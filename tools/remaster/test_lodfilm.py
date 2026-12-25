"""The film tool on two drawn stops of a camera over a level ground: motion alone is no pop, a thing that goes and a thing that changes its colour are."""
import unittest

import numpy as np

import lodfilm

WIDE, HIGH, UP, FAR = 480, 270, 10000., 100000.


def stop(x, things, tint=0):
    """Seen from straight above at place x: ground with a soft pattern, and boxes (x, y, half, height, colour)."""
    size = 1.5
    m = np.array([[size, 0, 0, 0], [0, size * WIDE / HIGH, 0, 0], [0, 0, -1, -1], [-x * size, 0, UP - 10, UP]])
    px, py = np.meshgrid(np.arange(WIDE), np.arange(HIGH))
    ray_x, ray_y = ((px + .5) / WIDE * 2 - 1) / size, (1 - (py + .5) / HIGH * 2) / size * HIGH / WIDE
    distance = np.full((HIGH, WIDE), UP, np.float32)
    colour = 110 + 25 * np.sin((x + ray_x * UP) / 900) * np.cos(ray_y * UP / 700)
    kind = np.full((HIGH, WIDE), 7, np.uint8)
    for bx, by, half, height, value in things:
        d = UP - height
        inside = (abs(x + ray_x * d - bx) < half) & (abs(ray_y * d - by) < half)
        distance[inside], colour[inside], kind[inside] = d, value, 11
    picture = np.repeat(np.clip(colour + tint, 0, 255).astype(np.uint8)[..., None], 3, 2)
    a = lodfilm.around
    return dict(meta=dict(camera=m.ravel().tolist(), depth_scale=FAR, jitter=[0, 0]), distance=distance, picture=picture, near=a(distance, True), deep=a(distance, False),
                low=a(picture, True), high=a(picture, False), kind=kind, sun=None, far=FAR * .98, stop={})


class Film(unittest.TestCase):
    house, tree = (300, 0, 500, 700, 60), (-2200, 900, 350, 900, 200)

    def patches(self, before, after):
        return [(p['kind'], p['what']) for p in lodfilm.pair(before, after, 24)[0]]

    def test_motion_alone_is_no_pop(self):
        self.assertEqual(self.patches(stop(0, [self.house, self.tree]), stop(260, [self.house, self.tree])), [])

    def test_a_thing_that_goes(self):
        self.assertEqual(self.patches(stop(0, [self.house, self.tree]), stop(260, [self.house])), [('models', 'vanish')])
        self.assertEqual(self.patches(stop(0, [self.house]), stop(260, [self.house, self.tree])), [('models', 'appear')])

    def test_a_thing_that_changes_its_look(self):
        self.assertEqual(self.patches(stop(0, [self.house, self.tree]), stop(260, [self.house, self.tree[:4] + (150,)])), [('models', 'look')])

    def test_paths_end_where_they_should(self):
        for name, (first, last, count) in lodfilm.PATHS.items():
            poses = lodfilm.poses(name)
            self.assertEqual((len(poses), poses[0], poses[-1]), (count, tuple(map(float, first)), tuple(map(float, last))))


if __name__ == '__main__':
    unittest.main()
