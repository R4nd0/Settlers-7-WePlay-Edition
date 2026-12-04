"""bba.Archive.add on an invented archive (no game data required)."""
import gzip
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "lan"))
import bba

BS = chr(92)


def tree_archive():
    """Root '.', folder 'Script' and one compressed file, linked and hashed like the game's archives."""
    entries = [(BS.join(("Script", "a.lua")), b"return 1\n", 17), ("Script", None, 256), (".", None, 256)]
    raw = bytearray(b"BAF\x06" + b"\0" * 76)
    struct.pack_into("<I", raw, 8, 64)
    sizes, offsets, position = [], {}, 0
    for name, _, _ in entries:
        length = len(name)
        padded = ((length + 3) & ~3) + (4 if length % 4 == 0 else 0)
        offsets[name] = position
        sizes.append(padded)
        position += 64 + padded
    directory = bytearray(276)
    struct.pack_into("<3I", directory, 0, 64, 272, 0)
    struct.pack_into("<I", directory, 272, len(entries))
    for (name, data, kind), padded in zip(entries, sizes):
        values = [0] * 16
        values[4], values[12] = kind, len(name)
        values[13] = name.rfind(BS) + 1
        values[14] = values[15] = bba.MASK
        if data is not None:
            payload = bba._gzip_xor(gzip.compress(data, mtime=0), len(name), True)
            values[2], values[3], values[6] = len(data), bba.crc32(data), len(raw)
            values[8], values[9], values[10] = len(payload), bba.crc32(payload), bba.MIB
            raw.extend(payload)
        if name == "Script":
            values[14] = offsets[BS.join(("Script", "a.lua"))]
        if name == ".":
            values[14] = offsets["Script"]
        directory.extend(struct.pack("<16I", *values))
        directory.extend(name.encode("ascii") + b"\0" * (padded - len(name)))
    struct.pack_into("<I", directory, 8, len(directory))
    size = 8
    table = [(0, 0)] * size
    for name in offsets:
        index = bba.crc32(name.encode("ascii")) & (size - 1)
        while table[index] != (0, 0):
            index = (index + 1) & (size - 1)
        table[index] = (bba.crc32(name.encode("ascii")), offsets[name])
    directory.extend(struct.pack("<I", size))
    for digest, offset in table:
        directory.extend(struct.pack("<2I", digest, offset))
    encrypted = bba.crypt(bytes(directory), bba.FILE_KEYS, 1532281822, 8, True)
    header = struct.pack("<4I", len(raw), 0, len(encrypted), bba.crc32(encrypted)) + b"\0" * 48
    raw[16:80] = bba.crypt(header, bba.HEAD_KEYS, 1231853475, 7, True)
    return bytes(raw + encrypted)


def lookup(archive, name):
    """Find an entry through the rebuilt filename hash table, as the game does."""
    directory, start = archive.directory, archive.hash_table_offset
    size = struct.unpack_from("<I", directory, start)[0]
    by_offset = {entry.directory_offset - 276: entry.name for entry in archive.entries.values()}
    digest = bba.crc32(name.replace("/", BS).encode("ascii"))
    index = digest & (size - 1)
    for _ in range(size):
        found, offset = struct.unpack_from("<2I", directory, start + 4 + 8 * index)
        if found == digest and by_offset.get(offset) == name:
            return True
        index = (index + 1) & (size - 1)
    return False


class AddTests(unittest.TestCase):
    def test_adds_files_and_new_folders_and_keeps_the_existing_archive(self):
        original = bba.Archive(tree_archive())
        self.assertEqual(original.children(), {"Script": ["Script/a.lua"], ".": ["Script"]})
        result = bba.Archive(original.add({
            "Script/b.lua": b"return 2\n",
            "Config/AI/Kingfredo/Preferences.xml": b"<Preferences/>",
        }))
        self.assertEqual(result.read("Script/a.lua"), b"return 1\n")
        self.assertEqual(result.read("Script/b.lua"), b"return 2\n")
        self.assertEqual(result.read("Config/AI/Kingfredo/Preferences.xml"), b"<Preferences/>")
        tree = result.children()
        self.assertEqual(tree["Script"], ["Script/a.lua", "Script/b.lua"])
        self.assertEqual(tree["."], ["Script", "Config"])
        self.assertEqual(tree["Config/AI/Kingfredo"], ["Config/AI/Kingfredo/Preferences.xml"])
        for name in result.entries:
            self.assertTrue(lookup(result, name), name)
        for name, entry in original.entries.items():
            self.assertEqual(result.entries[name].values[:14], entry.values[:14])

    def test_rejects_existing_names_files_as_folders_and_unsafe_paths(self):
        archive = bba.Archive(tree_archive())
        for bad in ({"Script/a.lua": b"x"}, {"script/A.LUA": b"x"}, {"Script/a.lua/c.xml": b"x"},
                    {"../x.xml": b"x"}, {BS.join(("Config", "x.xml")): b"x"}, {"Config/x.xml": "text"}):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                archive.add(bad)


if __name__ == "__main__":
    unittest.main()
