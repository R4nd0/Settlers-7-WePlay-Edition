import hashlib
import struct
import unittest
from . import on12_reactive_sources as r


class Tests(unittest.TestCase):
    def test_roles_and_canonical_order(self):
        water=(b'w'*32,b'p'*32,r.WATER);anchor=(b'a'*32,b'p'*32,r.ANCHOR)
        raw=r.assemble([water,anchor,water]);self.assertEqual(r.inspect(raw),[anchor,water])

    def test_identity_includes_vertex(self):
        rows=[(b'w'*32,b'p'*32,r.WATER),(b'a'*32,b'p'*32,r.ANCHOR)]
        self.assertEqual(len(r.inspect(r.assemble(rows))),2)
        with self.assertRaises(ValueError):r.assemble([rows[0],(*rows[0][:2],r.ANCHOR)])

    def test_corruption_and_truncation(self):
        raw=r.assemble([(b'w'*32,b'p'*32,r.WATER)])
        for n in range(len(raw)):
            with self.assertRaises(ValueError):r.inspect(raw[:n])
        altered=bytearray(raw);altered[-1]^=1
        with self.assertRaises(ValueError):r.inspect(altered)
        with self.assertRaises(ValueError):r.inspect(raw+b'\0')

    def test_rehashed_invalid_role_and_duplicates(self):
        entry=r.ENTRY.pack(b'w'*32,b'p'*32,5)
        for body,count in [(entry,1),(r.ENTRY.pack(b'w'*32,b'p'*32,1)*2,2)]:
            raw=r.HEADER.pack(r.MAGIC,1,count,len(body),hashlib.sha256(body).digest())+body
            with self.assertRaises(ValueError):r.inspect(raw)

    def test_invalid_keys_and_bound(self):
        for row in [(bytes(32),b'p'*32,1),(b'w'*32,b'p'*31,1),(b'w'*32,b'p'*32,5),(b'w'*32,b'p'*32,0)]:
            with self.assertRaises(ValueError):r.assemble([row])
        with self.assertRaises(ValueError):r.assemble([(struct.pack('<I',n)+b'v'*28,b'p'*32,1)for n in range(r.MAX_PAIRS+1)])

    def test_explicit_colour_role_is_canonical(self):
        row=(b'c'*32,b'p'*32,r.COLOUR_MOTION)
        self.assertEqual(r.inspect(r.assemble([row])),[row])

    def test_static_blend_role_is_canonical(self):
        rows=[(b'a'*32,b'p'*32,r.STATIC_BLEND),(b'b'*32,b'p'*32,r.WATER)]
        self.assertEqual(r.inspect(r.assemble(rows)),rows)
        self.assertEqual(set(r.STATIC_BLEND_RECORDS),{'Terrain','Decal','Entity'})
        self.assertNotIn('WaterfallShader',[x for v in r.STATIC_BLEND_RECORDS.values() for x in v])


if __name__=='__main__':unittest.main()
