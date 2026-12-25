"""python tools/remaster/test_cloth.py (no game data needed)"""
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import cloth

OWN = cloth.SOURCE.read_text('ascii')
CLASS = (cloth.ROOT / 'native/remaster_cloth.h').read_text('ascii')


class ClothTests(unittest.TestCase):
    def test_every_program_runs_the_game_and_keeps_its_alpha(self):
        for name, (entry, _) in cloth.PROGRAMS.items():
            self.assertRegex(OWN, rf'float4 {entry}\(\w+ i\) : COLOR\s*{{\s*(return \w+\(i, {name}\(i\)|float4 c = {name}\(i\)[;,])')
        self.assertNotRegex(OWN, r'\bc(\.\w*a\w*)?\s*=(?! PS)')  # only c.rgb is written later
        self.assertNotRegex(OWN, r'\b(clip|discard)\b')

    def test_placement_and_glow_pictures_stay_original(self):
        self.assertFalse([n for n in cloth.PROGRAMS if 'Ghost' in n or 'Post' in n or 'Slot' in n or 'Decal' in n])

    def test_registers_match_the_class_and_stay_free_of_other_owners(self):
        used = sorted(int(n) for n in re.findall(r'register\(c(\d+)\)', OWN))
        first, count = (int(re.search(rf'\b{name} = (\d+)', CLASS)[1]) for name in ('FirstConstant', 'Constants'))
        self.assertEqual(used, list(range(first, first + count)))
        self.assertEqual(used, list(cloth.CONSTANTS))
        self.assertNotIn('register(s', OWN)  # no sampler of its own
        for path in (cloth.ROOT / 'native').glob('remaster_*.hlsl'):
            if path != cloth.SOURCE:
                self.assertFalse(set(used) & {int(n) for n in re.findall(r'register\(c(\d+)\)', path.read_text('latin1'))}, path.name)

    def test_the_switch_bits_match_the_class(self):
        bits = dict(re.findall(r'\b(Glass|Sheet|Site) = (\d)', CLASS))
        self.assertEqual([int(bits[n]) for n in ('Glass', 'Sheet', 'Site')], [cloth.GLASS, cloth.CLOTH, cloth.SITE])


if __name__ == '__main__':
    unittest.main()
