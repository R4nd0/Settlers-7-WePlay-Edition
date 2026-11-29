"""Authored shader binding assets; no process or GPU starts."""
import hashlib
import struct
import unittest
from dataclasses import replace
from . import on12_motion_assets as assets
from . import on12_motion


class Tests(unittest.TestCase):
    def test_optional_alpha_policy_requires_version_two_and_keeps_v1_reserved_zero(self):
        payload=on12_motion.authored_programs();row=assets.inspect(payload['motion-assets.bin'])[0]
        pair=assets.Pair(payload['current.vs.bin'],payload['color.ps.bin'],row['vertex'],row['pixel'],row['target'],row['raster'],row['confidence'])
        original=assets.assemble([pair]);self.assertEqual(assets.HEADER.unpack_from(original)[1],1)
        enabled=assets.assemble([replace(pair,alpha_history=True)]);self.assertEqual(assets.HEADER.unpack_from(enabled)[1],2)
        self.assertTrue(assets.inspect(enabled)[0]['alpha_history']);self.assertFalse(assets.inspect(original)[0]['alpha_history'])
        for version,policy in ((1,1),(2,2),(3,0)):
            changed=bytearray(enabled);struct.pack_into('<I',changed,8,version);struct.pack_into('<I',changed,assets.HEADER.size+92,policy)
            changed[20:52]=hashlib.sha256(changed[52:]).digest()
            with self.assertRaises(ValueError):assets.inspect(changed)

    def test_native_keys_ignore_comments_but_preserve_every_executable_word(self):
        payload=on12_motion.authored_programs();code=payload['current.vs.bin'];canonical=assets.executable(code)
        comment=struct.pack('<2I',0x0001fffe,0xdeadbeef)
        self.assertEqual(assets.executable(code[:4]+comment+code[4:]),canonical)
        self.assertNotEqual(assets.executable(code[:4]+bytes(4)+code[4:]),canonical)
        row=assets.inspect(payload['motion-native-assets.bin'])[0]
        self.assertTrue(row['executable_keys']);self.assertEqual(row['vertex_sha256'],hashlib.sha256(canonical).hexdigest())
        self.assertEqual(row['pixel_sha256'],hashlib.sha256(assets.executable(payload['color.ps.bin'])).hexdigest())
        with self.assertRaises(ValueError):assets.executable(code[:4]+struct.pack('<I',0x7ffffffe)+code[4:])
        with self.assertRaises(ValueError):assets.executable(code+bytes(4)+code[-4:])

    def test_both_interpolation_layouts_bind_exact_original_pairs(self):
        for packed in (False,True):
            with self.subTest(packed=packed):
                payload=on12_motion.authored_programs(packed=packed);rows=assets.inspect(payload['motion-assets.bin'])
                self.assertEqual(len(rows),1);row=rows[0]
                self.assertEqual(row['vertex_sha256'],hashlib.sha256(payload['current.vs.bin']).hexdigest())
                self.assertEqual(row['pixel_sha256'],hashlib.sha256(payload['color.ps.bin']).hexdigest())
                self.assertEqual(row['vertex'],payload['combined.vs.bin']);self.assertEqual(row['pixel'],payload['combined.ps.bin'])
                self.assertEqual((row['target'],row['raster'],row['confidence']),struct.unpack('<3I',payload['motion-layout.bin']))
                self.assertEqual(row['previous_sampler'],3)

    def test_corrupt_truncated_duplicate_and_invalid_binding_assets_are_rejected(self):
        payload=on12_motion.authored_programs();row=assets.inspect(payload['motion-assets.bin'])[0]
        pair=assets.Pair(payload['current.vs.bin'],payload['color.ps.bin'],row['vertex'],row['pixel'],row['target'],row['raster'],row['confidence'])
        with self.assertRaises(ValueError):assets.assemble([pair,pair])
        with self.assertRaises(ValueError):assets.assemble([])
        with self.assertRaises(ValueError):assets.assemble([assets.Pair(pair.vertex,pair.pixel,pair.combined_vertex,pair.combined_pixel,0,pair.raster,pair.confidence)])
        original=payload['motion-assets.bin']
        for data in (original[:20],original[:-1],original+b'\0',original[:60]+bytes([original[60]^1])+original[61:]):
            with self.assertRaises(ValueError):assets.inspect(data)
        changed=bytearray(original);struct.pack_into('<I',changed,assets.HEADER.size+72,0)
        changed[20:52]=hashlib.sha256(changed[52:]).digest()
        with self.assertRaises(ValueError):assets.inspect(changed)


if __name__=='__main__':unittest.main()
