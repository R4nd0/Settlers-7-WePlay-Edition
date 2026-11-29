"""Shader interface admission and archive guards; authored bytecode only."""
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from . import on12_motion_scene as scene


def code(vertex,semantic=0,mask=0x30000):
    register=scene.vertex.register(scene.vertex.OUTPUT if vertex else scene.vertex.INPUT,0)|mask
    return struct.pack('<5I',0xfffe0300 if vertex else 0xffff0300,0x0200001f,0x80000005|(semantic<<16),register,0xffff)


class Tests(unittest.TestCase):
    def test_pixel_inputs_must_be_supplied_by_the_original_vertex_program(self):
        self.assertTrue(scene.compatible(code(True),code(False)))
        self.assertFalse(scene.compatible(code(True),code(False,semantic=1)))
        self.assertFalse(scene.compatible(code(True),code(False,mask=0x70000)))

    def test_native_aliases_cannot_select_different_previous_programs(self):
        pair=scene.assets.Pair(code(True),code(False),code(True),code(False),1,222,223)
        self.assertEqual(scene.unique([pair,pair]),[pair])
        conflict=scene.assets.Pair(pair.vertex,pair.pixel,code(True,semantic=1),pair.combined_pixel,1,222,223)
        with self.assertRaisesRegex(ValueError,'Ambiguous'):scene.unique([pair,conflict])

    def test_archive_identity_is_checked_before_compilation_or_output(self):
        with tempfile.TemporaryDirectory(dir=scene.recover.ROOT/'work')as directory:
            root=Path(directory);archive=root/'authored.bba';archive.write_bytes(b'not a game archive')
            with patch.object(scene.previous,'compile_previous')as compile_previous:
                with self.assertRaisesRegex(ValueError,'identity'):scene.prepare(archive,root/'out','0'*64)
                compile_previous.assert_not_called()
            self.assertFalse((root/'out').exists())

    def test_unknown_flavor_and_malformed_pin_do_not_read_an_archive(self):
        with patch.object(Path,'open')as opened:
            with self.assertRaises(ValueError):scene.prepare('unused','unused','bad')
            with self.assertRaises(ValueError):scene.prepare('unused','unused','0'*64,'invented')
            opened.assert_not_called()


if __name__=='__main__':unittest.main()
