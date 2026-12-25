r"""Own drawn surfaces of buildings (docs/REMASTER-MATERIALS.md, "Surfaces"): stone, plaster,
wood, tile, straw and metal, sixteen squares of 512 texels in one picture. No game data;
needs numpy and runs when the payload is assembled.

    python tools/remaster/surfaces.py --output work/surfaces/01     (pictures to look at)

One square: slope x, slope y, tone, height, every mean .5. The middle 448 texels repeat,
the edge of 32 texels is the wrapped neighbour, so that small levels do not bleed.
Grain runs along x.
"""
import argparse
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster')]
KEEP, STONE, PLASTER, WOOD, TILE, STRAW, METAL, CANVAS, GLASS, ROPE, CLAY, WEATHERED, LEATHER = range(13)
NAMES = 'keep', 'stone', 'plaster', 'wood', 'tile', 'straw', 'metal', 'canvas', 'glass', 'rope', 'clay', 'weathered', 'leather'
SQUARE, EDGE, SIDE, ACROSS = 512, 32, 448, 4
MAGIC = b'S7SURF01'  # magic, width, height, levels, 16 floats: metres per square; then the levels, A8R8G8B8


def noise(cells, seed, size=SIDE):
    """Periodic gradient noise; cells: (across x, across y)."""
    import numpy as np
    nx, ny = cells if isinstance(cells, tuple) else (cells, cells)
    angle = np.random.default_rng(seed).random((ny, nx)) * 2 * np.pi
    x, y = np.arange(size) * nx / size, np.arange(size) * ny / size
    ix, iy, fx, fy = np.floor(x).astype(int), np.floor(y).astype(int), x % 1, y % 1
    s = lambda f: f * f * f * (f * (f * 6 - 15) + 10)
    value = 0
    for dy in (0, 1):
        for dx in (0, 1):
            a = angle[np.ix_((iy + dy) % ny, (ix + dx) % nx)]
            value = value + (np.cos(a) * (fx - dx)[None, :] + np.sin(a) * (fy - dy)[:, None]) * (s(fx) if dx else 1 - s(fx))[None, :] * (s(fy) if dy else 1 - s(fy))[:, None]
    return value * 1.5


def bend(image, dx, dy):
    """The picture read at shifted places (texels), wrapped, bilinear."""
    import numpy as np
    size = image.shape[0]
    y, x = np.mgrid[0:size, 0:size].astype(float)
    x, y = x + dx, y + dy
    ix, iy = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = x - ix, y - iy
    at = lambda a, b: image[a % size, b % size]
    return (at(iy, ix) * (1 - fx) + at(iy, ix + 1) * fx) * (1 - fy) + (at(iy + 1, ix) * (1 - fx) + at(iy + 1, ix + 1) * fx) * fy


def strokes(count, seed, length, width, angle, spread, soft=1.5, size=SIDE, where=None):
    """Many brush strokes laid over each other, thin at their ends: (value of the top stroke
    -1..1, its profile 0..1)."""
    import numpy as np
    rng = np.random.default_rng(seed)
    value, body = np.zeros((size, size)), np.zeros((size, size))
    for x, y, a, b, c, d in zip(*(rng.random((2, count)) * size), rng.normal(size=count), rng.random(count), rng.random(count), rng.uniform(-1, 1, count)):
        if where is not None and where[int(y), int(x)] < b:
            continue
        way = angle(x, y) if callable(angle) else angle
        t, l, w = way + a * spread, length * (.5 + b), width * (.6 + .8 * c)
        half = int(l + 3)
        gx, gy = np.arange(int(x) - half, int(x) + half + 1), np.arange(int(y) - half, int(y) + half + 1)
        px, py = gx[None, :] - x, gy[:, None] - y
        along, across = (px * np.cos(t) + py * np.sin(t)) / l, np.abs(py * np.cos(t) - px * np.sin(t))
        cover = np.clip((w * np.clip(1 - along ** 2, 0, 1) ** .6 - across) / soft, 0, 1)
        rows, cols = np.nonzero(cover)
        k = cover[rows, cols]
        rows, cols = gy[rows] % size, gx[cols] % size
        value[rows, cols] += (d - value[rows, cols]) * k
        body[rows, cols] += (k - body[rows, cols]) * k
    return value, body


def cracks(cells, seed, thin):
    """Fine broken lines, 1 on the line; only in places."""
    import numpy as np
    from materials import facets
    gap = facets(SIDE, cells, seed)[1]
    line = np.clip(1 - gap / thin, 0, 1)
    return line * np.clip(noise(4, seed + 71) * 3 - .15, 0, 1)


