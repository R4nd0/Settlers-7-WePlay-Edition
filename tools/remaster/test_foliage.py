"""python tools/remaster/test_foliage.py (no game data needed)"""
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import foliage

OWN = foliage.SOURCE.read_text('ascii')
CLASS = (foliage.ROOT / 'native/remaster_foliage.h').read_text('ascii')


class FoliageTests(unittest.TestCase):
    def test_every_program_starts_from_the_game_and_keeps_its_alpha(self):
        for name, entry in foliage.PROGRAMS.items():
            body = re.search(rf'(?:half|float)4 {entry}\(\w+ i\) : COLOR\n{{(.*?)\n}}', OWN, re.S)[1]
            self.assertRegex(body, rf'^\s*(half|float)4 c = {name}\(i\)[;,]')
            self.assertNotRegex(body, r'\bc(\.\w*a\w*)?\s*=(?! %s)' % name)   # only c.rgb is written later
            self.assertTrue(body.rstrip().endswith('return c;'))
            self.assertNotRegex(body, r'\b(clip|discard)\b')

    def test_registers_match_the_class_and_stay_free_of_other_owners(self):
        used = sorted(int(n) for n in re.findall(r'register\(c(\d+)\)', OWN.split('#ifdef FOLIAGE_LAB')[0]))
        first, count = (int(re.search(rf'\b{name} = (\d+)', CLASS)[1]) for name in ('FirstConstant', 'Constants'))
        self.assertEqual(used, list(range(first, first + count)))
        self.assertLessEqual(set(used), set(foliage.CONSTANTS))
        self.assertLess(max(used), 216)                        # c216 and up: materials and water
        self.assertNotIn('register(s', OWN)                    # no sampler of its own

    def test_the_table_has_one_group(self):
        self.assertIn(f'p.group != {foliage.GROUP}', CLASS)


if __name__ == '__main__':
    unittest.main()
