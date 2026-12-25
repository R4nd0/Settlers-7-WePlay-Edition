"""The loading patch on authored text only; no build, GPU or game."""
from pathlib import Path
import tempfile
import unittest

from . import on12_loading_patch as loading, on12_runtime_build as build


class Tests(unittest.TestCase):
    def text(self, name, line='\n'):
        return line.join(['// before', *(before.rstrip('\n').replace('\n', line) for before, _ in loading.EDITS[name]), '// after', '']).encode()

    def test_every_edit_applies_once_and_keeps_line_ends(self):
        for name, edits in loading.EDITS.items():
            for line in ('\n', '\r\n'):
                with self.subTest(name=name, line=line):
                    value = loading.patched(name, self.text(name, line)).decode()
                    for _, after in edits:
                        self.assertEqual(value.count(after.replace('\n', line)), 1)
                    if line == '\r\n':
                        self.assertEqual(value.count('\n'), value.count('\r\n'))

    def test_missing_or_double_context_is_refused(self):
        for name in loading.EDITS:
            for raw in (b'// other source\n', self.text(name) * 2):
                with self.subTest(name=name), self.assertRaises(ValueError):
                    loading.patched(name, raw)

    def test_apply_writes_both_libraries_and_never_overwrites(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for name in [*loading.EDITS, *loading.ADDED]:
                (root / 'sources' / name).parent.mkdir(parents=True, exist_ok=True)
            for name in loading.EDITS:
                (root / 'sources' / name).write_bytes(self.text(name))
            loading.apply(root)
            for name, original in loading.ADDED.items():
                self.assertEqual((root / 'sources' / name).read_bytes(), (loading.ROOT / original).read_bytes())
            for name in loading.EDITS:
                (root / 'sources' / name).write_bytes(self.text(name))
            with self.assertRaises(ValueError):
                loading.apply(root)

    def test_only_the_product_runtime_is_bound_to_it(self):
        self.assertTrue(set(loading.INPUTS) <= set(build.project_inputs('product')))
        for variant in [v for v in build.VARIANTS if v != 'product']:
            self.assertFalse(set(loading.INPUTS) & set(build.project_inputs(variant)))


if __name__ == '__main__':
    unittest.main()
