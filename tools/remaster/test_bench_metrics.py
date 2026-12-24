import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parent))
import bench_metrics as m


class Flicker(unittest.TestCase):
    def run_series(self, values):
        frames = np.array(values, np.uint8).reshape(-1, 1, 1)
        return int(m.flicker(frames, 1)[1][0, 0])

    def test_reversals_need_the_step_both_ways(self):
        self.assertEqual(self.run_series([10, 13, 10, 13]), 2)
        self.assertEqual(self.run_series([10, 12, 10, 12, 10]), 0)
        self.assertEqual(self.run_series([10, 20, 30, 40]), 0)
        self.assertEqual(self.run_series([40, 30, 30, 20]), 0)
        self.assertEqual(self.run_series([10, 20, 18, 21, 17]), 1)
        self.assertEqual(self.run_series([20, 17, 18, 16, 19, 16]), 2)

    def test_slow_swing_counts_once_per_turn(self):
        self.assertEqual(self.run_series([10, 11, 12, 13, 14, 13, 12, 11, 10, 11, 12, 13]), 2)

    def test_share(self):
        frames = np.zeros((5, 10, 10), np.uint8)
        frames[1::2, 0, :5] = 9
        self.assertAlmostEqual(m.flicker(frames, 1)[0]['flicker_pct'], 5)


class Images(unittest.TestCase):
    def setUp(self):
        self.image = np.random.default_rng(1).integers(0, 255, (64, 96, 4), np.uint8)

    def test_equal_images_have_no_difference(self):
        result = m.compare(self.image, self.image.copy())
        self.assertEqual((result['diff_mean'], result['diff_changed_pct']), (0, 0))
        self.assertAlmostEqual(result['dissimilarity'], 0, 5)
        self.assertEqual(m.difference_image(self.image, self.image).max(), 0)

    def test_blur_lowers_sharpness_and_similarity(self):
        blurred = self.image.copy()
        blurred[1:-1] = (self.image[:-2].astype(int) + self.image[1:-1] + self.image[2:]) // 3
        self.assertLess(m.sharpness(m.luma(blurred)), m.sharpness(m.luma(self.image)))
        self.assertGreater(m.compare(self.image, blurred)['dissimilarity'], .1)

    def test_pairing_finds_the_same_pose(self):
        wide = np.random.default_rng(2).integers(0, 255, (64, 400), np.uint8)
        path = [wide[:, 4 * max(0, min(n - 3, 20)):][:, :200] for n in range(30)]
        self.assertEqual(m.motion_span(path), (4, 23))
        self.assertEqual(m.pair(path[10], path[2:], 10), 8)
        with self.assertRaises(ValueError):
            m.motion_span([wide] * 5)


class Timing(unittest.TestCase):
    def test_host_figures_pick_up_new_timers(self):
        before = dict(presents=100, reconstruction_applied=90, automatic_qpc_frequency=1000, new_pass_ticks=5)
        after = dict(presents=110, reconstruction_applied=98, automatic_qpc_frequency=1000, new_pass_ticks=25, temporal_reject_reason=256)
        result = m.host_figures(before, after)
        self.assertEqual(result['fsr_rejected'], 2)
        self.assertEqual(result['timers'], dict(new_pass_ms=2.0))
        self.assertEqual(m.host_figures({}, {}), {})

    def test_presentmon(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'a.csv'
            path.write_text('Application,ProcessID,SwapChainAddress,FrameTime,DisplayedTime\n'
                            + 'Settlers7R.exe,1,0x1,16,16\n' * 4 + 'worker.exe,2,0x2,8,NA\n' * 8)
            result = m.frame_times(path)
        self.assertEqual((result['present_mean_ms'], result['display_fps'], result['display_sd_ms']), (16, 125, 0))


class Verdict(unittest.TestCase):
    def test_noise_and_floor(self):
        self.assertEqual(m.judge('still_gpu_ms', 5.0, 5.1, repeat=5.01)['verdict'], 'same')    # below the 3 % floor
        self.assertEqual(m.judge('still_gpu_ms', 5.0, 5.7, repeat=5.4)['verdict'], 'same')     # below twice the noise
        self.assertEqual(m.judge('still_gpu_ms', 5.0, 6.0, repeat=5.01)['verdict'], 'worse')
        self.assertEqual(m.judge('still_gpu_ms', 5.0, 4.0, repeat=5.01)['verdict'], 'better')
        self.assertEqual(m.judge('still_diff_mean', 0, .4, repeat=.3)['verdict'], 'same')
        self.assertEqual(m.judge('still_diff_mean', 0, .9, repeat=.3)['verdict'], 'changed')

    def test_gate(self):
        table = dict(town=dict(sharpness=m.judge('sharpness', 5, 6, repeat=5), still_gpu_ms=m.judge('still_gpu_ms', 5, 5, repeat=5)))
        self.assertTrue(m.conclude(table, 'change')['passed'])
        self.assertFalse(m.conclude(table, 'same')['passed'])
        table['town']['still_gpu_ms'] = m.judge('still_gpu_ms', 5, 7, repeat=5)
        self.assertEqual(m.conclude(table, 'change')['failed'], ['town: still_gpu_ms worse'])


if __name__ == '__main__':
    unittest.main()
