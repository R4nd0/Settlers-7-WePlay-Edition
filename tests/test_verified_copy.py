"""Unchanged game files are not re-read before every start (owner decision 2026-12-07)."""
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools/installer'))
import compatibility
import verified_copy


class VerifiedCopyTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)/'game'
        for name, data in (('Base/Bin/Settlers7R.exe', b'executable' * 1000), ('Base/BBA/map.bba', b'archive' * 5000),
                           ('Server/server.ini', b'[server]'), ('Launcher/start.py', b'print(1)')):
            path = self.root/name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        (self.root/'compatibility.json').write_text(json.dumps(compatibility.create(self.root)), encoding='utf-8')
        self.record = Path(folder.name)/'State/VerifiedCopies/copy.json'
        verified_copy.register(self.root, self.record)
        self.addCleanup(verified_copy._records.clear)

    def hashed(self, **options):
        """Names whose bytes verify() actually read."""
        read = []
        real = verified_copy.digest
        def digest(path, advance):
            read.append(path.relative_to(self.root).as_posix())
            return real(path, advance)
        with patch.object(verified_copy, 'digest', side_effect=digest):
            verified_copy.verify(self.root, **options)
        return sorted(read)

    def test_first_check_reads_everything_then_unchanged_start_reads_nothing(self):
        self.assertEqual(len(self.hashed()), 4)
        self.assertTrue(self.record.is_file())
        self.assertEqual(self.hashed(), [])

    def test_only_a_touched_file_is_read_again(self):
        self.hashed()
        archive = self.root/'Base/BBA/map.bba'
        info = archive.stat()
        os.utime(archive, ns=(info.st_atime_ns, info.st_mtime_ns + 10**9))
        self.assertEqual(self.hashed(), ['Base/BBA/map.bba'])
        self.assertEqual(self.hashed(), [])

    def test_changed_bytes_are_refused_and_the_record_is_dropped(self):
        self.hashed()
        (self.root/'Base/BBA/map.bba').write_bytes(b'damaged archive')
        with self.assertRaises(compatibility.InventoryMismatch):
            verified_copy.verify(self.root)
        self.assertFalse(self.record.exists())

    def test_missing_and_extra_files_are_refused_without_reading_the_rest(self):
        self.hashed()
        (self.root/'Server/server.ini').unlink()
        with self.assertRaises(compatibility.InventoryMismatch):
            verified_copy.verify(self.root)
        (self.root/'Server/server.ini').write_bytes(b'[server]')
        verified_copy.verify(self.root)
        (self.root/'Base/extra.dat').write_bytes(b'extra')
        with self.assertRaises(compatibility.InventoryMismatch):
            verified_copy.verify(self.root)

    def test_requested_full_check_reads_every_byte(self):
        self.hashed()
        self.assertEqual(len(self.hashed(full=True)), 4)

    def test_record_for_another_manifest_is_ignored(self):
        self.hashed()
        value = json.loads(self.record.read_text(encoding='utf-8'))
        value['content_id'] = '0' * 64
        self.record.write_text(json.dumps(value), encoding='utf-8')
        self.assertEqual(len(self.hashed()), 4)

    def test_unreadable_record_means_a_full_check(self):
        self.hashed()
        self.record.write_text('{broken', encoding='utf-8')
        self.assertEqual(len(self.hashed()), 4)

    def test_progress_reports_bytes_and_can_cancel(self):
        calls = []
        with patch.object(verified_copy, 'PROGRESS_STEP', 1):
            verified_copy.verify(self.root, progress=lambda current, total: calls.append((current, total)))
        total = sum(path.stat().st_size for path in self.root.rglob('*')
                    if path.is_file() and path.parts[len(self.root.parts)] in ('Base', 'Server', 'Launcher'))
        self.assertEqual(calls[0], (0, total))
        self.assertEqual(calls[-1], (total, total))
        self.record.unlink()
        def cancel(current, total):
            if current:
                raise RuntimeError('cancelled')
        with self.assertRaisesRegex(RuntimeError, 'cancelled'):
            verified_copy.verify(self.root, progress=cancel)
        self.assertFalse(self.record.exists())

    def test_unregistered_copy_is_checked_in_full_and_nothing_is_written(self):
        verified_copy._records.clear()
        self.assertEqual(len(self.hashed()), 4)
        self.assertEqual(len(self.hashed()), 4)
        self.assertFalse(self.record.exists())
        self.assertFalse((self.root/'LocalData').exists())

    def test_installed_hook_routes_compatibility_verify_and_keeps_its_result(self):
        original = compatibility.verify
        self.addCleanup(setattr, compatibility, 'verify', original)
        compatibility.verify = verified_copy._full_verify
        verified_copy.install()
        verified_copy.install()
        self.assertTrue(compatibility.verify.verified_copy)
        expected = verified_copy._full_verify(self.root)
        self.assertEqual(compatibility.verify(self.root), expected)
        self.assertEqual(compatibility.verify(self.root), expected)


if __name__ == '__main__':
    unittest.main()
