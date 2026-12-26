"""Timers of the first frames of a world (native/on12_spatial_hook_start.h): builds and runs the C++ test, no game data and no device."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets_fixture

NATIVE = Path(__file__).resolve().parents[2] / 'native'


class StartTiming(unittest.TestCase):
    def test_native(self):
        try:
            environment = assets_fixture.compiler()
        except (OSError, RuntimeError, subprocess.SubprocessError) as error:
            self.skipTest(f'no compiler: {error}')
        folders = environment.get('Path', environment.get('PATH', '')).split(';')
        compiler = next(str(Path(p) / 'cl.exe') for p in folders if p and (Path(p) / 'cl.exe').is_file())
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
            program = Path(folder) / 'start.exe'
            built = subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', '/fp:strict', str(NATIVE / 'on12_spatial_hook_start_test.cpp'),
                                    f'/Fe:{program}', f'/Fo:{folder}\\'], env=environment, executable=compiler, capture_output=True, text=True, errors='replace')
            self.assertEqual(built.returncode, 0, built.stdout)
            result = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
        self.assertEqual(result.returncode, 0, result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual((report['start_worlds'], report['start_first']['frames'], len(report['start_frames_us'])), (2, 1, 1))
        self.assertEqual((report['timer_result'], len(report['timer_sleep_us'])), (0, 3))
        print('Sleep(1) in us, before/after/world:', report['timer_sleep_us'])


if __name__ == '__main__':
    unittest.main()
