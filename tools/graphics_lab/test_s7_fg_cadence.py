import tempfile
import unittest
from pathlib import Path

from tools.graphics_lab import s7_fg_cadence as cadence

WORLD = dict(menu=False, created=True, mode=1, box=False, x=29541.0, y=44299.0)
HEADER = 'Application,ProcessID,SwapChainAddress,PresentMode,AllowsTearing,FrameType,FrameTime,DisplayedTime\n'


class CadenceTests(unittest.TestCase):
    def test_only_an_open_world_is_measured(self):
        self.assertTrue(cadence.playable(WORLD))
        # The loading screen with the aborted load: InMapMode() is true, but there is no play camera.
        for change in (dict(created=False, mode=0, x=0, y=0), dict(box=True), dict(menu=True), dict(mode=0), dict(created=None)):
            self.assertFalse(cadence.playable({**WORLD, **change}), change)

    def test_even_share_counts_refresh_periods(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'a.csv'
            rows = [5.56 if n % 2 else 11.11 for n in range(200)] + [11.0] * 100
            path.write_text(HEADER + ''.join(f'worker.exe,1,0x1,Composed: Flip,0,Application,8.3,{v}\n' for v in rows))
            chain, = cadence.summarize(path, 180)
        self.assertEqual(chain['refreshes_per_frame'], {'1': .333, '2': .667})
        self.assertEqual(chain['even'], .667)


if __name__ == '__main__':
    unittest.main()
