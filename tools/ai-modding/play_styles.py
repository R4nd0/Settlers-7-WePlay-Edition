"""The play style of every WePlay AI, applied last to its finished strategy files.

The strategies grew over twenty revisions, and three things kept them from following
their style (docs/AI-NATIVE-REFERENCE.md, sections 4 and 5):

- the game runs only two `High` goals at a time, but every AI had 46 to 53 own ones
  beside the 28 shared ones. Here only the goals of the style (`core`), the opening
  (`...Early`) and the replaced shared goals (`Good...`) stay `High`. The builders' goal is
  `Normal`. It aims at six to nine builders by its own count sets (build_kingfredo.constructor_goal)
  and now gets a turn often enough to reach them: 6 to 8 in the lab, about 3 before;
- a preference with the name of a goal does nothing. Those entries are removed; what an
  AI wants is expressed by goals and by preferences the native plans read;
- an own food boost ran beside the shared one. It takes the shared name now, and
  build_kingfredo.replace_shared_goals makes equal names replace each other.

Goals with the decision variable `DefaultONE` (research, expeditions, generals) ignore
their policy, but their group has ten places of its own, so they never wait for the
economy. They need no change.

Everything is XML that every copy of a multiplayer game loads alike. Off by default until
the lab comparison is done and new pack pins are approved: WEPLAY_PLAY_STYLES=1.
"""
from dataclasses import dataclass, field
import os
import re
import xml.etree.ElementTree as ET

# Preferences with the name of a goal: the game never reads them.
DEAD_WEIGHTS = ('ChurchLvl0', 'ChurchUpgrade', 'BranchOfficeLvl0', 'BranchOfficeUpgrade', 'ResearchTech',
                'Culture', 'TradePosts', 'MostTechnologies', 'Army', 'MostKilledSoldiers')
# Goods only merchants need, and goods only clerics need.
MERCHANT_GOODS = ('Wool', 'Cloth', 'Garment')
CLERIC_GOODS = ('Beer', 'Paper', 'Book')


@dataclass(frozen=True)
class Style:
    prefix: str                       # of the goal names
    core: tuple                       # goals that stay High
    low: tuple = ()                   # goals that yield to everything else
    drop: tuple = ()                  # goals the style does not need
    drop_goods: tuple = ()            # goods without a late goal and without a stock target
    preferences: dict = field(default_factory=dict)
    aggressive: bool = True
    ornaments: bool = False           # prestige: ornaments while stone piles up
    stronghold_first: bool = False    # the original order: stronghold, then church


STYLES = {
    # Researcher with a strong army: church, books and clerics, then conquest. No trade.
    'Kingfredo': Style(
        'Kingfredo',
        core=('ChurchLvl0', 'KingfredoChurchUpgrade', 'KingfredoBookbindery', 'StrongholdLvl0', 'Population',
              'KingfredoStone', 'KingfredoGoldMints'),
        drop=('BranchOfficeLvl0', 'BranchOfficeUpgrade', 'SendExpeditions',
              'KingfredoIronBoost'),  # a second food boost; the smelter is in his own list
        drop_goods=MERCHANT_GOODS,
        preferences={'SciencePref': '2.0f', 'WarfarePref': '1.4f', 'TradePref': '0.0f', 'MerchantPrefValue': '0.0f',
                     'MerchantPrincePrefValue': '0.0f', 'MerchantLordPrefValue': '0.0f'},
        ornaments=True),
    # Researcher with active trade; the army only defends.
    'QueenMarryX': Style(
        'Queen',
        core=('ChurchLvl0', 'QueenChurchUpgrade', 'QueenBookbindery', 'Population', 'QueenMarryXStone'),
        preferences={'SciencePref': '2.5f', 'TradePref': '1.5f', 'WarfarePref': '0.75f'}),
    # Conqueror: the stronghold first, a large army, clerics only for military research.
    'HighpriestFab': Style(
        'Fab',
        core=('StrongholdLvl0', 'StrongholdUpgrade', 'FabArmament', 'Population', 'HighpriestFabStone'),
        drop_goods=MERCHANT_GOODS,
        # SuperiorityPref (default 1.5): more soldiers, and an attack only with a clearer majority.
        preferences={'SuperiorityPref': '2.0f', 'StrongholdUpgradeBPPrefValue': '0.995f',
                     'ChurchUpgradeBPPrefValue': '0.97f'},
        stronghold_first=True),
    # Trader: branch office, merchants of every rank, expeditions, coins. No church.
    'LordGeorgeII': Style(
        'LordGeorge',
        core=('BranchOfficeLvl0', 'Population', 'LordGeorgeGoldMints', 'LordGeorgeIIGarmentLate', 'LordGeorgeIICoinLate'),
        drop_goods=CLERIC_GOODS,
        preferences={'MerchantPrefValue': '5.0f', 'TradePref': '2.0f', 'SciencePref': '0.0f'},
        ornaments=True),  # prestige level 5 opens the branch office upgrade
    # Entrenches, retakes the land she needs, trades and does quests. No church.
    'LadyUte': Style(
        'LadyUte',
        core=('BranchOfficeLvl0', 'BranchOfficeUpgrade', 'LadyUteArmament', 'Population', 'LadyUteStone',
              'LadyUteGarmentLate'),
        drop=('ChurchLvl0', 'ChurchUpgrade', 'ResearchTech'),
        drop_goods=CLERIC_GOODS,
        preferences={'SuperiorityPref': '2.0f', 'SciencePref': '0.0f', 'NovicePrefValue': '0.0f'},
        aggressive=False),  # owner, 2026-12-29: replaces "every AI attacks" for her
}


