"""Interop admission rejects stale hosts, shaders and the wrong worker role."""
import json
from pathlib import Path
import shutil
import tempfile
import unittest
from unittest.mock import patch

from . import on12_reconstruction_interop as interop


class Tests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=interop.ROOT / 'work')
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.build = self.root / 'build'; self.build.mkdir()
        self.host = self.root / 'host'; self.host.mkdir()
        self.resolve = self.root / 'resolve'; self.resolve.mkdir()
        self.sources = sorted({*interop.on12_spatial.SOURCES, *interop.EXTRA})
        for name in self.sources:
            shutil.copyfile(interop.ROOT / 'native' / name, self.build / name)
        for name in (*interop.worker.SHADERS, interop.PROGRAM):
            (self.build / name).write_bytes(b'fixture-never-executed')
        (self.host / interop.on12_spatial.MANIFEST).write_text('host dependency')
        (self.resolve / interop.resolve.MANIFEST).write_text('SDK pass dependency')
        self.passes = dict(files={name: interop.digest(self.build / name) for name in interop.worker.SHADERS})
        for module, result in ((interop.on12_spatial, (self.host, {})), (interop.resolve, (self.resolve, self.passes))):
            dependency = patch.object(module, 'verify_build', return_value=result)
            dependency.start(); self.addCleanup(dependency.stop)
        self.manifest = dict(format='s7-on12-reconstruction-interop-build-v1', architecture='x86', cpu_only=True,
                             build_sha256=interop.digest(interop.BUILDER), sources=self.sources.copy(),
                             spatial_build=self.host.relative_to(interop.ROOT).as_posix(),
                             spatial_manifest_sha256=interop.digest(self.host / interop.on12_spatial.MANIFEST),
                             resolve_build=self.resolve.relative_to(interop.ROOT).as_posix(),
                             resolve_manifest_sha256=interop.digest(self.resolve / interop.resolve.MANIFEST),
                             files={name: interop.digest(self.build / name) for name in (*self.sources, *interop.worker.SHADERS, interop.PROGRAM)})
        self.save()

    def save(self):
        (self.build / interop.MANIFEST).write_text(json.dumps(self.manifest))

    def test_source_binary_and_shader_replacements_rejected(self):
        interop.verify_build(self.build)
        for name in ('on12_frame_context.cpp', 'on12_reconstruction_session.cpp', interop.PROGRAM, 'prepare-ps.bin'):
            path = self.build / name; original = path.read_bytes(); path.write_bytes(original + b'changed')
            with self.assertRaises(ValueError): interop.verify_build(self.build)
            path.write_bytes(original)

    def test_changed_dependency_manifest_rejected(self):
        for path in (self.host / interop.on12_spatial.MANIFEST, self.resolve / interop.resolve.MANIFEST):
            original = path.read_bytes(); path.write_bytes(original + b'changed')
            with self.assertRaises(ValueError): interop.verify_build(self.build)
            path.write_bytes(original)

    def test_wrong_architecture_and_ambiguous_source_set_rejected(self):
        for key, bad in (('architecture', 'x64'), ('cpu_only', False), ('sources', self.sources + [self.sources[0]]), ('sources', self.sources[:-1])):
            original = self.manifest[key]; self.manifest[key] = bad; self.save()
            with self.assertRaises(ValueError): interop.verify_build(self.build)
            self.manifest[key] = original
        self.save(); interop.verify_build(self.build)

    def test_rehashed_shader_must_still_match_resolve_dependency(self):
        path = self.build / 'compose-ps.bin'; path.write_bytes(b'rehashed replacement')
        self.manifest['files'][path.name] = interop.digest(path); self.save()
        with self.assertRaises(ValueError): interop.verify_build(self.build)

    def test_worker_role_and_unknown_provider_rejected_before_start(self):
        with patch.object(interop.worker, 'verify_build', return_value=(self.root, dict(role='producer'))), patch.object(interop.subprocess, 'Popen') as start:
            with self.assertRaises(ValueError): interop.gpu(self.build, self.root, self.root, self.root / 'result')
            with self.assertRaises(ValueError): interop.gpu(self.build, self.root, self.root, self.root / 'result', selection='unknown')
            start.assert_not_called()


if __name__ == '__main__': unittest.main()
