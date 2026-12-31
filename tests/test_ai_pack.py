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


class PinFileTests(unittest.TestCase):
    def test_every_pin_pair_sits_under_its_archive_and_follows_the_current_menu_patch(self):
        # rc4.17-dev.2 lab: two pairs written next to "interface" were never read,
        # and the installer refused every History copy (ai_pack_source_changed).
        import ai_pack
        sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "installer"))
        import install
        editions = ai_pack.pins()["editions"]
        for edition, pinned in editions.items():
            self.assertEqual(set(pinned), {"folder", "interface", "shr", "videos"}, edition)
        history = editions["history"]["interface"]
        self.assertIn(install.BOARD_RECOVERY_ARCHIVE, history)
        self.assertEqual(len(set(history.values())), len(history))
        self.assertEqual(install.weplay_ais_input(Path(__file__).resolve().parents[1] / "tools",
                                                  history[install.BOARD_RECOVERY_ARCHIVE]),
                         install.BOARD_RECOVERY_ARCHIVE)


@unittest.skipUnless(os.environ.get("S7_INSTALLATION"), "S7_INSTALLATION is not set")
class AiPackTests(unittest.TestCase):
    def test_pack_is_deterministic_complete_and_leaves_the_originals(self):
        import ai_pack
        from bba import Archive
        shr, interface = archives(os.environ["S7_INSTALLATION"])
        first, second = ai_pack.build(shr, interface), ai_pack.build(shr, interface)
        self.assertEqual(first, second)
        result, original = Archive(first[0]), Archive(shr)
        changed, added = ai_pack.parts(shr)
        for name, data in {**changed, **added}.items():
            self.assertEqual(result.read(name), data)
        # Shared goals leave reach; the original AIs get them as own copies (tests/test_play_styles.py).
        self.assertTrue(all(name.startswith("Config/AI/Shared/Goals/") for name in changed))
        for name, entry in original.entries.items():
            if entry.values[4] != 256 and name not in changed:
                self.assertEqual(result.read(name), original.read(name))
        lua = Archive(first[1]).read("Script/profiles/ainames.lua")
        for name in ai_pack.manifest(shr)["profiles"]:
            self.assertIn(('SetAIProfileDisplayName("%s")' % name).encode(), lua)
        with self.assertRaises(ValueError):
            ai_pack.build(first[0], interface)


@unittest.skipUnless(os.environ.get("S7_RELEASE_COPY"), "S7_RELEASE_COPY is not set")
class InstallerStepTests(unittest.TestCase):
    """S7_RELEASE_COPY: a game copy prepared by the current release (read only), Gold or History."""

    def test_installer_applies_the_pinned_pack_and_refuses_other_inputs(self):
        import hashlib
        import shutil
        import tempfile
        import ai_pack
        root = Path(os.environ["S7_RELEASE_COPY"])
        edition = "gold" if (root / "Data/Base/BBA").is_dir() else "history"
        folder = ai_pack.pins()["editions"][edition]["folder"]
        with tempfile.TemporaryDirectory() as temporary:
            target = Path(temporary) / folder
            target.mkdir(parents=True)
            for path in (root / folder).iterdir():
                if path.name.lower() in ("shr.bba", "interface.bba", "videos3.bba", "gfx.bba", "maps.bba"):
                    shutil.copyfile(path, target / path.name)
            if edition == "history":
                sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "installer"))
                import install
                recorded = {}
                written = install.apply_weplay_ais(Path(__file__).resolve().parents[1] / "tools", Path(temporary),
                                                   lambda path, digest: recorded.setdefault(path.name, digest))
            else:
                written = ai_pack.apply(Path(temporary), edition)
            expected = ai_pack.installed_digests(edition)
            files = {path.name.lower(): path for path in target.iterdir()}
            self.assertEqual(hashlib.sha256(files["interface.bba"].read_bytes()).hexdigest(), expected["interface"])
            self.assertEqual(hashlib.sha256(files["shr.bba"].read_bytes()).hexdigest(), expected["shr"])
            self.assertEqual(hashlib.sha256(files["videos3.bba"].read_bytes()).hexdigest(), expected["videos"])
            self.assertEqual(sorted(written.values()), sorted(expected.values()))
            with self.assertRaises(ValueError):  # already installed: the inputs no longer match the pins
                ai_pack.apply(Path(temporary), edition)


if __name__ == "__main__":
    unittest.main()
