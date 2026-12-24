r"""Foliage programs of the remaster, built on the player's PC (docs/REMASTER-FOLIAGE.md).

    python tools/remaster/foliage.py build --archive <Gfx.bba> --output work/foliage/build-01

Appends native/remaster_foliage.hlsl to the shader source in the player's own archive and
compiles one program per tree program of the game. foliage.bin has the format of
materials.bin and contains programs of the game: never commit or ship it.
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

SOURCE = ROOT / 'native/remaster_foliage.hlsl'
GROUP, CONSTANTS = 1, range(208, 212)
# program of the game: replacement
PROGRAMS = {'PSLeafMain': 'FoliageLeaf', 'PSBBLeafMain': 'FoliageLeafModel', 'PSBillboardCombinedMain': 'FoliageBillboard',
            'PSBranchMain': 'FoliageBranch', 'PSBBBranchMain': 'FoliageBranchModel', 'PSFrondMain': 'FoliageFrond', 'PSBBFrondMain': 'FoliageFrondModel'}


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
        if set(report) != set(PROGRAMS):
            raise ValueError('A tree program is missing.')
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
