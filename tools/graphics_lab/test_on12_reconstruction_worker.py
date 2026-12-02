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
        self.dlss=self.root/'dlss';self.dlss.mkdir();self.fg=self.root/'fg';self.fg.mkdir()
        for name in worker.SOURCES: shutil.copyfile(worker.ROOT / 'native' / name, self.build / name)
        names = (*worker.SHADERS, *worker.RUNTIME, worker.program('worker'), 'on12_reconstruction_worker_fixture.exe', 'cpu-result.private.json')
        for name in names: (self.build / name).write_bytes(b'fixture-never-executed')
        (self.resolve / worker.resolve.MANIFEST).write_text('resolve dependency'); (self.fsr / worker.fsr.MANIFEST).write_text('official SDK dependency')
        (self.dlss/worker.dlss.MANIFEST).write_text('official NVIDIA dependency');(self.fg/worker.reconstruction_sdk.FG_MANIFEST).write_text('official frame generation dependency')
        rm = {'files': {name: worker.digest(self.build / name) for name in worker.SHADERS}}
        sm = {'files': {('sdk/Kits/FidelityFX/docs/license.md' if name.endswith('.txt') else 'sdk/Kits/FidelityFX/signedbin/' + name): worker.digest(self.build / name) for name in worker.RUNTIME[:3]}}
        nm={'files':{('sdk/LICENSE.txt' if name.endswith('.txt') else 'sdk/lib/Windows_x86_64/rel/nvngx_dlss.dll'):worker.digest(self.build/name) for name in worker.RUNTIME[3:]}}
        for module, result in ((worker.resolve, (self.resolve, rm)), (worker.fsr, (self.fsr, sm)),(worker.dlss,(self.dlss,nm))):
            dependency = patch.object(module, 'verify_build', return_value=result); dependency.start(); self.addCleanup(dependency.stop)
        fg_runtime = 'amd_fidelityfx_framegeneration_dx12.dll'
        fm = {'files': {'Kits/FidelityFX/signedbin/' + fg_runtime: dict(sha256=worker.digest(self.build / fg_runtime))}}
        dependency = patch.object(worker.reconstruction_sdk, 'verify_amd_fg', return_value=(self.fg, fm)); dependency.start(); self.addCleanup(dependency.stop)
        cpu = dict(passed=True, cpu_only=True, legacy_abi_unchanged=True, pointer_bytes=8, bind_bytes=160, frame_bytes=168, status_bytes=128)
        (self.build / 'cpu-result.private.json').write_text(json.dumps(cpu))
        self.manifest = dict(format='s7-on12-reconstruction-worker-build-v2', role='worker', architecture='x64', cpu_only=True, wire_bytes=[160, 168, 128],
                             build_sha256=worker.digest(worker.BUILDER), resolve_build=self.resolve.relative_to(worker.ROOT).as_posix(), resolve_manifest_sha256=worker.digest(self.resolve / worker.resolve.MANIFEST),
                             fsr_build=self.fsr.relative_to(worker.ROOT).as_posix(), fsr_manifest_sha256=worker.digest(self.fsr / worker.fsr.MANIFEST),
                             dlss_build=self.dlss.relative_to(worker.ROOT).as_posix(),dlss_manifest_sha256=worker.digest(self.dlss/worker.dlss.MANIFEST),
                             fg_sdk=self.fg.relative_to(worker.ROOT).as_posix(),fg_manifest_sha256=worker.digest(self.fg/worker.reconstruction_sdk.FG_MANIFEST),
                             files={name: worker.digest(self.build / name) for name in (*worker.SOURCES, *names)})
        self.save()

    def save(self): (self.build / worker.MANIFEST).write_text(json.dumps(self.manifest))

    def test_source_and_runtime_changes_rejected(self):
        worker.verify_build(self.build)
        for name in ('on12_reconstruction_worker.cpp', 'amd_fidelityfx_upscaler_dx12.dll','nvngx_dlss.dll', 'prepare-ps.bin'):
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
            with self.assertRaises(ValueError): worker.gpu(self.build, self.build, self.root / 'result', encoding='assumed-gamma')
            start.assert_not_called()

    def test_automatic_fallback_requires_failed_dlss_attempt(self):
        value=dict(selected='4.1.2',dlss_attempted=True,fallback_used=True,dlss_initialize_hr=-2005270524)
        worker.validate_provider(value,'auto')
        for key,bad in (('dlss_attempted',False),('fallback_used',False),('dlss_initialize_hr',0)):
            changed={**value,key:bad}
            with self.assertRaises(ValueError):worker.validate_provider(changed,'auto')
        with self.assertRaises(ValueError):worker.validate_provider(value,'dlss')

    def test_explicit_modes_cannot_be_silently_replaced(self):
        worker.validate_provider(dict(selected='DLSS NGX 310.9.16',dlss_attempted=True,fallback_used=False),'dlss')
        worker.validate_provider(dict(selected='3.1.6',dlss_attempted=False,fallback_used=False),'fsr31')
        with self.assertRaises(ValueError):worker.validate_provider(dict(selected='DLSS NGX',dlss_attempted=True,fallback_used=False),'fsr31')


if __name__ == '__main__': unittest.main()
