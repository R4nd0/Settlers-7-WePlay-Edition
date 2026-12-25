r"""What the remaster replaces and what is still the game's own (docs/REMASTER-COVERAGE.md).

    python tools/remaster/coverage.py numbers --archive <copy>/Base/BBA --output work/coverage/<fresh>
    python tools/remaster/coverage.py marker --archive <copy>/Base/BBA --output work/coverage/<fresh>

`numbers` builds the replacement programs, asks for every visible program of the game
whether one of them takes its place, and counts the model parts per class.
`marker` writes a private table for a lab host: every visible program keeps its shape and
alpha but paints one flat colour per class, grey if it has a replacement
(coverage_picture.py shows it in the game). Both only read the player's archives;
nothing they write may be committed or shipped, the numbers in summary.json excepted.
"""
import argparse
import collections
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan')]
import assets_inventory
import materials

FLAVOR = 'ATIx_High'
# Class: colour in the marker picture, records as Library.Record. The first match counts.
# Programs of passes that never reach the picture by themselves (depth, shadow map, glow input) are left out.
HIDDEN = re.compile(r'Depth|Shadow|Post|Synthesis|Update|Zero|Debug|^PostFX|^Cloud\.|^Sky\.Cloud(?!Dome)|^Water\.Ocean(Height|Depth|Wave)|^Water\.(Refraction|LavaGlow)')
CLASSES = (
    ('cliffs and mountains', (128, 128, 128), r'Cliff\.(Rock|Sediment)|Mountain\.'),
    ('trees', (0, 110, 0), r'SpeedTree\.'),
    ('ground, base picture', (120, 60, 0), r'Terrain\.Base'),
    ('ground layers', (190, 130, 60), r'Terrain\.(Bump|Parallax)?Layer'),
    ('ground on slopes', (255, 128, 0), r'Terrain\.Cliff'),
    ('border and grid marks', (255, 0, 160), r'Terrain\.(Sector|Grid|Overlay)|Overlay\.|Border\.Line|Entity\.(Ghost|WorkYard|UI)|Decal\.Preview|Primitive\.'),
    ('map edge', (90, 0, 60), r'Terrain\.Border|Border\.'),
    ('grass patches', (110, 200, 0), r'Clutter\.Grass'),
    ('plants and small things', (0, 255, 0), r'Clutter\.'),
    ('roads and ground decals', (255, 200, 0), r'Decal\.|Entity\.(Detail)?Decal'),
    ('crop fields', (200, 255, 0), r'Entity\.Field'),
    ('waterfalls', (0, 255, 255), r'Entity\.Waterfall'),
    ('water', (0, 0, 255), r'Water\.|Entity\.Water'),
    ('windows', (255, 255, 160), r'Entity\.Window'),
    ('flags and cloth', (255, 0, 0), r'Entity\.(Fabric|Flag|HangingFlag)'),
    ('construction sites', (150, 255, 200), r'Entity\.Construction'),
    ('roofs', (230, 170, 170), r'Entity\.Roof'),
    ('burning and ruined buildings', (120, 0, 0), r'Entity\.Rubble'),
    ('glowing parts', (255, 160, 160), r'Entity\.Glow'),
    ('people, skin', (255, 0, 255), r'Entity\.Skin(?!ning)'),
    ('plain moving models', (150, 0, 255), r'Entity\.Diffuse(Specular)?(Alpha)?(PlayerColor)?Skinning'),
    ('plain models in player colour', (90, 90, 255), r'Entity\.Diffuse(Specular)?(Alpha)?PlayerColor'),
    ('plain models', (0, 170, 255), r'Entity\.(Diffuse(Specular)?(Alpha)?|Blank)(Instancing)?Shader'),
    ('buildings and props with normals', (190, 190, 190), r'Entity\.'),
    ('particles', (255, 255, 255), r'Particle\.'),
    ('sky and clouds', (0, 60, 90), r'Sky\.|Cloud\.'),
    ('rain and lightning', (60, 0, 120), r'Rain\.|Lightning\.'),
)
COLOUR_OUTPUT, FLOAT, TEMP, DCL, DEF, COMMENT = 8, 2, 0, 0x1F, 0x51, 0xFFFE
GREY = dict(materials=(150, 150, 150), foliage=(100, 100, 100), water=(60, 60, 60))
OWN_CONSTANT = 223  # no program of the game uses more than c111


def kind(name):
    """Class of one record, or None for a pass that is not seen by itself."""
    return None if HIDDEN.search(name) else next((label for label, _, pattern in CLASSES if re.match(pattern, name)), 'other')


def tint(code, colour):
    """The same pixel program with one flat colour: alpha, discarded pixels and shape stay."""
    from tools.material_shaders.bytecode import decode, register_type
    from tools.graphics_lab.on12_motion_program import parameters, register, replaced
    instructions = [i for i in decode(code, stage='pixel') if i.opcode != COMMENT]
    used = {t & 0x7ff for i in instructions if i.opcode not in (DCL, DEF) for t in (i.words[n] for n in parameters(i)) if register_type(t) == TEMP}
    free = next(n for n in range(32) if n not in used)
    head = [i.words for i in instructions if i.opcode in (DCL, DEF, 0x30, 0x2F)]
    body = []
    for i in instructions:
        if i.opcode in (DCL, DEF, 0x30, 0x2F):
            continue
        words = list(i.words)
        for n in parameters(i):
            if register_type(words[n]) == COLOUR_OUTPUT and not words[n] & 0x7ff:
                words[n] = replaced(words[n], TEMP, free)
        body.append(tuple(words))
    mov = lambda target, mask, source: (0x02000001, register(*target) | mask << 16, register(*source) | 0xE4 << 16)
    constant = (0x05000000 | DEF, register(FLOAT, OWN_CONSTANT) | 0xF << 16, *struct.unpack('<4I', struct.pack('<4f', *(c / 255 for c in colour), 1)))
    out = [constant, *head, mov((TEMP, free), 0xF, (FLOAT, OWN_CONSTANT)), *body, mov((TEMP, free), 0x7, (FLOAT, OWN_CONSTANT)),
           mov((COLOUR_OUTPUT, 0), 0xF, (TEMP, free))]
    return struct.pack('<I', 0xFFFF0300) + b''.join(struct.pack(f'<{len(w)}I', *w) for w in out) + struct.pack('<I', 0xFFFF)


