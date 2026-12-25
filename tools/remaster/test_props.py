"""python tools/remaster/test_props.py (no game data needed)"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import props


class PropsTests(unittest.TestCase):
    def test_places_lie_inside_the_picture(self):
        self.assertGreater(len(props.REGIONS), 25)
        for base, table in props.REGIONS.items():
            self.assertTrue(base.startswith('textures/') and base.endswith('_d') and base == base.lower(), base)
            for kind, left, top, right, bottom, angle in table:
                for one in kind if isinstance(kind, tuple) else (kind,):
                    self.assertIn(one, range(len(props.NAMES)))
                self.assertTrue(0 <= left < right <= 1 and 0 <= top < bottom <= 1, (base, left, top, right, bottom))
                self.assertIn(angle, (None, 0, 4))

    def test_first_named_place_wins(self):
        table = props.parse('i0 0 50 50, w|0 0 100 100')
        self.assertEqual([t[0] for t in table], [props.WOOD, props.METAL])  # the last match counts
        self.assertEqual((table[0][-1], table[1][-1]), (4, None))

    def test_colour_refuses_what_cannot_be_the_material(self):
        self.assertTrue(props.rule(props.WOOD, 130, 90, 50))
        self.assertTrue(props.rule(props.WOOD, 120, 112, 100))    # grey old board
        self.assertFalse(props.rule(props.WOOD, 120, 125, 135))   # iron band
        self.assertFalse(props.rule(props.WOOD, 50, 90, 30))      # moss
        self.assertFalse(props.rule(props.ROPE, 0, 0, 0))         # ground of a cut-out
        self.assertTrue(props.rule(props.CANVAS, 40, 140, 60))    # green cloth

    def test_tiles_repeat_and_are_neutral(self):
        import numpy as np
        for kind, (tile, metres) in props.tiles(128).items():
            self.assertEqual(tile.shape, (128, 128, 4))
            self.assertGreater(metres, 0)
            self.assertTrue(tile.min() >= 0 and tile.max() <= 1)
            np.testing.assert_allclose(tile.mean((0, 1)), .5, atol=.01, err_msg=props.NAMES[kind])
            for axis in (0, 1):  # the step over the border is no larger than the steps inside
                step = np.abs(np.diff(tile, axis=axis, append=np.take(tile, [0], axis)))
                self.assertLess(np.take(step, -1, axis).mean(), step.mean() * 2 + .01, props.NAMES[kind])


if __name__ == '__main__':
    unittest.main()
