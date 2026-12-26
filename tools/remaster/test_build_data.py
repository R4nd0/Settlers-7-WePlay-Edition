"""Remaster data on the player's PC: cache, failures and the payload's file list. No game data."""
import ast
import ctypes
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import threading
import time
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

MOTION = {'motion': b'motion data', 'reactive': b'reactive data'}
# A generator that does what plan.json says: parts in order, then "end" (how it ends).
FAKE = r'''
import hashlib, json, subprocess, sys, time
from pathlib import Path
folder = Path(__file__).resolve().parents[2]
plan = json.loads((folder / 'plan.json').read_text())
output, names = Path(sys.argv[2]), sys.argv[3:]
with open(folder / 'runs.txt', 'a') as stream:
    stream.write(json.dumps(names) + '\n')
say = lambda value: print(json.dumps(value), flush=True)
work = {name: 1 for name in names}
helper = subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(600)'])
(folder / 'helper.txt').write_text(str(helper.pid))
done = {name: 0 for name in names}
for name in names:
    value = plan['parts'].get(name)
    if value is None:
        continue
    done[name] = .5
    say(dict(progress=done, left=3, work=work, jobs=1))
    time.sleep(plan.get('pause', 0))
    if 'text' in value:
        (output / name).write_bytes(value['text'].encode())
        value = dict(sha256=hashlib.sha256((value.get('told') or value['text']).encode()).hexdigest())
    done[name] = 1
    say(dict(part=name, **value))
print('{"part": "wat', end='', flush=True)
while plan.get('end') == 'sleep':
    time.sleep(.05)
while plan.get('end') == 'work':
    pass
helper.kill()
sys.exit(plan.get('code', 0))
'''
FAKE_MOTION = '''
import sys
from pathlib import Path
for name, text in %r.items():
    (Path(sys.argv[2]) / (name + '.bin')).write_bytes(text)
''' % MOTION


def alive(pid):
    handle = ctypes.windll.kernel32.OpenProcess(0x100000, False, pid)
    if not handle:
        return False
    try:
        return ctypes.windll.kernel32.WaitForSingleObject(handle, 0) == 258
    finally:
        ctypes.windll.kernel32.CloseHandle(handle)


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
        self.generator = self.payload / on12.GENERATOR
        pins = {kind: hashlib.sha256(data).hexdigest() for kind, data in MOTION.items()}
        change = patch.object(on12, 'SCENE_SHA256', pins)
        change.start()
        self.addCleanup(change.stop)

    def fake(self, results=None, **plan):
        """The next builds run a generator that makes {part: text or failure} and ends as the plan says."""
        parts = {name: dict(text=value) if isinstance(value, str) else value for name, value in (results or {}).items()}
        (self.generator / 'plan.json').write_text(json.dumps(dict(parts=parts, **plan)))
        (self.generator / 'tools/remaster/build_data.py').write_text(FAKE)
        (self.generator / 'generate.py').write_text(FAKE_MOTION)

    @property
    def runs(self):
        path = self.generator / 'runs.txt'
        return [json.loads(line) for line in path.read_text().splitlines()] if path.exists() else []

    def build(self, **options):
        on12.make_data(self.root, self.files, **options)
        return json.loads((self.cache / on12.REMASTER_STATE).read_bytes())

    def state(self):
        return on12.data_state(self.root, self.files)

    def clean(self):
        """No process and no folder of a build is left."""
        self.assertFalse(alive(int((self.generator / 'helper.txt').read_text())))
        self.assertFalse([p for p in self.cache.iterdir() if p.is_dir()])

    def loaded(self):
        return set(on12.remaster_files(self.root, self.files))

    targets = staticmethod(lambda *names: {build_data.PARTS[name].target for name in names})
    own = property(lambda self: self.targets(*(name for name in build_data.PARTS if name not in ARCHIVE)))


