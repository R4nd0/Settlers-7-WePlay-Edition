"""DDS headers, S7MF models and texture naming of the game's own Gfx archive.

Read-only helpers of the asset inventory (docs/REMASTER-ASSETS.md). Nothing
here writes game data.
"""
import hashlib
import re
import struct

BLOCK = {'DXT1': 8, 'DXT3': 16, 'DXT5': 16, 'ATI1': 8, 'ATI2': 16, 'BC7 ': 16}
LEVEL = re.compile(r'(?i)^(?P<base>.*?)(?:_l(?P<level>[0-3]))?\.dds$')


def dds(data):
    """Width, height, stored levels, format and level sizes of a 2D DDS file."""
    if len(data) < 128 or data[:4] != b'DDS ' or struct.unpack_from('<I', data, 4)[0] != 124:
        raise ValueError('Not a DDS file')
    height, width = struct.unpack_from('<2I', data, 12)
    levels = max(1, struct.unpack_from('<I', data, 28)[0])
    flags, code, bits = struct.unpack_from('<I4sI', data, 80)
    masks = struct.unpack_from('<4I', data, 92)
    caps2 = struct.unpack_from('<I', data, 112)[0]
    if not 0 < width <= 16384 or not 0 < height <= 16384 or levels > 15:
        raise ValueError('Unreasonable DDS size')
    if flags & 4:
        name = code.decode('latin1')
        if name not in BLOCK:
            raise ValueError('Unsupported DDS format ' + name)
        size = lambda w, h: max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * BLOCK[name]
    else:
        name = f'{"L" if flags & 0x20000 else "A" if flags & 2 else "RGB"}{bits}'
        size = lambda w, h: (w * bits + 7) // 8 * h
    kind = 'cube' if caps2 & 0x200 else 'volume' if caps2 & 0x200000 else '2d'
    sizes, w, h = [], width, height
    for _ in range(levels):
        sizes.append(size(w, h))
        w, h = max(1, w // 2), max(1, h // 2)
    if kind == '2d' and 128 + sizes[0] > len(data):
        raise ValueError('Truncated DDS file')
    return dict(width=width, height=height, levels=levels, format=name, masks=masks, kind=kind, sizes=sizes, data=len(data) - 128)


def identity(info, data):
    """Content identity of a texture: size, format and the bytes of level 0.

    The native side computes the same value from the locked level 0
    (tools/remaster/assets_override.h), so an override never depends on a name.
    """
    head = struct.pack('<II4s', info['width'], info['height'], info['format'].encode('latin1')[:4].ljust(4, b'\0'))
    return hashlib.sha256(head + data[128:128 + info['sizes'][0]]).hexdigest()


def family(path):
    """('textures/buildings/b_farm_d', level or None) of an archive path."""
    folder, _, name = path.replace('\\', '/').lower().rpartition('/')
    folder = folder[folder.find('textures'):] if 'textures' in folder else folder
    match = LEVEL.match(name)
    if not match:
        return f'{folder}/{name}', None
    return f"{folder}/{match['base']}", match['level'] and int(match['level'])


def role(base):
    """Diffuse, normal, mask, height or other from the artists' suffix."""
    stem = base[:-3] if base.endswith('_hr') else base
    return {'d': 'diffuse', 'n': 'normal', 'm': 'mask', 'h': 'height', 's': 'snow'}.get(stem.rsplit('_', 1)[-1], 'other')


def model(data):
    """[(diffuse path, UV units per metre, surface m2)] of a S7MF model, or None.

    Positions are half floats in centimetres, UVs half floats at offset 8 of
    the first 24-byte stream. The reader accepts a file only when the submesh
    records cover the index buffer exactly.
    """
    import numpy as np
    if data[:4] != b'S7MF':
        return None
    count, indices, parts = struct.unpack_from('<2IH', data, 12)
    if not count or not indices or not parts:
        return None
    at = data.find(b'VST0')
    if at > 0 and struct.unpack_from('<I', data, at - 4)[0] == 24:
        start = at + 4
    else:
        at = data.find(struct.pack('<2I', 24 * count, 24))
        if at < 0:
            return None
        start = at + 12
    at = data.find(struct.pack('<3I', 2 * indices, 0, 0), start + 24 * count)
    if at < 0:
        return None
    order = np.frombuffer(data, '<u2', indices, at + 12)
    if order.max() >= count:
        return None
    for gap in range(4, 44, 2):
        records = [struct.unpack_from('<4H3I', data, at - gap - 20 * (parts - i)) for i in range(parts)]
        if records[0][6] == 0 and sum(r[5] for r in records) == indices and all(a[6] + a[5] == b[6] for a, b in zip(records, records[1:])):
            break
    else:
        return None
    raw = np.frombuffer(data, np.uint8, 24 * count, start).reshape(count, 24)
    points = raw[:, :6].copy().view('<f2').astype(float)
    uv = raw[:, 8:12].copy().view('<f2').astype(float)
    result = []
    for record in records:
        faces = order[record[6]:record[6] + record[5]].reshape(-1, 3)
        p, t = points[faces], uv[faces]
        area = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1) / 2
        e, f = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]
        texture = abs(e[:, 0] * f[:, 1] - e[:, 1] * f[:, 0]) / 2
        good = (area > 1) & (texture > 0)
        offset = 0x40 + record[1]
        end = data.find(b'\0', offset)
        name = data[offset:end].decode('latin1').replace('\\', '/').lower()
        if not good.any() or not name.endswith('.dds'):
            continue
        ratio = np.sqrt(texture[good] / area[good]) * 100
        rank = np.argsort(ratio)
        weight = np.cumsum(area[good][rank])
        result.append((name, float(ratio[rank][np.searchsorted(weight, weight[-1] / 2)]), float(area[good].sum() / 1e4)))
    return result
