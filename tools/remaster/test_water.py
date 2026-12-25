"""python tools/remaster/test_water.py (no game data needed)"""
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import water


class WaterTests(unittest.TestCase):
    def test_programs_stay_inside_their_registers(self):
        made = water.programs()  # raises for a sampler or constant the host does not offer
        self.assertEqual(set(made), {'River', 'Border', *(f'{entry}-{level}' for entry in ('River', 'Border', 'Ocean') for level in (water.CALM, water.STRONG))})
        for code, used in made.values():
            self.assertLessEqual(set(used['samplers']), water.SAMPLERS)
            self.assertNotIn(12, used['samplers'])  # the materials' own
            self.assertFalse({216, 217} & set(used['constants']))
        for entry in ('River', 'Border'):  # the water without the additions knows nothing of them
            self.assertFalse({180, 181, 182, *range(160, 176)} & set(made[entry][1]['constants']))
        self.assertEqual(len({code for code, _ in made.values()}), len(made))

    def test_the_additions_have_their_constants_alone(self):
        native = Path(water.__file__).resolve().parents[2] / 'native'
        others = [p for p in native.glob('remaster_*.h*') if not p.name.startswith('remaster_water')]
        self.assertGreater(len(others), 4)
        for path in others:
            text = path.read_text('utf8')
            taken = {int(n) for n in re.findall(r'register\(c(\d+)\)', text)}
            for first, count in re.findall(r'First\w*Constant = (\d+), \w*Constants = (\d+)', text):
                taken |= set(range(int(first), int(first) + int(count)))
            self.assertFalse({180, 181, 182, *range(160, 176)} & taken, path.name)

    def test_a_foreign_register_is_refused(self):
        text = water.SOURCE.read_text('ascii')
        for old, new in (('register(s13)', 'register(s12)'), ('register(c222)', 'register(c216)')):
            self.assertEqual(text.count(old), 1)
            with self.assertRaises(ValueError):
                water.programs(text.replace(old, new))

    def test_table_keeps_one_row_per_pair_and_group(self):
        a, b, code = b'a' * 32, b'b' * 32, b'\0\3\xff\xff' + b'\xff\xff\0\0'
        raw = water.pack([(a, b, 1, 0), (a, b, water.CALM, 1), (a, b, water.STRONG | water.SEA | water.DEPTH, 1)], [code, code + code])
        self.assertEqual(water.materials.unpack(raw)[1], [code, code + code])
        self.assertEqual(water.materials.HEADER.unpack_from(raw)[2], 3)
        water.pack([(a, b, water.CALM | water.RAIN, 0)], [code])
        for rows in ([], [(a, b, 1, 2)], [(a, b, 4, 0)], [(a, b, 1, 0), (a, b, 1, 1)], [(bytes([n]) * 32, b, 1, 0) for n in range(water.LIMITS[0] + 1)]):
            with self.assertRaises(ValueError):
                water.pack(rows, [code, code])

    def test_texture_repeats_and_is_reproducible(self):
        import numpy as np
        image = water.detail(128)
        self.assertTrue((image == water.detail(128)).all())
        values = image.astype(int)
        for axis in (0, 1):
            inside = np.abs(np.diff(values, axis=axis)).mean((0, 1))
            seam = np.abs(values.take(0, axis) - values.take(-1, axis)).mean(0)
            self.assertTrue((seam < inside * 2 + 2).all())
        self.assertLess(np.abs(image[..., :2].reshape(-1, 2).mean(0) - 127.5).max(), 2)  # no drift of the mirror
        self.assertAlmostEqual(image[..., 2].mean() / 255, .5, delta=.01)                  # foam share follows the threshold

    def test_slopes_belong_to_one_surface(self):
        """d(first)/dv equals d(second)/du."""
        import numpy as np
        _, dx, dy = water.field(256, 3, 2, 20, 2)
        a, b = np.roll(dx, -1, 0) - np.roll(dx, 1, 0), np.roll(dy, -1, 1) - np.roll(dy, 1, 1)
        self.assertGreater(np.corrcoef(a.ravel(), b.ravel())[0, 1], .99)


if __name__ == '__main__':
    unittest.main()
