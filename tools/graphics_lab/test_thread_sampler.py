import os
import unittest
from unittest import mock

from tools.graphics_lab import dxwrapper, thread_sampler


class SamplerTests(unittest.TestCase):
    def test_locate_attributes_addresses_to_modules(self):
        table = [(0x400000, 0x1000000, 'settlers7r.exe'), (0x6f000000, 0x80000, 'd3d9on12.dll')]
        self.assertEqual(thread_sampler.locate(table, 0x53AC40), ('settlers7r.exe', 0x13AC40))
        self.assertEqual(thread_sampler.locate(table, 0x6f0555b1), ('d3d9on12.dll', 0x555b1))
        self.assertEqual(thread_sampler.locate(table, 0x10), (None, None))
        self.assertEqual(thread_sampler.locate(table, 0x6f080000), (None, None))  # one past the end

    def test_wow64_context_layout(self):
        # Offsets of the fields the sampler reads (WOW64_CONTEXT, winnt.h).
        self.assertEqual(thread_sampler.WOW64_CONTEXT.Eip.offset, 0xB8)
        self.assertEqual(thread_sampler.WOW64_CONTEXT.Esp.offset, 0xC4)
        self.assertEqual(thread_sampler.c.sizeof(thread_sampler.WOW64_CONTEXT), 0x2CC)


class DxwrapperLabSwitchTests(unittest.TestCase):
    def test_defaults_unchanged(self):
        with mock.patch.dict(os.environ, {}, clear=False):
            os.environ.pop('S7_LAB_FRAME_LIMIT', None); os.environ.pop('S7_LAB_FORCE_VSYNC', None)
            ini = dxwrapper.configuration(dxwrapper.MODES[2])
        self.assertIn(b'LimitPerFrameFPS=60\n', ini)
        self.assertNotIn(b'ForceVsyncMode', ini)

    def test_overrides_and_validation(self):
        with mock.patch.dict(os.environ, {'S7_LAB_FRAME_LIMIT': '0', 'S7_LAB_FORCE_VSYNC': '2'}):
            ini = dxwrapper.configuration(dxwrapper.MODES[2])
        self.assertIn(b'LimitPerFrameFPS=0\n', ini)
        self.assertTrue(ini.endswith(b'ForceVsyncMode=2\n'))
        for key, value in (('S7_LAB_FRAME_LIMIT', '-1'), ('S7_LAB_FRAME_LIMIT', '1001'), ('S7_LAB_FRAME_LIMIT', 'x'),
                           ('S7_LAB_FORCE_VSYNC', '3'), ('S7_LAB_FORCE_VSYNC', '')):
            with mock.patch.dict(os.environ, {key: value}), self.assertRaises(ValueError):
                dxwrapper.configuration(dxwrapper.MODES[2])


if __name__ == '__main__':
    unittest.main()
