"""Source and embedded-payload checks for the portable kit; no executable starts."""
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from . import on12_dlss_kit as kit


class Tests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=kit.recover.ROOT / 'work')
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.dependency = self.root / 'dependency'
        self.dependency.mkdir()
        for source in kit.PAYLOADS.values():
            path = self.dependency / source
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(('Non-executable fixture: ' + source).encode())
        self.metadata = dict(files={source: kit.digest(self.dependency / source) for source in kit.PAYLOADS.values()})
        dependency = patch.object(kit.dlss, 'verify_build', return_value=(self.dependency, self.metadata))
        dependency.start(); self.addCleanup(dependency.stop)
        self.build = self.root / 'build'

    def test_payloads_and_embedded_pins_are_source_bound_without_starting_the_sdk(self):
        self.assertEqual(kit.freeze(self.dependency, self.build),
                         dict(frozen=True, gpu_created=False, sdk_executed=False))
        _, value = kit.inputs(self.build)
        self.assertEqual((self.build / 'on12_dlss_kit_pins.h').read_bytes(), kit.header(value['files']))
        self.assertEqual((self.build / 'NVIDIA-DLSS-LICENSE.txt').read_bytes(),
                         (self.dependency / 'sdk/LICENSE.txt').read_bytes())
        (self.build / 'on12_dlss_gpu.exe').write_bytes(b'changed')
        with self.assertRaises(ValueError): kit.inputs(self.build)

    def test_rehashing_a_different_embedded_pin_header_cannot_launder_it(self):
        kit.freeze(self.dependency, self.build)
        header = self.build / 'on12_dlss_kit_pins.h'
        header.write_bytes(header.read_bytes() + b'\n// different compilation input\n')
        path = self.build / 'inputs.private.json'
        value = json.loads(path.read_text())
        value['files'][header.name] = kit.digest(header)
        path.write_text(json.dumps(value))
        with self.assertRaisesRegex(ValueError, 'embedded payload pins'): kit.inputs(self.build)

    def test_package_has_no_absolute_source_paths_and_rejects_other_roots_or_overwrite(self):
        kit.freeze(self.dependency, self.build)
        (self.build / 'Test-DLSS.exe').write_bytes(b'fixture, never run')
        _, value = kit.inputs(self.build)
        value['files']['Test-DLSS.exe'] = kit.digest(self.build / 'Test-DLSS.exe')
        temporary = tempfile.TemporaryDirectory(dir=kit.recover.ROOT / 'outputs')
        self.addCleanup(temporary.cleanup)
        output = Path(temporary.name) / 'package'
        with patch.object(kit, 'verify_build', return_value=(self.build, value)):
            with self.assertRaises(ValueError): kit.package(self.build, self.root / 'wrong-root')
            result = kit.package(self.build, output)
            self.assertFalse(result['gpu_created']); self.assertFalse(result['sdk_executed'])
            manifest = (output / 'test-package.json').read_text()
            self.assertNotIn(str(self.root), manifest)
            self.assertTrue(json.loads(manifest)['inference_required'])
            with self.assertRaises(ValueError): kit.package(self.build, output)


if __name__ == '__main__':
    unittest.main()