def enabled():
    return os.environ.get('WEPLAY_PLAY_STYLES') == '1'


def _policy(raw, policy):
    raw, count = re.subn(rb'<Policy>\s*\w+\s*</Policy>', b'<Policy>' + policy.encode() + b'</Policy>', raw, count=1)
    if count != 1:
        raise ValueError('A goal without a policy.')
    return raw


def _ornaments(archive, prefix):
    from ais.lady_ute import culture_goal
    return culture_goal(archive).replace(b'LadyUteCultureNeed', f'{prefix}CultureNeed'.encode())


def _aggressive(raw, value):
    setup = ET.fromstring(raw)
    element = setup.find("./Functor[Type='CAnalyzeGenerals']/Config/Aggressive")
    if element is None:
        raise ValueError('No general analysis to change.')
    element.text = 'true' if value else 'false'
    ET.indent(setup, space='    ')
    return ET.tostring(setup, encoding='utf-8', xml_declaration=True)


def _remove_preferences(raw, names):
    for name in names:
        raw = re.sub(rb'\s*<Variable>\s*<Name>\s*' + re.escape(name.encode())
                     + rb'\s*</Name>\s*<Value>[^<]*</Value>\s*</Variable>', b'', raw)
    ET.fromstring(raw)
    return raw


def _set_preferences(raw, values):
    from build_kingfredo import preference, replace_xml
    raw = _remove_preferences(raw, values)
    closing = b'</VariableList>'
    entries = b''.join(b'    <Variable>' + preference(name, value) + b'</Variable>\n' for name, value in values.items())
    return replace_xml(raw, closing, entries + closing)


def _stronghold_first(files, archive):
    from build_kingfredo import replace_xml, stone_gate
    base = 'Config/AI/MilitaryCleric/Goals/'
    stronghold = archive.read(base + 'StrongholdLvl0.xml')
    files['Goals/StrongholdLvl0.xml'] = replace_xml(
        replace_xml(stronghold, b'<Policy>Normal</Policy>', b'<Policy>High</Policy>'),
        rb'StrongholdNeed\\NormalNeed', rb'StrongholdNeed\\HighNeed')
    files['Goals/ChurchLvl0.xml'] = archive.read(base + 'ChurchLvl0.xml')  # waits for the stronghold
    files['Goals/ChurchUpgrade.xml'] = archive.read(base + 'ChurchUpgrade.xml')
    files['Goals/ChurchLvl0.xml'] = stone_gate(files['Goals/ChurchLvl0.xml'])


def apply(folder, files, archive):
    """Change the finished strategy files of `folder` in place (nothing while switched off)."""
    if not enabled():
        return files
    style = STYLES[folder]
    if style.stronghold_first:
        _stronghold_first(files, archive)
    for goal in style.drop:
        del files[f'Goals/{goal}.xml']
    for good in style.drop_goods:
        for suffix in ('Late', 'Early'):
            files.pop(f'Goals/{folder}{good}{suffix}.xml', None)
        files.pop(f'Goals/Good{good}.xml', None)  # back to the shared goal, which works on demand
    files['Goals/FoodBoost.xml'] = files.pop(f'Goals/{style.prefix}FoodBoost.xml')
    if style.ornaments:
        files[f'Goals/{style.prefix}Prestige.xml'] = _ornaments(archive, style.prefix)
    missing = [goal for goal in style.core + style.low if f'Goals/{goal}.xml' not in files]
    if missing:
        raise ValueError(f'{folder}: no such goals: {missing}')
    for name, raw in list(files.items()):
        goal = name.removeprefix('Goals/').removesuffix('.xml')
        if goal == name.removesuffix('.xml') or b'>DefaultONE<' in raw:
            continue
        if goal in style.core:
            files[name] = _policy(raw, 'High')
        elif goal in style.low:
            files[name] = _policy(raw, 'Low')
        elif not goal.startswith('Good') and not goal.endswith('Early') and b'<Policy>High</Policy>' in raw:
            files[name] = _policy(raw, 'Normal')
    preferences = _remove_preferences(files['Preferences.xml'], DEAD_WEIGHTS)
    stocks = {f'{good}PrefStock': '0.00f' for good in style.drop_goods}
    files['Preferences.xml'] = _set_preferences(preferences, stocks | style.preferences)
    files['Functors.xml'] = _aggressive(files['Functors.xml'], style.aggressive)
    return files
