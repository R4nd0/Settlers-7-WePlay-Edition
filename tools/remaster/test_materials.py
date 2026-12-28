"""python tools/remaster/test_materials.py (no game data needed)"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import materials

# Own stand-in with the shape of the game's source: helpers first, then structures and programs.
SOURCE = '''
sampler2D g_NormalMap : register(s1);
float3 g_PSSunDirection : register(c5); float3 g_PSSunDiffuseColor : register(c6); float3 g_PSSunSpecularColor : register(c7); float3 g_PSSkyColor : register(c8);
float3 GetAmbientLight() { return g_PSSkyColor; }
float3 GetAmbientLight(float3 n) { return g_PSSkyColor * (n.z * .5f + .5f); }
float3 GetDiffuseLight(float3 n) { return g_PSSunDiffuseColor * saturate(dot(g_PSSunDirection, n)); }
float3 GetDiffuseLight(float3 l, float3 n) { return g_PSSunDiffuseColor * saturate(dot(l, n)); }
struct Wall { float4 m_Position : POSITION; float3 m_Tangent : TEXCOORD0; float3 m_Binormal : TEXCOORD1; float3 m_Normal : TEXCOORD2; float2 m_TexCoord0 : TEXCOORD3; };
float4 PSWall(Wall i) : COLOR { return float4(GetAmbientLight(i.m_Normal) + GetDiffuseLight(i.m_Normal), 1); }
'''


class MaterialTests(unittest.TestCase):
    def test_mist_of_the_game_stays_finite(self):
        files = {'A.inc': '#include "B.inc"\nx = pow(c, 2.0f);', 'B.inc': 'm = (1 + y) * pow(g_A   + g_B   * v.x, -1.5f);'}
        text = materials.flatten('A.inc', files.__getitem__)
        self.assertIn('min(pow(abs(g_A   + g_B   * v.x), -1.5f), 1e6f);', text)
        self.assertIn('x = pow(c, 2.0f);', text)

    def test_table_round_trip_and_damage(self):
        pairs, codes = {(b'a' * 32, b'b' * 32): (1, materials.ROCK), (b'c' * 32, b'b' * 32): (0, materials.STONE)}, [b'1234' * 4, b'5678' * 3]
        raw = materials.pack(pairs, codes)
        self.assertEqual(materials.unpack(raw), (pairs, codes))
        for damaged in (raw[:-1], raw[:-1] + b'x', b'x' + raw[1:], raw[:70] + b'x' + raw[71:]):
            with self.assertRaises(ValueError):
                materials.unpack(damaged)
        with self.assertRaises(ValueError):
            materials.pack({(b'a' * 32, b'b' * 32): (2, materials.ROCK)}, codes)
        with self.assertRaises(ValueError):
            materials.pack({(b'a' * 32, b'b' * 32): (0, 3)}, codes)

    def test_replacement_adds_only_its_own_registers(self):
        compiler, own = materials.Compiler(), materials.source_text()
        text = materials.compose(SOURCE, 'ATI', own, {'PSWall': ('Wall', materials.ROCK, materials.UV.format('9'))}, False)
        before, after = (materials.inspect(compiler.listing(compiler(text, name))) for name in ('PSWall', 'Remaster_PSWall'))
        self.assertEqual(set(after['samplers']) - set(before['samplers']), {12})
        self.assertEqual(set(after['constants']) - set(before['constants']), {216})

    def test_relief_moves_the_texture_and_keeps_to_its_registers(self):
        compiler, own = materials.Compiler(), materials.source_text()
        source = SOURCE.replace('float2 m_TexCoord0 : TEXCOORD3;', 'float2 m_TexCoord : TEXCOORD3; float3 m_View : TEXCOORD4;')
        source = source.replace('return float4(', 'return tex2D(g_NormalMap, i.m_TexCoord) + i.m_View.x * .001f + float4(')
        prepare = {name: ('Wall', materials.STONE, text) for name, text in (('PSWall', materials.ON_STONE), ('PSCut', materials.ON_CUT))}
        source += source[source.index('float4 PSWall('):].replace('PSWall', 'PSCut')
        text = materials.compose(source, 'ATI', own, prepare, '')
        found = {name: materials.inspect(compiler.listing(compiler(text, name))) for name in ('PSWall', 'Remaster_PSWall', 'Remaster_PSCut')}
        for name in ('Remaster_PSWall', 'Remaster_PSCut'):
            self.assertEqual(set(found[name]['samplers']) - set(found['PSWall']['samplers']), set())
            self.assertLessEqual({221, 222}, set(found[name]['constants']))
            self.assertLessEqual(set(found[name]['constants']) - set(found['PSWall']['constants']), {216, 221, 222})
            self.assertLess(found[name]['instructions'], 512)
        self.assertGreater(found['Remaster_PSWall']['instructions'], found['Remaster_PSCut']['instructions'])

    def test_forms_are_measured_with_the_player_colour(self):
        # Cloth in a player's colour is black in the picture; its stripes came out nearly black.
        for name, (_, _, before) in materials.PROGRAMS['Entity'].items():
            at, drawn = before.find('SurfacePlayer('), before.find('RemasterSurfaces(')
            self.assertEqual(at >= 0, 'PlayerColor' in name, name)
            self.assertTrue(at < drawn or drawn < 0 and at < 0, name)
        text = materials.source_text()
        body = text[text.index('void RemasterSurfaces('):text.index('// surfaces: end')]
        self.assertNotIn('tex2Dgrad(g_BaseMap', body)
        self.assertIn('SurfacePlayer(i.m_PlayerColor)', (materials.SOURCE.parent / 'remaster_units.hlsl').read_text('ascii'))

    def test_other_source_shape_is_refused(self):
        with self.assertRaises(ValueError):
            materials.compose('float4 x;', 'ATI', '', {}, False)

    def test_no_memory_in_the_compiler_is_no_final_failure(self):
        compiler = object.__new__(materials.Compiler)
        for code, wanted in ((0x8007000E, MemoryError), (0x80004005, ValueError)):
            compiler.dll = type('Dll', (), dict(D3DCompile=staticmethod(lambda *_, code=code: code - (1 << 32))))
            with self.assertRaises(wanted):
                compiler('', 'Main')

    def test_texture_is_flat_from_afar_and_repeats(self):
        import numpy as np
        image = materials.rock(256)
        self.assertLess(np.abs(image.reshape(-1, 4).mean(0) - 127.5).max(), 1.5)
        values = image.astype(int)
        inside, seam = np.abs(np.diff(values, axis=1)).mean((0, 1)), np.abs(values[:, 0] - values[:, -1]).mean(0)
        self.assertTrue((seam < inside * 2 + 2).all())
        chain = materials.chain(image)
        self.assertEqual(len(chain), sum((256 >> n) ** 2 * 4 for n in range(9)))
        self.assertTrue(all(abs(v - 127.5) <= 2 for v in chain[-4:]))
        self.assertTrue((image == materials.rock(256)).all())

    def test_ground_textures_keep_the_colour_and_repeat(self):
        import numpy as np
        for image in (materials.grass(256, strokes=1500), materials.soil(256, stones=160)):
            self.assertLess(np.abs(image.reshape(-1, 4).mean(0) - 127.5).max(), 1.5)
            values = image.astype(int)
            for axis in (0, 1):
                inside, seam = np.abs(np.diff(values, axis=axis)).mean((0, 1)), np.abs(np.take(values, 0, axis) - np.take(values, -1, axis)).mean(0)
                self.assertTrue((seam < inside * 2 + 2).all())
            chain = np.frombuffer(materials.chain(image, .4), np.uint8).reshape(-1, 4).astype(float)
            at = 0
            for n in range(9):  # every level keeps the mean: no brighter or darker ground with distance
                level = chain[at:at + (256 >> n) ** 2]
                at += len(level)
                self.assertLess(np.abs(level.mean(0) - 127.5).max(), 2)
            self.assertEqual(at, len(chain))

    def test_slope_directions_match_the_games_normal_maps(self):
        """First channel -dh/du, second +dh/dv: then d(first)/dv and d(second)/du run against each other."""
        import numpy as np
        image = materials.rock(256).astype(float)
        a, b = np.roll(image[..., 0], -1, 0) - np.roll(image[..., 0], 1, 0), np.roll(image[..., 1], -1, 1) - np.roll(image[..., 1], 1, 1)
        self.assertLess(np.corrcoef(a.ravel(), b.ravel())[0, 1], -.5)


if __name__ == '__main__':
    unittest.main()
