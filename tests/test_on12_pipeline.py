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
        from tools.graphics_lab import on12_reconstruction
        import os
        source = dict(pid=4242, creation=123456789, parent=os.getpid())
        peer = dict(pid=4343, creation=123456999, parent=os.getpid())
        nonce = '0123456789abcdef0123456789abcdef'
        expected = on12_reconstruction.configuration(source, peer, (0x104, 0x108), nonce, (1280, 720), (1920, 1080),
                                                     encoding=3, units_to_meters=.01, mode='fsr41', sequence=7,
                                                     device_generation=3)
        self.assertEqual(on12.connection_command(source, peer, (0x104, 0x108), nonce, (1280, 720), (1920, 1080), 7, 3),
                         expected)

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
        self.assertEqual(on12.validate_settings(None), on12.SETTINGS)
        with self.assertRaises(ValueError):
            on12.validate_settings({'frame_generation': 'always', 'upscale': 'quality'})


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
            def run(command, **_):
                seen.append(command)
                raise OSError('stop after the command')
            with patch.object(on12.subprocess, 'run', run), self.assertRaises(OSError):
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
