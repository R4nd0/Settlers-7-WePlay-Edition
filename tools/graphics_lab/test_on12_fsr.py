"""Source/runtime admission for FSR; no SDK is loaded and no GPU starts."""
import hashlib
import json
from pathlib import Path
import shutil
import tempfile
import unittest
from unittest.mock import patch
from types import SimpleNamespace

from . import on12_fsr as fsr


class Tests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=fsr.ROOT / 'work'); self.addCleanup(temporary.cleanup); self.build = Path(temporary.name)
        source = b'official-object-fixture'; blob = hashlib.sha1(b'blob '+str(len(source)).encode()+b'\0'+source).hexdigest()
        pins = patch.object(fsr.sdk, 'AMD_FILES', {'api/header.h': (blob, len(source))}); pins.start(); self.addCleanup(pins.stop)
        (self.build / 'sdk/api').mkdir(parents=True); (self.build / 'sdk/api/header.h').write_bytes(source)
        for name in fsr.SOURCES: shutil.copyfile(fsr.ROOT / 'native' / name, self.build / name)
        for name in fsr.ARTIFACTS: (self.build / name).write_bytes(b'fixture-not-executed')
        (self.build / 'cpu-result.private.json').write_text(json.dumps(dict(passed=True, cpu_only=True, sdk_loaded=False, gpu_created=False)))
        self.manifest = dict(format='s7-on12-fsr-build-v1', architecture='x64', cpu_only=True, sdk_commit=fsr.sdk.AMD_COMMIT,
                             build_sha256=fsr.digest(fsr.BUILDER), files={name: fsr.digest(self.build / name) for name in (*fsr.SOURCES, *fsr.ARTIFACTS, 'sdk/api/header.h')})
        self.save()

    def save(self): (self.build / fsr.MANIFEST).write_text(json.dumps(self.manifest))

    def test_source_and_binary_edits_rejected(self):
        fsr.verify_build(self.build)
        for name in ('on12_fsr_backend.cpp', 'on12_fsr_gpu.exe'):
            path = self.build / name; before = path.read_bytes(); path.write_bytes(before+b'changed')
            with self.assertRaises(ValueError): fsr.verify_build(self.build)
            path.write_bytes(before)

    def test_rehashed_dependency_still_must_match_official_object(self):
        path = self.build / 'sdk/api/header.h'; path.write_bytes(b'changed-object-fixture!')
        self.manifest['files']['sdk/api/header.h'] = fsr.digest(path); self.save()
        with self.assertRaises(ValueError): fsr.verify_build(self.build)

    def test_wrong_architecture_or_cpu_result_rejected(self):
        self.manifest['architecture'] = 'x86'; self.save()
        with self.assertRaises(ValueError): fsr.verify_build(self.build)
        self.manifest['architecture'] = 'x64'
        path = self.build / 'cpu-result.private.json'; path.write_text(json.dumps(dict(passed=True, cpu_only=True, sdk_loaded=True, gpu_created=False)))
        self.manifest['files'][path.name] = fsr.digest(path); self.save()
        with self.assertRaises(ValueError): fsr.verify_build(self.build)

    def test_invalid_runtime_request_never_starts_process(self):
        with patch.object(fsr.subprocess, 'run') as run:
            with self.assertRaises(ValueError): fsr.gpu(self.build, self.build)
            with self.assertRaises(ValueError): fsr.gpu(self.build, self.build, render_size=(640, 361))
            with self.assertRaises(ValueError): fsr.gpu(self.build, self.build, 'unknown')
            with self.assertRaises(ValueError): fsr.gpu(self.build, self.build, reactive_ab=1)
            for luid in (0, -1, True, 1 << 64, '42'):
                with self.assertRaises(ValueError): fsr.gpu(self.build, self.build, adapter_luid=luid)
            run.assert_not_called()

    def test_adapter_inventory_never_requests_device_or_sdk_creation(self):
        report = dict(format='s7-on12-adapters-v1', gpu_created=False, sdk_loaded=False,
                      adapters=[dict(luid=42, vendor_id=0x1002, device_id=0x13c0, software=False)])
        done = SimpleNamespace(returncode=0, stdout=json.dumps(report).encode(), stderr=b'')
        with patch.object(fsr.subprocess, 'run', return_value=done) as run:
            self.assertEqual(fsr.adapters(self.build), report)
            self.assertEqual(run.call_args.args[0], [str(self.build / 'on12_fsr_gpu.exe'), '--adapters'])
            report['adapters'].append(dict(report['adapters'][0]))
            done.stdout = json.dumps(report).encode()
            with self.assertRaisesRegex(RuntimeError, 'duplicate'): fsr.adapters(self.build)
            report['adapters'].pop(); report['gpu_created'] = True
            done.stdout = json.dumps(report).encode()
            with self.assertRaisesRegex(RuntimeError, 'inventory report'): fsr.adapters(self.build)

    def test_dispatch_preserves_requested_luid_and_rejects_other_or_software_adapter(self):
        for name in ('amd_fidelityfx_loader_dx12.dll', 'amd_fidelityfx_upscaler_dx12.dll'):
            key = 'sdk/Kits/FidelityFX/signedbin/' + name
            path = self.build / key; path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'never-loaded-runtime-fixture')
            self.manifest['files'][key] = fsr.digest(path)
        license_path = self.build / 'sdk/Kits/FidelityFX/docs/license.md'
        license_path.parent.mkdir(parents=True); license_path.write_bytes(b'fixture')
        report = dict(passed=True, sdk_executed=True, game_executed=False, frames=4, recorded=4,
            render_size=[640, 360], output_size=[960, 540], selected='3.1.6',
            changed_rgb_pixels=101, adapter_luid=42, software=False)
        done = SimpleNamespace(returncode=0, stdout=b'', stderr=b'')
        for changed in ({}, dict(adapter_luid=43), dict(software=True)):
            temporary = tempfile.TemporaryDirectory(dir=fsr.ROOT / 'work'); self.addCleanup(temporary.cleanup)
            output = Path(temporary.name) / 'fresh'
            done.stdout = json.dumps({**report, **changed}).encode()
            with self.subTest(changed=changed), patch.object(fsr, 'verify_build', return_value=(self.build, self.manifest)), \
                    patch.object(fsr.recover, '_no_games'), patch.object(fsr.subprocess, 'run', return_value=done) as run:
                if changed:
                    with self.assertRaisesRegex(RuntimeError, 'hardware adapter'): fsr.gpu(self.build, output, adapter_luid=42)
                else:
                    self.assertEqual(fsr.gpu(self.build, output, adapter_luid=42)['exit_code'], 0)
                self.assertEqual(run.call_args.args[0][-2:], ['--adapter-luid', '42'])
                # Preserve unsuccessful identity observations for diagnosis too.
                self.assertTrue((output / 'result.private.json').exists())


if __name__ == '__main__': unittest.main()