class CacheTests(Case):
    def test_built_once_and_again_after_an_update(self):
        self.fake({name: name for name in ARCHIVE})
        self.build()
        self.build()
        self.assertEqual(self.runs, [list(ARCHIVE)])
        self.assertEqual(self.loaded(), self.targets(*build_data.PARTS))
        self.assertEqual(self.state()['todo'], [])
        # Our water shader changes: the water programs only.
        self.files['_pins'][on12.GENERATOR + '/native/remaster_water.hlsl'] = 'f' * 64
        self.assertNotIn(build_data.PARTS['water.bin'].target, self.loaded())
        self.assertEqual(self.state()['todo'], ['water.bin'])
        self.build()
        self.assertEqual(self.runs[1:], [['water.bin']])
        # Tools or archive change: everything.
        self.files['_pins'][on12.GENERATOR + '/tools/remaster/materials.py'] = 'f' * 64
        self.build()
        self.archive.write_bytes(b'another archive')
        self.assertEqual(self.loaded(), self.own)
        self.assertEqual(self.state()['parts'][on12.MOTION], 'missing')
        self.build()
        self.assertEqual(self.runs[2:], [list(ARCHIVE)] * 2)

    def test_damaged_file_is_never_loaded(self):
        self.fake({name: 'data' for name in ARCHIVE})
        self.build()
        (self.cache / 'materials.bin').write_bytes(b'dat')
        self.assertEqual(self.loaded(), self.own | self.targets(*OTHERS))
        self.assertEqual(self.state()['todo'], ['materials.bin'])
        self.build()
        self.assertEqual(self.runs[1:], [['materials.bin']])

    def test_a_part_that_arrives_damaged_is_not_kept(self):
        self.fake({**{name: 'data' for name in OTHERS}, 'materials.bin': dict(text='torn', told='whole')})
        self.assertIn('not stored', self.build()['materials.bin']['failed'])
        self.assertFalse((self.cache / 'materials.bin').exists())
        self.assertEqual(self.loaded(), self.own | self.targets(*OTHERS))

    def test_scene_inputs_and_delete(self):
        self.fake({name: 'data' for name in ARCHIVE})
        motion, reactive = on12.scene_inputs(self.root, self.files)
        self.assertEqual((motion.read_bytes(), reactive.read_bytes()), tuple(MOTION.values()))
        self.assertEqual(self.runs, [])  # On12 alone needs no remaster data
        on12.scene_inputs(self.root, self.files, remaster_data=True)
        self.assertEqual(self.loaded(), self.targets(*build_data.PARTS))
        self.assertGreater(self.state()['bytes'], 4 * len(ARCHIVE))
        (self.cache / on12.LAST_START).write_text('{}')
        on12.delete_data(self.root)
        self.assertEqual({p.name for p in self.cache.iterdir()}, {on12.LAST_START, on12.DATA_LOCK})
        self.assertEqual((self.loaded(), self.state()['bytes']), (self.own, 0))
        self.fake()
        (self.generator / 'generate.py').write_text(FAKE_MOTION.replace('motion data', 'other data'))
        with self.assertRaises(ValueError):
            on12.scene_inputs(self.root, self.files)
        self.assertEqual(self.state()['parts'][on12.MOTION], 'on12_scene_inputs_unknown')


