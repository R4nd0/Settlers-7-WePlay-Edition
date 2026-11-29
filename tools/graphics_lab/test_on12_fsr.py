"""Source/runtime admission for FSR; no SDK is loaded and no GPU starts."""
import hashlib
import json
from pathlib import Path
import shutil
import tempfile
import unittest
from unittest.mock import patch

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
            run.assert_not_called()


if __name__ == '__main__': unittest.main()
