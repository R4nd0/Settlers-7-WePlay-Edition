"""No D3D9 fixture may reach a graphics card past fixture_card.h. Draws nothing, makes no device."""
import argparse
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import assets_fixture  # noqa: E402
import fixture_card  # noqa: E402
import lease  # noqa: E402

# Refusals only: every case ends before a device exists. A choice that is let through prints "chosen".
PROGRAM = '''
#include "fixture_card.h"
int main() {
    HMODULE self = GetModuleHandleW(nullptr);
    if (FixtureCard::Redirect(self) != 1) return 3;                         // this program's own import
    if (SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr)) == false) return 4;
    FixtureCard::Choose(); std::printf("chosen\\n"); return 0;
}
'''


class SourceTests(unittest.TestCase):
    def test_every_fixture_with_a_d3d9_device_uses_the_guard(self):
        guarded = []
        for source in HERE.glob('*_fixture.cpp'):
            text = source.read_text(encoding='utf-8')
            if 'Direct3DCreate9' not in text:
                continue
            guarded.append(source.stem)
            with self.subTest(source.name):
                self.assertIn('#include "fixture_card.h"', text)
                self.assertNotRegex(text, r'->\s*CreateDevice(Ex)?\s*\(')
                self.assertNotIn('d3d9on12.dll', text)
                self.assertNotIn('GetData(', text)  # FixtureCard::Wait notices a lost device
                self.assertLess(text.index('FixtureCard::Runtime(runtime);'), text.index('create(D3D_SDK_VERSION'))
                self.assertEqual(text.count('FixtureCard::Create('), text.count('create(D3D_SDK_VERSION'))
                script = source.with_suffix('.py').read_text(encoding='utf-8')
                self.assertIn('fixture_card.option(parser)', script)
                self.assertIn('env=fixture_card.environment(args.card, ', script)
        self.assertGreaterEqual(len(guarded), 10)


class ScriptTests(unittest.TestCase):
    def test_card_option_and_its_older_name(self):
        parser = argparse.ArgumentParser()
        fixture_card.option(parser)
        self.assertEqual(parser.parse_args([]).card, fixture_card.TEST_CARD)
        self.assertEqual(parser.parse_args(['--adapter', 'warp']).card, 'warp')

    def test_older_program_is_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            program = Path(folder) / 'cloth_fixture.exe'
            program.write_bytes(b'')
            self.assertEqual(fixture_card.environment('warp', program)['S7_FIXTURE_CARD'], 'warp')
            with self.assertRaises(SystemExit):
                fixture_card.environment(' ', program)
            os.utime(program, (1, 1))
            with self.assertRaises(SystemExit):
                fixture_card.environment('warp', program)

    def test_only_a_holder_passes_the_lease_on(self):
        with tempfile.TemporaryDirectory() as folder, patch.dict(os.environ, {'S7_REMASTER_LEASE': folder}), patch.object(lease.wait, '__defaults__', (list, lambda: True)):
            os.environ.pop(lease.HOLDER, None)
            with lease.hold('K6', ['x'], 5):
                self.assertEqual(os.environ[lease.HOLDER], 'K6')
            self.assertNotIn(lease.HOLDER, os.environ)
            with self.assertRaises(ZeroDivisionError), lease.hold('K6', ['x'], 5):
                1 / 0
            self.assertNotIn(lease.HOLDER, os.environ)


class ProgramTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            environment = assets_fixture.compiler()
            cl = next(str(Path(p) / 'cl.exe') for p in environment.get('Path', environment.get('PATH', '')).split(';') if p and (Path(p) / 'cl.exe').is_file())
        except (OSError, KeyError, StopIteration, subprocess.CalledProcessError):
            raise unittest.SkipTest('No C++ compiler on this PC.')
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.program, source = Path(folder.name) / 'guard.exe', Path(folder.name) / 'guard.cpp'
        source.write_text(PROGRAM)
        built = subprocess.run([cl, '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', f'/I{HERE}', str(source), f'/Fe:{cls.program}', f'/Fo:{folder.name}/guard.obj'],
                               env=environment, capture_output=True, text=True, errors='replace')
        if built.returncode:
            raise AssertionError(built.stdout + built.stderr)

    def run_with(self, card):
        environment = {k: v for k, v in os.environ.items() if k not in (lease.HOLDER, 'S7_FIXTURE_CARD')}
        if card is not None:
            environment['S7_FIXTURE_CARD'] = card
        return subprocess.run([str(self.program)], env=environment, capture_output=True, text=True, timeout=30)

    def test_doubt_ends_the_program(self):
        for card, why in ((None, 'no card named'), ('No Such Card', 'no card with this name')):
            with self.subTest(card):
                result = self.run_with(card)
                self.assertEqual(result.returncode, 8, result.stdout)
                self.assertIn(why, result.stdout)
                self.assertNotIn('chosen', result.stdout)

    def test_test_card_without_the_lease_is_refused(self):
        result = self.run_with(fixture_card.TEST_CARD)
        self.assertEqual(result.returncode, 8, result.stdout)
        self.assertRegex(result.stdout, 'run the fixture through|no card with this name')


if __name__ == '__main__':
    unittest.main()
