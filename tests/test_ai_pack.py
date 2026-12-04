"""The WePlay AI pack. Set S7_INSTALLATION to a game folder (read only) to run it."""
import os
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "ai-modding"))


def archives(root):
    for base in ("Base/BBA", "Data/Base/BBA"):
        folder = Path(root) / base
        if folder.is_dir():
            files = {path.name.lower(): path for path in folder.iterdir()}
            if "shr.bba" in files and "interface.bba" in files:
                return files["shr.bba"].read_bytes(), files["interface.bba"].read_bytes()
    raise unittest.SkipTest("no Shr.bba/Interface.bba below S7_INSTALLATION")


@unittest.skipUnless(os.environ.get("S7_INSTALLATION"), "S7_INSTALLATION is not set")
class AiPackTests(unittest.TestCase):
    def test_pack_is_deterministic_complete_and_leaves_the_originals(self):
        import ai_pack
        from bba import Archive
        shr, interface = archives(os.environ["S7_INSTALLATION"])
        first, second = ai_pack.build(shr, interface), ai_pack.build(shr, interface)
        self.assertEqual(first, second)
        result, original = Archive(first[0]), Archive(shr)
        for name, data in ai_pack.contents(shr).items():
            self.assertEqual(result.read(name), data)
        for name, entry in original.entries.items():
            if entry.values[4] != 256:
                self.assertEqual(result.read(name), original.read(name))
        lua = Archive(first[1]).read("Script/profiles/ainames.lua")
        for name in ai_pack.manifest(shr)["profiles"]:
            self.assertIn(('SetAIProfileDisplayName("%s")' % name).encode(), lua)
        with self.assertRaises(ValueError):
            ai_pack.build(first[0], interface)


if __name__ == "__main__":
    unittest.main()
