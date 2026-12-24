import sys
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rest_grid


class RestGridTests(unittest.TestCase):
    def setUp(self):
        y, x = np.mgrid[0:240, 0:384]
        self.x, self.y = x, y
        noise = np.random.default_rng(7).normal(0, 4, x.shape)
        self.picture = 120 + 30 * np.sin(x / 17) + 20 * np.cos(y / 11) + 60 * (x > 200) + noise

    def test_finds_a_local_grid_and_its_place(self):
        dots = 12. * ((self.x % 3 == 0) & (self.y % 3 == 0))
        dots[:96] = dots[144:] = 0
        dots[:, :96] = dots[:, 144:] = 0
        result = rest_grid.compare(self.picture, self.picture + dots)
        self.assertEqual(result['failed_tiles'], 1)
        self.assertEqual((result['worst'][0]['x'], result['worst'][0]['y']), (96, 96))

    def test_ignores_texture_edges_and_other_periods(self):
        bands = 60 * ((self.y % 48 == 12) | (self.y % 48 == 24))
        for extra in (0, bands, 25 * (self.x > 77), 12 * (self.x % 4 == 0), 12 * (self.x % 5 == 0)):
            self.assertEqual(rest_grid.compare(self.picture, self.picture + extra)['failed_tiles'], 0)

    def test_a_pattern_of_the_game_itself_is_no_fault(self):
        both = self.picture + 12 * ((self.x % 3 == 0) & (self.y % 3 == 0))
        self.assertEqual(rest_grid.compare(both, both)['failed_tiles'], 0)

    def test_half_scaling_has_period_two(self):
        self.assertGreater(rest_grid.compare(self.picture, self.picture + 16 * (self.x % 2) * (self.y % 2), 2)['failed_tiles'], 0)


if __name__ == '__main__':
    unittest.main()