class CancelTests(Case):
    """Cancel, the end of the launcher and a power cut: what is finished stays, the rest is made next time."""

    class Stop(Exception):
        pass

    def stop_when(self, reached):
        def tick(value):
            if reached(value):
                raise self.Stop
        with self.assertRaises(self.Stop):
            on12.make_data(self.root, self.files, tick=tick)

    def test_cancel_in_every_phase_and_resume(self):
        good = {name: name for name in ARCHIVE}
        self.fake(good, pause=.4)
        self.stop_when(lambda value: True)  # before anything is ready
        self.assertFalse([p for p in self.cache.iterdir() if p.is_dir()])
        self.assertEqual(self.state()['todo'], [on12.MOTION, *ARCHIVE])
        self.stop_when(lambda value: value['part'] in ARCHIVE and value['share'] > 0)  # inside a part
        self.clean()
        self.stop_when(lambda value: value['done'] >= 3)
        self.clean()
        ready = [name for name, value in self.state()['parts'].items() if value == 'ready']
        self.assertGreaterEqual(len(ready), 3)
        self.assertTrue(self.loaded() > self.own)
        self.fake({name: 'rest' for name in ARCHIVE}, end='sleep')
        self.stop_when(lambda value: value['done'] == value['parts'])  # everything stored, the generator still there
        self.clean()
        self.assertEqual(self.state()['todo'], [])
        self.assertFalse(set(self.runs[-1]) & set(ready))
        # A cancelled part is no failed one.
        self.assertFalse([value for value in json.loads((self.cache / on12.REMASTER_STATE).read_bytes()).values() if 'failed' in value])

    def test_the_end_of_the_launcher_ends_the_generator(self):
        self.fake({'materials.bin': 'done'}, end='sleep')
        code = ('import sys; sys.path.insert(0, sys.argv[1]); import json, on12_pipeline as on12; from pathlib import Path; a = json.loads(sys.argv[2]);'
                'on12.SCENE_SHA256 = a["pins"]; files = {n: Path(p) for n, p in a["files"].items()}; files["_pins"] = a["own"];'
                'on12.make_data(Path(a["root"]), files, tick=lambda v: v["done"] and print("ready", flush=True))')
        facts = dict(pins=on12.SCENE_SHA256, root=str(self.root), own=self.files['_pins'], files={n: str(p) for n, p in self.files.items() if n != '_pins'})
        maker = subprocess.Popen([sys.executable, '-c', code, str(ROOT / 'tools/installer'), json.dumps(facts)], stdout=subprocess.PIPE)
        try:
            while not self.loaded() - self.own:
                self.assertIsNone(maker.poll())
                time.sleep(.05)
        finally:
            maker.kill()  # no cleanup of ours runs
            maker.wait()
            maker.stdout.close()
        for _ in range(100):
            if not alive(int((self.generator / 'helper.txt').read_text())):
                break
            time.sleep(.05)
        self.fake({name: 'rest' for name in ARCHIVE})
        self.build()
        self.clean()
        self.assertEqual(self.runs[-1], list(OTHERS))
        self.assertEqual(self.loaded(), self.targets(*build_data.PARTS))

    def test_two_launchers_make_it_once(self):
        self.fake({name: 'data' for name in ARCHIVE}, pause=.1)
        ticks = []
        second = threading.Thread(target=on12.make_data, args=(self.root, self.files), kwargs=dict(tick=ticks.append))
        first = threading.Thread(target=on12.make_data, args=(self.root, self.files))
        first.start()
        while not self.runs:
            time.sleep(.02)
        second.start()
        first.join()
        second.join()
        self.assertEqual(len(self.runs), 1)
        self.assertGreater(len(ticks), 1)  # the one that waits can be cancelled, and shows that it waits
        self.assertEqual(self.loaded(), self.targets(*build_data.PARTS))

    def test_progress(self):
        self.fake({name: 'data' for name in ARCHIVE}, pause=.25)
        ticks = []
        self.build(tick=ticks.append)
        shares = [value['share'] for value in ticks]
        self.assertEqual(shares, sorted(shares))
        self.assertEqual((ticks[-1]['done'], ticks[-1]['parts'], ticks[-1]['share']), (10, 10, 1))
        self.assertGreater(len({value['part'] for value in ticks}), 4)
        self.assertEqual({value['left'] for value in ticks[3:-2]} - {None}, {3})


