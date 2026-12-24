r"""Window, cloth and building site programs of the remaster, built on the player's PC (docs/REMASTER-CLOTH.md).

    python tools/remaster/cloth.py build --archive <Gfx.bba> --output work/cloth/build-01

Appends native/remaster_cloth.hlsl to the shader source in the player's own archive and
compiles two programs per program of the game: the full one and a cheaper one. cloth.bin has
the format of materials.bin; its second half holds the cheaper programs in the same order.
It contains programs of the game: never commit or ship it.
"""
import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan')]
import materials

SOURCE = ROOT / 'native/remaster_cloth.hlsl'
GLASS, CLOTH, SITE = 1, 2, 4  # switch bits
CONSTANTS = range(211, 215)
# program of the game: (replacement, bit). The glow pictures (PS*PostMain) go to another target
# and the transparent building while placing one (PSGhostMain) is information: both stay original.
# PSGlowAlphaMain is the same program, word for word, as a building material of materials.py.
PROGRAMS = {'PSWindowMain': ('ClothWindow', GLASS), 'PSGlowMain': ('ClothGlow', GLASS),
            'PSFabricMain': ('ClothFabric', CLOTH), 'PSFabricAlphaMain': ('ClothFabricAlpha', CLOTH), 'PSFabricFlagMain': ('ClothFlag', CLOTH),
            'PSConstructionSiteMain': ('ClothSite', SITE), 'PSRubbleMain': ('ClothRubble', SITE), 'PSRubbleAlphaMain': ('ClothRubbleAlpha', SITE)}


def build(archive, own=None, samples=None):
    """(cloth.bin, report); samples collects one original pair and its bit per program."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    import assets_inventory
    own = SOURCE.read_text('ascii') if own is None else own
    source, compiler = assets_inventory.Source(archive), materials.Compiler()
    read = lambda name: source.read('Graphics/Shaders/' + name).decode('latin1')
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()
    pairs, both, report = {}, [], {}
    try:
        text = materials.flatten('Entity.inc', read)
        for vendor, define in materials.FLAVORS.items():
            family = scene.Family(source.archive, f'Graphics/Shaders/Entity_{vendor}_High.ShaderLib', source.read)
            whole, made = f'#define {define}\n#define HIGH\n%s{text}\n{own}', {}
            for record in family.records:
                name = re.search(r'ps_function\s*=\s*"(\w+)"', family.body(record)[2].decode('latin1'))
                if not name or name[1] not in PROGRAMS:
                    continue
                name, original = name[1], family.pixel(record).code
                entry, bit = PROGRAMS[name]
                if name not in made:
                    old, counts, codes = materials.inspect(compiler.listing(original)), [], []
                    for level in ('', '#define CLOTH_SIMPLE\n'):
                        code = assets.executable(compiler(whole.replace('%s', level, 1), entry))
                        new = materials.inspect(compiler.listing(code))
                        if (not set(new['samplers']) <= set(old['samplers']) or not set(new['constants']) <= {*old['constants'], *CONSTANTS}
                                or not set(new['inputs']) <= set(old['inputs']) or max(old['constants']) >= CONSTANTS[0]):
                            raise ValueError(f'{name} needs more than the original offers.')
                        codes.append(code)
                        counts.append(new['instructions'])
                    if codes not in both:
                        both.append(codes)
                    made[name] = both.index(codes)
                    report.setdefault(name, dict(instructions=[old['instructions'], *counts], pairs=0))
                vertex = sources.vertex(family, record)
                if not scene.compatible(vertex, original) or not all(scene.compatible(vertex, code) for code in both[made[name]]):
                    raise ValueError(f'{name}: shader pair does not fit.')
                if samples is not None:
                    samples.setdefault(name, (vertex, original, bit))
                found = made[name], bit
                known = pairs.setdefault((key(vertex), key(original)), found)
                if both[known[0]] != both[found[0]] or known[1] != bit:
                    raise ValueError('One original pair has two replacements.')
                report[name]['pairs'] += known is found
        if set(report) != set(PROGRAMS):
            raise ValueError('A program is missing.')
    finally:
        source.close()
    raw = materials.pack(pairs, [codes[0] for codes in both] + [codes[1] for codes in both])
    materials.unpack(raw)
    return raw, dict(pairs=len(pairs), programs=2 * len(both), bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest(), details=report)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=['build'])
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args(argv)
    if (ROOT / 'work').resolve() not in args.output.resolve().parents or args.output.exists():
        parser.error('Use a fresh output below work/.')
    raw, report = build(args.archive)
    args.output.mkdir(parents=True)
    (args.output / 'cloth.bin').write_bytes(raw)
    (args.output / 'cloth.private.json').write_text(json.dumps(report, indent=1))
    print(json.dumps(report, indent=1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
