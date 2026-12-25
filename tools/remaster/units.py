r"""Unit programs of the remaster, built on the player's PC (docs/REMASTER-UNITS.md).

    python tools/remaster/units.py build --archive <Gfx.bba> --output work/units/build-01

Appends native/remaster_units.hlsl to the shader source in the player's own archive and
compiles one program per unit program of the game. units.bin has the format of
materials.bin and contains programs of the game: never commit or ship it.
"""
import argparse
import concurrent.futures
import hashlib
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan')]
import materials

SOURCE = ROOT / 'native/remaster_units.hlsl'
GROUP, CONSTANTS = 1, range(204, 208)
LENT = (13, 14), (223,)  # samplers and constant of the surfaces: remaster_material.h owns and lends them
KINDS = [a + b for a in ('', 'Specular') for b in ('', 'Alpha')]
# (vertex programs of the game, its pixel program): replacement. Skin is people, horses and pigs only;
# the others also draw houses without a normal map, so they get a neutral surface.
SKIN = {(('VSSkinSkinningMain', 'VSSkinMain'), f'PSSkin{k}{p}Main'): f'UnitsSkin{k}{p}' for k in KINDS for p in ('', 'PlayerColor')}
SURFACE = {(('VSStandardMain', 'VSStandardInstancingMain', 'VSStandardSkinningMain'), f'PSDiffuse{k}{p or "Standard"}Main'): f'UnitsSurface{k}{p}' if k + p else 'UnitsSurfacePlain'
           for k in KINDS for p in ('', 'PlayerColor')}
PROGRAMS = {**SKIN, **SURFACE}


def wanted():
    return {(vertex, pixel): own for (vertices, pixel), own in PROGRAMS.items() for vertex in vertices}


def program():
    """Own source: the surfaces of the houses, then the units. s_Craft belongs to the relief these programs do not have."""
    block = re.search(r'(?s)// surfaces: begin.*?// surfaces: end', materials.source_text())[0]
    return '#define SURFACES_WITHOUT_NORMAL_MAP\nstatic const float s_Craft = 0;\n' + block + '\n' + SOURCE.read_text('ascii')


def fields(archive):
    """What the game's vertex program hands to the surface programs: [(type, name, semantic)]."""
    import assets_inventory
    source = assets_inventory.Source(archive)
    try:
        text = materials.flatten('Entity.inc', lambda name: source.read('Graphics/Shaders/' + name).decode('latin1'))
    finally:
        source.close()
    return re.findall(r'(float\d?)\s+(\w+)\s*:\s*(\w+)', re.search(r'(?s)struct\s+PSStandardIn\s*\{(.*?)\}', text)[1])


def build(archive, own=None, samples=None):
    """(units.bin, report); samples collects one original pair per replacement."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    import assets_inventory
    own = program() if own is None else own
    source, compiler = assets_inventory.Source(archive), materials.Compiler()
    read = lambda name: source.read('Graphics/Shaders/' + name).decode('latin1')
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()
    pairs, programs, report, rows, pool = {}, [], {}, wanted(), None
    try:
        text = materials.flatten('Entity.inc', read)
        own = '\n' + text + '\n' + own
        # The Windows compiler takes nearly all the time and works outside Python's lock.
        pool = concurrent.futures.ThreadPoolExecutor()
        compiled = {(define, name): pool.submit(compiler, f'#define {define}\n#define HIGH' + own, name)
                    for define in materials.FLAVORS.values() for name in sorted(set(PROGRAMS.values()))}
        for vendor, define in materials.FLAVORS.items():
            family = scene.Family(source.archive, f'Graphics/Shaders/Entity_{vendor}_High.ShaderLib', source.read)
            made, met = {}, set()
            for record in family.records:
                body = family.body(record)[2].decode('latin1')
                names = tuple(re.search(rf'{kind}_function\s*=\s*"(\w+)"', body) for kind in ('vs', 'ps'))
                name = rows.get(tuple(n and n[1] for n in names))
                if not name:
                    continue
                met.add((names[0][1], names[1][1]))
                original, vertex = family.pixel(record).code, sources.vertex(family, record)
                if name not in made:
                    code = assets.executable(compiled[define, name].result())
                    old, new = (materials.inspect(compiler.listing(c)) for c in (original, code))
                    lent = set(LENT[0]) if name in SURFACE.values() else set()
                    # The view direction is new for some programs; whether the vertex program gives it is checked below.
                    if not set(new['samplers']) - lent <= set(old['samplers']) or lent & set(old['samplers']) or not set(new['constants']) <= {*range(50), *CONSTANTS, *(LENT[1] if lent else ())} or max(old['constants']) >= CONSTANTS[0]:
                        raise ValueError(f'{name} needs more than the original offers.')
                    if code not in programs:
                        programs.append(code)
                    made[name] = programs.index(code)
                    report.setdefault(name, dict(instructions=[old['instructions'], new['instructions']], pairs=0))
                if not scene.compatible(vertex, original) or not scene.compatible(vertex, programs[made[name]]):
                    raise ValueError(f'{name}: shader pair does not fit.')
                if samples is not None:
                    samples.setdefault(name, (vertex, original, programs[made[name]]))
                entry = made[name], GROUP
                known = pairs.setdefault((key(vertex), key(original)), entry)
                if programs[known[0]] != programs[entry[0]]:
                    raise ValueError('One original pair has two replacements.')
                report[name]['pairs'] += known is entry
            if met != set(rows):
                raise ValueError('A unit program is missing.')
    finally:
        if pool:
            pool.shutdown(cancel_futures=True)
        source.close()
    raw = materials.pack(pairs, programs)
    materials.unpack(raw)
    return raw, dict(pairs=len(pairs), programs=len(programs), bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest(), details=report)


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
    (args.output / 'units.bin').write_bytes(raw)
    (args.output / 'units.private.json').write_text(json.dumps(report, indent=1))
    print(json.dumps(report, indent=1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
