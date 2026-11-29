"""Source/ABI admission for the sibling-process fixture; no processes launch."""
import json
from pathlib import Path
import shutil
import tempfile
import unittest
from unittest.mock import patch

from . import on12_reconstruction_transport as transport


class Tests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=transport.ROOT / 'work'); self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name); self.build = self.root / 'build'; self.build.mkdir(); self.dep = self.root / 'depth'; self.dep.mkdir()
        for name in transport.SOURCES: shutil.copyfile(transport.ROOT / 'native' / name, self.build / name)
        for name in transport.ARTIFACTS: (self.build / name).write_bytes(b'fixture-not-executed')
        cpu = dict(passed=True, cpu_only=True, header_bytes=40, bind_bytes=160, frame_bytes=144, status_bytes=64, pointer_bytes=8)
        (self.build / 'cpu-result.private.json').write_text(json.dumps(cpu))
        (self.dep / transport.depth.MANIFEST).write_text('dependency fixture')
        dep_files = {name: transport.digest(self.build / name) for name in ('depth-vs.bin', 'depth-ps.bin')}
        dependency = patch.object(transport.depth, 'verify_build', return_value=(self.dep, {'files': dep_files})); dependency.start(); self.addCleanup(dependency.stop)
        self.manifest = dict(format='s7-on12-reconstruction-transport-build-v1', architecture='x64', cpu_only=True,
                             wire_bytes=[40, 160, 144, 64], build_sha256=transport.digest(transport.BUILDER),
                             depth_build=self.dep.relative_to(transport.ROOT).as_posix(), depth_manifest_sha256=transport.digest(self.dep / transport.depth.MANIFEST),
                             files={name: transport.digest(self.build / name) for name in (*transport.SOURCES, *transport.ARTIFACTS)})
        self.save()

    def save(self): (self.build / transport.MANIFEST).write_text(json.dumps(self.manifest))

    def test_frozen_source_and_payload_changes_rejected(self):
        transport.verify_build(self.build)
        for name in (transport.SOURCES[0], 'depth-ps.bin', 'on12_reconstruction_transport_gpu.exe'):
            path = self.build / name; before = path.read_bytes(); path.write_bytes(before + b'changed')
            with self.assertRaises(ValueError): transport.verify_build(self.build)
            path.write_bytes(before)

    def test_wire_sizes_and_architecture_must_match_cpu_fixture(self):
        for key, bad in (('wire_bytes', [40, 160, 140, 64]), ('architecture', 'x86'), ('cpu_only', False)):
            old = self.manifest[key]; self.manifest[key] = bad; self.save()
            with self.assertRaises(ValueError): transport.verify_build(self.build)
            self.manifest[key] = old
        self.save(); transport.verify_build(self.build)

    def test_dependency_cannot_be_replaced(self):
        (self.dep / transport.depth.MANIFEST).write_text('replaced')
        with self.assertRaises(ValueError): transport.verify_build(self.build)

    def test_architecture_swap_never_starts_native_processes(self):
        with patch.object(transport.subprocess, 'Popen') as launch:
            with self.assertRaises(ValueError): transport.gpu(self.build, self.build, self.root / 'result')
            launch.assert_not_called()


if __name__ == '__main__': unittest.main()
