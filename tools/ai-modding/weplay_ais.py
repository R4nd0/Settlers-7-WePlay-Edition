"""The WePlay AI profiles that ship next to Kingfredo.

Each profile is a folder under Config/AI/ built from an original strategy
folder by its own module in tools/ai-modding/ais/. A module defines

    BASE = 'TradeCleric'          # original folder under Config/AI/ to start from
    REVISION = 1                  # raise with every strategy change
    def strategy(archive, files): # files: {relative name: bytes} copied from BASE
        ...                       # change, add or remove files and return the dict

Relative names are paths inside the profile folder, such as
'Preferences.xml' or 'Goals/ResearchTech.xml'. Every file must be XML that
parses. Strategies are XML only, so they run identically on every client of
a multiplayer game. Helpers such as replace_xml, preference, add_preferences
and prioritize_workshop can be imported from build_kingfredo.

build_kingfredo.py adds every profile listed here, with its portrait, to the
same archive pair as Kingfredo.
"""
from dataclasses import dataclass
import os
import importlib
from pathlib import Path
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


@dataclass(frozen=True)
class AiProfile:
    slug: str
    name: str
    folder: str
    portrait_index: int
    castle: str  # a castle design in Config/Castles.xml (castle forge)
    description_index: int  # reuses an original AI description text

    @property
    def portrait_entry(self):
        return f'Graphics/Textures/GUI/{self.slug}_portrait.png'

    @property
    def portrait_source(self):
        return ROOT / f'assets/modding/{self.slug}_portrait.png'

    def module(self):
        return importlib.import_module(f'ais.{self.slug}')


# Portrait index 22 belongs to Kingfredo (castle Grimhold, base type 05). Each
# WePlay AI gets its own original castle design on a different base type:
# Graubart (01, church parts), Herrmann (03, gargoyles and arrow slits), Muntz
# (04, trade windows) and Ramirez (02, walls and shields). The description indices reuse the
# original texts whose lobby icons show the focus order (from the original ainames.lua):
# 3 ClericTrade (research, trade), 11 MilitaryCleric (military, research), 7 TradeMilitary
# (trade, military), 8 ClericMilitary (research, military; Kingfredo).
PROFILES = (
    AiProfile('queen_marry_x', 'Queen Marry X', 'QueenMarryX', 23, 'Graubart', 3),
    AiProfile('highpriest_fab', 'Highpriest Fab', 'HighpriestFab', 24, 'Herrmann', 11),
    AiProfile('lord_george_ii', 'Lord George II', 'LordGeorgeII', 25, 'Muntz', 7),
    AiProfile('lady_ute', 'Lady Ute', 'LadyUte', 26, 'Ramirez', 7),
)


def copy_folder(archive, base):
    prefix = f'Config/AI/{base}/'
    files = {name.removeprefix(prefix): archive.read(name)
             for name, entry in archive.entries.items()
             if name.startswith(prefix) and entry.values[4] != 256}
    if not files or not all(name.endswith('.xml') for name in files):
        raise ValueError(f'Unexpected original strategy folder: {base}')
    return files


