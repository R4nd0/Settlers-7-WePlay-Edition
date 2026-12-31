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
                    and goal.findtext("Config/DecisionVariable") != "DefaultONE"
                    and float(goal.findtext("Config/MinValidity")) <= 1}  # the others only calculate
            extra = {name for name in high - set(style.core)
                     if not name.startswith(("Good", "Shared")) and not name.endswith("Early")}
            self.assertFalse(extra, folder)
            self.assertLessEqual(set(style.core), high, folder)

    def test_house_upgrades_before_the_street(self):
        import play_styles
        for folder in play_styles.STYLES:
            values = dict(re.findall(rb"<Name>(\w+)</Name>\s*<Value>([\d.]+)f?</Value>",
                                     self.pack.read(f"Config/AI/{folder}/Preferences.xml")))
            self.assertEqual(values[b"ResidenceUpgradeBPPrefValue"], b"0.985", folder)
            self.assertLess(values[b"StreetUpgradeBPPrefValue"], b"0.985", folder)
            # The prestige tree offers the house upgrade only after the builders' unlock.
            self.assertGreater(values[b"ConstructorBPPrefValue"], b"0.985", folder)

    def test_quests_are_wanted_and_other_readers_stay_calm(self):
        import play_styles
        for folder in play_styles.STYLES:
            calm = f"{folder}VPCalm"
            for prefix, variable, peak in (("QuestDrive", "VPRatio", "0.9"), (calm, calm, "0.35")):
                for policy in ("High", "Normal", "Low"):
                    goal = self.goals[folder][prefix + policy]
                    self.assertEqual(goal.findtext("Config/Policy"), policy)
                    self.assertGreater(float(goal.findtext("Config/MinValidity")), 1)  # never runs itself
                    self.assertEqual(goal.findtext("Config/DecisionVariable"), variable)
                    sets = {flv.findtext("Name"): flv.findtext("SetList/Set/Peak") for flv in goal.iter("FLV")}
                    self.assertEqual(sets[variable], peak)
                    terms = [term.text for term in goal.iter("Name") if "\\" in term.text]
                    self.assertEqual(terms, [r"DefaultONE\\On", variable + r"\\High"])
            functors = ET.fromstring(self.pack.read(f"Config/AI/{folder}/Functors.xml"))
            self.assertEqual({element.text for element in functors.iter("VPVariable")}, {calm}, folder)
            research = self.goals[folder].get("ResearchTech")
            if research is not None:
                self.assertEqual({element.text for element in research.iter("VPRatio")}, {calm}, folder)

    def test_only_merchants_save_wool_for_the_quest(self):
        for folder in ("Kingfredo", "QueenMarryX", "HighpriestFab", "LordGeorgeII", "LadyUte"):
            wool = re.findall(rb"<Name>WoolPrefStock</Name>\s*<Value>([\d.]+)f?</Value>",
                              self.pack.read(f"Config/AI/{folder}/Preferences.xml"))
            self.assertEqual(wool, [b"0.00" if folder in ("Kingfredo", "HighpriestFab") else b"30.00"], folder)

    def test_dead_goal_weights_are_gone_and_only_lady_ute_is_defensive(self):
        import play_styles
        for folder in play_styles.STYLES:
            names = re.findall(rb"<Name>([^<]+)</Name>", self.pack.read(f"Config/AI/{folder}/Preferences.xml"))
            self.assertFalse({n.decode() for n in names} & set(play_styles.DEAD_WEIGHTS), folder)
            self.assertEqual(len(names), len(set(names)), folder)
            setup = ET.fromstring(self.pack.read(f"Config/AI/{folder}/Functors.xml"))
            value = setup.findtext("./Functor[Type='CAnalyzeGenerals']/Config/Aggressive")
            self.assertEqual(value, "false" if folder == "LadyUte" else "true", folder)


# The pack digest of rc4.22; the pins of this branch are older.
RC422_PACK = "315eaae32e8dd54413d83eaff9136e1c87bfb367c609374490413979415598a1"


class ReleasePackTests(unittest.TestCase):
    """The installer builds its pack with ai_pack.py; it must contain what the lab measured."""

    def test_installers_ship_every_module_the_pack_imports(self):
        tools = Path(__file__).resolve().parents[1] / "tools"
        for name in ("installer/install.py", "gold/installer.py"):
            self.assertIn("'play_styles.py'", (tools / name).read_text(encoding="utf-8"), name)

    def test_off_is_the_released_pack_and_on_also_replaces_the_shared_goals(self):
        import ai_pack
        folder = source()
        shr = (folder / "Shr.bba").read_bytes()
        with mock.patch.dict(os.environ, {"WEPLAY_PLAY_STYLES": "0", "WEPLAY_REPLACE_SHARED_GOALS": "0"}):
            self.assertEqual(ai_pack.parts(shr)[0], {})
            self.assertEqual(ai_pack.digest(shr), RC422_PACK)
        with mock.patch.dict(os.environ, {"WEPLAY_PLAY_STYLES": "1"}):
            changed, added = ai_pack.parts(shr)
            self.assertTrue(changed)
            self.assertTrue(any("/Goals/Shared" in name for name in added))
            result = ai_pack.Archive(ai_pack.build(shr, (folder / "Interface.bba").read_bytes())[0])
            for name, data in {**changed, **added}.items():
                self.assertEqual(result.read(name), data, name)


if __name__ == "__main__":
    unittest.main()
