r"""Road, path and yard programs of the remaster, built on the player's PC (docs/REMASTER-ROADS.md).

    python tools/remaster/roads.py build --archive <Gfx.bba> --output work/roads/build-01
    python tools/remaster/roads.py texture --output work/roads/texture-01

`build` puts native/remaster_roads.hlsl between the helpers and the pixel programs of the
shader source in the player's own archive and compiles one program per ground decal of the
game. roads.bin has the format of materials.bin and contains programs of the game: never
commit or ship it. `texture` draws the own detail picture (needs numpy; own data).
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

SOURCE = ROOT / 'native/remaster_roads.hlsl'
GROUP, SAMPLER, CONSTANTS = 1, 11, range(200, 203)
GROUND_MAP, FAR = 15, {183, 184, 185, 186, 187}  # roads and paths only: colour map of the landscape, its light, the season (remaster_slots.h)
ENTRIES = '//ENTRIES'
# library: {program of the game: replacement}. Selections and borders have libraries of their own (Overlay, Border).
PROGRAMS = {
    'Decal': {'PS_MainInner': 'RoadInner', 'PS_MainOuter': 'RoadOuter'},
    'Entity': {'PSDecalMain': 'RoadYard', 'PSDecalBumpMain': 'RoadYardBump', 'PSDecalParallaxMain': 'RoadYardParallax',
               'PSDetailDecalBumpMain': 'RoadFloorBump', 'PSDetailDecalParallaxMain': 'RoadFloorParallax'}}


def compose(text, define, own, library):
    """Player's helpers, own functions, player's programs, own entries."""
    first = re.search(r'(?m)^struct\s', text)
    if not first or own.count(ENTRIES) != 1:
        raise ValueError('Shader source has another shape.')
    helpers, entries = own.split(ENTRIES)
    strip = '#define ROAD_STRIP\n' if library == 'Decal' else ''
    return f'#define {define}\n#define HIGH\n{strip}' + text[:first.start()] + '\n' + helpers + '\n' + text[first.start():] + '\n' + entries


def build(archive, own=None, samples=None):
    """(roads.bin, report); samples collects one original pair per program."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    import assets_inventory
    own = SOURCE.read_text('ascii') if own is None else own
    source, compiler = assets_inventory.Source(archive), materials.Compiler()
    read = lambda name: source.read('Graphics/Shaders/' + name).decode('latin1')
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()
    pairs, programs, report = {}, [], {}
    try:
        for library, wanted in PROGRAMS.items():
            text = materials.flatten(library + '.inc', read)
            for vendor, define in materials.FLAVORS.items():
                family = scene.Family(source.archive, f'Graphics/Shaders/{library}_{vendor}_High.ShaderLib', source.read)
                whole, made = compose(text, define, own, library), {}
                for record in family.records:
                    name = re.search(r'ps_function\s*=\s*"(\w+)"', family.body(record)[2].decode('latin1'))
                    if not name or name[1] not in wanted:
                        continue
                    name, original = name[1], family.pixel(record).code
                    old = materials.inspect(compiler.listing(original))
                    if name not in made:
                        code = assets.executable(compiler(whole, wanted[name]))
                        new = materials.inspect(compiler.listing(code))
                        if (not set(new['samplers']) <= {*old['samplers'], SAMPLER, *([GROUND_MAP] if library == 'Decal' else [])} or not set(new['constants']) <= {*old['constants'], *CONSTANTS, *(FAR if library == 'Decal' else ())}
                                or not set(new['inputs']) <= set(old['inputs']) or max(old['samplers']) >= SAMPLER or max(old['constants']) >= min(FAR)):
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
        if set(report) != {name for wanted in PROGRAMS.values() for name in wanted}:
            raise ValueError('A road program is missing.')
    finally:
        source.close()
    raw = materials.pack(pairs, programs)
    materials.unpack(raw)
    return raw, dict(pairs=len(pairs), programs=len(programs), bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest(), details=report)


def trodden(size=1024, seed=41, stones=5200):
    """Own texture, 8 m repeat: earth pressed flat, clods between, small stones half sunk in, fine cracks."""
    import numpy as np
    rng = np.random.default_rng(seed)
    lumps = sum(materials.noise(size, c, seed + 40 + n) * a for n, (c, a) in enumerate(((4, .55), (9, .7), (19, .65), (41, .5), (83, .38), (170, .26), (300, .16))))
    height = np.tanh(lumps * 1.3) * .5                        # high places are worn flat
    crust, gap = materials.facets(size, 13, seed)
    dry = np.clip(1.7 * materials.noise(size, 5, seed + 9), 0, 1)
    crack = np.clip(gap / .05, 0, 1) ** .5
    height += (crack - 1) * .4 * dry
    tone = lumps * .4 + (rng.random((size, size)) - .5) * .9 - (1 - crack) * 1.1 * dry
    where = materials.noise(size, 6, seed + 5)
    for x, y, a, b, c, d in zip(*(rng.random((2, stones)) * size), rng.random(stones), rng.random(stones), rng.random(stones), rng.normal(size=stones)):
        if where[int(y), int(x)] < -.25 + .4 * d:
            continue
        r, half = 1.8 + 7.5 * a ** 4, 12
        gx, gy = np.arange(int(x) - half, int(x) + half + 1), np.arange(int(y) - half, int(y) + half + 1)
        px, py, t = gx[None, :] - x, gy[:, None] - y, b * 3.14
        px, py = px + (np.abs(py) - r * .4) * (a - .5) * .9, py + px * (d * .12)      # no two alike
        q = ((px * np.cos(t) + py * np.sin(t)) / r) ** 2 + ((py * np.cos(t) - px * np.sin(t)) / (r * (.55 + .45 * c))) ** 2
        rows, cols = np.nonzero(q < 1.9)
        q, rows, cols = q[rows, cols], gy[rows] % size, gx[cols] % size
        dome, stone = np.sqrt(np.clip(1 - q, 0, 1)), q < 1
        height[rows, cols] += np.where(stone, .05 + dome * r * .06, 0)
        tone[rows, cols] = np.where(stone, .55 + .45 * d + .5 * dome, tone[rows, cols] - .5)   # a dark seam around it
    return materials.relief(height, tone, .5, 1)


def texture():
    """roads-detail.bin: the format of the material textures."""
    return struct.pack('<8s2I', b'S7ROCK01', 1024, 11) + materials.chain(trodden(), .4)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=['build', 'texture'])
    parser.add_argument('--archive', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args(argv)
    if (ROOT / 'work').resolve() not in args.output.resolve().parents or args.output.exists():
        parser.error('Use a fresh output below work/.')
    if args.command == 'build':
        if not args.archive:
            parser.error('build needs --archive.')
        raw, report = build(args.archive)
        args.output.mkdir(parents=True)
        (args.output / 'roads.bin').write_bytes(raw)
        (args.output / 'roads.private.json').write_text(json.dumps(report, indent=1))
        print(json.dumps(report, indent=1))
    else:
        args.output.mkdir(parents=True)
        (args.output / 'roads-detail.bin').write_bytes(texture())
    return 0


if __name__ == '__main__':
    sys.exit(main())