def strategy_files(archive, profile):
    """The profile's files under Config/AI/<folder>/, checked."""
    import build_kingfredo  # imports this module itself
    import play_styles
    module = profile.module()
    files = module.strategy(archive, copy_folder(archive, module.BASE))
    # Shared rules (build_kingfredo): training reserves below the starting stock;
    # an AI with a branch office goal places it with triple significance.
    files['Preferences.xml'] = build_kingfredo.cap_training_reserves(files['Preferences.xml'])
    if 'Goals/BranchOfficeLvl0.xml' in files:
        files['Preferences.xml'] = build_kingfredo.add_goal_weights(
            files['Preferences.xml'], {'BranchOfficeLvl0': '3.0f'})
    weights = getattr(module, 'VP_GOAL_WEIGHTS', None)
    if weights:
        files['Preferences.xml'] = build_kingfredo.add_goal_weights(files['Preferences.xml'], weights)
    files['Preferences.xml'] = build_kingfredo.apply_owner_settings(profile.folder, files['Preferences.xml'])
    build_kingfredo.apply_owner_goals(profile.folder, files, archive)
    files['Functors.xml'] = build_kingfredo.attacking_generals(files['Functors.xml'])
    files['Goals/GoodPlainFood.xml'] = build_kingfredo.fish_first(archive)
    # Building material: up to three stonecutters always producing (Lord George II has his own).
    if not any(name.endswith('Stone.xml') for name in files):
        files[f'Goals/{profile.folder}Stone.xml'] = build_kingfredo.stone_goal(archive)
    files.update(build_kingfredo.material_goals(archive, profile.folder))
    files.update(build_kingfredo.late_material_goals(archive, profile.folder))
    files.update(build_kingfredo.early_iron(archive, profile.folder,
                                            books=profile.folder in ('HighpriestFab', 'QueenMarryX'),
                                            # lab only: WEPLAY_EARLY_GOLDSMITH=1 (early goldsmith, not used in play)
                                            goldsmith=os.environ.get('WEPLAY_EARLY_GOLDSMITH') == '1'
                                            and profile.folder in ('LordGeorgeII', 'LadyUte')))
    files['Goals/Forester.xml'] = build_kingfredo.balanced_forester_goal(archive)
    build_kingfredo.apply_stone_gate(files, archive)
    play_styles.apply(profile.folder, files, archive)
    target =f'Config/AI/{profile.folder}/'
    if any((name.casefold() + '/').startswith(target.casefold()) for name in archive.entries):
        raise ValueError(f'Use an archive without the {profile.name} strategy.')
    result = {}
    for name, raw in files.items():
        parts = name.split('/')
        if (not name.endswith('.xml') or any(not part or part in ('.', '..') or ':' in part for part in parts)
                or not isinstance(raw, bytes)):
            raise ValueError(f'{profile.name}: invalid strategy file {name!r}')
        ET.fromstring(raw)  # every file must parse
        result[target + name] = raw
    for required in ('Preferences.xml', 'Functors.xml'):
        if target + required not in result:
            raise ValueError(f'{profile.name}: {required} is missing')
    return result, module.REVISION, module.BASE


def _lua_string(text):
    if not all(32 <= ord(c) < 127 and c not in '"\\' for c in text):
        raise ValueError(f'Unsupported character in {text!r}')
    return f'"{text}"'


def profile_lua(profile):
    var = profile.slug
    return (f'\ndo\n'
            f'    local {var} = t.AINameProfile:Create({_lua_string(profile.folder)})\n'
            f'    t.aiNameIDs.{profile.folder} = {var}\n'
            f'    {var}:SetAIProfileFolderName({_lua_string(profile.folder)})\n'
            f'    {var}:SetAIProfileDisplayName({_lua_string(profile.name)})\n'
            f'    {var}:SetAIProfilePortraitIndex({profile.portrait_index})\n'
            f'    {var}:SetAIProfileVisible(true)\n'
            f'    {var}:SetAIProfileCastleName({_lua_string(profile.castle)})\n'
            f'    {var}:SetAIProfileDescriptionIndex({profile.description_index})\n'
            f'    {var}:SetAIProfileDifficultyLevel(2)\n'
            f'    {var}:SetAIProfileAttacksHumans(true)\n'
            f'end\n').encode()


def portrait_lua(profile):
    name = f'{profile.slug}_portrait'
    return (f'\ndo\n'
            f'    local factory = l.iconFactory\n'
            f'    local original = factory.getPlayerPortraitIcon\n'
            f'    local keys = factory.textureKeys\n'
            f'    local portraits = {{\n'
            f'        [keys.small] = {{name="{name}", u=179, v=91, w=59, h=77}},\n'
            f'        [keys.large] = {{name="{name}", u=179, v=1, w=69, h=86}},\n'
            f'        [keys.profileButton] = {{name="{name}", u=1, v=1, w=173, h=180}},\n'
            f'    }}\n'
            f'    function factory.getPlayerPortraitIcon(index, key)\n'
            f'        if index ~= {profile.portrait_index} then return original(index, key) end\n'
            f'        local portrait = _G.assert(portraits[key])\n'
            f'        if l.ui.isTextureFileExistent(portrait) then return portrait end\n'
            f'        return original(12, key)\n'
            f'    end\n'
            f'end\n').encode()