def records(source):
    """(Library.Record, pair key, pixel program) of every draw program of the game's own shader set."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()
    skipped = []
    for resource in sorted(n for n in source.archive.entries if re.fullmatch(rf'Graphics/Shaders/(\w+_{FLAVOR}|[A-Za-z]+)\.ShaderLib', n)):
        library = resource.rsplit('/', 1)[1].split('_')[0].split('.')[0]
        try:
            family = scene.Family(source.archive, resource, source.read)
        except ValueError:
            skipped.append(library)  # GUI: another file layout; drawn after the scene, see REMASTER-UI.md
            continue
        for name in family.records:
            pixel = family.pixel(name).code
            yield f'{library}.{name}', (key(sources.vertex(family, name)), key(pixel)), pixel
    # The game draws the rivers with the medium program at high quality, too.
    river = scene.Family(source.archive, f'Graphics/Shaders/Water_{FLAVOR.replace("High", "Medium")}.ShaderLib', source.read)
    pixel = river.pixel('RiverColor').code
    yield 'Water.RiverColorMedium', (key(sources.vertex(river, 'RiverColor')), key(pixel)), pixel
    if skipped != ['GUI']:
        raise ValueError(f'Unexpected shader libraries: {skipped}')


def replacements(archive):
    """{pair key: part} of what the remaster builds from this archive."""
    import build_data
    found = {}
    for name, part in build_data.PARTS.items():
        if not part.own:  # a new part of the package counts by itself
            raw = part.make(archive)
            if raw.startswith(materials.MAGIC):  # classes.bin holds pictures' classes, no programs
                found.update(dict.fromkeys(materials.unpack(raw)[0], name.split('.')[0]))
    return found


def survey(source, have):
    """{class: {records, replaced, programs}} and one row per pair."""
    rows = {}
    for name, pair, pixel in records(source):
        row = rows.setdefault(pair, dict(names=[], classes=[], part=have.get(pair), pixel=pixel))
        row['names'].append(name)
        if kind(name):
            row['classes'].append(kind(name))
    return {p: r for p, r in rows.items() if r['classes']}


def marker(rows):
    """Table for the lab host. Group 1; its order is the sorted order of the pairs."""
    pairs, codes, index = {}, [], {}
    colours = {label: colour for label, colour, _ in CLASSES}
    for pair, row in sorted(rows.items()):
        # What has a replacement is grey, so every colour in the picture is still the game's own.
        colour = GREY.get(row['part'], (120, 120, 120)) if row['part'] else colours.get(row['classes'][0], (80, 80, 80))
        code = tint(row['pixel'], colour)
        if code not in index:
            index[code] = len(codes)
            codes.append(code)
        pairs[pair] = index[code], materials.ROCK
    return materials.pack(pairs, codes)


def models(source):
    """{folder class: Counter(shader class)}: which program the parts of the game's models ask for."""
    result = collections.defaultdict(collections.Counter)
    for name in source.names('_mat.xml'):
        folder = name.lower().split('/')
        label = '/'.join(folder[1:3]) if len(folder) > 3 else folder[0]
        text = source.read(name).decode('utf-8', 'replace')
        for block in assets_inventory.MATERIAL.findall(text):
            found = re.search(r'<ShaderClass>(.*?)</ShaderClass>', block)
            result[label][found[1] if found else '?'] += 1
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=('numbers', 'marker'))
    parser.add_argument('--archive', type=Path, required=True, help='folder with Gfx.bba and Shr.bba')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if (ROOT / 'work').resolve() not in output.parents:
        parser.error('The output holds game data; use a folder below work/.')
    output.mkdir(parents=True, exist_ok=False)
    source = assets_inventory.Source(args.archive / 'Gfx.bba')
    try:
        rows = survey(source, replacements(args.archive / 'Gfx.bba'))
        shapes = models(source)
    finally:
        source.close()
    if args.command == 'marker':
        (output / 'marker.bin').write_bytes(marker(rows))
        listed = [dict(names=r['names'], kind=r['classes'][0], part=r['part'], vertex=p[0].hex(), pixel=p[1].hex()) for p, r in sorted(rows.items())]
        (output / 'marker.json').write_text(json.dumps(dict(classes={l: c for l, c, _ in CLASSES}, rows=listed), indent=1))
        print(json.dumps(dict(pairs=len(rows), programs=len({r['pixel'] for r in rows.values()}))))
        return 0
    table = collections.defaultdict(lambda: dict(programs=0, replaced=0, original=[]))
    for row in rows.values():
        entry = table[row['classes'][0]]
        entry['programs'] += 1
        entry['replaced'] += bool(row['part'])
        if not row['part']:
            entry['original'] += row['names']
    summary = dict(format='s7-remaster-coverage-v1', classes=dict(table), models={k: dict(v) for k, v in shapes.items()})
    (output / 'summary.json').write_text(json.dumps(summary, indent=1))
    for label, entry in table.items():
        print(f"{label:34} {entry['replaced']:3} of {entry['programs']:3}")
    return 0


if __name__ == '__main__':
    sys.exit(main())
