"""python tools/remaster/test_foliage.py (no game data needed)"""
import re
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import foliage

OWN = foliage.SOURCE.read_text('ascii')
CLASS = (foliage.ROOT / 'native/remaster_foliage.h').read_text('ascii')


class FoliageTests(unittest.TestCase):
    def test_every_program_starts_from_the_game_and_keeps_its_alpha(self):
        for name, entry in {**foliage.PROGRAMS, **foliage.SMALL, 'PSFieldMain': 'FoliagePlantField'}.items():
            body = re.search(rf'(?:half|float)4 {entry}\(\w+ i(?:, float4 place : TEXCOORD7)?\) : COLOR\n{{(.*?)\n}}', OWN, re.S)[1]
            self.assertRegex(body, rf'^\s*(half|float)4 c = {dict(PSGrassMain='PLANT_GRASS').get(name, name)}\(i\)[;,]')
            self.assertNotRegex(body, r'\bc(\.\w*a\w*)?\s*=(?! (%s|PLANT_GRASS)\()' % name)   # only c.rgb is written later
            self.assertTrue(body.rstrip().endswith('return c;'))
            self.assertNotRegex(body, r'\b(clip|discard)\b')

    def test_registers_match_the_class_and_stay_free_of_other_owners(self):
        used = sorted(int(n) for n in re.findall(r'register\(c(\d+)\)', OWN))
        first, count = (int(re.search(rf'\b{name} = (\d+)', CLASS)[1]) for name in ('FirstConstant', 'Constants'))
        plant, plants = (int(re.search(rf'\b{name} = (\d+)', CLASS)[1]) for name in ('FirstPlantConstant', 'PlantConstants'))
        self.assertEqual(used, [186, 187, *range(first, first + count), *range(plant, plant + plants), 215])   # 215: lab
        self.assertLessEqual(set(used), {*foliage.CONSTANTS, *foliage.SEASON})
        self.assertLess(max(used), 216)                        # c216 and up: materials and water
        self.assertEqual(re.findall(r'register\(s(\d+)\)', OWN), [str(foliage.GROUND_MAP)])
        self.assertIn(f'GroundSampler = {foliage.GROUND_MAP}', CLASS)

    def test_the_groups_match_the_class(self):
        self.assertIn(f'Trees = {foliage.GROUP}, Plants = {foliage.PLANTS}, VertexProgram = {foliage.VERTEX};', CLASS)

    def test_a_vertex_program_only_gets_words_added(self):
        dcl = lambda usage, register: (0x0200001f, 0x80000000 | usage, 0x80000000 | register)
        head = (0xfffe0300, *dcl(0, 0x100f0000), *dcl(5 | 3 << 16, 0x100f0004), *dcl(0, 0x600f0000))
        # mov r1, v0; mov o0, r1
        body = (0x02000001, 0x800f0001, 0x90e40000, 0x02000001, 0xe00f0000, 0x80e40001)
        done = struct.unpack('<30I', foliage.with_place(struct.pack(f'<{len(head) + len(body) + 1}I', *head, *body, 0xffff)))
        self.assertEqual(done[:len(head)], head)
        self.assertEqual(done[len(head):len(head) + 3], dcl(5 | 7 << 16, 0x600f0001))      # first free output
        self.assertEqual(done[len(head) + 3:len(head) + 3 + len(body)], body)
        tail = done[len(head) + 3 + len(body):]
        self.assertEqual((tail[1], tail[6], tail[-3], tail[-1]), (0x800f0002, 0x90aa0000, 0xe00f0001, 0xffff))   # first free temporary
        with self.assertRaises(ValueError):
            foliage.with_place(struct.pack('<2I', 0xffff0300, 0xffff))


if __name__ == '__main__':
    unittest.main()
