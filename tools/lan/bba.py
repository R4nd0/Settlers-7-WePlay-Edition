"""Read and append replacements to S7 production BBA archives.

Format/crypto adapted from Eisenmonoxid/S7Packer (MIT, copyright 2025).
See LICENSE.S7Packer.txt. Existing entry order, names and filename hash tables
are retained; this module never opens an input file for writing.
"""
from dataclasses import dataclass
import gzip
import struct
import zlib
from pathlib import Path


def canonical_gzip(data):
    """Keep the release byte stream identical across Python/OS versions.

    Python 3.11/3.12 may delegate mtime=0 to zlib, whose gzip OS byte is 3
    on Linux. The verified Windows/CPython stream uses 255 (unspecified).
    This header field is outside gzip's data CRC; BBA's encoded CRC is computed
    after normalization as usual. All executable/archive fingerprints remain.
    """
    folder = Path(__file__).resolve().parent
    root = folder.parent.parent if folder.name == 'lan' else folder.parent
    library = root / 'Runtime/compression/libweplay-zlib.so'
    if library.is_file():
        from canonical_deflate import compress
        return compress(data, library)
    encoded = bytearray(gzip.compress(data, compresslevel=9, mtime=0))
    encoded[9] = 255
    return bytes(encoded)

MASK = 0xFFFFFFFF
MIB = 1048576
HEAD_KEYS = (623092400, 3578011951, 428883204, 211416760)
FILE_KEYS = (892421091, 3702197895, 3064602941, 189782668)
XOR = (68040748, 166934560, 1719695735, 4247314248)


def crc32(data):
    return zlib.crc32(data) & MASK


def _mix(y, z, total, key):
    return (((y >> 5 ^ z << 2) + (y << 4 ^ z >> 3))
            ^ ((total ^ z) + (key ^ y))) & MASK


