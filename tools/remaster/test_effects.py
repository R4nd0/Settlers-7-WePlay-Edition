"""python tools/remaster/test_effects.py (no game data needed)"""
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import effects

SKY = effects.SKY.read_text('ascii')
OWN = effects.SOURCE.read_text('ascii') + SKY
CLASS = (effects.ROOT / 'native/remaster_fx.h').read_text('ascii')
NAMES = {name: entry for *_, wanted in effects.PARTS.values() for name, entry in wanted.items()}


class EffectsTests(unittest.TestCase):
    def test_every_program_starts_from_the_game(self):
        for name, entry in {**NAMES, 'FxCloudCover': 'FxSkyCover', 'PSCloudCoverMain': 'FxCloudCover'}.items():
            body = re.search(rf'(?:half|float)4 {entry}\(\w+ i\) : COLOR\s*{{(.*?)}}\s*\n(?:half4|float4|#endif|$)', OWN, re.S)[1]
            self.assertRegex(body.strip(), rf'^((half|float)4 c = {name}\(i\);|return FxParticle\(i, {name}\(i\), (1|GetSoftParticleContrast\(i\.m_TexCoord1\))\);)')
        self.assertNotRegex(OWN, r'\bclip\s*\(|\bdiscard\b')

    def test_registers_match_the_class_and_stay_free_of_other_owners(self):
        used = sorted(int(n) for n in re.findall(r'register\(c(\d+)\)', OWN))
        first, count = (int(re.search(rf'\b{name} = (\d+)', CLASS)[1]) for name in ('FirstConstant', 'Constants'))
        self.assertEqual(used, list(range(first, first + count)))
        self.assertLessEqual(set(used), set(effects.CONSTANTS))
        self.assertLess(max(effects.CONSTANTS), 196)           # c196 and up: other parts of the remaster
        self.assertNotIn('register(s', OWN)                    # no sampler of its own

    def test_added_light_covers_only_as_far_as_it_is_bright(self):
        # Flames are drawn on black, opaque cards; their alpha once darkened a rectangle around every fire.
        body = OWN[OWN.index('float4 FxParticle('):OWN.index('float4 FxParticlePlain')]
        self.assertRegex(body, r'if \(g_FxDraw\.w > \.5f\)\s*{\s*float3 light = saturate\(c\.rgb\) \* saturate\(c\.a\);')
        self.assertIn('blend == D3DBLEND_ONE && source == D3DBLEND_SRCALPHA ? 1.f : 0.f', CLASS)

    def test_the_groups_match_the_class(self):
        self.assertIn(f'Particle = {effects.PARTICLE}, Fullscreen = {effects.FULLSCREEN};', CLASS)
        self.assertEqual({group for _, _, group, _ in effects.PARTS.values()}, {effects.PARTICLE, effects.FULLSCREEN})

    def test_source_inside_a_library(self):
        self.assertEqual(effects.embedded(b'x SOURCECODE=$TAG{ one } two }$TAG rest'), ' one } two ')


if __name__ == '__main__':
    unittest.main()
