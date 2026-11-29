"""Admission checks for the standalone conversion build; no GPU starts."""
import json
from pathlib import Path
import shutil
import tempfile
import unittest
from unittest.mock import patch

from . import on12_reconstruction_depth as depth


class Tests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=depth.ROOT / 'work'); self.addCleanup(temporary.cleanup)
        self.build = Path(temporary.name)
        for name in depth.SOURCES:
            shutil.copyfile(depth.ROOT / 'native' / name, self.build / name)
        for name in depth.ARTIFACTS:
            (self.build / name).write_bytes(b'fixture-never-executed')
        (self.build / 'cpu-result.private.json').write_text(json.dumps(dict(
            passed=True, cpu_only=True, gpu_device_created=False, device_depth_mapping=True)))
        self.manifest = dict(format='s7-on12-reconstruction-depth-build-v1', architecture='x64', cpu_only=True,
                             parameter_bytes=32, build_sha256=depth.digest(depth.BUILDER),
                             files={name: depth.digest(self.build / name) for name in (*depth.SOURCES, *depth.ARTIFACTS)})
        self.save()

    def save(self):
        (self.build / depth.MANIFEST).write_text(json.dumps(self.manifest))

    def test_frozen_source_and_binary_changes_are_rejected(self):
        depth.verify_build(self.build)
        for name in (depth.SOURCES[0], 'depth-ps.bin', 'on12_reconstruction_depth_gpu.exe'):
            path = self.build / name; before = path.read_bytes(); path.write_bytes(before + b'changed')
            with self.assertRaises(ValueError): depth.verify_build(self.build)
            path.write_bytes(before)
        depth.verify_build(self.build)

    def test_unknown_architecture_and_abi_rejected(self):
        for key, bad in (('architecture', 'arm64'), ('cpu_only', False), ('parameter_bytes', 16), ('build_sha256', '0' * 64)):
            before = self.manifest[key]; self.manifest[key] = bad; self.save()
            with self.assertRaises(ValueError): depth.verify_build(self.build)
            self.manifest[key] = before
        self.save(); depth.verify_build(self.build)

    def test_cpu_result_cannot_claim_a_gpu_run_or_failed_mapping(self):
        path = self.build / 'cpu-result.private.json'; before = json.loads(path.read_text())
        for key, bad in (('passed', False), ('gpu_device_created', True), ('device_depth_mapping', False)):
            result = dict(before); result[key] = bad; path.write_text(json.dumps(result))
            self.manifest['files'][path.name] = depth.digest(path); self.save()
            with self.assertRaises(ValueError): depth.verify_build(self.build)

    def test_existing_output_never_starts_a_gpu_process(self):
        with patch.object(depth.subprocess, 'run') as run:
            with self.assertRaises(ValueError): depth.gpu(self.build, self.build)
            run.assert_not_called()


if __name__ == '__main__':
    unittest.main()
