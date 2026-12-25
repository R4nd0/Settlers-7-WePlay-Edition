"""python tools/remaster/test_ui.py (no game data needed; the layout check needs the C++ tools)"""
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ui_fixture

NATIVE = ui_fixture.ROOT / 'native'


class UiTests(unittest.TestCase):
    def test_layout(self):
        folder = Path(tempfile.mkdtemp(prefix='ui-layout-'))
        try:
            result = subprocess.run([str(ui_fixture.build(folder)), 'layout'], capture_output=True, text=True, timeout=60)
        finally:
            shutil.rmtree(folder, ignore_errors=True)
        self.assertEqual(result.returncode, 0, result.stdout)

    def test_the_interface_program_is_the_one_the_rotation_fix_admits(self):
        """remaster_ui.h repeats both identities of ui_rotation_engine.h."""
        def digits(text):
            return ''.join(text.split()).replace('0x', '').replace(',', '')
        ours = digits((NATIVE / 'remaster_ui.h').read_text('ascii'))
        engine = (NATIVE / 'ui_rotation_engine.h').read_text('utf-8')
        for name in ('OriginalHash', 'PatchedHash'):
            body = digits(engine.split(f'{name}[32]={{')[1].split('}')[0])
            self.assertEqual(len(body), 64)
            self.assertIn(body, ours)

    def test_off_by_default_and_registered_once(self):
        hook = (NATIVE / 'on12_spatial_hook_ui.h').read_text('ascii')
        self.assertIn('bool ui_active=false', hook)
        features = (NATIVE / 'on12_spatial_hook_features.h').read_text('ascii')
        self.assertEqual((features.count('on12_spatial_hook_ui.h'), features[features.index('using Features='):].count('UiFeature')), (1, 1))


if __name__ == '__main__':
    unittest.main()