class FailureTests(Case):
    def test_only_a_standstill_ends_a_long_build(self):
        # It works, and it is far over the limit: nobody ends it but the player.
        self.fake({'materials.bin': 'done'}, end='work')
        seen = []

        def tick(value):
            seen.append(value['elapsed'])
            if value['elapsed'] > 6:
                raise CancelTests.Stop
        with patch.object(on12, 'STANDSTILL', 3), self.assertRaises(CancelTests.Stop):
            on12.make_data(self.root, self.files, tick=tick)
        self.fake({'classes.bin': 'done'}, end='sleep')
        with patch.object(on12, 'STANDSTILL', 1):
            state = self.build()
        self.clean()
        self.assertEqual(state['water.bin']['failed'], 'no sign of life for 1 s')
        self.assertEqual(self.loaded(), self.own | self.targets('materials.bin', 'classes.bin'))

    def test_a_sleeping_pc_is_no_standstill(self):
        maker = object.__new__(on12._Maker)
        maker.job, maker.used, maker.quiet = None, 0, 0
        with patch.object(on12, '_job_seconds', return_value=0):
            self.assertFalse(maker.stands_still(8 * 3600))
            self.assertTrue(any(maker.stands_still(5) for _ in range(on12.STANDSTILL // 5)))

    def test_final_failure_is_repeated_by_the_player_only(self):
        self.fake({**{name: 'data' for name in OTHERS}, 'materials.bin': dict(failed='another shape', final=True)})
        self.assertEqual(self.build()['materials.bin']['failed'], 'another shape')
        self.assertEqual((self.state()['todo'], self.state()['parts']['materials.bin']), ([], 'another shape'))
        self.build()
        self.assertEqual(len(self.runs), 1)
        self.assertEqual(self.loaded(), self.own | self.targets(*OTHERS))
        self.fake({'materials.bin': 'now'})
        self.build(again=True)
        self.assertEqual(self.runs[1:], [['materials.bin']])
        self.assertEqual(self.loaded(), self.targets(*build_data.PARTS))

    def test_passing_failure_is_tried_three_times_and_never_given_up_for_good(self):
        self.fake({name: dict(failed='busy', final=False) for name in ARCHIVE})
        for _ in range(5):
            self.build()
        self.assertEqual(len(self.runs), on12.REMASTER_TRIES)
        self.build(again=True)
        self.assertEqual(len(self.runs), on12.REMASTER_TRIES + 1)

    def test_a_lost_helper_is_no_final_failure(self):
        # Seen once on 2026-12-26 with much other work on the PC; the payload's generator calls it final.
        self.fake({**{name: 'data' for name in OTHERS}, 'materials.bin': dict(failed='EOFError: Ran out of input', final=True)})
        self.assertEqual(self.build()['materials.bin']['failed'], 'EOFError: Ran out of input')
        self.assertEqual(self.state()['todo'], ['materials.bin'])
        self.fake({'materials.bin': 'now'})
        self.build()
        self.assertEqual(self.runs[1:], [['materials.bin']])

    def test_a_generator_that_ends_early(self):
        self.fake({'materials.bin': 'done'}, code=5)
        state = self.build()
        self.assertIn('code 5', state['water.bin']['failed'])
        self.assertIn('sha256', state['materials.bin'])

    def test_nothing_stops_the_start(self):
        self.fake()
        with patch.object(on12, '_Maker', side_effect=OSError('no process')):
            self.assertIn('did not start', self.build()['water.bin']['failed'])
        self.assertEqual(self.loaded(), self.own)
        old = {name: path for name, path in self.files.items() if name != on12.REMASTER_TABLE}
        self.fake()
        on12.make_data(self.root, old)
        self.assertEqual(on12.remaster_files(self.root, old), {})
        self.assertEqual(on12.data_state(self.root, old)['parts'], {on12.MOTION: 'ready'})

    def test_real_generator_names_the_reason(self):
        # The shipped file list, isolated as in the package; the archive is damaged.
        state = self.build()
        self.assertEqual(self.loaded(), self.own)
        for name in ARCHIVE:
            self.assertTrue(state[name]['failed'])
            self.assertTrue(state[name]['final'])
            self.assertNotIn('ModuleNotFound', state[name]['failed'])
            self.assertNotIn(str(self.root), json.dumps(state))

    def test_no_compiler(self):
        import materials
        missing = FileNotFoundError("Could not find module 'd3dcompiler_47'")
        with patch.object(ctypes, 'WinDLL', side_effect=missing), \
                patch.dict(build_data.PARTS, {'x.bin': build_data.Part('x', lambda archive: materials.Compiler(), ('x',))}):
            result = build_data.build(self.archive, self.root, 'x.bin')
        self.assertIn('d3dcompiler_47', result['failed'])
        self.assertFalse(result['final'])


class FarmTests(unittest.TestCase):
    def test_every_program_once_and_errors_reach_the_part(self):
        calls = []

        class Compiler:
            preprocessed = staticmethod(lambda text: text.replace('ATI', '').encode())

            def compile(self, text, entry, profile):
                calls.append((text, entry))
                if entry == 'bad':
                    raise ValueError('bad program')
                return entry.encode()
        farm = build_data.Farm(None, 3)
        try:
            for vendor in ('ATI', ''):
                farm.expect(Compiler(), vendor + 'text', 'a', 'ps_3_0')
                self.assertEqual(farm.program(Compiler(), vendor + 'text', 'a', 'ps_3_0'), b'a')
                with self.assertRaises(ValueError):
                    farm.program(Compiler(), vendor + 'text', 'bad', 'ps_3_0')
            self.assertEqual(sorted(entry for _, entry in calls), ['a', 'bad'])
            shares, _, jobs = farm.progress(set())
            self.assertEqual(jobs, 2)
            self.assertTrue(all(0 <= share < 1 for share in shares.values()))
        finally:
            farm.close()

    def test_the_pc_stays_usable(self):
        self.assertEqual([build_data.workers(count) for count in (1, 2, 4, 8, 16, 32)], [1, 1, 3, 6, 14, 16])
        self.assertGreaterEqual(build_data.processors(), 1)

    def test_a_long_job_goes_first_and_then_part_after_part(self):
        farm = build_data.Farm(None, 0)
        farm.count = 4
        for part, name in (('water.bin', 'Falls'), ('units.bin', 'UnitsSkin'), ('water.bin', 'River'), ('foliage.bin', 'x'), ('farground.bin', 'x')):
            build_data.PART.name = part
            farm.submit(name, None)
        farm.queue += [build_data.Job('classes.bin', 'class', None) for _ in range(200)]
        order = [(job.part, job.cost) for job in (farm.take() for _ in range(len(farm.queue)))]
        self.assertEqual(order[:3], [('farground.bin', .1), ('foliage.bin', .1), ('classes.bin', .4)])
        self.assertLess(order.index(('water.bin', 12)), len(order) - 5)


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
