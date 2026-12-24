"""Texture packs for assets_override.h: an index sorted by content identity and one data file.

A pack is private data of one PC: it is made from the player's own files and
never shipped. Building is atomic; a pack without index.bin does not exist.
"""
import hashlib
import os
import struct
from pathlib import Path

import assets_formats as formats

HEADER = struct.Struct('<8s2I')
ENTRY = struct.Struct('<32s32sQ6I')
MAGIC = b'S7TXPAK1'
CODES = {'DXT1': b'DXT1', 'DXT5': b'DXT5', 'BC5': b'ATI2', 'BC7': b'BC7 '}


def level_bytes(code, width, height):
    return max(1, (width + 3) // 4) * max(1, (height + 3) // 4) * (8 if code == 'DXT1' else 16)


def levels(code, width, height):
    """Complete chain; BC5 and BC7 stop at 4x4 (see Valid() in assets_override.h)."""
    count = max(width, height).bit_length()
    return count if code in ('DXT1', 'DXT5') else max(1, min(width, height).bit_length() - 2)


def payload(code, width, height, count, data):
    """Check that data is exactly the chain the header promises."""
    if code not in CODES or not 0 < width <= 8192 or not 0 < height <= 8192 or not 0 < count <= max(width, height).bit_length():
        raise ValueError('Unsupported replacement')
    if sum(level_bytes(code, max(1, width >> n), max(1, height >> n)) for n in range(count)) != len(data):
        raise ValueError('Replacement data does not match its size')
    return data


class Writer:
    """with Writer(folder) as pack: pack.add(identity, 'DXT1', w, h, levels, data)"""
    def __init__(self, folder):
        self.folder = Path(folder)
        self.rows = {}

    def __enter__(self):
        self.folder.mkdir(parents=True, exist_ok=True)
        (self.folder / 'index.bin').unlink(missing_ok=True)
        self.stream = open(self.folder / 'pack.bin', 'wb')
        return self

    def add(self, identity, code, width, height, count, data):
        payload(code, width, height, count, data)
        if identity in self.rows:
            return
        self.rows[identity] = ENTRY.pack(bytes.fromhex(identity), hashlib.sha256(data).digest(), self.stream.tell(), len(data), width, height, count,
                                         struct.unpack('<I', CODES[code])[0], 0)
        self.stream.write(data)

    def __exit__(self, kind, *_):
        self.stream.flush()
        os.fsync(self.stream.fileno())
        self.stream.close()
        if kind is None:
            temporary = self.folder / 'index.tmp'
            temporary.write_bytes(HEADER.pack(MAGIC, 1, len(self.rows)) + b''.join(self.rows[k] for k in sorted(self.rows)))
            os.replace(temporary, self.folder / 'index.bin')


def read(folder):
    """[(identity, code, width, height, levels, offset, bytes)] after checking every payload."""
    index = (Path(folder) / 'index.bin').read_bytes()
    magic, version, count = HEADER.unpack_from(index)
    if magic != MAGIC or version != 1 or len(index) != HEADER.size + count * ENTRY.size:
        raise ValueError('Not a texture pack')
    names, result = {v: k for k, v in CODES.items()}, []
    with open(Path(folder) / 'pack.bin', 'rb') as stream:
        for n in range(count):
            key, digest, offset, size, width, height, chain, code, _ = ENTRY.unpack_from(index, HEADER.size + n * ENTRY.size)
            stream.seek(offset)
            data = stream.read(size)
            name = names[struct.pack('<I', code)]
            payload(name, width, height, chain, data)
            if hashlib.sha256(data).digest() != digest:
                raise ValueError('Damaged pack entry')
            result.append((key.hex(), name, width, height, chain, offset, size))
    return result


def dds_identity(data):
    return formats.identity(formats.dds(data), data)
