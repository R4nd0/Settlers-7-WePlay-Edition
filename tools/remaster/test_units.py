"""python tools/remaster/test_units.py (no game data needed)"""
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import foliage
import materials
import units

OWN = units.SOURCE.read_text('ascii')
CLASS = (units.ROOT / 'native/remaster_units.h').read_text('ascii')
HOOK = (units.ROOT / 'native/on12_spatial_hook_units.h').read_text('ascii')


class UnitsTests(unittest.TestCase):
    def test_every_program_starts_from_the_game_and_keeps_its_alpha(self):
        for (_, name), entry in units.PROGRAMS.items():
            if name.startswith('PSSkin'):
                self.assertRegex(OWN, rf'(?m)^float4 {entry}\(PSSkinIn i\) : COLOR {{ return Units\w+\({name}\(i\), UNITS_IN(, i\.m_Color\.rgb)?\); }}$')
            else:
                self.assertRegex(OWN, rf'(?m)^UNITS_SURFACE\({entry}, {name}, ')
        self.assertIn('float4 c = game(i)', OWN)
        self.assertNotRegex(OWN, r'\bc(\.a)?\s*=(?!=)(?! game\(i\))')    # only c.rgb is written later
        self.assertNotRegex(OWN, r'\b(clip|discard)\b')

    def test_a_marked_unit_keeps_the_picture_of_the_game(self):
        self.assertEqual(len(re.findall(r'marked = saturate\(8 \* max', OWN)), 3)
        self.assertEqual(len(re.findall(r'(?:lit|given), marked\)', OWN)) + OWN.count('c.rgb, marked)'), 3)

    def test_houses_get_no_look_of_people(self):
        surface = OWN[OWN.index('float3 UnitsSurface('):]
        for name in ('g_UnitsForm', 'g_UnitsTone', 'UnitsLight'):
            self.assertNotIn(name, surface)

    def test_no_pair_belongs_to_the_materials(self):
        self.assertFalse({pixel for _, pixel in units.PROGRAMS} & set(materials.PROGRAMS['Entity']))
        self.assertNotIn('PSGhostMain', {pixel for _, pixel in units.PROGRAMS})

    def test_registers_match_the_class_and_stay_free_of_other_owners(self):
        used = sorted(int(n) for n in re.findall(r'register\(c(\d+)\)', OWN))
        first, count = (int(re.search(rf'\b{name} = (\d+)', CLASS)[1]) for name in ('FirstConstant', 'Constants'))
        self.assertEqual(used, list(range(first, first + count)))
        self.assertLessEqual(set(used), set(units.CONSTANTS))
        self.assertFalse(set(units.CONSTANTS) & {*foliage.CONSTANTS, *range(216, 224)})
        self.assertNotIn('register(s', OWN)

    def test_the_switch(self):
        self.assertIn(f'p.group != {units.GROUP}', CLASS)
        self.assertIn('units_enabled=0', HOOK)      # off by default
        self.assertIn('packet.enabled<=RemasterUnits::Full', HOOK)


if __name__ == '__main__':
    unittest.main()
