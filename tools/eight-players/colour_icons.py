"""Icons of the player colours 7 (orange) and 8 (white), made from the player's own six coloured sets.

The game keeps each coloured icon six times in its texture sheets. Orange is a weighted sum of the six
versions, white their brightness wherever the colour changes. Result: one PNG and the places in it.
Runs on the player's computer without other packages; the sheets come from Gfx.bba.
"""
import json
from pathlib import Path
import struct
import zlib

HERE = Path(__file__).resolve().parent
TEXTURE = 'Graphics/Textures/GUI/wp_colours.png'
WIDTH = 512
# Least squares over red, yellow, green, cyan, blue, magenta (1, .5, 1) for (1, .5, 0).
ORANGE = (.4615, .3846, .1538, -.1154, -.0385, .1538)


def places():
    return json.loads((HERE / 'icon-places.json').read_text(encoding='utf-8'))


def decode(png, last_row):
    """RGBA rows 0..last_row-1 of an 8-bit RGBA PNG."""
    if png[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('not a PNG')
    at, data, head = 8, bytearray(), None
    while at < len(png):
        size, kind = struct.unpack_from('>I4s', png, at)
        if kind == b'IHDR':
            head = struct.unpack_from('>IIBBBBB', png, at + 8)
        elif kind == b'IDAT':
            data += png[at + 8:at + 8 + size]
        at += size + 12
    width, height, depth, kind, _, _, interlace = head
    if (depth, kind, interlace) != (8, 6, 0):
        raise ValueError('unexpected PNG kind')
    stride = width * 4
    last_row = min(last_row, height)
    raw = zlib.decompressobj().decompress(bytes(data), (stride + 1) * last_row)
    rows, above = [], bytearray(stride)
    for y in range(last_row):
        start = y * (stride + 1)
        kind, row = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        if kind == 1:
            for i in range(4, stride):
                row[i] = (row[i] + row[i - 4]) & 255
        elif kind == 2:
            row = bytearray((a + b) & 255 for a, b in zip(row, above))
        elif kind == 3:
            for i in range(stride):
                row[i] = (row[i] + ((row[i - 4] if i > 3 else 0) + above[i] >> 1)) & 255
        elif kind == 4:
            for i in range(4):
                row[i] = (row[i] + above[i]) & 255
            for i in range(4, stride):
                a, b, c = row[i - 4], above[i], above[i - 4]
                p, q, r = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                row[i] = (row[i] + (a if p <= q and p <= r else b if q <= r else c)) & 255
        elif kind:
            raise ValueError('unknown PNG filter')
        rows.append(row)
        above = row
    return rows


def encode(width, rows):
    def part(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    body = b''.join(b'\0' + bytes(row) for row in rows)
    return (b'\x89PNG\r\n\x1a\n' + part(b'IHDR', struct.pack('>IIBBBBB', width, len(rows), 8, 6, 0, 0, 0))
            + part(b'IDAT', zlib.compress(body, 9)) + part(b'IEND', b''))


def recolour(six):
    """Two pixel rows (orange, white) from the same row of the six coloured versions."""
    orange, white = bytearray(), bytearray()
    for i in range(0, len(six[0]), 4):
        pixel = [row[i:i + 4] for row in six]
        orange += bytes(min(255, max(0, int(sum(k * p[c] for k, p in zip(ORANGE, pixel)) + .5))) for c in range(4))
        bright = min(238, sum(max(p[:3]) for p in pixel) / 6 + 15)
        change = min(1, max(max(p[c] for p in pixel) - min(p[c] for p in pixel) for c in range(3)) / 50)
        white += bytes(int(change * bright + (1 - change) * sum(p[c] for p in pixel) / 6 + .5) for c in range(3))
        white.append(sum(p[3] for p in pixel) // 6)
    return orange, white


# The rank numbers I to VI stand in gui_01; VII and VIII are put together from V with II and III.
RANK_SIZE, RANK_FIVE, RANKS = (47, 19), 1119, {7: 978, 8: 1025}
RANK_ROW = 1081


def rank_number(rows, second):
    w, h = RANK_SIZE
    def glyph(u):
        used = [x for x in range(u, u + w) if any(rows[RANK_ROW + y][x * 4 + 3] for y in range(h))]
        return range(used[0], used[-1] + 1)
    columns = [*glyph(RANK_FIVE), *glyph(second)][:w]
    left = (w - len(columns)) // 2
    result = []
    for y in range(h):
        row = bytearray(w * 4)
        for at, x in enumerate(columns, left):
            row[at * 4:at * 4 + 4] = rows[RANK_ROW + y][x * 4:x * 4 + 4]
        result.append(row)
    return result


def layout():
    """{(colour, key, size): (u, v, w, h)}, rows from tall to flat with two pixels between."""
    table, x, y, tall = {}, 0, 0, 0
    for key, size, _, w, h, _ in sorted(places(), key=lambda row: (-row[4], row[0], row[1])):
        for colour in (7, 8):
            if x + w > WIDTH:
                x, y, tall = 0, y + tall + 2, 0
            table[colour, key, size] = (x, y, w, h)
            x, tall = x + w + 2, max(tall, h)
    top = y + tall + 2
    for at, rank in enumerate(RANKS):
        table[0, 'rank', rank] = (at * (RANK_SIZE[0] + 2), top, *RANK_SIZE)
    return table, top + RANK_SIZE[1]


def build(sheet):
    """sheet(name) returns the bytes of Graphics/Textures/GUI/<name>.png."""
    table, height = layout()
    page = [bytearray(WIDTH * 4) for _ in range(height + 3 & ~3)]
    needed = {'gui_01': RANK_ROW + RANK_SIZE[1]}
    for _, _, name, _, h, six in places():
        needed[name] = max(needed.get(name, 0), max(v for _, v in six) + h)
    sheets = {name: decode(sheet(name), rows) for name, rows in needed.items()}
    for key, size, name, w, h, six in places():
        for line in range(h):
            result = recolour([sheets[name][v + line][u * 4:(u + w) * 4] for u, v in six])
            for colour, row in zip((7, 8), result):
                u, v, _, _ = table[colour, key, size]
                page[v + line][u * 4:(u + w) * 4] = row
    for rank, second in RANKS.items():
        u, v, w, _ = table[0, 'rank', rank]
        for line, row in enumerate(rank_number(sheets['gui_01'], second)):
            page[v + line][u * 4:(u + w) * 4] = row
    return encode(WIDTH, page), table
