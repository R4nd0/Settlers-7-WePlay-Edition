"""python tools/remaster/test_water.py (no game data needed)"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import water


class WaterTests(unittest.TestCase):
    def test_programs_stay_inside_their_registers(self):
        made = water.programs()  # raises for a sampler or constant the host does not offer
        self.assertEqual(set(made), {'River', 'Border'})
        for code, used in made.values():
            self.assertLessEqual(set(used['samplers']), water.SAMPLERS)
            self.assertNotIn(12, used['samplers'])  # the materials' own
            self.assertFalse({216, 217} & set(used['constants']))

    def test_a_foreign_register_is_refused(self):
        text = water.SOURCE.read_text('ascii')
        for old, new in (('register(s13)', 'register(s12)'), ('register(c222)', 'register(c216)')):
            self.assertEqual(text.count(old), 1)
            with self.assertRaises(ValueError):
                water.programs(text.replace(old, new))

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
