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

Tried and left out, because twelve matches showed no gain (docs/WEPLAY-AIS.md, Play styles):
higher targets for wood and planks, more free housing, upgrades that wait for planks, the own
builders' goal in place of the shared one, no musketeers for Lord George II.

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

# Owner, 2026-12-29: upgrade residences and noble residences rather than build new ones. The game
# already rates the upgrade higher (1.0 against 0.5 for a new residence), but only once the prestige
# unlock is there, and that stood at 0.5 to 0.8. The prestige tree offers it only after the builders'
# unlock (Constructor), so both move up, before the street upgrade (0.98). The geologist needs the
# street upgrade and therefore comes two unlocks later.
HOUSE_UPGRADE_FIRST = {'ConstructorBPPrefValue': '0.987f', 'ResidenceUpgradeBPPrefValue': '0.985f'}
# Owner, 2026-12-31: the AIs go for quest victory points. The game rates such a goal with VPRatio and
# asks for 0.75, but CAnalyzeVPStatus writes the share of victory points into it (0 to 0.57), so the
# plan was never even asked. These goals never run themselves (MinValidity 2); their rules only hold
# VPRatio high. One per policy, because a full group is not evaluated.
# Two other readers must not see that value: the choice of technologies and the trade board. They
# read a variable of the AI's own, held near the mean VPRatio had before.
QUEST_SHARE = ('0.75', '0.9', '1.0')
CALM_SHARE = ('0.25', '0.35', '0.45')
VP_SHARE = 'VPRatio'
# Field of Mandrakes takes 30 wool, and 6 more for every victory point the player already has, even while
# the quest is running. Nothing else makes an AI save up, so the three AIs with merchants keep that much.
QUEST_WOOL = {'WoolPrefStock': '30.00f'}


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
        preferences={'SciencePref': '2.5f', 'TradePref': '1.5f', 'WarfarePref': '0.75f'} | QUEST_WOOL),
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
        preferences={'MerchantPrefValue': '5.0f', 'TradePref': '2.0f', 'SciencePref': '0.0f'} | QUEST_WOOL,
        ornaments=True),  # prestige level 5 opens the branch office upgrade
    # Entrenches, retakes the land she needs, trades and does quests. No church.
    'LadyUte': Style(
        'LadyUte',
        core=('BranchOfficeLvl0', 'BranchOfficeUpgrade', 'LadyUteArmament', 'Population', 'LadyUteStone',
              'LadyUteGarmentLate'),
        drop=('ChurchLvl0', 'ChurchUpgrade', 'ResearchTech'),
        drop_goods=CLERIC_GOODS,
        preferences={'SuperiorityPref': '2.0f', 'SciencePref': '0.0f', 'NovicePrefValue': '0.0f'} | QUEST_WOOL,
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


def _hold_share(variable, bounds, policy):
    """A goal that only calculates: it keeps `variable` within `bounds` and never runs."""
    def variables(name, label, low, peak, high):
        return (f'<FLV><Name>{name}</Name><SetList><Set><Type>3</Type><Name>{label}</Name><MinBound>{low}</MinBound>'
                f'<Peak>{peak}</Peak><MaxBound>{high}</MaxBound></Set></SetList></FLV>')

    def term(name):
        return f'<Term class="CFuzzySetProxy"><Name>{name}</Name></Term>'
    goal = ET.fromstring(
        f'<Goal><Config type="Standard"><Policy>{policy}</Policy><MinValidity>2.0</MinValidity>'
        f'<DecisionVariable>{variable}</DecisionVariable><RuleSet><VariableSetup>'
        + variables('DefaultONE', 'On', '0.0', '0.5', '2.0') + variables(variable, 'High', *bounds)
        + r'</VariableSetup><RuleSetup><Rule><Antecedent>' + term(r'DefaultONE\\On') + '</Antecedent><Consequence>'
        + term(variable + r'\\High') + '</Consequence></Rule></RuleSetup></RuleSet></Config>'
        '<PlanList><Plan classname="EAI::CPlanUpgradeConsumer"><Group>BranchOffice</Group></Plan></PlanList></Goal>')
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def _quests(folder, files):
    from build_kingfredo import replace_xml
    calm = f'{folder}VPCalm'
    for policy in ('High', 'Normal', 'Low'):
        files[f'Goals/QuestDrive{policy}.xml'] = _hold_share(VP_SHARE, QUEST_SHARE, policy)
        files[f'Goals/{calm}{policy}.xml'] = _hold_share(calm, CALM_SHARE, policy)
    for name, tag in (('Functors.xml', 'VPVariable'), ('Goals/ResearchTech.xml', 'VPRatio')):
        if name in files:  # Lady Ute and Lord George II research nothing
            files[name] = replace_xml(files[name], f'<{tag}>{VP_SHARE}</{tag}>'.encode(), f'<{tag}>{calm}</{tag}>'.encode())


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
    files['Preferences.xml'] = _set_preferences(preferences, stocks | HOUSE_UPGRADE_FIRST | style.preferences)
    files['Functors.xml'] = _aggressive(files['Functors.xml'], style.aggressive)
    _quests(folder, files)
    return files
