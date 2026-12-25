"""Remaster data on the player's PC: cache, failures and the payload's file list. No game data."""
import ast
import hashlib
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools/installer'), str(ROOT / 'tools/remaster')]
import build_data
import on12_package
import on12_pipeline as on12

ARCHIVE = tuple(name for name, part in build_data.PARTS.items() if not part.own)
OTHERS = tuple(name for name in ARCHIVE if name != 'materials.bin')


class Case(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        (self.root / 'Base/BBA').mkdir(parents=True)
        self.archive = self.root / 'Base/BBA/Gfx.bba'
        self.archive.write_bytes(b'not an archive')
        self.cache = self.root / on12.CACHE
        self.payload = self.root / 'payload'
        own = {name: part._replace(make=lambda name=name: name.encode()) for name, part in build_data.PARTS.items() if part.own}
        with patch.dict(build_data.PARTS, own):  # the real pictures need numpy and seconds
            pins = on12_package.generator(self.payload)
        self.files = {**{name: self.payload / name for name in pins}, on12.RUNTIME: self.payload / on12.RUNTIME, '_pins': pins}
        self.runs = []

    def fake(self, results, error=None):
        """A generator that writes {part: bytes or failure} and may end with an exception."""
        def run(command, **_):
            self.runs.append(command[6:])
            lines = b''
            for name in command[6:]:
                value = results.get(name)
                if isinstance(value, bytes):
                    (Path(command[5]) / name).write_bytes(value)
                    value = dict(sha256=hashlib.sha256(value).hexdigest())
                if value:
                    lines += json.dumps(dict(part=name, **value)).encode() + b'\n'
            if error == 'timeout':
                raise subprocess.TimeoutExpired(command, 1, output=lines + b'{"part": "wat')
            return subprocess.CompletedProcess(command, 0, lines, b'')
        return patch.object(on12.subprocess, 'run', run)

    def build(self):
        on12.build_remaster(self.root, self.files)
        return json.loads((self.cache / on12.REMASTER_STATE).read_bytes())

    def loaded(self):
        return set(on12.remaster_files(self.root, self.files))

    targets = staticmethod(lambda *names: {build_data.PARTS[name].target for name in names})
    own = property(lambda self: self.targets(*(name for name in build_data.PARTS if name not in ARCHIVE)))


class CacheTests(Case):
    def test_built_once_and_again_after_an_update(self):
        good = {name: name.encode() for name in ARCHIVE}
        with self.fake(good):
            self.build()
            self.build()
            self.assertEqual(self.runs, [list(ARCHIVE)])
            self.assertEqual(self.loaded(), self.targets(*build_data.PARTS))
            # Our water shader changes: the water programs only.
            self.files['_pins'][on12.GENERATOR + '/native/remaster_water.hlsl'] = 'f' * 64
            self.assertNotIn(build_data.PARTS['water.bin'].target, self.loaded())
            self.build()
            self.assertEqual(self.runs[1:], [['water.bin']])
            # Tools or archive change: everything.
            self.files['_pins'][on12.GENERATOR + '/tools/remaster/materials.py'] = 'f' * 64
            self.build()
            self.archive.write_bytes(b'another archive')
            self.assertEqual(self.loaded(), self.own)
            self.build()
            self.assertEqual(self.runs[2:], [list(ARCHIVE)] * 2)

    def test_damaged_file_is_never_loaded(self):
        with self.fake({name: b'data' for name in ARCHIVE}):
            self.build()
            (self.cache / 'materials.bin').write_bytes(b'dat')
            self.assertEqual(self.loaded(), self.own | self.targets(*OTHERS))
            self.build()
            self.assertEqual(self.runs[1:], [['materials.bin']])

    def test_interrupted_build_keeps_finished_parts(self):
        with self.fake({'materials.bin': b'done'}, 'timeout'):
            state = self.build()
        self.assertEqual(self.loaded(), self.own | self.targets('materials.bin'))
        self.assertIn('not ready', state['water.bin']['failed'])
        self.assertFalse([p for p in self.cache.iterdir() if p.is_dir()])
        (self.cache / 'remaster-dead').mkdir()  # the launcher itself was killed
        with self.fake({name: b'later' for name in OTHERS}):
            self.build()
        self.assertFalse((self.cache / 'remaster-dead').exists())
        self.assertEqual(self.loaded(), self.targets(*build_data.PARTS))


    def test_slow_pc_goes_on_at_the_next_start(self):
        # One part per start before the time is up: more starts than REMASTER_TRIES, and nothing is given up.
        for name in ARCHIVE:
            with self.fake({name: b'done'}, 'timeout'):
                self.build()
        self.assertEqual(self.loaded(), self.targets(*build_data.PARTS))
        self.assertEqual([len(run) for run in self.runs], list(range(len(ARCHIVE), 0, -1)))

    def test_time_without_any_result_is_a_try(self):
        with self.fake({}, 'timeout'):
            for _ in range(5):
                self.build()
        self.assertEqual(len(self.runs), on12.REMASTER_TRIES)

    def test_no_more_parts_at_once_than_processors(self):
        import threading
        lock, now, most = threading.Lock(), [0], [0]

        def make(archive):
            with lock:
                now[0] += 1
                most[0] = max(most[0], now[0])
            threading.Event().wait(.02)
            with lock:
                now[0] -= 1
            return b'x'
        parts = {f'{n}.bin': build_data.Part(str(n), make, ('x',)) for n in range(6)}
        with patch.dict(build_data.PARTS, parts), patch.object(build_data, 'processors', return_value=2), patch('builtins.print') as told:
            build_data.main(['', str(self.archive), str(self.root), *parts])
        self.assertEqual((most[0], told.call_count), (2, 6))
        self.assertGreaterEqual(build_data.processors(), 1)


class FailureTests(Case):
    def test_final_failure_is_not_repeated(self):
        with self.fake({**{name: b'data' for name in OTHERS}, 'materials.bin': dict(failed='another shape', final=True)}):
            self.assertEqual(self.build()['materials.bin']['failed'], 'another shape')
            self.build()
        self.assertEqual(len(self.runs), 1)
        self.assertEqual(self.loaded(), self.own | self.targets(*OTHERS))

    def test_passing_failure_is_tried_three_times(self):
        with self.fake({name: dict(failed='busy', final=False) for name in ARCHIVE}):
            for _ in range(5):
                self.build()
        self.assertEqual(len(self.runs), on12.REMASTER_TRIES)

    def test_nothing_stops_the_start(self):
        for broken in (OSError('no process'), RuntimeError('unexpected')):
            with patch.object(on12.subprocess, 'run', side_effect=broken):
                on12.build_remaster(self.root, self.files)
        self.assertEqual(self.loaded(), self.own)
        old = {name: path for name, path in self.files.items() if name != on12.REMASTER_TABLE}
        on12.build_remaster(self.root, old)
        self.assertEqual(on12.remaster_files(self.root, old), {})
        self.archive.unlink()
        on12.build_remaster(self.root, self.files)
        self.assertEqual(self.loaded(), set())

    def test_real_generator_names_the_reason(self):
        # The shipped file list, isolated as in the package; the archive is damaged.
        state = self.build()
        for name in ARCHIVE:
            self.assertTrue(state[name]['failed'])
            self.assertTrue(state[name]['final'])
            self.assertNotIn('ModuleNotFound', state[name]['failed'])
            self.assertNotIn(str(self.root), json.dumps(state))


    def test_no_compiler(self):
        import ctypes
        import materials
        missing = FileNotFoundError("Could not find module 'd3dcompiler_47'")
        with patch.object(ctypes, 'WinDLL', side_effect=missing), \
                patch.dict(build_data.PARTS, {'x.bin': build_data.Part('x', lambda archive: materials.Compiler(), ('x',))}):
            result = build_data.build(self.archive, self.root, 'x.bin')
        self.assertIn('d3dcompiler_47', result['failed'])
        self.assertFalse(result['final'])


class PackageTests(unittest.TestCase):
    def test_table_and_sources(self):
        targets = [part.target for part in build_data.PARTS.values()]
        self.assertEqual(len(set(targets)), len(targets))
        for name, part in build_data.PARTS.items():
            self.assertRegex(part.target, r'^on12-[a-z0-9-]+\.private\.bin$')
            self.assertTrue(part.own or part.sources, name)
        for name in build_data.sources():
            self.assertTrue((ROOT / name).is_file(), name)

    def test_only_the_standard_library_is_loaded(self):
        # numpy and Pillow may only be named inside functions that make our own pictures.
        for name in (*on12_package.GENERATOR_SOURCES, *build_data.sources()):
            if name.endswith('.py'):
                tree = ast.parse((ROOT / name).read_text('utf-8'))
                top = {a.name.split('.')[0] for node in tree.body if isinstance(node, ast.Import) for a in node.names}
                self.assertFalse(top & {'numpy', 'PIL'}, name)


if __name__ == '__main__':
    unittest.main()
