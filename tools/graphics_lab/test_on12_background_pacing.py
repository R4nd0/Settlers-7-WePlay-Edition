import hashlib
import struct
import unittest
from pathlib import Path

from tools.graphics_lab import on12_background_pacing as pacing

ROOT = Path(__file__).resolve().parents[2]
# Unpacked on disk: Ubisoft History and Gold. Steam's guard comes from its
# decoded image and is checked live only.
IMAGES = {
    pacing.UBISOFT_HISTORY_SHA256: ROOT / 'work/sg24/Base/Bin/Settlers7R.exe',
    pacing.GOLD_SHA256: ROOT / 'work/gold-20261110/Gold-unlocked-relocation-fixed.exe',
}


def read_va(image, va, size):
    pe = struct.unpack_from('<I', image, 0x3c)[0]
    count = struct.unpack_from('<H', image, pe + 6)[0]
    optional = struct.unpack_from('<H', image, pe + 20)[0]
    for index in range(count):
        offset = pe + 24 + optional + 40 * index
        _, rva, raw_size, raw = struct.unpack_from('<4I', image, offset + 8)
        start = pacing.PREFERRED_BASE + rva
        if start <= va < start + raw_size:
            return image[raw + va - start: raw + va - start + size]
    raise ValueError(hex(va))


class GuardTests(unittest.TestCase):
    def test_guard_shapes(self):
        for sha, (edition, va, guard) in pacing.EDITIONS.items():
            self.assertEqual(guard[:1] + guard[2:7], b'\x80\x96\x00\x00\x00\x00', edition)  # cmp byte [reg+96h],0
            self.assertEqual(guard[pacing.BRANCH_OFFSET], pacing.ORIGINAL, edition)
            self.assertEqual(guard[-8:-4], b'\x6a\x32\xff\x15', edition)  # push 50; call [Sleep]
            # The JE must skip exactly past the Sleep call.
            self.assertEqual(pacing.BRANCH_OFFSET + 2 + guard[pacing.BRANCH_OFFSET + 1], len(guard), edition)

    def test_guards_match_original_images(self):
        checked = 0
        for sha, path in IMAGES.items():
            if not path.exists():
                continue
            image = path.read_bytes()
            self.assertEqual(hashlib.sha256(image).hexdigest(), sha)
            _, va, guard = pacing.EDITIONS[sha]
            self.assertEqual(read_va(image, va, len(guard)), guard)
            checked += 1
        if not checked:
            self.skipTest('No original lab images present.')


if __name__ == '__main__':
    unittest.main()
