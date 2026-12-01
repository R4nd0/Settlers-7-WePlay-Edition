import argparse
import json
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.graphics_lab import s7_measure as m


class MeasureTests(unittest.TestCase):
    def test_variants(self):
        self.assertEqual(m.parse_variant('colour:off'), 'colour:off')
        with self.assertRaises(argparse.ArgumentTypeError):
            m.parse_variant('colour')

    def test_launch_command_carries_all_game_settings(self):
        args = m.build_parser().parse_args(['--output', 'work/x', '--bridge-build', 'work/b', '--mode', 'fsr41'])
        command = m.launch_command(args)
        self.assertEqual(command[1:3], ['-m', 'tools.graphics_lab.on12_game'])
        for key, value in m.DEFAULT_GAME.items():
            flag = '--' + key.replace('_', '-')
            self.assertEqual(command[command.index(flag) + 1], str(value))
        self.assertEqual(command[command.index('--seconds') + 1], '1200')

    def test_find_nested_metric(self):
        frames = {'status': 'frames-observed', 'rows': [{'cpu_frame_rate_hz': 14.7, 'mean_frame_ms': 68.0}]}
        self.assertEqual(m._find(frames, 'cpu_frame_rate_hz'), 14.7)
        self.assertIsNone(m._find(frames, 'missing'))

    def test_warm_requires_ready_camera_and_frames(self):
        with tempfile.TemporaryDirectory() as directory:
            case = Path(directory)
            state = dict(reconstruction_ready=True, reconstruction_applied=200, pacing_camera_valid=True, failure=0)
            (case / 'on12-spatial-live.private.json').write_text(json.dumps(state))
            self.assertTrue(m.warm(case))
            state['pacing_camera_valid'] = False
            (case / 'on12-spatial-live.private.json').write_text(json.dumps(state))
            self.assertFalse(m.warm(case))

    def test_rejects_existing_or_outside_output(self):
        args = m.build_parser().parse_args(['--output', str(Path(tempfile.gettempdir())), '--bridge-build', 'b'])
        with self.assertRaises(ValueError):
            m.run(args)
        args = m.build_parser().parse_args(['--output', 'work', '--bridge-build', 'b'])
        with self.assertRaises(ValueError):
            m.run(args)

    def test_wait_until_aborts(self):
        with self.assertRaises(RuntimeError):
            m.wait_until(lambda: False, 5, 'never', poll=0.01, abort=lambda: True)
        with self.assertRaises(TimeoutError):
            m.wait_until(lambda: False, 0.05, 'never', poll=0.01)
        self.assertEqual(m.wait_until(lambda: 3, 1, 'value'), 3)

    def test_baseline_variant_does_not_command(self):
        sequences = dict(colour=4, static=2)
        with mock.patch.object(m.on12_colour_control, 'request') as request:
            m.set_variant(Path('.'), 'baseline', sequences)
            request.assert_not_called()
        self.assertEqual(sequences, dict(colour=4, static=2))

    def test_static_command_layout(self):
        with tempfile.TemporaryDirectory() as directory:
            case = Path(directory)
            (case / 'on12-spatial-live.private.json').write_text(json.dumps(dict(static_blend_sequence=3)))
            m.static_request(case, 4, False)
            self.assertEqual((case / 'on12-static-blend.private.command').read_bytes(),
                             m.struct.pack('<4I', 16, 1, 4, 0))
            with self.assertRaises(ValueError):
                m.static_request(case, 3, True)  # stale sequence
            (case / 'on12-spatial-live.private.json').write_text('{}')
            with self.assertRaises(ValueError):
                m.static_request(case, 9, True)  # host without support


if __name__ == '__main__':
    unittest.main()
