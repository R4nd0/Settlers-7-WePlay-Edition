"""Denser rock meshes (native/on12_spatial_hook_geometry_mesh.h): builds and runs the C++ test, no game data and no device."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets_fixture

NATIVE = Path(__file__).resolve().parents[2] / 'native'


class Geometry(unittest.TestCase):
    def test_no_cracks_and_limits(self):
        try:
            environment = assets_fixture.compiler()
        except (Exception, SystemExit) as error:
            self.skipTest(f'no compiler: {error}')
        folders = environment.get('Path', environment.get('PATH', '')).split(';')
        compiler = next(str(Path(p) / 'cl.exe') for p in folders if p and (Path(p) / 'cl.exe').is_file())
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
            program = Path(folder) / 'geometry.exe'
            built = subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', '/fp:strict', str(NATIVE / 'on12_spatial_hook_geometry_test.cpp'),
                                    f'/Fe:{program}', f'/Fo:{folder}\\'], env=environment, executable=compiler, capture_output=True, text=True, errors='replace')
            self.assertEqual(built.returncode, 0, built.stdout[-2000:])
            result = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
            self.assertEqual(result.returncode, 0, result.stdout[-2000:])


if __name__ == '__main__':
    unittest.main()
