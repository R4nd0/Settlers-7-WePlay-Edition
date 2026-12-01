"""Constant-path opt-in cannot change executable geometry or pixel semantics."""
import struct
import unittest
from . import on12_pose_constants as constants,on12_motion_assets as assets

class OptInTests(unittest.TestCase):
    def pair(self):
        vs=struct.pack('<5I',0xfffe0300,0x02000001,0xe00f0000,0x90e40000,0xffff)
        ps=struct.pack('<5I',0xffff0300,0x02000001,0x800f0800,0xa0e40000,0xffff)
        return assets.Pair(vs,ps,vs,ps,1,200,201)

    def test_only_comments_and_envelope_digest_change(self):
        for native in (False,True):
            pair=self.pair();raw=assets.assemble([pair],native_keys=native)
            original=assets.inspect(raw)[0];result=assets.inspect(constants.opt_in(raw))[0]
            self.assertEqual(assets.executable(original['vertex']),assets.executable(result['vertex']))
            self.assertEqual(original['pixel'],result['pixel'])
            self.assertEqual({k:v for k,v in original.items() if k!='vertex'},{k:v for k,v in result.items() if k!='vertex'})
            self.assertEqual(result['vertex'],original['vertex'][:4]+constants.MARKER+original['vertex'][4:])

    def test_untrusted_or_repeated_envelopes_fail(self):
        raw=assets.assemble([self.pair()],native_keys=True)
        for broken in (b'',raw[:-1],raw+b'X',raw[:30]+bytes(32)+raw[62:]):
            with self.assertRaises(ValueError):constants.opt_in(broken)
        with self.assertRaises(ValueError):constants.opt_in(constants.opt_in(raw))

if __name__=='__main__':unittest.main()
