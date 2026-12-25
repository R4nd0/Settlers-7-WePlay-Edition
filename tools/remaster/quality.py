"""Which of the game's shader qualities the generated programs cover (docs/REMASTER-MATERIALS.md)."""
import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parents[2]), str(Path(__file__).resolve().parents[1] / 'lan')]
import cloth
import foliage
import materials
import roads
import units
import water

QUALITIES = 'High', 'Medium', 'Low'


def state(found, covered):
    """A quality must be replaced as a whole or not at all: anything between shows new beside old."""
    if not found:
        raise ValueError('No draw program was found.')
    return 'covered' if covered == found else 'original' if not covered else 'partly'


def survey(archive, files):
    """{quality: {library: [records, covered]}} for the parts the generators replace."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    import assets_inventory
    have = {pair for raw in files for pair in materials.unpack(raw)[0]}
    wanted = {**{name: set(functions) for name, functions in materials.PROGRAMS.items()}, 'SpeedTree': set(foliage.PROGRAMS), 'Water': None}
    for library, functions in roads.PROGRAMS.items():
        wanted[library] = wanted.get(library, set()) | set(functions)
    wanted['Entity'] |= {pixel for _, pixel in units.PROGRAMS} | set(cloth.PROGRAMS)
    key, source, result = lambda code: hashlib.sha256(assets.executable(code)).digest(), assets_inventory.Source(archive), {}
    try:
        for quality in QUALITIES:
            for library, functions in wanted.items():
                count = result.setdefault(quality, {}).setdefault(library, [0, 0])
                for vendor in materials.FLAVORS:
                    family = scene.Family(source.archive, f'Graphics/Shaders/{library}_{vendor}_{quality}.ShaderLib', source.read)
                    for record in family.records:
                        name = re.search(r'ps_function\s*=\s*"(\w+)"', family.body(record)[2].decode('latin1'))
                        if record in water.RECORDS if functions is None else name and name[1] in functions:
                            count[0] += 1
                            count[1] += (key(sources.vertex(family, record)), key(family.pixel(record).code)) in have
    finally:
        source.close()
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('files', type=Path, nargs='+', help='materials.bin, water.bin, foliage.bin, roads.bin, units.bin and cloth.bin')
    args = parser.parse_args(argv)
    found = survey(args.archive, [path.read_bytes() for path in args.files])
    total = {quality: state(*map(sum, zip(*parts.values()))) for quality, parts in found.items()}
    print(json.dumps(dict(qualities=total, records=found), indent=1))
    return int('partly' in total.values())


if __name__ == '__main__':
    raise SystemExit(main())
