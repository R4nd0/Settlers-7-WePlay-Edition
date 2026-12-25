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


class Plan(unittest.TestCase):
    def test_switches_get_the_shipped_value(self):
        a, b = bench.configuration(''), bench.configuration('command:on12-static-blend.private.command:static_blend_sequence=0')
        self.assertEqual(bench.switches(a, b), {'on12-static-blend.private.command': ('static_blend_sequence', 1)})
        self.assertEqual(bench.switches(b, a), {'on12-static-blend.private.command': ('static_blend_sequence', 0)})
        with self.assertRaises(ValueError):
            bench.switches(a, bench.configuration('command:new-pass.txt:pass_sequence=1'))

    def test_one_start(self):
        a = bench.configuration('')
        self.assertTrue(bench.one_start(a, bench.configuration('frame_generation=on')))
        for text in ('upscale=native', 'renderer=dxvk', 'env:X=1'):
            self.assertFalse(bench.one_start(a, bench.configuration(text)), text)

    def test_frame_limit_needs_the_payload_limiter(self):
        with tempfile.TemporaryDirectory() as folder:
            a, b = (bench.configuration(f'payload={folder},frame_limit={n}') for n in (60, 90))
            self.assertFalse(bench.one_start(a, b))
            (Path(folder) / 'on12-payload.json').write_text('{"frame_limiter": true}')
            self.assertTrue(bench.one_start(a, b))

    def runs(self, *arguments):
        """Order of (start, scene, role) without a game."""
        seen = []

        def game_run(args, case, start, plan, phases):
            seen.append([(name, role) for name, steps in plan for role, *_ in steps])
            phases['wait'] = 0
            return {}
        report = dict(gate=dict(passed=True, failed=[], detected=[], close=[]), disturbed=[])
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(bench, 'game_run', game_run), \
                mock.patch.object(bench, 'report', return_value=report), contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(bench.main(['--holder', 'x', '--output', 'x', '--work', folder, *arguments]), 0)
        return seen

    def test_default_is_one_start_with_one_switch_per_scene(self):
        self.assertEqual(self.runs('--b', 'frame_generation=on', '--scenes', 'far', 'town'), [[('town', 'a'), ('town', 'b'), ('far', 'b'), ('far', 'a')]])

    def test_start_setting_and_full(self):
        self.assertEqual(self.runs('--b', 'upscale=native', '--scenes', 'town'), [[('town', 'a')], [('town', 'b')]])
        full = self.runs('--b', '', '--full')
        self.assertEqual((len(full), len(full[0]), full[0][:3]), (1, 3 * len(SCENES), [('town', 'a'), ('town', 'b'), ('town', 'repeat')]))


class Report(unittest.TestCase):
    """Fixture figures through pairing, verdict, page and exit data; no game."""
    def result(self, offset, gpu):
        base = np.random.default_rng(1).integers(0, 200, (72, 128, 4), np.uint8)
        still = np.clip(base.astype(int) + offset, 0, 255).astype(np.uint8)
        state = dict(gpu_ms=dict(game=gpu), cpu_ms=dict(game=5.0), host={}, display_fps=60.0, display_sd_ms=1.0, other_cpu=.5, other_gpu=0.0,
                     disturbed=False, present_mean_ms=16.7, present_p95_ms=17.5, longest_frame_ms=20.0)
        path = np.stack([np.roll(still, shift, 1) for shift in range(-4, 5)])
        return dict(move=state), dict(still=still, path=[path] * len(bench.CHECKPOINTS),
                                      flicker=(np.repeat(metrics.luma(still)[None], 5, 0), [n * 10 ** 6 for n in range(5)]))

    def judged(self, offset, gpu, expect, repeat=False):
        results = {('a', 'town'): self.result(0, 2.0), ('b', 'town'): self.result(offset, gpu)}
        if repeat:
            results['repeat', 'town'] = self.result(0, 2.02)
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            result = bench.report(root, dict(name='</script>'), dict(name='b'), results, expect, {})
            self.assertEqual((root / 'index.html').read_text(encoding='utf-8').count('</script>'), 1)
            for view in result['scenes']['town']['views'].values():
                for kind in ('a', 'b', 'diff') + (('noise',) if repeat else ()):
                    self.assertTrue((root / f'{view}-{kind}.png').exists())
            return result['gate']

    def test_same(self):
        for repeat in (False, True):
            gate = self.judged(0, 2.01, 'same', repeat)
            self.assertTrue(gate['passed'])
            self.assertEqual(gate['detected'], [])

    def test_image_change(self):
        self.assertTrue(self.judged(6, 2.0, 'change')['passed'])
        self.assertFalse(self.judged(6, 2.0, 'same')['passed'])

    def test_cost(self):
        self.assertEqual(self.judged(0, 3.0, 'change')['failed'], ['town: move_gpu_ms worse'])


class Interface(unittest.TestCase):
    def test_every_measure_has_a_label(self):
        self.assertEqual(set(bench_page.LABELS), set(metrics.MEASURES))

    def test_unknown_scene(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            bench.main(['--holder', 'x', '--b', '', '--output', 'x', '--scenes', 'sea'])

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


class Editions(unittest.TestCase):
    """Gold has another folder layout, no local-bundle.json and no local service."""
    def check(self, edition, executable):
        import bench_session
        import launch_local
        import platform_standalone
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            game = root / executable
            game.parent.mkdir(parents=True)
            game.with_name('d3d9.dll').write_bytes(b'dxvk')
            with mock.patch.object(platform_standalone, 'load', return_value=(dict(edition=edition), game, None)), \
                    mock.patch.object(launch_local, 'verify_bundle') as bundle, \
                    mock.patch.object(bench_session, 'DXVK_SHA256', bench_session.digest(game.with_name('d3d9.dll'))), \
                    mock.patch.object(bench_session.subprocess, 'run', return_value=mock.Mock(returncode=0)):
                self.assertEqual(bench_session.verify_copy(root), (edition, game))
                game.with_name('d3d9.dll').write_bytes(b'other')
                with self.assertRaises(ValueError):
                    bench_session.verify_copy(root)
        return bundle.called

    def test_copies(self):
        self.assertTrue(self.check('history', 'Base/Bin/Settlers7R.exe'))
        self.assertFalse(self.check('gold', 'Data/Base/_Dbg/Bin/Release/Settlers7R.exe'))

    def test_gold_start(self):
        import bench_session
        import platform_standalone
        game, seen = mock.Mock(), []
        game.wait.return_value, game.poll.return_value = 0, 0
        with mock.patch.object(platform_standalone, 'launch', return_value=game) as launch, \
                mock.patch.dict('os.environ', dict(DXVK_HUD='1', WEPLAY_X='1', S7_KEEP='1')):
            self.assertEqual(bench_session.cadence.start_gold(Path('x'), ('-a',), ('on12', 1), seen.append), 0)
        given = launch.call_args.kwargs
        self.assertEqual((given['arguments'], given['renderer'], seen), (('-a',), ('on12', 1), [game]))
        self.assertIn('S7_KEEP', given['environment'])
        self.assertFalse({'DXVK_HUD', 'WEPLAY_X'} & set(given['environment']))
        game.close.assert_called_once()


if __name__ == '__main__':
    unittest.main()
