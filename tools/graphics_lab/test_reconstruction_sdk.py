"""Official SDK file admission; no downloads or runtime execution."""
import hashlib
import struct
import tempfile
from pathlib import Path
import unittest
from unittest.mock import patch

from . import reconstruction_sdk as sdk


class Tests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=sdk.recover.ROOT / 'work'); self.addCleanup(temporary.cleanup); self.directory = Path(temporary.name)

    def test_blob_hash_includes_official_size_and_type(self):
        path = self.directory / 'header.h'; path.write_bytes(b'authored fixture')
        blob, sha = sdk.fingerprints(path, 16)
        self.assertEqual(blob, hashlib.sha1(b'blob 16\0authored fixture').hexdigest())
        self.assertEqual(sha, hashlib.sha256(b'authored fixture').hexdigest())
        for size in (15, 17):
            with self.assertRaises(ValueError): sdk.fingerprints(path, size)

    def test_runtime_machine_is_read_from_pe_header(self):
        raw = bytearray(70); raw[:2] = b'MZ'; struct.pack_into('<I', raw, 60, 64); raw[64:68] = b'PE\0\0'; struct.pack_into('<H', raw, 68, 0x8664)
        path = self.directory / 'fixture.dll'; path.write_bytes(raw); self.assertEqual(sdk.pe_machine(path), 0x8664)
        raw[64] = 0; path.write_bytes(raw)
        with self.assertRaises(ValueError): sdk.pe_machine(path)

    def test_existing_destination_never_downloads(self):
        with patch.object(sdk.urllib.request, 'urlopen') as download:
            with self.assertRaises(ValueError): sdk.fetch_amd(self.directory)
            with self.assertRaises(ValueError): sdk.fetch_dlss(self.directory)
            download.assert_not_called()


if __name__ == '__main__': unittest.main()
