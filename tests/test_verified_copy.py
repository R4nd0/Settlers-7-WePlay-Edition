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

    def test_an_install_reads_each_new_file_once_and_a_changed_one_again(self):
        read = []
        real = verified_copy._full_digest
        self.addCleanup(verified_copy._known.clear)
        def digest(path):
            read.append(Path(path).relative_to(self.root).as_posix())
            return real(path)
        files = ('Base/Bin/Settlers7R.exe', 'Base/BBA/map.bba', 'Server/server.ini', 'Launcher/start.py')
        with patch.object(verified_copy, '_full_digest', side_effect=digest), verified_copy.installing():
            for name in files:verified_copy.known_digest(self.root/name)
            self.assertEqual(sorted(read), sorted(files))
            self.assertEqual(self.hashed(), [])          # the final check of the new copy
            self.assertTrue(self.record.is_file())       # and the first start's record is there already
            (self.root/'Base/BBA/map.bba').write_bytes(b'damaged archive')
            with self.assertRaises(compatibility.InventoryMismatch):self.hashed()
        (self.root/'Base/BBA/map.bba').write_bytes(b'archive' * 5000)
        self.assertEqual(len(self.hashed()), 4)          # outside an install nothing is taken from memory

    def test_the_gold_installer_gets_its_own_digest_back(self):
        import types
        own = lambda path: 'own'
        gold = types.SimpleNamespace(digest=own)
        loader = lambda app, **options: types.SimpleNamespace(gold=gold)
        support = types.SimpleNamespace(module=loader)
        with verified_copy.installing(support):
            support.module('app');support.module('app')
            self.assertIs(gold.digest, verified_copy.known_digest)
        self.assertIs(gold.digest, own);self.assertIs(support.module, loader)

    def test_only_files_unchanged_since_the_last_check_are_proven_for_a_removal(self):
        files = json.loads((self.root/'compatibility.json').read_text(encoding='utf-8'))['files']
        self.assertEqual(verified_copy.proven(self.root, self.record, files), {})   # never checked
        self.hashed()
        self.assertEqual(verified_copy.proven(self.root, self.record, files), files)
        (self.root/'Launcher/start.py').write_bytes(b'print(2)')                    # same size
        os.utime(self.root/'Launcher/start.py', ns=(1, 1))
        self.assertNotIn('launcher/start.py', verified_copy.proven(self.root, self.record, files))
        self.assertEqual(verified_copy.proven(self.root, self.record, {**files, 'base/x': '0'*64}), {})
        self.assertEqual(verified_copy.proven(self.root, self.record, None), {})

    def test_installed_hook_routes_compatibility_verify_and_keeps_its_result(self):
        original = compatibility.verify
        self.addCleanup(setattr, compatibility, 'verify', original)
        restore_catalog_hooks(self)
        compatibility.verify = verified_copy._full_verify
        verified_copy.install()
        verified_copy.install()
        self.assertTrue(compatibility.verify.verified_copy)
        expected = verified_copy._full_verify(self.root)
        self.assertEqual(compatibility.verify(self.root), expected)
        self.assertEqual(compatibility.verify(self.root), expected)


def restore_catalog_hooks(case):
    import crossplay_content
    case.addCleanup(setattr, compatibility, 'digest', compatibility.digest)
    case.addCleanup(setattr, crossplay_content.Catalog, 'verify', crossplay_content.Catalog.verify)
    case.addCleanup(verified_copy._known.clear)


class CatalogReuseTests(VerifiedCopyTests):
    """A lobby create or join reuses what the game start proved (owner decision 2026-12-20)."""
    def reads(self, call):
        read = []
        real = verified_copy._full_digest
        def counted(path):
            read.append(Path(path).relative_to(self.root).as_posix())
            return real(path)
        with patch.object(verified_copy, '_full_digest', side_effect=counted):
            result = call()
        return result, sorted(read)

    def install(self):
        import crossplay_content
        restore_catalog_hooks(self)
        files = [('Base/Bin/Settlers7R.exe'), ('Base/BBA/map.bba')]

        def fake_verify(catalog, root, edition):
            # Stands in for crossplay_content.Catalog.verify: it hashes through compatibility.digest.
            return [compatibility.digest(Path(root)/name) for name in files]
        crossplay_content.Catalog.verify = fake_verify
        verified_copy.install_catalog()
        verified_copy.install_catalog()
        return crossplay_content.Catalog

    def test_catalog_check_after_the_start_check_reads_nothing(self):
        catalog = self.install()
        self.hashed()  # the game start's check
        expected = [compatibility.member(self.root, name).read_bytes() for name in ('base/bin/settlers7r.exe', 'base/bba/map.bba')]
        import hashlib
        result, read = self.reads(lambda: catalog.verify(None, self.root, 2))
        self.assertEqual(read, [])
        self.assertEqual(result, [hashlib.sha256(data).hexdigest() for data in expected])

    def test_a_touched_file_is_read_and_a_catalog_check_alone_teaches_the_next_one(self):
        catalog = self.install()
        _, read = self.reads(lambda: catalog.verify(None, self.root, 2))
        self.assertEqual(read, ['Base/BBA/map.bba', 'Base/Bin/Settlers7R.exe'])
        _, read = self.reads(lambda: catalog.verify(None, self.root, 2))
        self.assertEqual(read, [])
        path = self.root/'Base/BBA/map.bba'
        path.write_bytes(b'changed' * 5000)
        result, read = self.reads(lambda: catalog.verify(None, self.root, 2))
        self.assertEqual(read, ['Base/BBA/map.bba'])
        import hashlib
        self.assertEqual(result[1], hashlib.sha256(b'changed' * 5000).hexdigest())

    def test_outside_a_catalog_check_every_digest_reads_the_file(self):
        self.install()
        self.hashed()
        _, read = self.reads(lambda: compatibility.digest(self.root/'Base/BBA/map.bba'))
        self.assertEqual(read, ['Base/BBA/map.bba'])


