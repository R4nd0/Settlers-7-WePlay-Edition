"""Remaster parts that share a texture slot or constants (native/remaster_slots.h)."""
import re
import unittest
from pathlib import Path

NATIVE = Path(__file__).resolve().parents[2] / 'native'


class SlotTests(unittest.TestCase):
    def test_every_user_of_sampler_11_claims_it(self):
        users = [p.stem for p in NATIVE.glob('remaster_*.hlsl') if re.search(r'register\(s11\)', p.read_text('utf-8'))]
        self.assertGreaterEqual(len(users), 2)
        for name in users:
            text = (NATIVE / f'{name}.h').read_text('utf-8')
            claim = text.index('RemasterSlots::sampler11 != this) { prepared = false; RemasterSlots::sampler11 = this; }')
            self.assertLess(claim, text.index('if (prepared) return true;'), name)
            self.assertRegex(text, r'!prepared \|\| RemasterSlots::sampler11 != this', name)  # the short way of Again()


if __name__ == '__main__':
    unittest.main()
