"""python tools/remaster/test_roads.py (no game data needed)"""
import re
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import roads

OWN = roads.SOURCE.read_text('ascii')
CLASS = (roads.ROOT / 'native/remaster_roads.h').read_text('ascii')


class RoadTests(unittest.TestCase):
    def test_every_program_runs_the_game_s_own(self):
        for wanted in roads.PROGRAMS.values():
            for name, entry in wanted.items():
                self.assertRegex(OWN, rf'(float4 {entry}\(|ROAD_YARD\({entry}, )')
                self.assertRegex(OWN, rf'\b{name}(\(i\)|\))')
        self.assertNotRegex(OWN, r'\b(clip|discard)\b')

    def test_marked_roads_get_no_strength(self):
        helpers, entries = OWN.split(roads.ENTRIES)
        strip = entries.split('#else')[0]
        self.assertEqual(strip.count('float on = RoadOn();'), 2)
        self.assertEqual(len(re.findall(r'RoadPainted\(.*, on\);', strip)), 2)
        self.assertEqual(len(re.findall(r'RoadAlpha\(.*\bon\)', strip)), 2)
        self.assertIn('g_ColorMark', strip)

    def test_registers_match_the_class_and_stay_free_of_other_owners(self):
        number = lambda name: int(re.search(rf'\b{name} = (\d+)', CLASS)[1])
        used = sorted(int(n) for n in re.findall(r'register\(c(\d+)\)', OWN))
        self.assertEqual({n for n in used if n < 200}, roads.FAR)
        self.assertEqual(min(used), number('FarConstant'))
        used = [n for n in used if n >= 200]
        self.assertEqual(used, list(range(number('FirstConstant'), number('FirstConstant') + number('Constants'))))
        self.assertEqual(used, list(roads.CONSTANTS))
        self.assertLess(max(used), 204)                        # c204 and up: units, foliage, materials, water
        self.assertEqual([int(n) for n in re.findall(r'register\(s(\d+)\)', OWN)], [roads.SAMPLER, roads.GROUND_MAP])
        self.assertEqual(number('GroundSampler'), roads.GROUND_MAP)
        self.assertEqual(number('Sampler'), roads.SAMPLER)

    def test_the_table_has_one_group(self):
        self.assertIn(f'p.group != {roads.GROUP}', CLASS)

    def test_the_picture_repeats_and_keeps_the_mean(self):
        import numpy as np
        raw = roads.texture()
        self.assertEqual(struct.unpack_from('<8s2I', raw), (b'S7ROCK01', 1024, 11))
        self.assertEqual(len(raw), 16 + sum(4 * (1024 >> n) ** 2 for n in range(11)))
        top = np.frombuffer(raw, np.uint8, 1024 * 1024 * 4, 16).reshape(1024, 1024, 4).astype(float)
        self.assertLess(abs(top.mean((0, 1)) - 127.5).max(), 3)
        inner = abs(np.diff(top, axis=1)).mean()
        self.assertLess(abs(top[:, 0] - top[:, -1]).mean(), 1.5 * inner)
        self.assertEqual(raw, roads.texture())                 # the same bytes on every PC


if __name__ == '__main__':
    unittest.main()
