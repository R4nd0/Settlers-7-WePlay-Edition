import contextlib
import inspect
import io
import json
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import numpy as np

import bench
import bench_metrics as metrics
import bench_page
from bench_scenes import SCENES


class Configuration(unittest.TestCase):
    def test_defaults_and_values(self):
        self.assertEqual(bench.configuration('')['upscale'], 'quality')
        given = bench.configuration('upscale=performance, frame_limit=0, command:a.txt:a_sequence=0x10, env:S7_X=1')
        self.assertEqual((given['upscale'], given['frame_limit']), ('performance', 0))
        self.assertEqual(given['commands'], [dict(file='a.txt', sequence_key='a_sequence', value=16)])
        self.assertEqual(given['environment'], {'S7_X': '1'})

    def test_json_file(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'c.json'
            path.write_text(json.dumps(dict(name='pass', upscale='native')))
            self.assertEqual(bench.configuration(str(path))['name'], 'pass')

    def test_errors_are_not_defaults(self):
        for text in ('upscal=native', 'upscale=best', 'quality', 'renderer=dxvk,upscale=native', 'manifest_sha256=12'):
            with self.subTest(text), self.assertRaises(ValueError):
                bench.configuration(text)

    def test_scenes(self):
        for name, scene in SCENES.items():
            self.assertEqual((len(scene['start']), len(scene['end'])), (6, 6), name)
            self.assertNotEqual(scene['start'], scene['end'])
        self.assertEqual(len({(s['save'], s['turn']) for s in SCENES.values()}), 1)
        self.assertFalse(any(s.get('live') for s in list(SCENES.values())[:-1]))  # live scene last


class WorldImage(unittest.TestCase):
    def path(self, moving):
        base = np.random.default_rng(2).integers(0, 200, (72, 128, 4), np.uint8)
        return np.stack([np.roll(base, min(max(n - 5, 0), moving), 1) for n in range(60)])

    def test_loading_picture_is_no_scene(self):
        with self.assertRaises(ValueError):
            bench.candidates(self.path(0), 40)
        with self.assertRaises(RuntimeError):
            bench.candidates(self.path(3), 40)

    def test_moving_world(self):
        frames, span = bench.candidates(self.path(40), 40)
        self.assertEqual((span['first'], span['last'], len(frames)), (6, 45, 2))


class Report(unittest.TestCase):
    """Fixture runs through pairing, verdict, page and exit data; no game."""
    def run_folder(self, root, role, name, offset, gpu):
        folder = root / role / 'town'
        folder.mkdir(parents=True)
        base = np.random.default_rng(1).integers(0, 200, (72, 128, 4), np.uint8)
        still = np.clip(base.astype(int) + offset, 0, 255).astype(np.uint8)
        np.save(folder / 'still.npy', still)
        np.save(folder / 'average.npy', metrics.luma(still).astype(np.float32))
        for number in range(len(bench.CHECKPOINTS)):
            np.save(folder / f'path-{number}.npy', np.stack([np.roll(still, shift, 1) for shift in range(-4, 5)]))
        from PIL import Image
        Image.fromarray(np.zeros((72, 128), np.uint8)).save(folder / 'flicker.png')
        state = dict(gpu_ms=dict(game=gpu), cpu_ms=dict(game=5.0), host={}, display_fps=60.0, other_cpu=.5, other_gpu=0.0, disturbed=False, display_sd_ms=1.0,
                     present_mean_ms=16.7, present_p95_ms=17.5)
        run = dict(config=dict(name=name), seconds=1, worlds=[], scenes=dict(town=dict(
            still=state, move=state, flicker=dict(flicker_pct=.1, flicker_1hz_pct=.05))))
        (root / role / 'run.json').write_text(json.dumps(run))
        return root / role

    def judged(self, offset, gpu, expect):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            runs = {role: self.run_folder(root, role, name, *values) for role, name, values in
                    (('a', '</script>', (0, 2.0)), ('repeat', '</script>', (0, 2.02)), ('b', 'b', (offset, gpu)))}
            result = bench.report(root, runs, expect, 3)
            page = (root / 'index.html').read_text(encoding='utf-8')
            self.assertEqual(page.count('</script>'), 1)
            for view in result['scenes']['town']['views'].values():
                for kind in ('a', 'b', 'diff', 'noise'):
                    self.assertTrue((root / f'{view}-{kind}.png').exists())
            return result['gate']

    def test_same(self):
        gate = self.judged(0, 2.01, 'same')
        self.assertTrue(gate['passed'])
        self.assertEqual(gate['detected'], [])

    def test_image_change(self):
        self.assertTrue(self.judged(3, 2.0, 'change')['passed'])
        self.assertFalse(self.judged(3, 2.0, 'same')['passed'])

    def test_cost(self):
        self.assertEqual(self.judged(0, 3.0, 'change')['failed'], ['town: still_gpu_ms worse', 'town: move_gpu_ms worse'])


class Interface(unittest.TestCase):
    def test_every_measure_has_a_label(self):
        self.assertEqual(set(bench_page.LABELS), set(metrics.MEASURES))

    def test_unknown_scene(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            bench.main(['compare', '--holder', 'x', '--b', '', '--output', 'x', '--scenes', 'sea'])

    def test_lost_request_is_sent_again(self):
        import bench_session
        answers = [TimeoutError(), PermissionError(), 7]
        with mock.patch.object(bench_session.Bridge, 'query', side_effect=answers), mock.patch.object(bench_session.time, 'sleep'):
            self.assertEqual(bench_session.PatientBridge.query(object.__new__(bench_session.PatientBridge), 'x'), 7)

    def test_cadence_signatures(self):
        """The bench builds on another tool; a changed signature shall fail here and not in the game."""
        import bench_session
        cadence = bench_session.cadence
        self.assertEqual(list(inspect.signature(cadence.Game.__init__).parameters)[1:7],
                         ['root', 'payload', 'case', 'size', 'upscale', 'frame_limit'])
        self.assertEqual(list(inspect.signature(cadence.record).parameters)[:4], ['presentmon', 'directory', 'name', 'seconds'])
        self.assertEqual(list(inspect.signature(cadence.world_open).parameters), ['bridge'])


if __name__ == '__main__':
    unittest.main()
