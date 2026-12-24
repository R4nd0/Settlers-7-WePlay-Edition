"""Coverage map without game data: classes, flat programs, host edit."""
import struct
import tempfile
import unittest
from pathlib import Path

import coverage
import coverage_picture as picture

ROOT = Path(__file__).resolve().parents[2]


class Classes(unittest.TestCase):
    def test_programs_find_their_class(self):
        for name, label in {'Entity.DiffuseSpecularSkinningShader': 'plain moving models', 'Entity.DiffuseNormalSpecularSkinningShader': 'buildings and props with normals',
                            'Entity.SkinPlayerColorSkinningShader': 'people, skin', 'Entity.DetailDecalShader': 'roads and ground decals', 'Entity.WaterfallShader': 'waterfalls',
                            'Terrain.BaseShader': 'ground, base picture', 'Decal.PreviewInnerShader': 'border and grid marks', 'Entity.GlowPostShader': None,
                            'Terrain.BaseDepthShader': None}.items():
            self.assertEqual(coverage.kind(name), label, name)

    def test_colours_differ_from_each_other_and_from_grey(self):
        colours = [colour for _, colour, _ in coverage.CLASSES]
        self.assertEqual(len(set(colours)), len(colours))
        self.assertFalse(set(colours) & set(coverage.GREY.values()))

    def test_flat_program_keeps_alpha(self):
        # ps_3_0: dcl_texcoord v0; mov oC0, v0
        code = struct.pack('<8I', 0xFFFF0300, 0x0200001F, 0x80000005, 0x900F0000, 0x02000001, 0x800F0800, 0x90E40000, 0xFFFF)
        flat = coverage.tint(code, (255, 0, 0))
        words = struct.unpack(f'<{len(flat) // 4}I', flat)
        self.assertEqual((words[0], words[-1]), (0xFFFF0300, 0xFFFF))
        self.assertEqual(words[-4:-1], (0x02000001, 0x800F0800, 0x80E40000))     # the last write is the only one to the output
        self.assertEqual(words[-7:-4], (0x02000001, 0x80070000, 0xA0E400DF))     # colour without alpha
        self.assertEqual(words.count(0x800F0800), 1)


class Host(unittest.TestCase):
    def test_marker_fits_the_current_host(self):
        seen = {}

        def compiler(command, cwd, **_):
            for name in ('features', 'device'):
                seen[name] = (Path(cwd) / f'native/on12_spatial_hook_{name}.h').read_text('utf-8')
            return type('Result', (), dict(returncode=0))()
        original, picture.subprocess.run = picture.subprocess.run, compiler
        try:
            with tempfile.TemporaryDirectory() as folder:
                picture.host(Path(folder))
        finally:
            picture.subprocess.run = original
        self.assertIn('HookFeatures<MarkerFeature,', seen['features'])
        self.assertEqual(seen['device'].count('const Features::Draw features(d);'), (ROOT / 'native/on12_spatial_hook_device.h').read_text('utf-8').count('const Features::Draw features(d);') + 2)


if __name__ == '__main__':
    unittest.main()