def octaves(first, seed, steps, fall=.6):
    grow = lambda c, n: (c[0] * 2 ** n, c[1] * 2 ** n) if isinstance(c, tuple) else c * 2 ** n
    return sum(noise(grow(first, n), seed + n) * fall ** n for n in range(steps))


def stone():
    """Dressed stone: flat chisel marks, pits, a few cracks, broad patches of tone."""
    import numpy as np
    broad = octaves(3, 1, 3)
    marks, body = strokes(1500, 5, 17, 3.2, lambda x, y: .6 + .5 * np.sin(x * 2 * np.pi / SIDE) + .4 * np.cos(y * 2 * np.pi / SIDE), .3)
    grit = octaves(40, 9, 3, .8)
    pits = np.clip(octaves(26, 15, 2) - .38, 0, 1) * 3
    line = cracks(5, 31, .035)
    height = broad * 1.2 + marks * .30 + grit * .28 - pits * .8 - line * 1.4
    tone = broad * 1.0 + marks * .62 + grit * .35 - pits * 1.0 - line * 2.0
    return height, tone, 1.6


def plaster():
    """Lime plaster: wide trowel arcs, grain, stains running down, hair cracks."""
    import numpy as np
    broad = octaves(2, 101, 4, .65)
    arcs, body = strokes(420, 103, 46, 9, lambda x, y: 2.2 * np.sin(x * 2 * np.pi / SIDE + 1) + 1.4 * np.cos(y * 2 * np.pi / SIDE), .5, 5)
    grain = octaves(56, 109, 2, .8)
    line = np.maximum(cracks(4, 131, .022), cracks(7, 141, .02) * .7)
    chips = np.clip(octaves(9, 151, 3) - .55, 0, 1) * 4
    height = broad * 1.0 + arcs * .42 + grain * .18 - line * 1.3 - np.clip(chips, 0, .7)
    tone = broad * 1.25 + arcs * .55 + grain * .25 - line * 1.8 - chips * .6
    return height, tone, 2.4


def grained(seed, split, rough):
    """Wood along x: year rings drawn out, bent around knots, fibres and splits."""
    import numpy as np
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:SIDE, 0:SIDE].astype(float)
    wrap = lambda d: (d + SIDE / 2) % SIDE - SIDE / 2
    shift, knots = noise((1, 3), seed) * 13 + noise((3, 6), seed + 1) * 6, np.zeros((SIDE, SIDE))
    for kx, ky, r in zip(*(rng.random((2, 5)) * SIDE), rng.uniform(5, 9, 5)):
        px, py = wrap(x - kx), wrap(y - ky)
        reach = np.exp(-(px / (r * 5)) ** 2 - (py / (r * 2.2)) ** 2)
        shift -= np.sign(py + 1e-6) * reach * r * 1.6
        knots = np.maximum(knots, np.clip(1.25 - np.hypot(px * .7, py) / r, 0, 1))
    rings = octaves((2, 15), seed + 5, 3, .7)
    fibre = octaves((6, 96), seed + 11, 2, .8)
    rings, fibre = bend(rings, 0, shift), bend(fibre, 0, shift)
    lines, _ = strokes(split, seed + 21, 62, 1.3, 0, .015, .8)
    line = bend(np.clip(-lines, 0, 1), 0, shift)
    board = noise((2, 5), seed + 31)
    height = rings * .75 + fibre * .45 * rough - line * 1.2 * rough + knots * .4
    tone = rings * 1.15 + fibre * .75 - line * 1.7 - knots * 1.7 + board * .6
    return height, tone


def wood():
    return *grained(201, 230, 1), 1.3


def tile():
    """Fired clay and slate: speckle, streaks from the rain along y, spots of lichen."""
    import numpy as np
    broad, speck = octaves(4, 301, 3), octaves(48, 305, 2, .8)
    streak = octaves((26, 3), 309, 3, .7)
    spots = np.clip(octaves(11, 315, 3) - .42, 0, 1) * 3
    flakes, _ = strokes(900, 321, 13, 4, 1.57, .5, 2)
    height = broad * .6 + speck * .35 + flakes * .4 + np.clip(spots, 0, 1) * .5
    tone = broad * .9 + streak * .8 + speck * .4 + flakes * .55 + spots * .9
    return height, tone, 1.4


