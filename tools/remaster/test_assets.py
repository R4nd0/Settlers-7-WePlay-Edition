import hashlib
import struct
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).parent))
import assets_fixture as fixture
import assets_formats as formats
import assets_generate as generate
import assets_inventory as inventory
import assets_memory as memory
import assets_on12_bc7 as bc7
import assets_pack as packs


def dds(width, height, code, levels, body):
    head = bytearray(128)
    head[:4] = b'DDS '
    struct.pack_into('<7I', head, 4, 124, 0x1007, height, width, 0, 0, levels)
    struct.pack_into('<2I4s', head, 76, 32, 4, code)
    return bytes(head) + body


class FormatTest(unittest.TestCase):
    def test_level_sizes_and_identity_of_the_first_level(self):
        body = bytes(range(32)) + b'x' * 8
        data = dds(8, 8, b'DXT1', 2, body)
        info = formats.dds(data)
        self.assertEqual((info['width'], info['format'], info['sizes']), (8, 'DXT1', [32, 8]))
        self.assertEqual(formats.identity(info, data), hashlib.sha256(struct.pack('<II4s', 8, 8, b'DXT1') + body[:32]).hexdigest())
        # Other mips do not change it, other picture data does.
        self.assertEqual(formats.identity(info, data[:-8] + b'y' * 8), formats.identity(info, data))
        self.assertNotEqual(formats.identity(info, data[:128] + b'\xff' + data[129:]), formats.identity(info, data))

    def test_damaged_files_are_refused(self):
        for bad in (b'', b'DDS ' + b'\0' * 200, dds(8, 8, b'ZZZZ', 1, b'\0' * 64), dds(8, 8, b'DXT1', 1, b'\0' * 8), dds(0, 8, b'DXT1', 1, b'\0' * 64)):
            with self.assertRaises(ValueError):
                formats.dds(bad)

    def test_names(self):
        self.assertEqual(formats.family('X\\Textures\\Buildings\\B_Farm_D_l2.dds'), ('textures/buildings/b_farm_d', 2))
        self.assertEqual(formats.family('textures/water/ocean_n.dds'), ('textures/water/ocean_n', None))
        self.assertEqual([formats.role(n) for n in ('a_d', 'a_n', 'a_m_hr', 'a')], ['diffuse', 'normal', 'mask', 'other'])
        self.assertEqual([inventory.kind(n) for n in ('textures/buildings/a_d', 'textures/miller', 'textures/ocean_1', 'textures/gui/x')], ['buildings', 'units', 'water', 'ui'])


class PackTest(unittest.TestCase):
    def test_round_trip_and_damage(self):
        with tempfile.TemporaryDirectory() as folder:
            fixture.pack(Path(folder) / 'a')  # holds damaged entries on purpose
            with self.assertRaises((ValueError, KeyError)):
                packs.read(Path(folder) / 'a')
            data = fixture.dxt1(64, 1, 2)
            with packs.Writer(Path(folder) / 'b') as out:
                out.add('ab' * 32, 'DXT1', 64, 64, 7, data)
                out.add('ab' * 32, 'DXT1', 64, 64, 7, data)
                with self.assertRaises(ValueError):
                    out.add('cd' * 32, 'DXT1', 64, 64, 6, data)
            self.assertEqual(packs.read(Path(folder) / 'b'), [('ab' * 32, 'DXT1', 64, 64, 7, 0, len(data))])

    def test_a_failed_build_leaves_no_pack(self):
        with tempfile.TemporaryDirectory() as folder:
            with self.assertRaises(RuntimeError), packs.Writer(folder):
                raise RuntimeError
            self.assertFalse((Path(folder) / 'index.bin').exists())

    def test_block_chains_end_where_a_block_fits(self):
        self.assertEqual([packs.levels(c, 2048, 1024) for c in ('DXT1', 'BC5', 'BC7')], [12, 9, 9])


class MemoryTest(unittest.TestCase):
    def test_summary(self):
        mib = memory.MIB
        row = memory.summarize([(0, 10 * mib, 0x10000, 0), (10 * mib, 5 * mib, 0x1000, 0x20000), (15 * mib, 5 * mib, 0x2000, 0x20000), (20 * mib, 40 * mib, 0x10000, 0)])
        self.assertEqual((row['free'], row['largest_free'], row['free_blocks_over_16'], row['private_committed'], row['private_reserved']), (50, 40, 1, 5, 5))


class GenerateTest(unittest.TestCase):
    def setUp(self):
        self.picture = np.random.default_rng(7).random((16, 16, 3), dtype=np.float32)

    def test_enlarging_keeps_what_was_painted(self):
        four = lambda rgb: np.clip(rgb.repeat(4, 0).repeat(4, 1) * .8, 0, 1)  # a model that darkens
        soft = self.picture * .2 + .4
        result = generate.double(soft, four)
        self.assertEqual(result.shape, (32, 32, 3))
        self.assertLess(abs(float(result.mean() - soft.mean())), .01)

    def test_wrapped_resize_is_seamless(self):
        ramp = np.sin(np.arange(16) / 16 * 2 * np.pi, dtype=np.float32)[None, :, None].repeat(16, 0) / 2 + .5
        big = generate.resize(ramp, (32, 32))
        self.assertLess(float(np.abs(big[:, 0] - big[:, -1]).max()), float(np.abs(np.diff(big, axis=1)).max()) * 1.2)

    def test_hidden_colours_come_from_visible_neighbours(self):
        rgba = np.zeros((8, 8, 4), np.float32)
        rgba[:, :4] = (.2, .6, .1, 1)
        result = generate.fill(rgba)
        self.assertTrue(np.allclose(result, (.2, .6, .1), atol=1e-4))

    def test_score_tells_true_from_invented_detail(self):
        base = np.full((16, 16, 3), .5, np.float32)
        truth = base + (self.picture - .5) * .2
        invented = base + (np.random.default_rng(8).random((16, 16, 3)) - .5) * .2
        self.assertEqual((generate.compare(truth, truth, base)['gain'], generate.compare(truth, truth, base)['match']), (1, 1))
        self.assertLess(generate.compare(invented, truth, base)['gain'], 0)
        self.assertLess(generate.compare(invented, truth, base)['match'], .3)

    def test_only_the_same_picture_in_the_same_format_is_a_master(self):
        low, other = Image.new('RGBA', (64, 64), (90, 80, 70, 255)), Image.new('RGBA', (128, 128), (90, 88, 70, 255))
        same, one, five = low.resize((128, 128)), dict(format='DXT1'), dict(format='DXT5')
        self.assertTrue(generate.usable(one, one, low, same))
        self.assertFalse(generate.usable(one, five, low, same))
        self.assertFalse(generate.usable(one, one, low, other))


class RuntimeEditTest(unittest.TestCase):
    def test_context_must_be_unique(self):
        before = bc7.EDITS['src/9on12Adapter.cpp'][0][0].encode()
        self.assertIn(b'D3DFMT_BC7', bc7.patched('src/9on12Adapter.cpp', before))
        for raw in (b'', before * 2):
            with self.assertRaises(ValueError):
                bc7.patched('src/9on12Adapter.cpp', raw)


if __name__ == '__main__':
    unittest.main()
