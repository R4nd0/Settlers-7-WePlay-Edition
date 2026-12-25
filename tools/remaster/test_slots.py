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

    def test_grass_and_roads_claim_the_colour_map_of_the_landscape(self):
        users = [p.stem for p in NATIVE.glob('remaster_*.hlsl') if re.search(r'register\(s15\)', p.read_text('utf-8'))]
        self.assertEqual(sorted(users), ['remaster_foliage', 'remaster_roads'])
        for name in users:
            text = (NATIVE / f'{name}.h').read_text('utf-8')
            self.assertRegex(text, r'if \(RemasterSlots::sampler15 != this\) \{ (plant_)?prepared = false; RemasterSlots::sampler15 = this; \}', name)
            self.assertRegex(text, r'RemasterSlots::sampler15 (== this :|!= this \|\|)', name)  # the short way of Again()

    def test_ground_layers_far_ground_grass_and_roads_have_one_season(self):
        text = [(NATIVE / f'remaster_{name}.hlsl').read_text('utf-8') for name in ('material', 'farground', 'foliage', 'roads')]
        lines = [re.search(r'(float4 g_SeasonBare .*?\n}\n)', t, re.S)[1] for t in text]
        self.assertEqual(len(set(lines)), 1)
        first = int(re.search(r'namespace RemasterSeason \{\s*constexpr UINT FirstConstant = (\d+)', (NATIVE / 'remaster_slots.h').read_text('utf-8'))[1])
        self.assertIn(f'register(c{first})', lines[0])
        self.assertIn(f'register(c{first + 1})', lines[0])


if __name__ == '__main__':
    unittest.main()
