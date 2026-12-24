"""python tools/remaster/test_particles.py (no game data needed)"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import particles


class ParticleTests(unittest.TestCase):
    def setUp(self):
        self.text = particles.SOURCE.read_text('ascii')

    def test_programs_use_only_what_the_game_has_bound(self):
        made = particles.programs()
        self.assertEqual(set(made), {'Particle'})
        for _, used in made.values():
            self.assertEqual(set(used['samplers']), particles.SAMPLERS)
            self.assertEqual(set(used['constants']), particles.CONSTANTS)

    def test_a_foreign_register_is_refused(self):
        for old, new in (('register(s1)', 'register(s12)'), ('register(c74)', 'register(c216)')):
            self.assertEqual(self.text.count(old), 1)
            with self.assertRaises(ValueError):
                particles.programs(self.text.replace(old, new))

    def test_fade_lengths(self):
        """The rule of the program, with its own numbers: never shorter than the game's, flames untouched."""
        import re
        width, stretch = (float(re.search(rf'#define {n} ([\d.]+)f', self.text)[1]) for n in ('WIDTH', 'STRETCH'))
        self.assertIn('g_Lit.x > 0 ? min(g_Depth.x, max(g_Depth.x / STRETCH, g_Camera.w / WIDTH)) : g_Depth.x', self.text)
        far = 100000
        for game, expected in ((6, 48), (30, 240), (60, 250), (100, 250), (1500, 1500)):  # seen in the game, cm
            own = far / game
            self.assertAlmostEqual(far / min(own, max(own / stretch, far / width)), expected)


if __name__ == '__main__':
    unittest.main()
