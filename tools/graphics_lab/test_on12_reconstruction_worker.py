"""Worker role/dependency admission; no child process, SDK or GPU starts."""
import json
from pathlib import Path
import shutil
import tempfile
import unittest
from unittest.mock import patch

from . import on12_reconstruction_worker as worker


class Tests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=worker.ROOT / 'work'); self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name); self.build = self.root / 'build'; self.build.mkdir(); self.resolve = self.root / 'resolve'; self.resolve.mkdir(); self.fsr = self.root / 'fsr'; self.fsr.mkdir()
        for name in worker.SOURCES: shutil.copyfile(worker.ROOT / 'native' / name, self.build / name)
        names = (*worker.SHADERS, *worker.RUNTIME, worker.program('worker'), 'on12_reconstruction_worker_fixture.exe', 'cpu-result.private.json')
        for name in names: (self.build / name).write_bytes(b'fixture-never-executed')
        (self.resolve / worker.resolve.MANIFEST).write_text('resolve dependency'); (self.fsr / worker.fsr.MANIFEST).write_text('official SDK dependency')
        rm = {'files': {name: worker.digest(self.build / name) for name in worker.SHADERS}}
        sm = {'files': {('sdk/Kits/FidelityFX/docs/license.md' if name.endswith('.txt') else 'sdk/Kits/FidelityFX/signedbin/' + name): worker.digest(self.build / name) for name in worker.RUNTIME}}
        for module, result in ((worker.resolve, (self.resolve, rm)), (worker.fsr, (self.fsr, sm))):
            dependency = patch.object(module, 'verify_build', return_value=result); dependency.start(); self.addCleanup(dependency.stop)
        cpu = dict(passed=True, cpu_only=True, legacy_abi_unchanged=True, pointer_bytes=8, bind_bytes=160, frame_bytes=168, status_bytes=128)
        (self.build / 'cpu-result.private.json').write_text(json.dumps(cpu))
        self.manifest = dict(format='s7-on12-reconstruction-worker-build-v1', role='worker', architecture='x64', cpu_only=True, wire_bytes=[160, 168, 128],
                             build_sha256=worker.digest(worker.BUILDER), resolve_build=self.resolve.relative_to(worker.ROOT).as_posix(), resolve_manifest_sha256=worker.digest(self.resolve / worker.resolve.MANIFEST),
                             fsr_build=self.fsr.relative_to(worker.ROOT).as_posix(), fsr_manifest_sha256=worker.digest(self.fsr / worker.fsr.MANIFEST),
                             files={name: worker.digest(self.build / name) for name in (*worker.SOURCES, *names)})
        self.save()

    def save(self): (self.build / worker.MANIFEST).write_text(json.dumps(self.manifest))

    def test_source_and_runtime_changes_rejected(self):
        worker.verify_build(self.build)
        for name in ('on12_reconstruction_worker.cpp', 'amd_fidelityfx_upscaler_dx12.dll', 'prepare-ps.bin'):
            path = self.build / name; before = path.read_bytes(); path.write_bytes(before + b'changed')
            with self.assertRaises(ValueError): worker.verify_build(self.build)
            path.write_bytes(before)

    def test_wrong_architecture_and_wire_layout_rejected(self):
        for key, bad in (('architecture', 'x86'), ('wire_bytes', [160, 144, 64]), ('cpu_only', False)):
            before = self.manifest[key]; self.manifest[key] = bad; self.save()
            with self.assertRaises(ValueError): worker.verify_build(self.build)
            self.manifest[key] = before
        self.save(); worker.verify_build(self.build)

    def test_dependency_replacement_rejected(self):
        (self.fsr / worker.fsr.MANIFEST).write_text('replaced SDK dependency')
        with self.assertRaises(ValueError): worker.verify_build(self.build)

    def test_worker_role_cannot_be_used_as_source_process(self):
        with patch.object(worker.subprocess, 'Popen') as start:
            with self.assertRaises(ValueError): worker.gpu(self.build, self.build, self.root / 'result')
            with self.assertRaises(ValueError): worker.gpu(self.build, self.build, self.root / 'result', disconnect=1)
            start.assert_not_called()


if __name__ == '__main__': unittest.main()
