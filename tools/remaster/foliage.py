r"""Foliage programs of the remaster, built on the player's PC (docs/REMASTER-FOLIAGE.md).

    python tools/remaster/foliage.py build --archive <Gfx.bba> --output work/foliage/build-01

Appends native/remaster_foliage.hlsl to the shader source in the player's own archive and
compiles one program per tree and per plant program of the game. foliage.bin has the format
of materials.bin and contains programs of the game: never commit or ship it.
"""
import argparse
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan')]
import materials

SOURCE = ROOT / 'native/remaster_foliage.hlsl'
GROUP, PLANTS, VERTEX, CONSTANTS = 1, 2, 4, range(208, 216)
WITH_GROUND, NO_PIXEL = b'\xff' * 32, bytes(32)  # in place of a program: pair on top of the ground materials; vertex program
GROUND_MAP = 15
SEASON = {186, 187}  # remaster_slots.h: the season's tint of the ground, for grass
# program of the game: replacement
PROGRAMS = {'PSLeafMain': 'FoliageLeaf', 'PSBBLeafMain': 'FoliageLeafModel', 'PSBillboardCombinedMain': 'FoliageBillboard',
            'PSBranchMain': 'FoliageBranch', 'PSBBBranchMain': 'FoliageBranchModel', 'PSFrondMain': 'FoliageFrond', 'PSBBFrondMain': 'FoliageFrondModel'}

SMALL = {'PSGrassMain': 'FoliagePlantGrass', 'PSDiffuseGrassMain': 'FoliagePlantFlower', 'PSVegetationMain': 'FoliagePlantBush'}


def with_place(code):
    """The game's vertex program of a plant plus one output, TEXCOORD7: instance x, y and scale times height.

    Only appended: every word that computes the position stays, or the plant would miss its own depth.
    """
    words = list(struct.unpack(f'<{len(code) // 4}I', code))
    if words[0] != 0xfffe0300 or words[-1] != 0xffff:
        raise ValueError('Not a vs_3_0 program.')
    inputs, outputs, last, at, temporaries = {}, {}, 0, 1, 0
    while words[at] != 0xffff:
        length = (words[at] >> 24 & 15) + 1 if words[at] & 0xffff != 0xfffe else (words[at] >> 16 & 0x7fff) + 1
        if words[at] & 0xffff == 0x1f:
            register, usage = words[at + 2], words[at + 1]
            kind = (register >> 28 & 7) | (register >> 8 & 0x18)
            {1: inputs, 6: outputs}[kind][usage & 31, usage >> 16 & 15] = register & 0x7ff
            last = at + length
        elif words[at] & 0xffff not in (0xfffe, 0x51):
            for word in words[at + 1:at + length]:
                if word >> 31 and not (word >> 28 & 7) | (word >> 8 & 0x18):
                    temporaries = max(temporaries, (word & 0x7ff) + 1)
        at += length
    POSITION, TEXCOORD = 0, 5
    free = next(n for n in range(12) if n not in outputs.values())
    if (TEXCOORD, 7) in outputs or temporaries >= 32:
        raise ValueError('No free output.')
    source, instance = inputs[POSITION, 0], inputs[TEXCOORD, 3]
    t = temporaries
    target = lambda kind, n, mask: 0x80000000 | (kind & 7) << 28 | (kind & 0x18) << 8 | n | mask << 16
    value = lambda kind, n, swizzle: 0x80000000 | (kind & 7) << 28 | (kind & 0x18) << 8 | n | swizzle << 16
    XYZW, ZZZZ, ZZZW = 0xe4, 0xaa, 0xea
    # One input register per instruction: mov t, instance; mul t.zw, t.z, position.z; mov output, t
    tail = [0x02000001, target(0, t, 15), value(1, instance, XYZW), 0x03000005, target(0, t, 12), value(0, t, ZZZZ), value(1, source, ZZZZ),
            0x02000001, target(6, free, 15), value(0, t, XYZW)]
    words[at:at] = tail
    words[last:last] = [0x0200001f, 0x80000000 | TEXCOORD | 7 << 16, target(6, free, 15)]
    return struct.pack(f'<{len(words)}I', *words)


