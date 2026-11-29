"""Admission checks for GPU preparation/composition; no GPU or SDK executes."""
import json
from pathlib import Path
import shutil
import tempfile
import unittest
from unittest.mock import patch

from . import on12_reconstruction_resolve as resolve


class Tests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=resolve.ROOT / 'work'); self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name); self.build = self.root / 'build'; self.build.mkdir(); self.dependency = self.root / 'depth'; self.dependency.mkdir()
        for name in resolve.SOURCES: shutil.copyfile(resolve.ROOT / 'native' / name, self.build / name)
        for name in resolve.ARTIFACTS: (self.build / name).write_bytes(b'fixture-never-executed')
        (self.build / 'cpu-result.private.json').write_text(json.dumps(dict(passed=True, cpu_only=True, gpu_created=False, shaders_prepared=5)))
        (self.dependency / resolve.depth.MANIFEST).write_text('reference fixture')
        self.dep_files = {name: resolve.digest(self.build / name) for name in ('depth-vs.bin', 'depth-ps.bin')}
        dependency = patch.object(resolve.depth, 'verify_build', return_value=(self.dependency, {'files': self.dep_files})); dependency.start(); self.addCleanup(dependency.stop)
        self.manifest = dict(format='s7-on12-reconstruction-resolve-build-v1', architecture='x64', cpu_only=True, build_sha256=resolve.digest(resolve.BUILDER),
                             depth_build=self.dependency.relative_to(resolve.ROOT).as_posix(), depth_manifest_sha256=resolve.digest(self.dependency / resolve.depth.MANIFEST),
                             files={name: resolve.digest(self.build / name) for name in (*resolve.SOURCES, *resolve.ARTIFACTS)})
        self.save()

    def save(self): (self.build / resolve.MANIFEST).write_text(json.dumps(self.manifest))

    def test_frozen_source_and_shader_edits_rejected(self):
        resolve.verify_build(self.build)
        for name in ('on12_reconstruction_resolve.cpp', 'compose-ps.bin', 'prepare-ps.bin'):
            path = self.build / name; before = path.read_bytes(); path.write_bytes(before + b'changed')
            with self.assertRaises(ValueError): resolve.verify_build(self.build)
            path.write_bytes(before)

    def test_reference_shader_cannot_silently_change(self):
        self.dep_files['depth-ps.bin'] = '0' * 64
        with self.assertRaises(ValueError): resolve.verify_build(self.build)

    def test_cpu_only_and_shader_count_are_required(self):
        path = self.build / 'cpu-result.private.json'; path.write_text(json.dumps(dict(passed=True, cpu_only=True, gpu_created=True, shaders_prepared=5)))
        self.manifest['files'][path.name] = resolve.digest(path); self.save()
        with self.assertRaises(ValueError): resolve.verify_build(self.build)

    def test_existing_output_never_executes_gpu_program(self):
        with patch.object(resolve.subprocess, 'run') as run:
            with self.assertRaises(ValueError): resolve.gpu(self.build, self.build)
            run.assert_not_called()


if __name__ == '__main__': unittest.main()
