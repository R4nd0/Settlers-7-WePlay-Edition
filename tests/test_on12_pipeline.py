import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

REPOSITORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPOSITORY / 'tools/installer'))
sys.path.insert(0, str(REPOSITORY))
import on12_pipeline as on12


class PacketTests(unittest.TestCase):
    """The product packets must equal the lab chain's packets byte for byte."""

    def setUp(self):
        work = REPOSITORY / 'work'
        work.mkdir(exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(dir=work)
        self.addCleanup(self.temp.cleanup)
        self.case = Path(self.temp.name)

    def test_host_configuration_matches_lab(self):
        from tools.graphics_lab import on12_spatial
        report = self.case / 'on12-spatial-live.private.json'
        for render, output in (((1280, 720), (1920, 1080)), ((1920, 1080), (1920, 1080)), ((1280, 720), (2560, 1440))):
            if output[0] > render[0] * 2:
                continue
            self.assertEqual(on12.host_configuration(report, render, output),
                             on12_spatial.configuration(report, render_size=render, output_size=output, scene_only=True))

    def test_release_payload_has_no_water_observer(self):
        # The water fix lives in the runtime; the lab observer only wrote shader copies.
        self.assertFalse(any('water' in name.lower() for name in on12.BINARIES))

    def test_connection_command_matches_lab(self):
        from tools.graphics_lab import on12_reconstruction, on12_reconstruction_worker
        import os
        source = dict(pid=4242, creation=123456789, parent=os.getpid())
        peer = dict(pid=4343, creation=123456999, parent=os.getpid())
        nonce = '0123456789abcdef0123456789abcdef'
        expected = on12_reconstruction.configuration(source, peer, (0x104, 0x108), nonce, (1280, 720), (1920, 1080),
                                                     encoding=3, units_to_meters=.01, mode='fsr41', sequence=7,
                                                     device_generation=3)
        self.assertEqual(on12.connection_command(source, peer, (0x104, 0x108), nonce, (1280, 720), (1920, 1080), 7, 3, 'fsr41'),
                         expected)
        for mode in on12.UPSCALERS:  # the lab's 'fsr' is the launcher's automatic choice
            lab = {'auto': 'fsr'}.get(mode, mode)
            self.assertEqual(on12.MODES[mode], on12_reconstruction_worker.MODES[lab])
        self.assertEqual(on12.MODES['dlss'], on12_reconstruction_worker.MODES['auto'])  # with the DLSS payload

    def test_scene_and_settings_commands(self):
        self.assertEqual(on12.value_command(1, on12.CAMERA_MODE), struct.pack('<4I', 16, 1, 1, 2519))
        self.assertEqual(on12.value_command(1, on12.GRADED | 64 | (128 << 8)), struct.pack('<4I', 16, 1, 1, 0x80008040))
        # s7_play frame_generation(): <9I 36,4,sequence,mode,hudless,pacing,debug,queue,swap_latency
        self.assertEqual(on12.frame_generation_command(1, 'auto'), struct.pack('<9I', 36, 4, 1, 2, 1, 1, 0, 2, 1))
        self.assertEqual(on12.frame_generation_command(1, 'auto', True),
                         struct.pack('<12I', 48, 5, 1, 2, 1, 1, 0, 2, 1, 1, on12.LIMITER_FPS, on12.LIMITER_PHASE))
        motion, roles = 'aa' * 32, 'bb' * 32
        self.assertEqual(on12.scene_command(1, motion, roles),
                         struct.pack('<4I32s32s2I', 88, 5, 1, 0, bytes.fromhex(motion), bytes.fromhex(roles), 7, 0))

    def test_render_sizes(self):
        self.assertEqual(on12.render_size((1920, 1080), 'quality'), (1280, 720))
        self.assertEqual(on12.render_size((1920, 1080), 'performance'), (960, 540))
        self.assertEqual(on12.render_size((1920, 1080), 'native'), (1920, 1080))
        self.assertEqual(on12.render_size((2560, 1440), 'quality'), (1696, 954))
        self.assertEqual(on12.render_size((3840, 2160), 'performance'), (1920, 1080))
        self.assertEqual(on12.render_size((1366, 768), 'native'), (1366, 768))
        with self.assertRaises(ValueError):
            on12.render_size((800, 600), 'performance')

    def test_release_dxwrapper_configuration(self):
        ini = on12.dxwrapper_ini().decode('ascii')
        self.assertIn('D3d9on12=1', ini)
        self.assertIn('DisableLogging=1', ini)
        # Same frame cap as the DXVK pipeline; no DwmFlush vsync emulation.
        self.assertIn('LimitPerFrameFPS=60', ini)
        self.assertIn(b'maxFrameRate = 60', __import__('graphics_profile').CONFIG)
        self.assertIn('ForceVsyncMode=2', ini)
        self.assertNotIn('S7_LAB', ini)
        # With the host's own limiter dxwrapper keeps a higher safety cap.
        limited = on12.dxwrapper_ini(True).decode('ascii')
        self.assertEqual(limited, ini.replace('LimitPerFrameFPS=60', 'LimitPerFrameFPS=120'))

    def test_settings(self):
        self.assertEqual(on12.validate_settings(None), {**on12.SETTINGS, 'remaster': 'full'})
        with self.assertRaises(ValueError):
            on12.validate_settings({'frame_generation': 'always', 'upscale': 'quality'})
        # Saved settings of older launchers have no FSR version; auto is stored the same way.
        old = {'frame_generation': 'on', 'upscale': 'native', 'remaster': 'off'}
        self.assertEqual(on12.validate_settings(old), old)
        self.assertEqual(on12.validate_settings({**old, 'upscaler': 'auto'}), old)
        for name in on12.UPSCALERS[1:]:
            self.assertEqual(on12.validate_settings({**old, 'upscaler': name})['upscaler'], name)
        for bad in ({**old, 'upscaler': 'dlss'}, {**old, 'upscaler': None}, {**old, 'other': 1}):
            with self.assertRaises(ValueError):
                on12.validate_settings(bad)

    def test_running_version(self):
        self.assertEqual(on12.running_version('4.1.2'), ('fsr41', {}))
        self.assertEqual(on12.running_version('2.3.4 (4.1 not offered, 3.1 failed 3)'), ('fsr23', {'fsr41': 0, 'fsr31': 3}))
        self.assertEqual(on12.running_version('DLSS NGX 310.9.16'), ('dlss', {}))
        self.assertEqual(on12.running_version('3.1.6 (DLSS not offered, 4.1 not offered)'), ('fsr31', {'dlss': 0, 'fsr41': 0}))
        self.assertEqual(on12.running_version('3.1.6 (DLSS failed 1)'), ('fsr31', {'dlss': 1}))
        for text in (None, '', 'DLSS SR SDK 310', '3.1.6 fallback'):
            self.assertEqual(on12.running_version(text), (None, {}))


class VersionReportTests(unittest.TestCase):
    """What the player's history and the support package say about the running versions."""
    def report(self, settings, provider, backend=None, presentation=None, upscalers=on12.UPSCALERS, polls=2, dlss=False):
        from unittest import mock
        with tempfile.TemporaryDirectory() as folder:
            root, notes = Path(folder), []
            session = on12.Session(root, root / 'game.exe', {'_upscalers': upscalers, '_dlss': dlss}, settings, (1920, 1080), (None, None), notes.append)
            run = session.directory / 'worker-0001'
            run.mkdir(parents=True)
            session.sequence, session.worker = 1, mock.Mock(poll=lambda: None)
            for name, value in (('worker-backend', backend), ('worker-presentation-1', presentation)):
                if value is not None:
                    (run / f'{name}.private.json').write_text(json.dumps(value), encoding='utf-8')
            for _ in range(polls):
                session._report({'reconstruction_ready': provider is not None, 'reconstruction_provider': provider or ''})
            kept = root / on12.CACHE / on12.LAST_START
            return notes, json.loads(kept.read_text()) if kept.is_file() else None, session._mode()

    def test_reasons_are_told_once(self):
        notes, kept, mode = self.report(None, '3.1.6 (4.1 not offered)', {'result': 0, 'selected': '3.1.6'}, {'result': 0, 'provider': '3.1.6 3.1.6 sleep'})
        self.assertEqual(notes, ['on12_uses_fsr31', 'on12_missing_fsr41', 'on12_frame_generation_31'])
        self.assertEqual((kept['provider'], kept['backend']['selected'], mode), ('3.1.6 (4.1 not offered)', '3.1.6', 'auto'))
        notes, _, mode = self.report({**on12.SETTINGS, 'upscaler': 'fsr23'}, '4.1.2 (2.3 failed 3)', {'result': 0})
        self.assertEqual((notes, mode), (['on12_uses_fsr41', 'on12_refused_fsr23'], 'fsr23'))

    def test_nothing_starts(self):
        notes, kept, _ = self.report(None, None, {'result': -2005270524, 'skipped': '4.1 not offered'}, {'result': -1, 'provider': ''})
        self.assertEqual(notes, ['on12_uses_none', 'on12_frame_generation_none'])
        self.assertIsNone(kept['provider'])

    def test_older_payload_takes_auto(self):
        notes, _, mode = self.report({**on12.SETTINGS, 'upscaler': 'fsr23'}, '4.1.2', upscalers=('auto', 'fsr41', 'fsr31'))
        self.assertEqual((notes, mode), (['on12_uses_fsr41', 'on12_missing_fsr23'], 'auto'))

    def test_dlss(self):
        nvidia, amd = ({'result': 0, 'device': {'vendor_id': vendor}} for vendor in (0x10de, 0x1002))
        self.assertEqual(self.report(None, 'DLSS NGX 310.9.16', nvidia, dlss=True)[::2], (['on12_uses_dlss'], 'dlss'))
        self.assertEqual(self.report(None, '3.1.6 (DLSS not offered)', nvidia, dlss=True)[0], ['on12_uses_fsr31', 'on12_missing_dlss'])
        self.assertEqual(self.report(None, '3.1.6 (DLSS failed 1)', nvidia, dlss=True)[0], ['on12_uses_fsr31', 'on12_refused_dlss'])
        self.assertEqual(self.report(None, '4.1.2 (DLSS not offered)', amd, dlss=True)[0], ['on12_uses_fsr41'])
        # DLSS frame generation on RTX 40 and newer, AMD's on the other RTX cards.
        for provider, code in (('DLSS-FG 310.9.16 3.1.7 sdk', 'dlss'), ('3.1.6 3.1.7 sdk (4.0 not offered) (DLSS-FG not offered)', '31')):
            self.assertEqual(self.report(None, 'DLSS NGX 310.9.16', nvidia, {'result': 0, 'provider': provider}, dlss=True)[0],
                             ['on12_uses_dlss', 'on12_frame_generation_' + code])
        # A named FSR version stays FSR on every card.
        self.assertEqual(self.report({**on12.SETTINGS, 'upscaler': 'fsr31'}, '3.1.6', nvidia, dlss=True)[::2], (['on12_uses_fsr31'], 'fsr31'))

    def test_dlss_payload(self):
        from unittest import mock
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            def make(names, **extra):
                for name in names:
                    (root / name).parent.mkdir(parents=True, exist_ok=True)
                    (root / name).write_bytes(name.encode())
                (root / on12.MANIFEST).write_text(json.dumps(dict(format=on12.FORMAT, files={n: on12.digest(root / n) for n in names}, **extra)))
                pins = {'STUB_SHA256': on12.digest(root / on12.STUB), 'WRAPPER_SHA256': on12.digest(root / on12.WRAPPER)}
                with mock.patch.multiple(on12, **pins):
                    return on12.payload(None, directory=root, qualified={on12.digest(root / on12.MANIFEST)})
            plain = (*on12.BINARIES, *on12.LICENSES)
            self.assertEqual(make(plain, upscaler_choice=True)['_dlss'], False)
            self.assertEqual(make((*plain, *on12.DLSS), upscaler_choice=True, dlss=True)['_dlss'], True)
            for names, extra in (((*plain, *on12.DLSS), dict(upscaler_choice=True)), (plain, dict(upscaler_choice=True, dlss=True)),
                                 ((*plain, *on12.DLSS), dict(dlss=True)), ((*plain, *on12.DLSS), dict(upscaler_choice=True, dlss=False))):
                with self.assertRaisesRegex(ValueError, 'on12_payload_invalid'):
                    make(names, **extra)

    def test_every_code_has_a_text(self):
        for language in ('en', 'de'):
            strings = json.loads((REPOSITORY / f'tools/desktop/Strings.{language}.json').read_text(encoding='utf-8'))
            for name in ('fsr41', 'fsr31', 'fsr23'):
                self.assertTrue({f'on12_{what}_{name}' for what in ('uses', 'missing', 'refused')} <= set(strings))
            self.assertTrue({'on12_uses_dlss', 'on12_missing_dlss', 'on12_refused_dlss'} <= set(strings))
            self.assertTrue({'on12_uses_none', *('on12_frame_generation_' + n for n in ('dlss', 'ml', '31', 'none'))} <= set(strings))


class WindowSizeTests(unittest.TestCase):
    """A new window size gets a worker of its own; the game never loses the upscaler until the next start."""
    STATE = {'scene_width': 1056, 'scene_height': 594, 'output_width': 1600, 'output_height': 900,
             'reconstruction_device_generation': 2, 'reconstruction_sequence': 1}

    def test_extent(self):
        self.assertEqual(on12.scene_extent(self.STATE), ((1056, 594), (1600, 900)))
        self.assertEqual(on12.scene_extent({**self.STATE, 'scene_width': 1366, 'scene_height': 768, 'output_width': 1366, 'output_height': 768}),
                         ((1366, 768), (1366, 768)))
        for bad in ({'scene_width': 0}, {'scene_width': None}, {'scene_width': True}, {'scene_width': 1057}, {'output_width': 1000},
                    {'scene_width': 2560, 'scene_height': 1440, 'output_width': 5120, 'output_height': 2880}):
            self.assertIsNone(on12.scene_extent({**self.STATE, **bad}), bad)

    def test_worker_follows_the_last_size(self):
        from unittest import mock
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            session = on12.Session(root, root / 'game.exe', {}, None, (1920, 1080), (None, None))
            session.attempted.add(1)
            begin = lambda generation: session._start(mock.Mock(_handle=1), {**self.STATE, 'reconstruction_device_generation': generation})
            # A window that is being pulled: no process is started before the size rests.
            with mock.patch.object(on12, '_kernel', side_effect=OSError('started')), mock.patch.object(on12.time, 'monotonic') as clock:
                for clock.return_value, generation in ((10.0, 2), (10.2, 3), (10.4, 4), (10.6, 4)):
                    begin(generation)
                self.assertEqual((session.attempted, session.output), ({1}, (1920, 1080)))
                clock.return_value = 10.8
                with self.assertRaisesRegex(OSError, 'started'):
                    begin(4)
                self.assertEqual((session.attempted, session.render, session.output), ({1, 4}, (1056, 594), (1600, 900)))
                begin(4)  # one worker for each device generation


class RemasterTests(unittest.TestCase):
    """The host folder of one start: today's files without the remaster, its switches with it."""
    OLD = {'frame_generation': 'auto', 'upscale': 'quality', 'remaster': 'off'}
    PROGRAMS = {'materials.bin': 'on12-materials', 'water.bin': 'on12-water-programs', 'foliage.bin': 'on12-foliage-programs',
                'roads.bin': 'on12-roads-programs', 'farground.bin': 'on12-farground-programs',
                'effects.bin': 'on12-effects-programs', 'units.bin': 'on12-units-programs', 'cloth.bin': 'on12-cloth-programs'}
    PICTURES = {'rock.bin': 'on12-material-rock', 'grass.bin': 'on12-material-grass', 'soil.bin': 'on12-material-soil',
                'water-detail.bin': 'on12-water-detail', 'roads-detail.bin': 'on12-roads-detail',
                'farground-land.bin': 'on12-farground-land', 'classes.bin': 'on12-material-classes', 'surfaces.bin': 'on12-material-surfaces'}

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        self.notes = []
        (self.root / 'Base/BBA').mkdir(parents=True)
        (self.root / 'Base/BBA/Gfx.bba').write_bytes(b'fixture')
        self.cache, payload = self.root / on12.CACHE, self.root / 'payload'
        self.cache.mkdir(parents=True)
        payload.mkdir()
        for name in ('motion', 'reactive', *self.PROGRAMS):
            (self.cache / name).write_bytes(name.encode())
        for name in self.PICTURES:
            (payload / name).write_bytes(name.encode())
        table = {name: dict(target=target + '.private.bin', own=name in self.PICTURES, sources=[])
                 for name, target in {**self.PROGRAMS, **self.PICTURES}.items()}
        (payload / 'remaster.json').write_text(json.dumps(table))
        self.files = {'_pins': {}, '_limiter': True, on12.REMASTER_TABLE: payload / 'remaster.json',
                      **{on12.REMASTER_OWN + name: payload / name for name in self.PICTURES}}
        self.built(self.PROGRAMS)

    def built(self, names):
        keys = on12._remaster(self.root, self.files)[3]
        state = {name: dict(key=keys[name], **(dict(sha256=on12.digest(self.cache / name)) if name in names else dict(failed='another shape', final=True)))
                 for name in self.PROGRAMS}
        (self.cache / on12.REMASTER_STATE).write_text(json.dumps(state))

    def start(self, settings, files=None, **options):
        session = on12.Session(self.root, self.root / 'game.exe', self.files if files is None else files, settings, (1920, 1080),
                               (self.cache / 'motion', self.cache / 'reactive'), self.notes.append, **options)
        session.prepare()
        return session, {p.name: p.read_bytes() for p in session.directory.iterdir()}

    def today(self, remaster=False):
        """Written out here on purpose: what the launcher writes without the remaster, and with its data for the lab."""
        value = lambda n: struct.pack('<4I', 16, 1, 1, n)
        return {'on12-reactive-grade.private.command': value(0x80008040), 'on12-camera-motion.private.command': value(2519),
                'on12-frame-generation.private.command': struct.pack('<12I', 48, 5, 1, 2, 1, 1, 0, 2, 1, 1, 60, 100),
                'on12-motion-native-assets.private.bin': b'motion', 'on12-reactive-sources.private.bin': b'reactive',
                **({target + '.private.bin': name.encode() for name, target in {**self.PROGRAMS, **self.PICTURES}.items()} if remaster else {})}

    def test_off_writes_exactly_the_same_files(self):
        for settings in (self.OLD, {**self.OLD, 'ultrawide': False}):
            session, written = self.start(settings)
            self.assertEqual(written, self.today())
            session._machines({'fg_state': 2, 'limiter_generate': True})
            self.assertEqual({p.name: p.read_bytes() for p in session.directory.iterdir()}, self.today())
        self.assertEqual(self.notes, [])
        self.assertFalse((self.cache / on12.LAST_START).exists())

    def switches(self, settings, files=None):
        written = self.start(settings, files)[1]
        return {name[5:-16]: struct.unpack(f'<{len(raw) // 4}I', raw) for name, raw in written.items()
                if name.endswith('.command') and raw != self.today().get(name)}

    def test_data_is_built_and_copied_for_a_level_only(self):
        from unittest.mock import patch
        off, fill = self.OLD, {**self.OLD, 'ultrawide': True}
        self.assertEqual([on12.wants_remaster(s) for s in (None, off, fill, {**off, 'remaster': 'subtle'}, {**off, 'remaster': 'full'})],
                         [True, False, False, True, True])
        with patch.object(on12, '_motion_ready', return_value=True), patch.object(on12, 'make_data') as make:
            on12.scene_inputs(self.root, self.files)
            make.assert_not_called()
            on12.scene_inputs(self.root, self.files, remaster_data=True)
            self.assertTrue(make.call_args.kwargs['remaster'])
        data = {target + '.private.bin' for target in (*self.PROGRAMS.values(), *self.PICTURES.values())}
        self.assertFalse(data & set(self.start(fill)[1]))
        self.assertTrue(data <= set(self.start({**off, 'remaster': 'full'})[1]))
        # The lab asks for the data although the start is Off.
        self.assertEqual(self.start(off, remaster_data=True)[1], self.today(remaster=True))

    def test_levels(self):
        rest = {'ui': (16, 1, 1, 1)}
        self.assertEqual(self.switches({**self.OLD, 'remaster': 'full'}), {**rest, 'water': (16, 1, 1, 6), 'foliage': (16, 1, 1, 2), 'roads': (16, 1, 1, 1), 'farground': (16, 1, 1, 2), 'effects': (16, 1, 1, 2), 'units': (16, 1, 1, 2), 'cloth': (16, 1, 1, 7), 'geometry': (16, 1, 1, 2), 'cards': (16, 1, 1, 1), 'material': (16, 1, 1, 63), 'remaster': (24, 1, 1, 32248, 0, 0), 'camera-motion': (16, 1, 1, 4055)})
        self.assertEqual(self.switches({**self.OLD, 'remaster': 'subtle'}), {**rest, 'water': (16, 1, 1, 5), 'foliage': (16, 1, 1, 3), 'roads': (16, 1, 1, 2), 'farground': (16, 1, 1, 1), 'effects': (16, 1, 1, 1), 'units': (16, 1, 1, 1), 'cloth': (16, 1, 1, 15), 'geometry': (16, 1, 1, 1), 'cards': (16, 1, 1, 0), 'material': (16, 1, 1, 7), 'remaster': (24, 1, 1, 511, 0, 1)})
        self.assertEqual(self.switches({**self.OLD, 'ultrawide': True}), {'ui': (16, 1, 1, 1)})
        self.assertEqual(self.notes, [])

    def test_smooth_lod_needs_level_and_adapter(self):
        def begin(settings, knows, files=None):
            session = on12.Session(self.root, self.root / 'game.exe', self.files if files is None else files, settings, (1920, 1080),
                                   (self.cache / 'motion', self.cache / 'reactive'), self.notes.append)
            session.smooth_lod = knows
            session.prepare()
            commands = {p.name: struct.unpack('<4I', p.read_bytes()) for p in session.directory.iterdir()
                        if p.name in ('on12-dissolve.private.command', 'on12-shadow.private.command')}
            return session.adapter_environment(), commands
        full = {**self.OLD, 'remaster': 'full'}
        for level in on12.REMASTER:  # a new level must not pop either
            self.assertEqual(begin({**self.OLD, 'remaster': level}, True), (
                {'S7_LOD_DISSOLVE': '1', 'S7_KEEP_PROPS': '1', 'S7_SHADOW_CASTERS': '1', 'S7_FINE_GROUND': '1', 'S7_ROCK_SHADING': '1'},
                {'on12-dissolve.private.command': (16, 1, 1, 1), 'on12-shadow.private.command': (16, 1, 1, 1)}))
        for settings, knows, files in ((full, False, None), (self.OLD, True, None), ({**self.OLD, 'remaster': 'subtle'}, False, None),
                                       (full, True, {'_pins': {}, '_limiter': True})):
            self.assertEqual(begin(settings, knows, files), ({}, {}))

    def test_payload_without_the_remaster(self):
        old = {'_pins': {}, '_limiter': True}
        for extra in ({'remaster': 'full'}, {'ultrawide': True}):
            session, written = self.start({**self.OLD, **extra}, old)
            self.assertEqual(written, self.today())
            self.assertIsNone(session.level)

    def test_part_that_could_not_be_built(self):
        self.built(('materials.bin', 'foliage.bin', 'roads.bin', 'farground.bin', 'effects.bin', 'units.bin', 'cloth.bin'))
        self.assertNotIn('water', self.switches({**self.OLD, 'remaster': 'full'}))
        self.assertEqual(self.notes, ['on12_remaster_incomplete'])
        self.assertEqual(json.loads((self.cache / on12.LAST_START).read_text())['remaster'],
                         {'level': 'full', 'missing': {'water.bin': 'another shape'}})
        self.start(self.OLD)
        self.assertEqual(len(self.notes), 1)  # nothing to say without the remaster

    def test_part_that_cannot_be_copied_is_left_out(self):
        # A full disk while the game starts: On12 starts without the part, and nothing half written stays.
        from unittest.mock import patch
        real = on12.shutil.copyfile

        def copy(source, target):
            if Path(target).name == 'on12-material-rock.private.bin':
                Path(target).write_bytes(b'half')
                raise OSError(28, 'No space left on device')
            return real(source, target)
        with patch.object(on12.shutil, 'copyfile', copy):
            _, written = self.start({**self.OLD, 'remaster': 'full'})
        self.assertNotIn('on12-material-rock.private.bin', written)
        self.assertNotIn('on12-material.private.command', written)
        self.assertIn('on12-water.private.command', written)
        self.assertEqual(self.notes, ['on12_remaster_incomplete'])
        self.assertEqual(json.loads((self.cache / on12.LAST_START).read_text())['remaster']['missing'],
                         {'on12-material-rock.private.bin': 'not copied: OSError'})

    def test_file_in_use_does_not_end_the_supervision(self):
        # A virus scanner holds a file for a moment. Giving up would leave the game without FSR after the next Reset.
        from unittest.mock import patch
        real, locked = on12.os.replace, {on12.LAST_START}

        def replace(source, target):
            if Path(target).name in locked:
                raise PermissionError(13, 'in use')
            return real(source, target)
        with patch.object(on12.os, 'replace', side_effect=replace):
            session, _ = self.start({**self.OLD, 'remaster': 'full'})
            names = ('automatic_supported', 'reactive_supported', 'taa_supported', 'continuous_taa_supported',
                     'initialized', 'scene_only', 'scene_extent_ready', 'limiter_generate')
            session.report.write_text(json.dumps({'format': 's7-on12-spatial-live-v1', 'stopped': False, 'failure': 0, 'composite_draw_calls': 1,
                                                  'projection_jitter_hr': 0, 'reconstruction_ready': True, 'fg_state': 2, **dict.fromkeys(names, True)}))
            camera, motion = (session.directory / f'on12-{name}.private.command' for name in ('camera-motion', 'auto-motion'))
            locked |= {camera.name, motion.name}
            nothing, live = {'composite_draw_calls': 0, 'ui_draw_calls': 0}, json.loads(session.report.read_text())
            session.report.write_text(json.dumps({**live, **nothing}))
            locked.discard(motion.name)
            session.observe(None)
            self.assertEqual((session.failed, session.armed, motion.exists()), (False, False, False))  # nothing drawn yet
            locked.add(motion.name)
            session.report.write_text(json.dumps({**live, **nothing, 'ui_draw_calls': 1}))  # the menu is enough
            session.observe(None)
            self.assertEqual((session.failed, session.armed, motion.exists()), (False, False, False))
            locked.discard(motion.name)
            session.observe(None)
            self.assertEqual((session.failed, session.armed, session.camera), (False, True, (1, on12.CAMERA_MODE | 1536)))
            locked.clear()
            session.observe(None)
        self.assertEqual(struct.unpack('<4I', camera.read_bytes())[2:], (2, on12.MACHINE_MODE | 1536))
        self.assertFalse([p for p in (*session.directory.iterdir(), *self.cache.iterdir()) if p.suffix == '.tmp'])

    def test_machine_motion_follows_frame_generation(self):
        for level, still, running in (('subtle', 2519, 6615), ('full', 4055, 8151)):  # full: leaves have motion of their own too
            session, _ = self.start({**self.OLD, 'remaster': level})
            mode = lambda: struct.unpack('<4I', (session.directory / 'on12-camera-motion.private.command').read_bytes())[2:]
            self.assertEqual(mode(), (1, still))
            for state, expected in (({'fg_state': 1, 'limiter_generate': True}, (1, still)), ({'fg_state': 2, 'limiter_generate': False}, (1, still)),
                                    ({'fg_state': 2, 'limiter_generate': True}, (2, running)), ({'fg_state': 2, 'limiter_generate': True}, (2, running)),
                                    ({'fg_state': 0, 'limiter_generate': True}, (3, still))):
                session._machines(state)
                self.assertEqual(mode(), expected)

    def test_saved_settings(self):
        self.assertEqual(on12.validate_settings({**self.OLD, 'ultrawide': False}), self.OLD)
        # Settings from before there were levels, or none at all: the whole Remaster.
        before = {key: value for key, value in self.OLD.items() if key != 'remaster'}
        for value in (None, before):
            self.assertEqual(on12.validate_settings(value), {**self.OLD, 'remaster': 'full'})
        self.assertEqual(self.switches(before), self.switches({**self.OLD, 'remaster': 'full'}))

    def test_play_numbers_for_the_support_package(self):
        from unittest.mock import patch
        session, _ = self.start({**self.OLD, 'remaster': 'full'})
        clock, frames = [100.0], 0
        with patch.object(on12.time, 'monotonic', side_effect=lambda: clock[0]):
            session.play['written'] = 100.0
            session._play({'presents': 5})  # a host without the counter
            for second in range(63):
                clock[0] += 1
                frames += 60 if second < 50 else 30 if second < 60 else 0  # the last seconds: a menu
                session._play({'automatic_ordered_frames': frames, 'failure': 0, 'secret_path': 'C:/x', 'temporal_rejects': {'camera': 3}})
        play = json.loads((self.cache / on12.LAST_START).read_text('utf-8'))['play']
        self.assertEqual((play['real_fps'], play['seconds_below_40']), ({'slowest_5_percent': 30, 'median': 60}, 10))
        self.assertEqual(play['last'], {'failure': 0, 'automatic_ordered_frames': frames, 'rejects': {'camera': 3}})
        session.reason = 'ValueError: x'
        session.close()
        kept = json.loads((self.cache / on12.LAST_START).read_text('utf-8'))
        self.assertEqual((kept['play']['stopped'], kept['remaster']['level']), ('ValueError: x', 'full'))
        for good in ({'remaster': 'subtle'}, {'remaster': 'full', 'ultrawide': True}, {'ultrawide': True}):
            self.assertEqual(on12.validate_settings({**self.OLD, **good}), {**self.OLD, **good})
        for bad in ({'remaster': 'max'}, {'remaster': None}, {'ultrawide': 1}, {'ultrawide': 'on'}):
            with self.assertRaises(ValueError):
                on12.validate_settings({**self.OLD, **bad})

    def test_every_text_exists(self):
        for language in ('en', 'de'):
            strings = json.loads((REPOSITORY / f'tools/desktop/Strings.{language}.json').read_text(encoding='utf-8'))
            self.assertTrue({'phase_on12_data', 'on12_remaster_incomplete', 'on12Remaster', 'on12RemasterOff', 'on12RemasterSubtle',
                             'on12RemasterFull', 'on12RemasterInfo', 'on12Ultrawide'} <= set(strings))


class GoldScreenTests(unittest.TestCase):
    def test_sets_exact_size_and_keeps_other_entries(self):
        with tempfile.TemporaryDirectory() as folder:
            options = Path(folder) / 'Profiles/Options.ini'
            options.parent.mkdir()
            options.write_bytes(b'[Quality]\r\nFullScreen = 1\r\nScreenWidth = 1024\r\nShaderQuality = 2\r\n\r\n[Effects]\r\nSSAO = 1\r\n')
            on12.gold_screen_size(options, (1920, 1080))
            text = options.read_text()
            self.assertEqual(text.count('ScreenWidth'), 1)
            for line in ('ScreenWidth = 1920', 'ScreenHeight = 1080', 'FullScreen = 0', 'ShaderQuality = 2', 'SSAO = 1'):
                self.assertIn(line, text)
            self.assertLess(text.index('ScreenHeight'), text.index('[Effects]'))

    def test_creates_missing_file(self):
        with tempfile.TemporaryDirectory() as folder:
            options = Path(folder) / 'Profiles/Options.ini'
            on12.gold_screen_size(options, (2560, 1440))
            self.assertIn('ScreenWidth = 2560', options.read_text())


class GeneratorTests(unittest.TestCase):
    def test_generator_never_writes_bytecode_into_the_package(self):
        # __pycache__ under Payload/On12 would break the package integrity check.
        from unittest.mock import patch
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / 'Base/BBA').mkdir(parents=True)
            (root / 'Base/BBA/Gfx.bba').write_bytes(b'fixture')
            runtime = root / 'payload' / on12.RUNTIME
            runtime.parent.mkdir()
            seen = []
            def maker(command):
                seen.append(command)
                raise OSError('stop after the command')
            with patch.object(on12, '_Maker', maker), self.assertRaises(ValueError):
                on12.scene_inputs(root, {on12.RUNTIME: runtime}, python='python.exe')
            self.assertIn('-B', seen[0])
            self.assertIn('-I', seen[0])


class PayloadTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.directory = self.root / on12.DIRECTORY
        self.directory.mkdir(parents=True)
        files = {}
        for name in (*on12.BINARIES, *on12.LICENSES):
            path = self.directory / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(('authored fixture ' + name).encode())
            files[name] = hashlib.sha256(path.read_bytes()).hexdigest()
        files[on12.STUB], files[on12.WRAPPER] = on12.STUB_SHA256, on12.WRAPPER_SHA256
        self.files = files

    def write_manifest(self):
        raw = json.dumps(dict(format=on12.FORMAT, files=self.files)).encode()
        (self.directory / on12.MANIFEST).write_bytes(raw)
        return hashlib.sha256(raw).hexdigest()

    def test_unqualified_manifest_exposes_nothing(self):
        self.write_manifest()
        self.assertEqual(on12.available(self.root), (False, 'on12_unavailable'))

    def test_changed_file_is_refused(self):
        # The fixture stub cannot match the real dxwrapper pin, so the file check refuses it.
        pin = self.write_manifest()
        with self.assertRaises(ValueError):
            on12.payload(self.root, qualified={pin})

    def test_manifest_without_licenses_is_refused(self):
        for name in on12.LICENSES:
            del self.files[name]
        pin = self.write_manifest()
        with self.assertRaisesRegex(ValueError, 'on12_payload_invalid'):
            on12.payload(self.root, qualified={pin})


class RendererTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.bin = self.root / 'Base/Bin'
        self.bin.mkdir(parents=True)
        self.executable = self.bin / 'Settlers7R.exe'
        self.executable.write_bytes(b'fixture')

    def test_refuses_unknown_d3d9(self):
        (self.bin / 'd3d9.dll').write_bytes(b'not dxvk')
        with self.assertRaisesRegex(ValueError, 'renderer_payload_invalid'):
            on12.apply_renderer(self.root, self.executable, {})

    def fixture(self):
        """Authored stand-ins for DXVK, the dxwrapper stub/DLL and the runtime."""
        from unittest.mock import patch
        payload = self.root / 'payload'
        payload.mkdir()
        raw = {'dxvk': b'fixture dxvk', on12.STUB: b'fixture stub', on12.WRAPPER: b'fixture wrapper', on12.RUNTIME: b'fixture runtime'}
        pins = {name: hashlib.sha256(value).hexdigest() for name, value in raw.items()}
        files = {'_pins': {}}
        for name in (on12.STUB, on12.WRAPPER, on12.RUNTIME):
            (payload / name).write_bytes(raw[name])
            files[name] = payload / name
            files['_pins'][name] = pins[name]
        (self.bin / 'd3d9.dll').write_bytes(raw['dxvk'])
        for name, value in (('DXVK_SHA256', pins['dxvk']), ('STUB_SHA256', pins[on12.STUB]), ('WRAPPER_SHA256', pins[on12.WRAPPER])):
            patcher = patch.object(on12, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        import graphics_profile
        patcher = patch.object(graphics_profile, 'ensure_closed', lambda: None)
        patcher.start()
        self.addCleanup(patcher.stop)
        return files, raw

    def test_stage_and_recover_after_interrupted_start(self):
        files, raw = self.fixture()
        on12.apply_renderer(self.root, self.executable, files)
        self.assertEqual((self.bin / 'd3d9.dll').read_bytes(), raw[on12.STUB])
        for name in ('dxwrapper.dll', 'd3d9on12.dll', 'dxwrapper.ini'):
            self.assertTrue((self.bin / name).is_file())
        self.assertEqual((self.bin / 'dxwrapper.ini').read_bytes(), on12.dxwrapper_ini())
        (self.root / on12.SESSION).mkdir(parents=True)
        # The launcher crashed: a later start of any kind recovers without the payload.
        on12.recover_renderer(self.root, self.executable)
        self.assertEqual((self.bin / 'd3d9.dll').read_bytes(), raw['dxvk'])
        self.assertEqual(sorted(p.name for p in self.bin.iterdir()), ['Settlers7R.exe', 'd3d9.dll'])
        self.assertFalse((self.root / on12.JOURNAL).exists())
        self.assertFalse((self.root / on12.SESSION).exists())
        on12.recover_renderer(self.root, self.executable)  # no journal: nothing to do

    def test_own_limiter_configuration_is_staged_and_recovered(self):
        files, raw = self.fixture()
        files['_limiter'] = True
        on12.apply_renderer(self.root, self.executable, files)
        self.assertEqual((self.bin / 'dxwrapper.ini').read_bytes(), on12.dxwrapper_ini(True))
        on12.recover_renderer(self.root, self.executable)
        self.assertEqual((self.bin / 'd3d9.dll').read_bytes(), raw['dxvk'])
        self.assertFalse((self.bin / 'dxwrapper.ini').exists())

    def test_recovery_takes_the_dxvk_file_from_the_package_when_the_saved_one_is_damaged(self):
        for damage in ('missing', 'changed'):
            with self.subTest(damage=damage):
                case = RendererTests()
                case.setUp()
                try:
                    files, raw = case.fixture()
                    package = case.root / 'package'
                    (package / 'Payload/Graphics').mkdir(parents=True)
                    on12.apply_renderer(case.root, case.executable, files)
                    saved = case.root / on12.CACHE / 'dxvk-d3d9.dll'
                    saved.unlink() if damage == 'missing' else saved.write_bytes(b'damaged')
                    import graphics_profile
                    from unittest.mock import patch
                    with patch.object(graphics_profile, 'DXVK_SHA256', on12.DXVK_SHA256):
                        (package / 'Payload/Graphics/d3d9.dll').write_bytes(b'also damaged')
                        with self.assertRaisesRegex(ValueError, 'renderer_payload_invalid'):
                            on12.recover_renderer(case.root, case.executable, package=package)
                        (package / 'Payload/Graphics/d3d9.dll').write_bytes(raw['dxvk'])
                        on12.recover_renderer(case.root, case.executable, package=package)
                    self.assertEqual((case.bin / 'd3d9.dll').read_bytes(), raw['dxvk'])
                    self.assertFalse((case.root / on12.JOURNAL).exists())
                finally:
                    case.doCleanups()

    def test_recovery_keeps_foreign_files(self):
        files, raw = self.fixture()
        on12.apply_renderer(self.root, self.executable, files)
        (self.bin / 'dxwrapper.dll').write_bytes(b'someone else')
        with self.assertRaisesRegex(ValueError, 'renderer_payload_invalid'):
            on12.recover_renderer(self.root, self.executable, files)
        self.assertEqual((self.bin / 'dxwrapper.dll').read_bytes(), b'someone else')

    def test_staging_refuses_existing_wrapper(self):
        files, raw = self.fixture()
        (self.bin / 'dxwrapper.dll').write_bytes(b'left by another tool')
        with self.assertRaisesRegex(ValueError, 'renderer_payload_invalid'):
            on12.apply_renderer(self.root, self.executable, files)
        self.assertEqual((self.bin / 'd3d9.dll').read_bytes(), raw['dxvk'])


if __name__ == '__main__':
    unittest.main()
