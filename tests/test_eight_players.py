"""Up to eight players: icons, colours, texts. S7_MENU_ARCHIVES: folder with Interface.bba files after the AI pack."""
import json
import os
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools/eight-players'), str(ROOT / 'tools/lan')]
import colour_icons  # noqa: E402
import interface_patch  # noqa: E402
import shr_patch  # noqa: E402

COLOURS = '<root>\r\n <NamedItems>\r\n' + ''.join(
    f'  <NamedItem>\r\n   <Name>{name}</Name>\r\n  </NamedItem>\r\n'
    for name in ('Grey', 'Red', 'Yellow', 'Green', 'Blue', 'Cyan', 'Magenta')) + ' </NamedItems>\r\n</root>\r\n'


class IconTests(unittest.TestCase):
    def test_places_do_not_overlap_and_stay_on_the_page(self):
        table, height = colour_icons.layout()
        used = set()
        for u, v, w, h in table.values():
            self.assertLessEqual(u + w, colour_icons.WIDTH)
            self.assertLessEqual(v + h, height)
            cells = {(x, y) for x in range(u, u + w) for y in range(v, v + h)}
            self.assertFalse(cells & used)
            used |= cells

    def test_png_round_trip(self):
        rows = [bytearray((x * 7 + y * 31) & 255 for x in range(8 * 4)) for y in range(5)]
        self.assertEqual(colour_icons.decode(colour_icons.encode(8, rows), 5), rows)

    def test_recolour_makes_orange_and_white_and_keeps_grey(self):
        six = [bytearray((*rgb, 255, 90, 90, 90, 128)) for rgb in
               ((255, 0, 0), (255, 255, 0), (0, 255, 0), (0, 255, 255), (0, 0, 255), (255, 0, 255))]
        orange, white = colour_icons.recolour(six)
        self.assertTrue(orange[0] > 200 and 90 < orange[1] < 170 and orange[2] < 60, list(orange[:3]))
        self.assertTrue(min(white[:3]) > 200)
        for row in (orange, white):
            self.assertTrue(all(abs(value - 90) <= 3 for value in row[4:7]))
            self.assertEqual(row[7], 128)


class SharedArchiveTests(unittest.TestCase):
    def test_two_colours_follow_the_seven_original_ones(self):
        text = shr_patch.colours(COLOURS.encode()).decode()
        self.assertEqual(text.count('<Name>'), 9)
        self.assertLess(text.index('Magenta'), text.index('Orange'))
        self.assertLess(text.index('Orange'), text.index('White'))
        self.assertTrue(text.endswith(' </NamedItems>\r\n</root>\r\n'))
        with self.assertRaises(ValueError):
            shr_patch.colours(text.encode())

    def test_texts_are_added_once_and_quoted(self):
        raw = shr_patch.add_texts(b'<root>\r\n</root>\r\n', {'WP_Lake': 'WP_See & Berg (4vs4)', 'A"B': 'x'})
        self.assertIn('<![CDATA[WP_See & Berg (4vs4)]]>'.encode(), raw)
        self.assertIn(b"<string id='A\"B' ", raw)
        self.assertTrue(raw.endswith(b'</root>\r\n'))
        with self.assertRaises(ValueError):
            shr_patch.add_texts(raw, {'WP_Lake': 'again'})
        with self.assertRaises(ValueError):
            shr_patch.add_texts(raw, {'C': 'a]]>b'})

    def test_every_filter_text_has_english(self):
        self.assertTrue(all('EN' in languages for languages in shr_patch.load_texts().values()))


class PackageTests(unittest.TestCase):
    def test_both_packages_carry_every_file_the_step_needs(self):
        import importlib.util
        import shutil
        import subprocess
        import tempfile
        def load(name, path):
            spec = importlib.util.spec_from_file_location(name, path)
            module = importlib.util.module_from_spec(spec)
            sys.path.insert(0, str(path.parent))
            spec.loader.exec_module(module)
            return module
        gold = load('eight_gold_installer', ROOT / 'tools/gold/installer.py').AI_PACK_TOOLS + ('lan/bba.py',)
        history = load('eight_history_install', ROOT / 'tools/installer/install.py').WEPLAY_AI_PACKAGE_TOOLS + (
            'multiplayer-resume/interface_patch.py',)  # shipped for the saves of History rooms
        catalogue = json.loads((ROOT / 'tools/mapsmith/recipes/maps.json').read_text(encoding='utf-8'))['maps']
        recipes = {'mapsmith/recipes/' + entry['recipe'] for entry in catalogue}
        for names in (gold, history):
            self.assertEqual({name for name in names if name.startswith('mapsmith/')},
                             recipes | {'mapsmith/mapsmith.exe', 'mapsmith/LICENSES.txt', 'mapsmith/recipes/maps.json'})
            with tempfile.TemporaryDirectory() as folder:
                for name in names:
                    source = ROOT / 'tools' / name
                    if source.is_file():  # the portraits lie in assets/modding
                        target = Path(folder, name)
                        target.parent.mkdir(parents=True, exist_ok=True)
                        shutil.copyfile(source, target)
                done = subprocess.run([sys.executable, '-I', '-B', '-c', 'import sys; sys.path.insert(0, sys.argv[1]); '
                                       'import eight_pack; eight_pack.texts()', str(Path(folder, 'eight-players'))],
                                      capture_output=True, text=True)
                self.assertEqual(done.returncode, 0, done.stderr[-600:])

    def test_a_generator_that_windows_refuses_to_start_is_named(self):
        import tempfile
        from unittest.mock import patch
        sys.path.insert(0, str(ROOT / 'tools/installer'))
        import desktop_backend
        import eight_pack
        import platform_standalone
        with tempfile.TemporaryDirectory() as folder, patch.object(eight_pack, 'Mapped') as archive, \
                patch.object(eight_pack.subprocess, 'run', side_effect=OSError(22, 'infected', 'mapsmith.exe', 225)):
            archive.return_value.__enter__.return_value.entries = {}
            with self.assertRaises(ValueError) as raised:
                eight_pack.build_maps('Maps.bba', folder)
            self.assertEqual(desktop_backend.error_code(raised.exception), 'map_builder_blocked')
            with self.assertRaises(platform_standalone.MapBuilderError) as raised:
                platform_standalone.require_helper(Path(folder, 'mapsmith.exe'), platform_standalone.MapBuilderError)
            self.assertEqual(desktop_backend.error_code(raised.exception), 'map_builder_blocked')


@unittest.skipUnless(os.environ.get('S7_MENU_ARCHIVES'), 'S7_MENU_ARCHIVES is not set')
class InterfaceTests(unittest.TestCase):
    def test_every_pattern_fits_and_every_changed_script_compiles(self):
        import lupa.lua51 as lupa
        lua = lupa.LuaRuntime(encoding='latin1').eval('function(s) return loadstring(s) end')
        table, _ = colour_icons.layout()
        for path in sorted(Path(os.environ['S7_MENU_ARCHIVES']).glob('*Interface.bba')):
            raw = path.read_bytes()
            before = interface_patch.Archive(raw)
            after = interface_patch.Archive(interface_patch.build(raw, table))
            changed = [name for name in before.entries if name.endswith(('.lua', '.xml')) and before.read(name) != after.read(name)]
            self.assertGreaterEqual(len(changed), 14, path.name)
            for name in changed:
                result = lua(after.read(name).decode('latin1'))
                self.assertTrue(callable(result), (path.name, name, result))


if __name__ == '__main__':
    unittest.main()