def crypt(data, keys, delta, rounds, encrypt=False):
    if len(data) < 8 or len(data) % 4:
        raise ValueError("Invalid BBA encrypted block size")
    words = list(struct.unpack("<" + "I" * (len(data) // 4), data))
    total = 0 if encrypt else (rounds * delta) & MASK
    for _ in range(rounds):
        if encrypt:
            total = (total + delta) & MASK
            e = (total >> 2) & 3
            y = words[-1]
            for p in range(len(words) - 1):
                z = words[p + 1]
                words[p] = (words[p] + _mix(y, z, total, keys[(p & 3) ^ e])) & MASK
                y = words[p]
            words[-1] = (words[-1] + _mix(y, words[0], total, keys[((len(words) - 1) & 3) ^ e])) & MASK
        else:
            e = (total >> 2) & 3
            z = words[0]
            for p in range(len(words) - 1, 0, -1):
                y = words[p - 1]
                words[p] = (words[p] - _mix(y, z, total, keys[(p & 3) ^ e])) & MASK
                z = words[p]
            words[0] = (words[0] - _mix(words[-1], z, total, keys[e])) & MASK
            total = (total - delta) & MASK
    return struct.pack("<" + "I" * len(words), *words)


def _gzip_xor(payload, name_length, encrypt=False):
    result = bytearray(payload)
    for offset in range(0, len(result), MIB):
        if len(result) - offset < 16:
            raise ValueError("BBA compressed chunk is too short")
        words = list(struct.unpack_from("<4I", result, offset))
        if encrypt:
            words[0] ^= words[3] ^ name_length ^ XOR[0]
            words[1] ^= words[0] ^ name_length ^ XOR[1]
            words[2] ^= words[1] ^ name_length ^ XOR[2]
            words[3] ^= words[2] ^ name_length ^ XOR[3]
        else:
            words[3] ^= words[2] ^ name_length ^ XOR[3]
            words[2] ^= words[1] ^ name_length ^ XOR[2]
            words[1] ^= words[0] ^ name_length ^ XOR[1]
            words[0] ^= words[3] ^ name_length ^ XOR[0]
        struct.pack_into("<4I", result, offset, *words)
    return bytes(result)


@dataclass(frozen=True)
class Entry:
    name: str
    directory_offset: int
    values: tuple


class Archive:
    def __init__(self, raw, *, copy=True):
        """Parse an archive; optionally borrow a caller-owned read-only buffer.

        A borrowed mapping must stay open for this object's entire lifetime.
        Directory/payload checks are identical; replace() still returns new bytes.
        """
        if copy:
            self.raw = bytes(raw)
        else:
            with memoryview(raw) as view:
                if not view.readonly or not view.c_contiguous or view.itemsize != 1:
                    raise ValueError("Borrowed BBA input must be a contiguous read-only byte buffer")
            self.raw = raw
        if len(raw) < 32 or raw[:4] != b"BAF\x06":
            raise ValueError("Not a supported production BBA v6 archive")
        self.header_size = struct.unpack_from("<I", raw, 8)[0]
        if self.header_size not in (16, 64) or 16 + self.header_size > len(raw):
            raise ValueError("Unsupported BBA header size")
        self.header = crypt(raw[16:16 + self.header_size], HEAD_KEYS, 1231853475, 7)
        offset, high, size, checksum = struct.unpack_from("<4I", self.header)
        if high or offset < 16 + self.header_size or offset + size > len(raw):
            raise ValueError("Invalid BBA directory range")
        encoded = raw[offset:offset + size]
        if crc32(encoded) != checksum:
            raise ValueError("BBA encrypted directory CRC32 mismatch")
        self.directory = crypt(encoded, FILE_KEYS, 1532281822, 8)
        if len(self.directory) < 276:
            raise ValueError("BBA directory is truncated")
        _, entries_offset, self.hash_table_offset = struct.unpack_from("<3I", self.directory)
        if entries_offset != 272 or not 276 <= self.hash_table_offset <= len(self.directory) - 4:
            raise ValueError("Unsupported BBA directory layout")
        count = struct.unpack_from("<I", self.directory, entries_offset)[0]
        if not 0 < count <= 100000:
            raise ValueError("Invalid BBA entry count")
        position = entries_offset + 4
        self.entries = {}
        for _ in range(count):
            if position + 64 > self.hash_table_offset:
                raise ValueError("Truncated BBA entry")
            values = struct.unpack_from("<16I", self.directory, position)
            name_length = values[12]
            padded = ((name_length + 3) & ~3) + (4 if name_length % 4 == 0 else 0)
            if not 0 < name_length < 10000 or position + 64 + padded > self.hash_table_offset:
                raise ValueError("Invalid BBA entry name")
            name = self.directory[position + 64:position + 64 + name_length].rstrip(b"\0").decode("ascii").replace("\\", "/")
            if name in self.entries:
                raise ValueError("Duplicate BBA entry: " + name)
            self.entries[name] = Entry(name, position, values)
            position += 64 + padded
        if position != self.hash_table_offset:
            raise ValueError("Unexpected bytes between BBA entries and hash table")
        hash_count = struct.unpack_from("<I", self.directory, self.hash_table_offset)[0]
        if self.hash_table_offset + 4 + hash_count * 8 != len(self.directory):
            raise ValueError("Invalid BBA filename hash table size")

    def read(self, name):
        entry = self.entries[name]
        v = entry.values
        if v[4] == 256:
            raise ValueError("Cannot read a BBA directory as a file")
        if v[6] < 16 + self.header_size or v[6] + v[8] > len(self.raw):
            raise ValueError("Invalid BBA payload range: " + name)
        payload = self.raw[v[6]:v[6] + v[8]]
        # The pristine Ubisoft HE Interface.bba has stale stored compressed
        # checksums for 206 of its 284 files. The whole input fingerprint is
        # pinned by prepare.py; directory CRC and decompressed CRC/size remain
        # mandatory. Newly written payloads receive their actual encoded CRC.
        if v[4] == 17:
            result = gzip.decompress(_gzip_xor(payload, v[12]))
        elif v[4] == 0:
            result = payload
        elif v[4] == 2:
            if not 0 < v[10] <= MIB:
                raise ValueError("Unsupported BBA TEA block size")
            result = b"".join(crypt(payload[p:p + v[10]] + b"\0" * (-len(payload[p:p + v[10]]) % 4),
                                    tuple(key ^ v[12] for key in FILE_KEYS), 1532281822, 8)[:len(payload[p:p + v[10]])]
                              for p in range(0, len(payload), v[10]))
        else:
            raise ValueError("Unsupported BBA file type: " + str(v[4]))
        if len(result) != v[2] or crc32(result) != v[3]:
            raise ValueError("BBA decompressed size/CRC32 mismatch: " + name)
        return result

    def children(self):
        """{entry name: [child names]} following the archive's own directory links."""
        by_offset = {entry.directory_offset - 276: entry for entry in self.entries.values()}
        tree = {}
        for entry in self.entries.values():
            if entry.values[4] != 256:
                continue
            names, link, seen = [], entry.values[14], set()
            while link != MASK:
                child = by_offset.get(link)
                if child is None or link in seen:
                    raise ValueError("Broken BBA directory link under " + entry.name)
                seen.add(link)
                names.append(child.name)
                link = child.values[15]
            tree[entry.name] = names
        return tree

    def add(self, additions):
        """Return new bytes with new files (and their missing folders) added.

        Existing entries, payloads and links stay byte for byte; new entries are
        appended to the directory and linked at the end of their folder's chain,
        as S7Packer links siblings. The filename hash table is rebuilt for all
        entries (CRC32 of the backslash path, linear probing, S7Packer's size).
        New files are stored gzip-compressed (type 17), as S7Packer stores all
        files other than .mp3 and .bik.
        """
        if not additions:
            raise ValueError("No BBA additions were supplied")
        existing = {name.casefold() for name in self.entries}
        plan = []  # (name, data or None for a folder)
        planned = set()
        for name, data in additions.items():
            parts = name.split("/")
            if (not isinstance(data, bytes) or any(not part or part in (".", "..") for part in parts)
                    or not all(32 < ord(c) < 127 and c not in "\\:*?\"<>|" for c in name.replace("/", ""))):
                raise ValueError("Invalid BBA addition: " + repr(name))
            if name.casefold() in existing or name.casefold() in planned:
                raise ValueError("BBA entry already exists: " + name)
            for depth in range(1, len(parts)):
                folder = "/".join(parts[:depth])
                if folder.casefold() in existing or folder.casefold() in planned:
                    entry = self.entries.get(folder)
                    if folder.casefold() in existing and (entry is None or entry.values[4] != 256):
                        raise ValueError("BBA addition below a file or case-mismatched folder: " + folder)
                    continue
                plan.append((folder, None))
                planned.add(folder.casefold())
            plan.append((name, data))
            planned.add(name.casefold())
        if "." not in self.entries or self.entries["."].values[4] != 256:
            raise ValueError("BBA archive has no root folder entry")

        directory = bytearray(self.directory[:self.hash_table_offset])
        end_of_entries = self.hash_table_offset - 276
        old_directory_offset = struct.unpack_from("<I", self.header)[0]
        result = bytearray(self.raw[:old_directory_offset])
        offsets = {entry.name: entry.directory_offset - 276 for entry in self.entries.values()}
        values = {entry.name: list(entry.values) for entry in self.entries.values()}
        last_child = {}
        for folder, names in self.children().items():
            last_child[folder] = names[-1] if names else None
        position = end_of_entries
        order = []
        for name, data in plan:
            encoded_name = name.replace("/", "\\").encode("ascii")
            v = [0] * 16
            v[12] = len(encoded_name)
            v[13] = encoded_name.rfind(b"\\") + 1
            v[14] = v[15] = MASK
            if data is None:
                v[4] = 256
            else:
                payload = _gzip_xor(canonical_gzip(data), v[12], True)
                v[2], v[3], v[4] = len(data), crc32(data), 17
                v[6], v[8], v[9], v[10] = len(result), len(payload), crc32(payload), MIB
                result.extend(payload)
            if any(value > MASK for value in v):
                raise ValueError("BBA addition exceeds the 32-bit limit: " + name)
            offsets[name], values[name] = position, v
            padded = ((v[12] + 3) & ~3) + (4 if v[12] % 4 == 0 else 0)
            position += 64 + padded
            order.append((name, encoded_name, padded))
            parent = name.rsplit("/", 1)[0] if "/" in name else "."
            previous = last_child.get(parent)
            if previous is None:
                values[parent][14] = offsets[name]
            else:
                values[previous][15] = offsets[name]
            last_child[parent] = name
            if data is None:
                last_child[name] = None
        for name, encoded_name, padded in order:
            directory.extend(struct.pack("<16I", *values[name]))
            directory.extend(encoded_name + b"\0" * (padded - len(encoded_name)))
        for entry in self.entries.values():  # links of existing entries may have changed
            struct.pack_into("<16I", directory, entry.directory_offset, *values[entry.name])

        count = len(values)
        size, power, counter = 0, 0, count + 1
        while True:
            counter >>= 1
            power += 1
            if counter == 0:
                break
        size = 1 << power
        size = size * 4 if count * 1.5 > size else size * 2
        table = [(0, 0)] * size
        used = [False] * size
        for name in sorted(offsets, key=offsets.get):
            digest = crc32(name.replace("/", "\\").encode("ascii"))
            index = digest & (size - 1)
            while used[index]:
                index = (index + 1) & (size - 1)
            used[index] = True
            table[index] = (digest, offsets[name])
        hash_table_offset = len(directory)
        struct.pack_into("<I", directory, 8, hash_table_offset)
        struct.pack_into("<I", directory, 272, count)
        directory.extend(struct.pack("<I", size))
        for digest, offset in table:
            directory.extend(struct.pack("<2I", digest, offset))

        encoded_directory = crypt(bytes(directory), FILE_KEYS, 1532281822, 8, True)
        header = bytearray(self.header)
        struct.pack_into("<4I", header, 0, len(result), 0, len(encoded_directory), crc32(encoded_directory))
        result[16:16 + self.header_size] = crypt(header, HEAD_KEYS, 1231853475, 7, True)
        result.extend(encoded_directory)
        verified = Archive(result)
        for name, data in additions.items():
            if verified.read(name) != data:
                raise ValueError("BBA addition failed round-trip validation: " + name)
        for name in self.entries:
            if verified.entries[name].values[:14] != self.entries[name].values[:14]:
                raise ValueError("BBA addition changed an existing entry: " + name)
        return bytes(result)

    def replace(self, replacements):
        """Return new bytes; existing payloads/tables remain in place, unused.

        Only existing entries can be replaced. This intentionally does not add
        names or rebuild the game's filename lookup tables.
        """
        if not replacements:
            raise ValueError("No BBA replacements were supplied")
        result = bytearray(self.raw)
        directory = bytearray(self.directory)
        for name, data in replacements.items():
            entry = self.entries[name]
            self.read(name)  # Validate original content before creating a delta.
            v = list(entry.values)
            if v[4] not in (0, 17):
                raise ValueError("Replacing this BBA file type is not supported: " + name)
            encoded = _gzip_xor(canonical_gzip(data), v[12], True) if v[4] == 17 else data
            v[2], v[3], v[6], v[8], v[9] = len(data), crc32(data), len(result), len(encoded), crc32(encoded)
            if any(value > MASK for value in v):
                raise ValueError("Replacement exceeds the BBA 32-bit limit")
            struct.pack_into("<16I", directory, entry.directory_offset, *v)
            result.extend(encoded)
        encoded_directory = crypt(directory, FILE_KEYS, 1532281822, 8, True)
        header = bytearray(self.header)
        struct.pack_into("<4I", header, 0, len(result), 0, len(encoded_directory), crc32(encoded_directory))
        result[16:16 + self.header_size] = crypt(header, HEAD_KEYS, 1231853475, 7, True)
        result.extend(encoded_directory)
        if directory[self.hash_table_offset:] != self.directory[self.hash_table_offset:]:
            raise ValueError("BBA hash table unexpectedly changed")
        verified = Archive(result)
        for name, data in replacements.items():
            if verified.read(name) != data:
                raise ValueError("BBA replacement failed round-trip validation: " + name)
        return bytes(result)