def straw():
    """Thatch: stalks along x over each other."""
    import numpy as np
    top, body = strokes(5200, 401, 40, 2.3, 0, .07, 1.2)
    broad = octaves((2, 5), 405, 3)
    return body * .9 + top * .7 + broad * .5, top * 1.1 + body * .5 + broad * .7, 1.0


def metal():
    """Forged sheet: shallow hammer marks, scratches, patches of patina."""
    import numpy as np
    from materials import facets
    dents = np.clip(facets(SIDE, 12, 501)[1] / .5, 0, 1) ** 1.5
    broad = octaves(3, 505, 4, .65)
    scratch, _ = strokes(260, 511, 34, .8, .3, .9, .7)
    return dents * 1.0 + broad * .35 + scratch * .12, broad * 1.25 + dents * .35 + scratch * .75, 1.2


OWN = {STONE: stone, PLASTER: plaster, WOOD: wood, TILE: tile, STRAW: straw, METAL: metal}
CONTRAST = {PLASTER: .5, STONE: .55, WOOD: .6, TILE: .55, STRAW: .6, METAL: .5}


def squares():
    """{class: (HxWx4 bytes, metres)}; props.py adds the surfaces of small objects."""
    from materials import relief
    made = {}
    for kind, draw in OWN.items():
        height, tone, metres = draw()
        made[kind] = relief(height, tone, CONTRAST[kind], 1), metres
    try:
        import props
    except ImportError:
        return made
    import numpy as np
    for kind, (image, metres) in props.tiles().items():
        if image.shape[:2] != (SIDE, SIDE):
            from PIL import Image
            image = np.stack([np.asarray(Image.fromarray((np.tile(image[..., n], (3, 3)) * 255).astype(np.float32)).resize((SIDE * 3, SIDE * 3), Image.BOX))[SIDE:2 * SIDE, SIDE:2 * SIDE] / 255 for n in range(4)], -1)
        made[kind] = np.clip(np.rint(image * 255), 0, 255).astype(np.uint8) if image.dtype != np.uint8 else image, metres
    return made


def texture():
    """The file for the host."""
    import numpy as np
    made = squares()
    metres = [made[n][1] if n in made else 1. for n in range(ACROSS * ACROSS)]
    whole = np.full((SQUARE * ACROSS, SQUARE * ACROSS, 4), 127.5, np.float32)
    around = np.arange(-EDGE, SIDE + EDGE) % SIDE
    for kind, (image, _) in made.items():
        y, x = kind // ACROSS * SQUARE, kind % ACROSS * SQUARE
        whole[y:y + SQUARE, x:x + SQUARE] = image[np.ix_(around, around)]
    levels, first = [], None
    while whole.shape[0] >= ACROSS * 16:  # 16 texels a square: smaller ones would mix neighbours
        # Averaging takes contrast away; some of it comes back, or the drawing is gone at the normal distance.
        out = np.empty_like(whole)
        side = whole.shape[0] // ACROSS
        spread = np.array([[whole[y * side:(y + 1) * side, x * side:(x + 1) * side].std((0, 1)) for x in range(ACROSS)] for y in range(ACROSS)])
        first = spread if first is None else first
        gain = np.clip((first / np.maximum(spread, 1e-3)) ** .45, 1, 2.6)
        for y in range(ACROSS):
            for x in range(ACROSS):
                s = slice(y * side, (y + 1) * side), slice(x * side, (x + 1) * side)
                out[s] = 127.5 + (whole[s] - 127.5) * gain[y, x]
        levels.append(np.clip(np.rint(out[..., [2, 1, 0, 3]]), 0, 255).astype(np.uint8).tobytes())
        whole = whole.reshape(whole.shape[0] // 2, 2, whole.shape[1] // 2, 2, 4).mean((1, 3))
    return struct.pack('<8s3I16f', MAGIC, SQUARE * ACROSS, SQUARE * ACROSS, len(levels), *metres) + b''.join(levels)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if (ROOT / 'work').resolve() not in args.output.resolve().parents or args.output.exists():
        parser.error('Use a fresh output below work/.')
    from PIL import Image
    import numpy as np
    args.output.mkdir(parents=True)
    for kind, (image, metres) in squares().items():
        light = np.clip((image[..., 2] / 127.5) * (1 + (image[..., 0] / 127.5 - 1) * -.5 + (image[..., 1] / 127.5 - 1) * .5) * 120, 0, 255)
        Image.fromarray(light.astype(np.uint8)).save(args.output / f'{NAMES[kind]}.png')
    (args.output / 'surfaces.bin').write_bytes(texture())
    return 0


if __name__ == '__main__':
    sys.exit(main())