class GoldFilesCheckTests(unittest.TestCase):
    """Gold's own manifest check (verified_files) gets the same record."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)/'gold'
        self.files = {}
        for name, data in (('Data/Base/_Dbg/Bin/Release/Settlers7R.exe', b'gold' * 3000),
                           ('Data/Base/BBA/Interface.bba', b'interface' * 900), ('Launcher/start.py', b'print(2)')):
            path = self.root/name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            self.files[name] = compatibility.digest(path)
        self.record = Path(folder.name)/'State/VerifiedCopies/gold.json'
        self.read = []

    def original(self, root, files, folders):
        # Stand-in for tools/gold/installer.py verified_files.
        if not isinstance(files, dict) or not 1 <= len(files) <= 20000:
            raise ValueError('manifest')
        for name, digest in files.items():
            if name.split('/')[0] not in folders:
                raise ValueError('path')
            self.read.append(name)
            path = root/name
            if not path.is_file() or compatibility.digest(path) != digest:
                raise ValueError('changed: ' + name)

    def check(self, **options):
        self.read = []
        verified_copy.files_check(self.original, record=self.record, **options)(self.root, self.files, ('Data', 'Launcher'))
        return sorted(self.read)

    def test_unchanged_gold_copy_is_not_read_again(self):
        self.assertEqual(len(self.check()), 3)
        self.assertTrue(self.record.is_file())
        self.assertEqual(self.check(), [])
        self.assertEqual(len(self.check(full=True)), 3)

    def test_touched_or_damaged_gold_file_is_read_and_refused(self):
        self.check()
        interface = self.root/'Data/Base/BBA/Interface.bba'
        info = interface.stat()
        os.utime(interface, ns=(info.st_atime_ns, info.st_mtime_ns + 10**9))
        self.assertEqual(self.check(), ['Data/Base/BBA/Interface.bba'])
        interface.write_bytes(b'damaged')
        with self.assertRaisesRegex(ValueError, 'changed'):
            self.check()
        self.assertFalse(self.record.exists())
        (self.root/'Launcher/start.py').unlink()
        with self.assertRaisesRegex(ValueError, 'changed'):
            self.check()

    def test_record_of_another_manifest_and_progress_cancel(self):
        self.check()
        self.files['Launcher/start.py'] = '0' * 64
        (self.root/'Launcher/start.py').write_bytes(b'print(2)')
        with self.assertRaises(ValueError):
            self.check()
        self.files['Launcher/start.py'] = compatibility.digest(self.root/'Launcher/start.py')
        calls = []
        def cancel(current, total):
            calls.append((current, total))
            if current:
                raise RuntimeError('cancelled')
        with self.assertRaisesRegex(RuntimeError, 'cancelled'):
            self.check(progress=cancel)
        self.assertEqual(calls[0][0], 0)
        self.assertFalse(self.record.exists())

    def test_gold_verify_wraps_the_bundled_check_and_restores_the_loader(self):
        import types
        test = self
        runtime = types.SimpleNamespace(verified_files=self.original)
        runtime.verify_root = lambda root: runtime.verified_files(root, test.files, ('Data', 'Launcher')) or {'files': {}}
        loader = lambda app, **options: runtime
        support = types.SimpleNamespace(module=loader)
        support.verify = lambda package, root: support.module(package/'Payload/Gold').verify_root(root)
        for expected in (3, 0):
            self.read = []
            verified_copy.gold_verify(support, Path('package'), self.root, record=self.record)
            self.assertEqual(len(self.read), expected)
            self.assertIs(support.module, loader)

    def test_invalid_manifest_goes_to_the_original(self):
        with self.assertRaisesRegex(ValueError, 'manifest'):
            verified_copy.files_check(self.original, record=self.record)(self.root, {}, ('Data',))
        self.files['Other/x'] = '0' * 64
        with self.assertRaisesRegex(ValueError, 'path'):
            self.check()


if __name__ == '__main__':
    unittest.main()
