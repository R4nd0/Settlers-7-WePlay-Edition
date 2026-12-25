"""python tools/remaster/test_surfaces.py (no game data needed): class maps and own drawings of the houses"""
import struct
import subprocess
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import material_classes as mc
import material_regions
import surfaces


def block(a, b, bits):
    return struct.pack('<2HI', a, b, bits)


class ClassTests(unittest.TestCase):
    def rows(self, *names):
        return [(name, [([20 + 60 * n, 200 - 50 * n, 90, 14], 77 + n), ([200, 90 + 40 * n, 30, 130], 50 + n)], 128, bytes([mc.WOOD * 16 + 4]) * 128 ** 2, b'\xff' * 128 ** 2) for n, name in enumerate(names)]

    def test_file_is_found_by_the_smallest_level(self):
        names = sorted(mc.SCALE)[:3]
        raw, order, alike = mc.pack(self.rows(*names))
        magic, width, height, count = struct.unpack_from('<8s3I', raw)
        self.assertEqual((magic, width, count, alike), (mc.MAGIC, 2048, 3, []))
        self.assertEqual(len(raw), 20 + width * height * 2)
        texel = lambda x, y: raw[20 + (y * width + x) * 2:][:2]
        for n, name in enumerate(names):
            for off in (-3, 0, 3):  # other decoders round differently
                a, b, c, d = (v + off >> 3 for v in (20 + 60 * n, 200 - 50 * n, 90, 14))
                self.assertEqual(tuple(texel(a * 32 + b, c * 32 + d)), (order.index(name) + 1, 77 + n))
                a, b, c, d = (v + off >> 3 for v in (200, 90 + 40 * n, 30, 130))  # another file of the same picture
                self.assertEqual(tuple(texel(a * 32 + b, c * 32 + d)), (order.index(name) + 1, 50 + n))
            number = order.index(name) + 1
            (x, y), (side, scale) = texel(1024 + number, 0), texel(1024 + number, 1)
            self.assertEqual(side * 32, 128)
            self.assertAlmostEqual(2 ** (scale / 16 - 4), mc.SCALE[name], delta=mc.SCALE[name] * .03)
            self.assertEqual(tuple(texel(x * 32 + 5, y * 32 + 9)), (mc.WOOD * 16 + 4, 255))
        self.assertEqual(texel(31 * 32 + 31, 31 * 32 + 31), b'\0\0')

    def test_two_pictures_at_one_place_are_told(self):
        a, b = sorted(mc.SCALE)[:2]
        one, two = self.rows(a, b)
        self.assertEqual(mc.pack([one, (b, one[1], *two[2:])])[2], [(a, b)])

    def test_place_between_texels(self):
        # Left half 0, right half 255 within every block: at 32 texels the card reads the mean of two.
        data = block(0xffff, 0, 0x55555555 & 0x0f0f0f0f) * 64
        texels = mc.decode(data, 32, 32, False)
        four, check = mc.places(data, 32, 32, False)
        for value, (x, y, k) in zip(four, mc.PLACES):
            self.assertAlmostEqual(value, sum(texels[(2 * y + j) * 32 + 2 * x + i][k] for i in (0, 1) for j in (0, 1)) / 4, delta=.51)

    def test_colours(self):
        for colour, clear, rough, wanted in (((225, 210, 190), 1, 1, mc.PLASTER), ((120, 75, 40), 8, 6, mc.WOOD), ((130, 128, 120), 2, 8, mc.STONE),
                                             ((210, 160, 40), 2, 5, mc.METAL), ((5, 5, 5), 0, 0, mc.KEEP), ((60, 130, 40), 2, 8, mc.KEEP), ((90, 40, 160), 2, 3, mc.KEEP)):
            self.assertEqual(mc.general(*colour, clear, rough), wanted, colour)

    def test_grain_direction(self):
        # Brown blocks, light and dark columns: boards that run down the picture.
        side, tables = 32, mc._tables()
        columns = block(0x8A85, 0x49A2, 0x44444444)
        name = next(n for n in sorted(mc.SCALE) if n not in mc.REGIONS and n not in mc.RULES)
        for data, angle in ((columns, 4), (block(0x8A85, 0x49A2, 0x55005500), 0)):
            got, value, piece = mc.classes(data * side ** 2, side, side, False, name, tables)
            self.assertEqual((got, set(value)), (side, {mc.WOOD * 16 + angle}))
            self.assertNotIn(0, piece)

    def test_every_stone_is_one_piece(self):
        # Stones of 8 x 6 cells with dark joints of one cell.
        side = 48
        light = [40. if x % 8 == 0 or y % 6 == 0 else 150. for y in range(side) for x in range(side)]
        piece = mc.pieces(light, side, [mc.STONE] * side ** 2, [0] * side ** 2)
        for y in range(0, side, 6):
            for x in range(0, side, 8):
                inside = {piece[(y + j) * side + x + i] for j in range(2, 5) for i in range(2, 7)}
                self.assertEqual(len(inside), 1)
        self.assertGreater(len(set(piece)), 30)
        self.assertEqual(set(mc.pieces(light, side, [mc.PLASTER] * side ** 2, [0] * side ** 2)), {128})

    def test_places_of_the_houses(self):
        for name, places in material_regions.REGIONS.items():
            self.assertIn(name, material_regions.SCALE)
            for what, left, top, right, bottom, angle in places:
                self.assertTrue(0 <= left < right <= 1 and 0 <= top < bottom <= 1, (name, what))
                self.assertIn(angle, (None, 0, 4))
        self.assertLessEqual(set(material_regions.RULES), set(material_regions.SCALE))

    def test_needs_the_standard_library_only(self):
        code = f"import sys; sys.path.insert(0, {str(Path(mc.__file__).parent)!r}); import material_classes; sys.exit('numpy' in sys.modules)"
        self.assertEqual(subprocess.run([sys.executable, '-I', '-S', '-c', code]).returncode, 0)


class DrawingTests(unittest.TestCase):
    def test_file(self):
        import numpy as np
        raw = surfaces.texture()
        magic, width, height, levels, metres = struct.unpack_from('<8s3If', raw)
        self.assertEqual((magic, width, height, metres), (b'S7SURF01', 2048, 1536, 2))
        self.assertEqual(len(raw), 24 + sum((width >> n) * (height >> n) * 4 for n in range(levels)))
        first = np.frombuffer(raw, np.uint8, width * height * 4, 24).reshape(height, width, 4)
        for kind in range(12):
            square = first[kind // 4 * 512:][:512, kind % 4 * 512:][:, :512].astype(float)
            with self.subTest(kind=kind):
                self.assertLess(np.abs(square[32:480, 32:480].mean((0, 1)) - 127.5).max(), 3)
                # The edge continues the drawing on the other side: no seam between repeats.
                self.assertTrue((square[:32] == square[448:480]).all() and (square[:, 480:] == square[:, 32:64]).all())


if __name__ == '__main__':
    unittest.main()
