r"""Class maps of the building textures, made on the player's PC (docs/REMASTER-MATERIALS.md, "Surfaces").

    python tools/remaster/material_classes.py --archive <Gfx.bba> --output work/classes/01

Reads the textures of houses, castle and small objects in the player's archive and writes
one picture that says for every place which material is painted there. Nothing of it may be
committed or shipped. Standard library only: the launcher's Python has nothing else.

classes.bin: magic S7CLAS01, width, height, used textures; then width x height x 2 bytes, D3DFMT_A8L8.
  0..1023, 0..1023    where a texture is found (PLACES): first byte its number (0 unknown), second a check value
  1024 + number, 0..1 a texture: (x / 32, y / 32) and (side / 32, metres per picture width as 16 * (log2 + 4))
  from row 1024       the class maps: class * 16 + angle (0..7, steps of 22.5 degrees, 0 = grain
                      along u, 4 = along v), and one random value 1..255 per drawn stone, tile or plank, 128: none
A texture comes in up to four files, each with a few levels; the game binds one of them, by distance.
The program reads the last level that is there, so every file has its own place in the table.
"""
import argparse
import math
import operator
import os
import struct
import subprocess
import sys
from itertools import accumulate, chain, product
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan')]
KEEP, STONE, PLASTER, WOOD, TILE, STRAW, METAL, CANVAS, GLASS, ROPE, CLAY, WEATHERED, LEATHER = range(13)
BOARDS, WHOLE = (WOOD, WEATHERED), (PLASTER, CANVAS, GLASS, ROPE)  # long pieces; no pieces
PALE = 150  # darkest channel of white stone
MAGIC = b'S7CLAS01'
WIDTH, LIMIT, TABLE = 2048, 4096, 1024
# Places (sixteenths of the picture) and the channel that is read there; chosen so that no two of the
# textures below share a place in the table. The next channel of each goes into the check value.
PLACES = (13, 6, 0), (10, 11, 0), (1, 1, 0), (3, 7, 2)
B, D = 'textures/buildings/', 'textures/doodads/'