def plants(source, compiler, own, lab, vendor, define, pairs, programs, report, samples):
    """Adds the programs of Clutter.inc: pixel programs in group 2, vertex programs in group 4."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    read = lambda name: source.read('Graphics/Shaders/' + name).decode('latin1')
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()
    family = scene.Family(source.archive, f'Graphics/Shaders/Clutter_{vendor}_High.ShaderLib', source.read)
    text, mark = materials.flatten('Clutter.inc', read), '#define FOLIAGE_PLANTS\n' + ('#define FOLIAGE_LAB\n' if lab else '')
    plain = f'#define {define}\n#define HIGH\n{mark}#define PLANT_GRASS PSGrassMain\n{text}\n{own}'
    tuft = materials.compose(text, define, materials.SOURCE.read_text('ascii'), materials.PROGRAMS['Clutter'], 'TUFT')
    detailed = f'{mark}#define PLANT_GRASS Remaster_PSGrassMain\n{tuft}\n{own}'
    index = lambda code: programs.index(code) if code in programs else programs.append(code) or len(programs) - 1
    for record in family.records:
        body = family.body(record)[2].decode('latin1')
        name, stage = re.search(r'ps_function\s*=\s*"(\w+)"', body), re.search(r'vs_function\s*=\s*"(\w+)"', body)
        # Without instancing the place is a constant. Those programs stay original.
        if not name or name[1] not in SMALL or 'Instancing' not in stage[1]:
            continue
        name, original, vertex = name[1], family.pixel(record).code, sources.vertex(family, record)
        old, patched = materials.inspect(compiler.listing(original)), with_place(assets.executable(vertex))
        variants = [(key(vertex), plain)] + ([(WITH_GROUND, detailed)] if name == 'PSGrassMain' else [])
        for left, whole in variants:
            code = assets.executable(compiler(whole, SMALL[name]))
            new = materials.inspect(compiler.listing(code))
            extra = {12, 13, 14}, {*range(216, 221)}
            if (not set(new['samplers']) <= {*old['samplers'], GROUND_MAP, *(extra[0] if whole is detailed else ())}
                    or not set(new['constants']) <= {*old['constants'], 2, 6, 8, *CONSTANTS, *SEASON, *(extra[1] if whole is detailed else ())} or max(old['constants']) >= CONSTANTS[0]):
                raise ValueError(f'{name} needs more than the original offers.')
            if not scene.compatible(patched, code):
                raise ValueError(f'{name}: shader pair does not fit.')
            entry = index(code), PLANTS
            if pairs.setdefault((left, key(original)), entry) != entry:
                raise ValueError('One original pair has two replacements.')
            report.setdefault(name + ('+ground' if whole is detailed else ''), dict(instructions=[old['instructions'], new['instructions']], pairs=1))
        entry = index(patched), VERTEX
        if pairs.setdefault((key(vertex), NO_PIXEL), entry) != entry:
            raise ValueError('One vertex program has two replacements.')
        if samples is not None:
            samples.setdefault(name, (vertex, original, patched))
    # Corn: every vertex program of the game fits as it is.
    family = scene.Family(source.archive, f'Graphics/Shaders/Entity_{vendor}_High.ShaderLib', source.read)
    code, whole = None, f"#define {define}\n#define HIGH\n{mark}#define FOLIAGE_FIELD\n{materials.flatten('Entity.inc', read)}\n{own}"
    for record in family.records:
        if not re.search(r'ps_function\s*=\s*"PSFieldMain"', family.body(record)[2].decode('latin1')):
            continue
        original, vertex = family.pixel(record).code, sources.vertex(family, record)
        code = code or assets.executable(compiler(whole, 'FoliagePlantField'))
        old, new = materials.inspect(compiler.listing(original)), materials.inspect(compiler.listing(code))
        if not set(new['samplers']) <= {*old['samplers'], GROUND_MAP} or not set(new['constants']) <= {*old['constants'], *CONSTANTS} or max(old['constants']) >= CONSTANTS[0]:
            raise ValueError('PSFieldMain needs more than the original offers.')
        if not scene.compatible(vertex, code):
            raise ValueError('PSFieldMain: shader pair does not fit.')
        pairs[key(vertex), key(original)] = index(code), PLANTS
        if samples is not None:
            samples.setdefault('PSFieldMain', (vertex, original))
        report.setdefault('PSFieldMain', dict(instructions=[old['instructions'], new['instructions']], pairs=0))['pairs'] += 1


def build(archive, own=None, lab=False, samples=None):
    """(foliage.bin, report); samples collects one original pair per program."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    import assets_inventory
    own = SOURCE.read_text('ascii') if own is None else own
    source, compiler = assets_inventory.Source(archive), materials.Compiler()
    read = lambda name: source.read('Graphics/Shaders/' + name).decode('latin1')
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()
    pairs, programs, report = {}, [], {}
    try:
        text = materials.flatten('SpeedTree.inc', read)
        for vendor, define in materials.FLAVORS.items():
            family = scene.Family(source.archive, f'Graphics/Shaders/SpeedTree_{vendor}_High.ShaderLib', source.read)
            whole, made = f'#define {define}\n#define HIGH\n' + ('#define FOLIAGE_LAB\n' if lab else '') + text + '\n' + own, {}
            for record in family.records:
                name = re.search(r'ps_function\s*=\s*"(\w+)"', family.body(record)[2].decode('latin1'))
                if not name or name[1] not in PROGRAMS:
                    continue
                name, original = name[1], family.pixel(record).code
                old = materials.inspect(compiler.listing(original))
                if name not in made:
                    code = assets.executable(compiler(whole, PROGRAMS[name]))
                    new = materials.inspect(compiler.listing(code))
                    if (not set(new['samplers']) <= set(old['samplers']) or not set(new['constants']) <= {*old['constants'], *CONSTANTS}
                            or not set(new['inputs']) <= set(old['inputs']) or max(old['constants']) >= CONSTANTS[0]):
                        raise ValueError(f'{name} needs more than the original offers.')
                    if code not in programs:
                        programs.append(code)
                    made[name] = programs.index(code)
                    report.setdefault(name, dict(instructions=[old['instructions'], new['instructions']], pairs=0))
                vertex = sources.vertex(family, record)
                if not scene.compatible(vertex, original) or not scene.compatible(vertex, programs[made[name]]):
                    raise ValueError(f'{name}: shader pair does not fit.')
                if samples is not None:
                    samples.setdefault(name, (vertex, original))
                entry = made[name], GROUP
                known = pairs.setdefault((key(vertex), key(original)), entry)
                if programs[known[0]] != programs[entry[0]]:
                    raise ValueError('One original pair has two replacements.')
                report[name]['pairs'] += known is entry
            plants(source, compiler, own, lab, vendor, define, pairs, programs, report, samples)
        if set(report) != {*PROGRAMS, *SMALL, 'PSGrassMain+ground', 'PSFieldMain'}:
            raise ValueError('A tree or plant program is missing.')
    finally:
        source.close()
    raw = materials.pack(pairs, programs)
    materials.unpack(raw)
    return raw, dict(pairs=len(pairs), programs=len(programs), bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest(), details=report)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=['build'])
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--lab', action='store_true', help='diagnostic views; never for players')
    args = parser.parse_args(argv)
    if (ROOT / 'work').resolve() not in args.output.resolve().parents or args.output.exists():
        parser.error('Use a fresh output below work/.')
    raw, report = build(args.archive, lab=args.lab)
    args.output.mkdir(parents=True)
    (args.output / 'foliage.bin').write_bytes(raw)
    (args.output / 'foliage.private.json').write_text(json.dumps(report, indent=1))
    print(json.dumps(report, indent=1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
