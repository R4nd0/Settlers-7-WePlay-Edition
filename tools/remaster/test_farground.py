"""python tools/remaster/test_farground.py (no game data needed)"""
import re
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_data
import farground
import materials

ROOT = farground.ROOT
OWN = farground.SOURCE.read_text('ascii')
CLASS = (ROOT / 'native/remaster_farground.h').read_text('ascii')
FEATURE = (ROOT / 'native/on12_spatial_hook_farground.h').read_text('ascii')


class FarGroundTests(unittest.TestCase):
    def test_registers_match_the_class_and_stay_free_of_other_owners(self):
        used = sorted(int(n) for n in re.findall(r'register\(c(\d+)\)', OWN))
        first, count = (int(re.search(rf'\b{name} = (\d+)', CLASS)[1]) for name in ('FirstConstant', 'Constants'))
        self.assertEqual(used, [186, 187, *range(first, first + count), int(re.search(r'MapConstant = (\d+)', CLASS)[1])])
        self.assertEqual(used, list(farground.CONSTANTS))
        self.assertEqual(re.findall(r'register\(s(\d+)\)', OWN), [str(farground.SAMPLER)])
        self.assertIn(f'LandSampler = {farground.SAMPLER};', CLASS)
        for name in ('material', 'water', 'foliage'):
            other = (ROOT / f'native/remaster_{name}.hlsl').read_text('ascii')
            taken = set(re.findall(r'register\((\w+)\)', other))
            # The near ground reads the height line that the base ground has set in the same frame; nothing else is shared.
            shared = {'c199', 'c203'} if name == 'material' else set()
            self.assertEqual(({f'c{n}' for n in used if n not in (186, 187)} | {f's{farground.SAMPLER}'}) & taken, shared)
        host = (ROOT / 'native/remaster_material.h').read_text('utf-8')
        self.assertIn('constexpr UINT FirstConstant = 216;', host)
        self.assertEqual(re.findall(r'SetPixelShaderConstantF\((\w+)', host), ['FirstConstant'])

    def test_the_replacement_never_writes_alpha_or_discards(self):
        self.assertNotRegex(OWN, r'\b(clip|discard)\b')
        self.assertIn('return float4(FarColour(c.rgb), c.a);', OWN)

    def test_the_host_reads_the_main_pass_before_any_replacement(self):
        """The base ground anchors the main colour pass and the sun: DrawHooks must see the game's own pair."""
        from tools.graphics_lab import on12_reactive_sources as sources
        self.assertEqual(sources.ANCHOR, 2)
        device = (ROOT / 'native/on12_spatial_hook_device.h').read_text('ascii')
        for name in ('SceneDraw', 'SceneDrawIndexed'):
            body = re.search(rf'HRESULT STDMETHODCALLTYPE {name}\(.*?(?=\nHRESULT STDMETHODCALLTYPE)', device, re.S)[0]
            self.assertLess(body.index('DrawHooks(d);'), body.index('const Features::Draw features(d);'))
            self.assertLess(body.index('DrawHooks(d);'), body.index('const CardsDraw card(d);'))
            # Put back at the end of this block; the draws of the tree cards wrap it and are put back after it.
            self.assertRegex(body, r'\{(?:const CardsDraw card\(d\);)?const Features::Draw features\(d\);const FogDraw fog\(d\);const StartScope inner\(StartPart::DrawD3d\);hr=SceneOriginal')
        self.assertIn('farground.End(context->NativeDevice())', FEATURE)
        self.assertNotRegex(FEATURE, r'\bd->Set')               # never through the hooked device: its caches would change

    def test_the_picture_repeats_and_keeps_the_mean(self):
        import numpy as np
        raw = farground.texture()
        magic, size, levels = struct.unpack_from('<8s2I', raw)
        self.assertEqual((magic, size, 1 << (levels - 1)), (b'S7ROCK01', farground.SIZE, farground.SIZE))
        self.assertEqual(len(raw), 16 + sum((size >> n) ** 2 * 4 for n in range(levels)))
        image = np.frombuffer(raw, np.uint8, size * size * 4, 16).reshape(size, size, 4).astype(float)
        self.assertLess(abs(image.mean((0, 1)) - 127.5).max(), 2)
        for axis in (0, 1):
            inside = np.abs(np.diff(image, axis=axis)).mean()
            self.assertLess(np.abs(np.take(image, 0, axis) - np.take(image, -1, axis)).mean(), inside * 1.4)
        self.assertEqual(set(raw[-4:]) - {127, 128}, set())     # the last level is neutral: no tint far away

    def test_the_map_edge_reads_no_colour_of_the_opposite_side(self):
        """FarInside as the source has it: one filter width inside at the edge, unchanged further in, never backwards."""
        import numpy as np
        body = re.search(r'float2 FarInside.*?\n\}', OWN, re.S)[0]
        self.assertIn('far = abs(place - half_), move = max(0, far - half_ + wide + .75f * (half_ - far));', body)
        for share, wide in ((s, w) for s in (.5, .875, 1) for w in (.5 / 1024, .004, .02)):
            place, half = np.linspace(0, share, 100001), share / 2
            far = np.abs(place - half)
            moved = place + np.where(place < half, 1, -1) * np.maximum(0, far - half + wide + .75 * (half - far))
            self.assertAlmostEqual(moved[0], wide)
            self.assertAlmostEqual(moved[-1], share - wide)
            self.assertGreater(np.diff(moved).min(), 0)
            inner = far < half - 4 * wide - 1e-9
            self.assertLess(np.abs(moved - place)[inner].max(), 1e-12)
        for name, moved in (('PSMainBase', 'FarInsideTile(i.m_TexCoord.zw, i.m_TexCoord.xy)'), ('PS_MainZero', 'FarInside(i.m_TexCoord.zw)'), ('PSBorderMain', 'FarInside(i.m_TexCoord.zw)')):  # a near tile has a picture of its own
            self.assertIn(moved, farground.PROGRAMS[name][1])

    def test_both_forms_are_built_and_the_parts_are_listed(self):
        one = materials.pack({(b'v' * 32, b'p' * 32): (0, farground.GROUP)}, [b'full', b'lite'])
        self.assertEqual(materials.unpack(one)[1], [b'full', b'lite'])
        self.assertIn('p.program >= h.programs / 2 || (p.group != %d && p.group != %d && p.group != %d)' % (farground.GROUP, *farground.PICTURE.values()), CLASS)
        for name in ('farground.bin', 'farground-land.bin'):
            self.assertIn('L"\\\\' + build_data.PARTS[name].target + '"', FEATURE)


if __name__ == '__main__':
    unittest.main()