def places(blocks, width, height, alpha):
    """(four values 0..255, check value) as the card reads them from one level, between four texels."""
    size, across, colours = 16 if alpha else 8, max(1, (width + 3) // 4), []

    def texel(x, y):
        x, y = min(max(x, 0), width - 1), min(max(y, 0), height - 1)
        n = (y // 4 * across + x // 4) * size
        return decode(blocks[n:n + size], 4, 4, alpha)[y % 4 * 4 + x % 4]
    for x, y, _ in PLACES:
        u, v = (x + .5) / 16 * width - .5, (y + .5) / 16 * height - .5
        i, j = math.floor(u), math.floor(v)
        s, t = u - i, v - j
        four = texel(i, j), texel(i + 1, j), texel(i, j + 1), texel(i + 1, j + 1)
        colours.append([(p * (1 - s) + q * s) * (1 - t) + (k * (1 - s) + l * s) * t for p, q, k, l in zip(*four)])
    return [round(c[k]) for c, (_, _, k) in zip(colours, PLACES)], round(sum(c[(k + 1) % 3] for c, (_, _, k) in zip(colours, PLACES)) / 4)


NINTH = [n // 9 for n in range(256 * 9)]  # sums of nine cells


def five(c):
    return (c >> 11) * 527 + 23 >> 6, (c >> 5 & 63) * 259 + 33 >> 6, (c & 31) * 527 + 23 >> 6


def decode(data, width, height, alpha):
    """One DXT1 or DXT5 level as a list of (r, g, b)."""
    out, across = [(0, 0, 0)] * (width * height), max(1, (width + 3) // 4)
    for n in range(across * max(1, (height + 3) // 4)):
        a, b, bits = struct.unpack_from('<2HI', data, n * (16 if alpha else 8) + (8 if alpha else 0))
        p, q = five(a), five(b)
        if a > b or alpha:
            colours = p, q, tuple((2 * x + y) // 3 for x, y in zip(p, q)), tuple((x + 2 * y) // 3 for x, y in zip(p, q))
        else:
            colours = p, q, tuple((x + y) // 2 for x, y in zip(p, q)), (0, 0, 0)
        for k in range(16):
            x, y = n % across * 4 + k % 4, n // across * 4 + k // 4
            if x < width and y < height:
                out[y * width + x] = colours[bits >> 2 * k & 3]
    return out


# What 4 x 4 texels say about their direction, from the two index bits of each texel.
def _tables():
    weight = 0, 3, 1, 2
    rows = [[weight[n >> 2 * k & 3] for k in range(4)] for n in range(256)]
    total = [sum(r) for r in rows]
    steps = [(r[1] - r[0], r[2] - r[1], r[3] - r[2]) for r in rows]
    along = [a * a + b * b + c * c for a, b, c in steps]
    pair_sum, pair_x, pair_y, pair_xy = [], [], [], []
    for high in range(256):
        h, sh, th, ah = rows[high], steps[high], total[high], along[high]
        for low in range(256):
            l, sl = rows[low], steps[low]
            a, b, c, d = h[0] - l[0], h[1] - l[1], h[2] - l[2], h[3] - l[3]
            pair_sum.append(th + total[low]); pair_x.append(ah + along[low]); pair_y.append(a * a + b * b + c * c + d * d)
            pair_xy.append((sh[0] + sl[0]) * (a + b) + (sh[1] + sl[1]) * (b + c) + (sh[2] + sl[2]) * (c + d))
    return pair_sum, pair_x, pair_y, pair_xy


def box(field, side, reach, down=None):
    """Sums over (2 reach + 1) x (2 down + 1) cells; the edge repeats."""
    down = reach if down is None else down

    def line(rows):
        width = 2 * reach + 1
        for row in rows:
            row = [row[0]] * (reach + 1) + row + [row[-1]] * reach
            sums = list(accumulate(row))
            yield list(map(operator.sub, sums[width:], sums))
    rows = list(line(field[n * side:(n + 1) * side] for n in range(side)))
    padded = [rows[0]] * (down + 1) + rows + [rows[-1]] * down
    sums = list(accumulate(padded, lambda a, b: list(map(operator.add, a, b))))
    return list(chain.from_iterable(map(operator.sub, b, a) for a, b in zip(sums, sums[2 * down + 1:])))


def pieces(light, side, kind, turn):
    """Which stone, tile or plank a cell belongs to: every cell climbs to the brightest one near it, so the
    dark joints part them. One random byte 1..255 per piece; 128: none."""
    even = box(box(light, side, 1), side, 1)
    along, down = (box(box(light, side, *way), side, *way) for way in ((5, 0), (0, 5)))  # planks are long
    field = [e / 81 if k not in BOARDS or t in (2, 6) else (a if t in (0, 1, 7) else d) / 121 for e, a, d, k, t in zip(even, along, down, kind, turn)]
    top = [(int(v * 256) << 17) + n for n, v in enumerate(field)]
    for step in (1, side):
        rows = [top[n:n + side] for n in range(0, len(top), side)]
        if step == 1:
            top = list(chain.from_iterable(map(max, row, row[1:] + row[-1:], row[:1] + row[:-1]) for row in rows))
        else:
            top = list(chain.from_iterable(map(max, row, under, over) for row, under, over in zip(rows, rows[1:] + rows[-1:], rows[:1] + rows[:-1])))
    to = [v & 0x1ffff for v in top]
    while True:
        further = [to[n] for n in to]
        if further == to:
            break
        to = further
    return bytes(0 if not k else 128 if k in WHOLE else ((n * 2654435761 & 0xffffffff) >> 24) or 1 for n, k in zip(to, kind))


def general(r, g, b, clear, rough):
    """The class by colour (0..255), clearness of the direction (0..10) and roughness (0..15)."""
    most, least = max(r, g, b), min(r, g, b)
    rich = (most - least) / (most + 4)
    if most < 22:
        return KEEP
    hue = 0 if most == least else ((g - b) / (most - least) % 6 if most == r else (b - r) / (most - least) + 2 if most == g else (r - g) / (most - least) + 4) * 60
    if 62 < hue < 170 and rich > .42 and clear < 6:
        return KEEP  # leaves, moss
    if rich > .5 and 170 <= hue < 330:
        return KEEP  # painted blue and violet things
    if 34 < hue < 56 and rich > .62 and most > 150 and clear < 6:
        return METAL  # gilt
    if clear >= 6 and rich > .2 and rough > 1:
        return WOOD
    if (hue < 46 or hue > 345) and rich > .5 and most < 190:
        return WOOD
    if 175 < hue < 270 and rich > .1:
        return METAL if most < 140 else STONE
    if most > 140 and rough < 4 and rich < .5:
        return PLASTER
    return STONE


# material_regions.py: SCALE, RULES and REGIONS of the houses; props.py: of the small objects.
from material_regions import REGIONS as OWN, RULES, SCALE  # noqa: E402
import props  # noqa: E402

REGIONS = {**OWN, **props.REGIONS}
SCALE = {**SCALE, **getattr(props, 'SCALE', {})}


def classes(blocks, across, down, alpha, base, tables):
    """(side, bytes class * 16 + angle, bytes of the pieces) of one level's blocks."""
    side = across
    pair_sum, pair_x, pair_y, pair_xy = tables
    words = struct.unpack(f'<{len(blocks) // 2}H', blocks)
    first, step = (4, 8) if alpha else (0, 4)
    c0, c1, low, high = (words[first + n::step] for n in range(4))
    share = [(pair_sum[a] + pair_sum[b]) / 48 for a, b in zip(low, high)]
    statue = 'statue' in base
    r, g, b, ex, ey, exy, light = [], [], [], [], [], [], []
    colour = {}
    for a, z, w, l, h in zip(c0, c1, share, low, high):
        p = colour.get(a) or colour.setdefault(a, five(a))
        q = colour.get(z) or colour.setdefault(z, five(z))
        dr, dg, db = q[0] - p[0], q[1] - p[1], q[2] - p[2]
        r.append(p[0] + dr * w); g.append(p[1] + dg * w); b.append(p[2] + db * w)
        # Half the mean, half the darkest colour: a joint thinner than a cell counts too.
        step = dr * .3 + dg * .59 + db * .11
        light.append(p[0] * .3 + p[1] * .59 + p[2] * .11 + step * w * .5 + min(0, step) * .5)
        e = step ** 2 / 9
        m = (h & 255) << 8 | l >> 8
        ex.append(e * (pair_x[l] + pair_x[h])); ey.append(e * (pair_y[l] + pair_y[h] + pair_y[m])); exy.append(e * (pair_xy[l] + pair_xy[h] + pair_xy[m]) / 4)
    if down < across:  # a picture half as high as wide: every row twice
        twice = lambda f: list(chain.from_iterable(f[n * across:(n + 1) * across] * (across // down) for n in range(down)))
        r, g, b, ex, ey, exy, light = map(twice, (r, g, b, ex, ey, exy, light))
    # The direction of a board is clearer from a wider look; the near cells still decide.
    ex, ey, exy = ([p + q / 8 for p, q in zip(box(f, side, 2), box(f, side, 6))] for f in (ex, ey, exy))
    r, g, b = (box(f, side, 1) for f in (r, g, b))
    pale, change = RULES.get(base, (0, {}))
    known, kind, turn = {}, [], []
    for x, y, xy, red, green, blue in zip(ex, ey, exy, r, g, b):
        x *= .75  # three steps in a row of four, but also between the rows' halves
        total = x + y + 1e-3
        clear = math.sqrt((x - y) ** 2 + 4 * xy * xy) / total
        key = int(red) // 45, int(green) // 45, int(blue) // 45, int(clear * 10), min(15, int(math.sqrt(total) / 19))
        found = known.get(key)
        if found is None:
            found = general(*(5 * n + 2 for n in key[:3]), *key[3:])
            if found == STONE and pale and max(key[:3]) * 5 >= pale and min(key[:3]) * 1.8 > max(key[:3]):
                found = PLASTER
            found = change.get(found, found)
            known[key] = found
        kind.append(found)
        # The grain runs across the steepest way.
        turn.append(int(round((math.atan2(2 * xy, x - y) / 2 + math.pi / 2) / (math.pi / 8))) & 7)
    # Single cells follow their neighbours.
    votes = {n: box([int(k == n) for k in kind], side, 2) for n in set(kind)}
    names = list(votes)
    kind = [names[row.index(max(row))] for row in zip(*votes.values())]
    ours = base not in props.REGIONS
    for entry in REGIONS.get(base, ()):
        what, u0, v0, u1, v1, angle = entry
        x0, x1 = round(u0 * side), round(u1 * side)
        for y in range(round(v0 * side), round(v1 * side)):
            at = y * side
            if isinstance(what, tuple):  # (from, to): only this class changes
                kind[at + x0:at + x1] = [what[1] if k == what[0] else k for k in kind[at + x0:at + x1]]
            else:
                kind[at + x0:at + x1] = [what if ours or props.rule(what, *map(NINTH.__getitem__, map(int, c))) else KEEP for c in zip(r[at + x0:at + x1], g[at + x0:at + x1], b[at + x0:at + x1])]
            if angle is not None:
                turn[at + x0:at + x1] = [angle] * (x1 - x0)
    grained = WOOD, STRAW, WEATHERED, ROPE, CANVAS
    # Boards run straight: only a clear slant is one.
    straight = 0, 0, 2, 4, 4, 4, 6, 0
    value = [k * 16 + (straight[t] if k in grained else 0) if k else 0 for k, t in zip(kind, turn)]
    piece = bytearray(pieces(light, side, kind, turn))
    # Marble, white cornices and columns are one piece: patches would look like camouflage.
    mean = [box(c, side, 3) for c in (r, g, b)]
    for n, (k, *c) in enumerate(zip(kind, *mean)):
        if k == STONE and (statue or min(c) > PALE * 49 and min(c) > .7 * max(c)):
            piece[n] = 128
    return side, bytes(value), bytes(piece)


def levels(data):
    """(blocks, width, height, 16 bytes a block) of every level of a texture file."""
    import assets_formats as formats
    info = formats.dds(data)
    if info['format'] not in ('DXT1', 'DXT5'):
        raise ValueError(f'No block format: {info["format"]}.')
    at, w, h, size = 128, info['width'], info['height'], 16 if info['format'] == 'DXT5' else 8
    for _ in range(max(1, info['levels'])):
        count = max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * size
        yield data[at:at + count], w, h, size == 16
        at, w, h = at + count, max(1, w // 2), max(1, h // 2)


def read(source, base, files):
    """(blocks of the level that is read, blocks across, down, alpha, colours of PLACES for every file)."""
    raw = {n: list(levels(source.read(name))) for n, name in files.items()}
    known = [places(*chain_[-1]) for chain_ in raw.values()]
    # A cell of the map is 4 texels, at most about a decimetre on the house.
    size = 1024 if SCALE[base] > 13 else 512
    best = min((l for chain_ in raw.values() for l in chain_), key=lambda l: (l[1] > size, abs(l[1] - size)))
    return best[0], max(1, (best[1] + 3) // 4), max(1, (best[2] + 3) // 4), best[3], known


def wanted(source):
    """{family: {level: file}} of every texture with a scale."""
    import assets_formats as formats
    found = {}
    for name in source.names('.dds'):
        base, level = formats.family(name)
        if base in SCALE:
            found.setdefault(base, {})[level] = name
    # The smallest file has the number 0 or none.
    for files in found.values():
        files.setdefault(0, files.pop(None, None))
        files.pop(None, None)
    return found


def part(archive, bases):
    import assets_inventory
    source, tables = assets_inventory.Source(archive), _tables()
    try:
        files = wanted(source)
        out = []
        for base in bases:
            blocks, across, down, alpha, colours = read(source, base, files[base])
            out.append((base, colours, *classes(blocks, across, down, alpha, base, tables)))
        return out
    finally:
        source.close()


class Helper:
    """A process that makes the maps of one texture after another; it gets the texture files, so it never reads the archive."""

    def __init__(self, archive, source):
        self.source, self.files = source, wanted(source)
        self.run = subprocess.Popen([sys.executable, '-I', '-B', __file__, '--serve'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                    creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))

    def __call__(self, base):
        import pickle
        files = self.files[base]
        pickle.dump((base, files, {name: self.source.read(name) for name in files.values()}), self.run.stdin)
        self.run.stdin.flush()
        row = pickle.load(self.run.stdout)  # our own process wrote it
        if isinstance(row, str):
            raise ValueError(row)
        return row

    def close(self):
        self.run.stdin.close()
        self.run.wait()
        self.run.stdout.close()


def serve(stdin, stdout):
    import pickle
    tables = _tables()
    while True:
        try:
            base, files, data = pickle.load(stdin)
        except EOFError:
            return
        try:
            blocks, across, down, alpha, colours = read(type('Files', (), dict(read=staticmethod(data.__getitem__))), base, files)
            row = base, colours, *classes(blocks, across, down, alpha, base, tables)
        except Exception as error:  # noqa: BLE001 - the part names it
            row = f'{type(error).__name__}: {error}'
        pickle.dump(row, stdout)
        stdout.flush()


def spread(value):
    """The steps of 32 a card may see: decoders differ by a few units."""
    return {max(0, value - 3) >> 3, min(255, value + 3) >> 3}


def pack(rows):
    """rows: (base, [(four values, check) of every file], side, value, piece)."""
    order = sorted(rows, key=lambda r: (-r[2], r[0]))
    at, x, y, line = {}, 0, TABLE, 0
    for base, _, side, *_ in order:
        if x + side > WIDTH:
            x, y, line = 0, y + line, 0
        at[base], x, line = (x, y), x + side, max(line, side)
    height = y + line
    if len(order) > 255 or height > LIMIT:
        raise ValueError('Too many textures.')
    first, second = bytearray(WIDTH * height), bytearray(WIDTH * height)
    taken, alike = {}, set()
    # First the exact places, then their neighbours where nothing else is.
    for exact in (True, False):
        for number, (base, known, *_) in enumerate(order, 1):
            for four, check in known:
                for a, b, c, d in [tuple(v >> 3 for v in four)] if exact else product(*map(spread, four)):
                    place = (c * 32 + d) * WIDTH + a * 32 + b
                    if taken.setdefault(place, number) == number:
                        if exact or not first[place]:
                            first[place], second[place] = number, check
                    elif exact:
                        alike.add(tuple(sorted((base, order[taken[place] - 1][0]))))
    for number, (base, _, side, value, piece) in enumerate(order, 1):
        px, py = at[base]
        scale = max(0, min(255, round(16 * (math.log2(SCALE[base]) + 4))))
        for row, pair in enumerate(((px // 32, py // 32), (side // 32, scale))):
            first[row * WIDTH + TABLE + number], second[row * WIDTH + TABLE + number] = pair
        for n in range(side):
            to = (py + n) * WIDTH + px
            first[to:to + side], second[to:to + side] = value[n * side:(n + 1) * side], piece[n * side:(n + 1) * side]
    body = bytearray(2 * WIDTH * height)
    body[::2], body[1::2] = first, second
    return struct.pack('<8s3I', MAGIC, WIDTH, height, len(order)) + bytes(body), [r[0] for r in order], sorted(alike)


def build(archive, workers=None):
    """(classes.bin, report)."""
    import assets_inventory
    import pickle
    source = assets_inventory.Source(archive)
    bases = sorted(wanted(source))
    source.close()
    import materials
    if workers is None and materials.Compiler.farm:
        raw, order, alike = pack(materials.Compiler.farm.classes(bases))
        return raw, dict(textures=len(order), bytes=len(raw), order=order, alike=alike)
    workers = min(workers or max(1, (os.cpu_count() or 1) // 2), 6)
    if workers == 1:
        rows = part(archive, bases)
    else:
        runs = [subprocess.Popen([sys.executable, '-I', '-B', __file__, '--part', str(n), str(workers), str(archive)], stdout=subprocess.PIPE,
                                 creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0)) for n in range(workers)]
        texts = [run.communicate()[0] for run in runs]
        if any(run.returncode for run in runs):
            raise ValueError('A class map could not be made.')
        rows = list(chain.from_iterable(pickle.loads(text) for text in texts))  # our own processes wrote it
    raw, order, alike = pack(rows)
    return raw, dict(textures=len(order), bytes=len(raw), order=order, alike=alike)


def main():
    if sys.argv[1:2] == ['--serve']:
        serve(sys.stdin.buffer, sys.stdout.buffer)
        return 0
    if sys.argv[1:2] == ['--part']:
        import pickle
        import assets_inventory
        n, count, archive = int(sys.argv[2]), int(sys.argv[3]), Path(sys.argv[4])
        source = assets_inventory.Source(archive)
        bases = sorted(wanted(source))
        source.close()
        sys.stdout.buffer.write(pickle.dumps(part(archive, bases[n::count])))
        return 0
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if (ROOT / 'work').resolve() not in args.output.resolve().parents or args.output.exists():
        parser.error('Use a fresh output below work/.')
    raw, report = build(args.archive)
    args.output.mkdir(parents=True)
    (args.output / 'classes.bin').write_bytes(raw)
    (args.output / 'order.private.txt').write_text('\n'.join(report['order']))
    print(report['textures'], 'textures,', report['bytes'], 'bytes', report['alike'])
    return 0


if __name__ == '__main__':
    sys.exit(main())
