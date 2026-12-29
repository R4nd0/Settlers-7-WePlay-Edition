"""The play styles of the WePlay AIs. Set S7_INSTALLATION to a game folder (read only), or S7_AI_SOURCE to a
folder with the original Shr.bba and Interface.bba, to check the finished pack."""
import os
from pathlib import Path
import re
import sys
import tempfile
import unittest
from unittest import mock
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "ai-modding"))


def source():
    root = os.environ.get("S7_AI_SOURCE")
    if root:
        return Path(root)
    for base in ("Data/Base/BBA", "Base/BBA"):
        folder = Path(os.environ.get("S7_INSTALLATION", "")) / base
        if os.environ.get("S7_INSTALLATION") and folder.is_dir():
            return folder
    raise unittest.SkipTest("neither S7_AI_SOURCE nor S7_INSTALLATION is set")


class TableTests(unittest.TestCase):
    def test_styles_cover_the_five_ais_and_do_not_contradict_themselves(self):
        import play_styles
        import weplay_ais
        self.assertEqual(set(play_styles.STYLES), {"Kingfredo", *(p.folder for p in weplay_ais.PROFILES)})
        for folder, style in play_styles.STYLES.items():
            self.assertFalse(set(style.core) & set(style.drop), folder)
            self.assertLessEqual(len(style.core), 7, folder)
            self.assertFalse(set(style.preferences) & set(play_styles.DEAD_WEIGHTS), folder)
        self.assertEqual([f for f, s in play_styles.STYLES.items() if not s.aggressive], ["LadyUte"])


class PackTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        import build_kingfredo
        folder = source()
        cls.original = build_kingfredo.Archive((folder / "Shr.bba").read_bytes())
        work = build_kingfredo.ROOT / "work"  # the build renames within one drive
        work.mkdir(exist_ok=True)
        cls.temp = tempfile.TemporaryDirectory(prefix="play-styles-", dir=work)
        cls.addClassCleanup(cls.temp.cleanup)
        with mock.patch.dict(os.environ, {"WEPLAY_PLAY_STYLES": "1"}):
            build_kingfredo.build(folder, Path(cls.temp.name) / "pack")
        cls.pack = build_kingfredo.Archive((Path(cls.temp.name) / "pack" / "Shr.bba").read_bytes())
        cls.goals = {}
        for name in cls.pack.entries:
            match = re.fullmatch(r"Config/AI/(\w+)/Goals/(\w+)\.xml", name)
            if match:
                cls.goals.setdefault(match[1], {})[match[2]] = ET.fromstring(cls.pack.read(name))

    def test_no_goal_runs_twice(self):
        # The game loads Shared and the strategy; the shared one of an own goal must be out of reach.
        for folder in ("Kingfredo", "QueenMarryX", "HighpriestFab", "LordGeorgeII", "LadyUte"):
            for name in set(self.goals[folder]) & set(self.goals["Shared"]):
                self.assertEqual(self.goals["Shared"][name].findtext("Config/MinValidity"), "99", (folder, name))
            boosts = [name for name, goal in self.goals[folder].items()
                      if goal.find("PlanList/Plan[@classname='EAI::CPlanFoodBoost']") is not None]
            self.assertEqual(boosts, ["FoodBoost"], folder)

    def test_original_ais_keep_every_shared_goal(self):
        prefix = "Config/AI/Shared/Goals/"
        for name in self.original.entries:
            if not name.startswith(prefix) or not name.endswith(".xml") or self.original.entries[name].values[4] == 256:
                continue
            goal = name.removeprefix(prefix)
            if self.pack.read(name) == self.original.read(name):
                continue
            for folder in ("TradeCleric", "MilitaryTradeCleric", "Trade"):
                own = f"Config/AI/{folder}/Goals/{goal}"
                kept = own if own in self.original.entries else f"Config/AI/{folder}/Goals/Shared{goal}"
                self.assertIn(self.pack.read(kept), (self.original.read(name), self.pack.read(own) if kept == own else b""))

    def test_only_the_style_is_high(self):
        import play_styles
        for folder, style in play_styles.STYLES.items():
            high = {name for name, goal in self.goals[folder].items()
                    if goal.findtext("Config/Policy") == "High"
                    and goal.findtext("Config/DecisionVariable") != "DefaultONE"}
            extra = {name for name in high - set(style.core)
                     if not name.startswith(("Good", "Shared")) and not name.endswith("Early")}
            self.assertFalse(extra, folder)
            self.assertLessEqual(set(style.core), high, folder)

    def test_dead_goal_weights_are_gone_and_only_lady_ute_is_defensive(self):
        import play_styles
        for folder in play_styles.STYLES:
            names = re.findall(rb"<Name>([^<]+)</Name>", self.pack.read(f"Config/AI/{folder}/Preferences.xml"))
            self.assertFalse({n.decode() for n in names} & set(play_styles.DEAD_WEIGHTS), folder)
            self.assertEqual(len(names), len(set(names)), folder)
            setup = ET.fromstring(self.pack.read(f"Config/AI/{folder}/Functors.xml"))
            value = setup.findtext("./Functor[Type='CAnalyzeGenerals']/Config/Aggressive")
            self.assertEqual(value, "false" if folder == "LadyUte" else "true", folder)


if __name__ == "__main__":
    unittest.main()
