"""Build a local Kingfredo archive pair from the player's own game files."""

import argparse
import copy
import hashlib
import json
import os
import re
from pathlib import Path, PurePosixPath
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import time
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/lan'))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from bba import Archive
import weplay_ais

PROFILE_ENTRY = 'Script/profiles/ainames.lua'
ICON_FACTORY_ENTRY = 'Script/local/ui/iconFactory.lua'
ICON_FACTORY_SOURCE = '0cabbcd9e206b3a9965d00d3252c15828924c109f9c2526d08ba0fce1aa3d80c'
PORTRAIT_ENTRY = 'Graphics/Textures/GUI/kingfredo_portrait.png'
PORTRAIT_SOURCE = ROOT / 'assets/modding/kingfredo_portrait.png'
PORTRAIT_INDEX = 22
PROFILE_SOURCES = {
    'a7c28cf068487426fd3d444b699e63721635049307f7bb3ea84e6226fdbf1637',  # History
    '8036d1f55829048c3a40a7698a1717a344dc2b457f7bbc5b6d2ae326ce2f2ef1',  # Gold
}
STRATEGY_SOURCE = 'Config/AI/MilitaryTradeCleric/'
STRATEGY_TARGET = 'Config/AI/Kingfredo/'
SHARED_PREFERENCES = 'Config/AI/Shared/Preferences.xml'
SHARED_FOOD_BOOST = 'Config/AI/Shared/Goals/FoodBoost.xml'
SHARED_PLAIN_FOOD_GOAL = 'Config/AI/Shared/Goals/GoodPlainFood.xml'
SHARED_ANIMAL_GOAL = 'Config/AI/Shared/Goals/GoodAnimal.xml'
SHARED_STONE_GOAL = 'Config/AI/Shared/Goals/GoodStone.xml'
SHARED_PLANK_GOAL = 'Config/AI/Shared/Goals/GoodPlank.xml'
SHARED_COIN_GOAL = 'Config/AI/Shared/Goals/GoodCoin.xml'
FORESTER_LIMIT = 10


def balanced_forester_goal(archive):
    """Foresters and woodcutters one to one (December 2026, owner).

    The shared forester goal asks for up to four more foresters whenever woodcutters
    are inefficient, and the late wood goal added one with every woodcutter: matches
    510-515 had 5.5 forester huts against 3.3 woodcutter huts on average. This goal
    replaces Goals/Forester.xml: another forester hut is wanted only while fewer
    forester huts stand than woodcutter huts (rule k: at least k woodcutter huts and
    fewer than k forester huts), and none while there are as many. It keeps the
    shared goal's placement plan."""
    sep = chr(92) * 2
    goal = ET.fromstring(archive.read('Config/AI/Shared/Goals/Forester.xml'))
    if goal.findtext('./Config/DecisionVariable') != 'ForesterNeed':
        raise ValueError('Unexpected shared forester goal.')
    place = goal.findall("./PlanList/Plan[@classname='EAI::CPlanPlaceWorkshop']")
    if len(place) != 1 or place[0].findtext('./PlacementHelper/Group') != 'ForestersHut':
        raise ValueError('Unexpected shared forester plan.')

    def sets(prefix, kind):
        out = []
        for k in range(0, FORESTER_LIMIT + 1):
            if kind == 'ge':   # at least k
                out.append(f'<Set><Type>3</Type><Name>{prefix}Ge{k}</Name><MinBound>{k - 0.5}</MinBound>'
                           f'<Peak>{k}</Peak><MaxBound>9999</MaxBound></Set>')
            else:              # at most k (le) or fewer than k (lt)
                top = k if kind == 'le' else k - 1
                out.append(f'<Set><Type>2</Type><Name>{prefix}{kind.title()}{k}</Name><MinBound>-1</MinBound>'
                           f'<Peak>{top}</Peak><MaxBound>{top + 0.5}</MaxBound></Set>')
        return ''.join(out)

    def term(name):
        return f'<Term class="CFuzzySetProxy"><Name>{name}</Name></Term>'

    rules = ''
    for k in range(1, FORESTER_LIMIT + 1):
        rules += ('<Rule><Antecedent><Term class="CFuzzyOperatorAND"><TermList>'
                  f'{term("WoodcuttersHutCount" + sep + "WcGe" + str(k))}'
                  f'{term("ForestersHutCount" + sep + "FoLt" + str(k))}'
                  '</TermList></Term></Antecedent>'
                  f'<Consequence>{term("ForesterNeed" + sep + "HighNeed")}</Consequence></Rule>')
    for k in range(0, FORESTER_LIMIT + 1):
        rules += ('<Rule><Antecedent><Term class="CFuzzyOperatorAND"><TermList>'
                  f'{term("WoodcuttersHutCount" + sep + "WcLe" + str(k))}'
                  f'{term("ForestersHutCount" + sep + "FoGe" + str(k))}'
                  '</TermList></Term></Antecedent>'
                  f'<Consequence>{term("ForesterNeed" + sep + "LowNeed")}</Consequence></Rule>')
    config = ET.fromstring(
        '<Config type="Standard"><Policy>High</Policy><MinValidity>0.5</MinValidity>'
        '<DecisionVariable>ForesterNeed</DecisionVariable><RuleSet><VariableSetup>'
        f'<FLV><Name>WoodcuttersHutCount</Name><SetList>{sets("Wc", "ge")}{sets("Wc", "le")}</SetList></FLV>'
        f'<FLV><Name>ForestersHutCount</Name><SetList>{sets("Fo", "ge")}{sets("Fo", "lt")}</SetList></FLV>'
        '<FLV><Name>ForesterNeed</Name><SetList>'
        '<Set><Type>1</Type><Name>LowNeed</Name><MinBound>0</MinBound><Peak>0.1</Peak><MaxBound>0.3</MaxBound></Set>'
        '<Set><Type>1</Type><Name>HighNeed</Name><MinBound>0.6</MinBound><Peak>0.9</Peak><MaxBound>1</MaxBound></Set>'
        f'</SetList></FLV></VariableSetup><RuleSetup>{rules}</RuleSetup></RuleSet></Config>')
    goal.remove(goal.find('Config'))
    goal.insert(0, config)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


SHARED_IRON_GOAL = 'Config/AI/Shared/Goals/GoodIron.xml'
SHARED_WEAPON_GOAL = 'Config/AI/Shared/Goals/GoodWeapon.xml'
SHARED_GEOLOGIST_GOAL = 'Config/AI/Shared/Goals/GeologistOn.xml'
CLERIC_PREFERENCES = 'Config/AI/Cleric/Preferences.xml'
STRATEGIES = (
    'balanced', 'competitive', 'sausage', 'research-first', 'novice-supply',
    'smaller-housing-buffer', 'fishing', 'economy', 'frontier-defence',
    'variable-probe',  # lab only: research-first plus goals that read unused AI variables
    'native-noop',  # lab only: research-first plus a goal using the native lab plan class
    'native-surplus',  # lab only: research-first plus native plans that sell surplus goods for coins
    'conqueror',  # revision 13: conquest backed by a coin and weapon economy (default)
)
DEFAULT_STRATEGY = 'conqueror'
PREFERENCES = {
    'TradePref': ('1.0f', '1.5f'),
    'SciencePref': ('1.0f', '1.5f'),
    'BranchOfficeUpgradeBPPrefValue': ('0.8f', '0.95f'),
    'ChurchUpgradeBPPrefValue': ('0.6f', '0.85f'),
    'CathedralUpgradeBPPrefValue': ('0.1f', '0.5f'),
}
COMPETITIVE_PREFERENCES = {
    'WarfarePref': ('0.75f', '1.25f'),
    'StrongholdUpgradeBPPrefValue': ('0.7f', '0.85f'),
}
COMPETITIVE_RESERVES = {
    'PlankPrefStock': ('10.00f', '14.00f'),
    'StonePrefStock': ('10.00f', '14.00f'),
}
CONSTRUCTION_RESERVES = {
    'PlankPrefStock': ('10.00f', '24.00f'),
    'StonePrefStock': ('10.00f', '22.00f'),
    'WoodPrefStock': ('10.00f', '16.00f'),
}
SAUSAGE_PREFERENCES = {
    'AnimalPrefStock': ('0.00f', '3.00f'),
    'FancyFoodPrefStock': ('0.00f', '12.00f'),
    'FancyFoodPrefValue': ('2.0f', '3.25f'),
}
NOVICE_SUPPLY_RESERVES = {
    'BeerPrefStock': ('0.00f', '5.00f'),
    'PlainFoodPrefStock': ('0.00f', '10.00f'),
}
# Fancy food first where it pays most (community Food Boosting guide): the
# butcher's meat chain, hunters, beer for clerics, rings and coins for trade,
# then weapons and tools.
FOOD_BOOST_PRIORITIES = {
    'Butchery': '24.0',
    'HuntersHut': '22.0',
    'Brewery': '18.0',
    'GoldsmithsShop': '17.0',
    'Coinage': '19.0',
    'BlacksmithsShop': '14.0',
    'ToolmakersShop': '23.5',  # right behind the butcher: tools 0 blocks every new worker (owner, December 2026)
}
RESEARCH_PREFERENCES = {
    # The goal preferences act relative to each other. Revision 3 shifts weight from
    # science to warfare so his army keeps pace with the stock opponents'.
    'SciencePref': ('1.0f', '1.75f'),
    'TradePref': ('1.0f', '1.55f'),
    'WarfarePref': ('0.75f', '1.6f'),
    'NovicePrefValue': ('3.0f', '8.0f'),
    'BrotherPrefValue': ('2.0f', '5.0f'),
    'FatherPrefValue': ('1.0f', '2.5f'),
    # The Consumers blueprint unlocks church, branch office and stronghold. With
    # street, geologist and constructor also at 1.0 (revisions 3 to 5) the church
    # came at turn 7,524 against Zoe's 2,508; revision 6 keeps Consumers alone on top.
    'StreetUpgradeBPPrefValue': ('0.90f', '0.9f'),
    'GeologistBPPrefValue': ('0.95f', '0.9f'),
    'ConstructorBPPrefValue': ('0.75f', '0.85f'),
    # Brothers need the upgraded church; with only novices research stopped after
    # one technology in match 42 although 13 novices waited.
    'ChurchUpgradeBPPrefValue': ('0.6f', '0.97f'),
    'ResidenceUpgradeBPPrefValue': ('0.7f', '0.8f'),
    # Prestige goes to fortifications only after the economy branches.
    'FortificationUpgradeBPPrefValue': ('0.7f', '0.2f'),
}
# Stock targets for coins and gold make the AI use trade offers that turn
# goods into coins or gold (CPlanUseConsumer); it has no plan to sell otherwise.
TRADE_RESERVES = {
    # Revision 8: coins, not gold. A gold target of 12 made him mine gold that
    # piled up (282 in match 47) while he held 1 to 18 coins; gold now only
    # feeds the mint, which the coin goal builds twice and runs constantly.
    'CoinPrefStock': ('0.00f', '30.00f'),
    # Revision 9: without any gold target he mined 15 gold in match 49 and the
    # mints stood idle; 6 keeps them supplied without the earlier pile.
    'GoldPrefStock': ('0.00f', '6.00f'),
    # Units need a weapon and coins; idle stock should become soldiers.
    'WeaponPrefStock': ('0.00f', '8.00f'),
    # A novice costs 1 beer and 2 plain food, a merchant 1 garment (settlers.lua
    # cost profiles). Revision 4 produced no garments and trained no merchants.
    'BeerPrefStock': ('0.00f', '6.00f'),
    # Revision 11, from the tournament: Queen Marry X sent up to 127 expeditions
    # and held up to 46 trade posts with stock targets for the higher merchant
    # ranks (prince: garment + jewellery; lord: also horse and 2 wheels), while
    # Kingfredo sent 8 to 18. Brothers need books (paper), musketeers and mints coal.
    'GarmentPrefStock': ('0.00f', '6.00f'),
    'JeweleryPrefStock': ('0.00f', '3.00f'),
    'HorsePrefStock': ('0.00f', '3.00f'),
    'WheelPrefStock': ('0.00f', '4.00f'),
    'BookPrefStock': ('0.00f', '6.00f'),
    'PaperPrefStock': ('0.00f', '4.00f'),
    'CoalPrefStock': ('0.00f', '10.00f'),
}
STRATEGY_REVISION = 21
# Enemy territory counts as a threat only within two sectors.
THREAT_DISTANCE = 2
RESEARCH_TECH_WEIGHTS = {
    # 6.0 in revisions 3 and 4 pinned research on one technology; Princess Zoe
    # researches ten or more with 0.9.
    'OrnamentationPrefValue': ('0.4f', '1.0f'),
    'Victory PointPrefValue': ('2.0f', '3.0f'),
}
RESEARCH_GOALS = {
    'Goals/ChurchLvl0.xml': b'Normal',
    'Goals/ChurchUpgrade.xml': b'Normal',
    'Goals/BranchOfficeLvl0.xml': b'Normal',
}
RESEARCH_OPENING_RULES = {
    'Goals/ChurchLvl0.xml': ('ClericTrade', {r'ChurchCount\\NotAvailable'}, 'HighNeed'),
    # The branch office no longer waits for novices: revisions 3 and 4 did and
    # took their first trade post 10,000 to 20,000 turns after Princess Zoe.
    'Goals/BranchOfficeLvl0.xml': ('TradeCleric', {r'BranchOfficeCount\\NotAvailable'}, 'NormalNeed'),
    'Goals/StrongholdLvl0.xml': (
        'TradeMilitary', {r'StrongholdCount\\NotAvailable', r'MerchantProduction\\Available'}, 'NormalNeed',
    ),
}
PRIORITY_GOALS = {
    'Goals/ResearchTech.xml': 'EAI::CPlanResearchTechnology',
    'Goals/SendExpeditions.xml': 'EAI::CPlanSendExpedition',
}
PROFILE = b'''
do
    local kingfredo = t.AINameProfile:Create("Kingfredo")
    t.aiNameIDs.Kingfredo = kingfredo
    kingfredo:SetAIProfileFolderName("Kingfredo")
    kingfredo:SetAIProfileDisplayName("Kingfredo")
    kingfredo:SetAIProfilePortraitIndex(%d)
    kingfredo:SetAIProfileVisible(true)
    kingfredo:SetAIProfileCastleName("Grimhold")
    kingfredo:SetAIProfileDescriptionIndex(8)
    kingfredo:SetAIProfileDifficultyLevel(2)
    kingfredo:SetAIProfileAttacksHumans(true)
end
''' % PORTRAIT_INDEX
PORTRAIT_LOOKUP = b'''
do
    local factory = l.iconFactory
    local original = factory.getPlayerPortraitIcon
    local keys = factory.textureKeys
    local portraits = {
        [keys.small] = {name="kingfredo_portrait", u=179, v=91, w=59, h=77},
        [keys.large] = {name="kingfredo_portrait", u=179, v=1, w=69, h=86},
        [keys.profileButton] = {name="kingfredo_portrait", u=1, v=1, w=173, h=180},
    }
    function factory.getPlayerPortraitIcon(index, key)
        if index ~= %d then return original(index, key) end
        local portrait = _G.assert(portraits[key])
        if l.ui.isTextureFileExistent(portrait) then return portrait end
        return original(12, key)
    end
end
''' % PORTRAIT_INDEX


def sha(data):
    return hashlib.sha256(data).hexdigest()


def replace_xml(raw, before, after):
    if raw.count(before) != 1:
        raise ValueError(f'Unexpected stock strategy entry for {before.decode()}')
    result = raw.replace(before, after)
    ET.fromstring(result)
    return result


def preference(name, value):
    return f'<Name>{name}</Name><Value>{value}</Value>'.encode()


def add_preferences(raw, reference, changes):
    present = {entry.findtext('Name') for entry in ET.fromstring(raw).findall('Variable')}
    defaults = {entry.findtext('Name'): entry.findtext('Value')
                for entry in ET.fromstring(reference).findall('Variable')}
    entries = []
    for name, (original, target) in changes.items():
        if name in present or defaults.get(name) != original:
            raise ValueError(f'Unexpected reference preference for {name}')
        entries.append(b'    <Variable>' + preference(name, target) + b'</Variable>\n')
    closing = b'</VariableList>'
    return replace_xml(raw, closing, b''.join(entries) + closing)


# December 2026, team matches against the original AIs: a stock target above
# the stock held back training that consumes the good. Princess Zoe (no targets
# besides 5 beer, her starting stock) trained her first merchant at turn 2,300
# and researched from 9,000; Lord George II (garments 6, coins 60) trained his
# first merchant at 15,400 and researched nothing; Queen Marry X and Highpriest
# Fab (beer 8, books 6) researched from 19,600 and 36,000. Owner rule: whoever
# can train should train, so goods that training consumes get no stock target
# (novice beer, brother books, merchant garments, jewellery for princes and
# fathers, horses and wheels for merchant lords and cavalry, weapons and coins
# for soldiers). Production goals keep their own stock bounds.
TRAINING_RESERVE_CAPS = {
    'BeerPrefStock': 0.0,
    'BookPrefStock': 0.0,
    'GarmentPrefStock': 0.0,
    'JeweleryPrefStock': 0.0,
    'HorsePrefStock': 0.0,
    'WheelPrefStock': 0.0,
    'WeaponPrefStock': 0.0,
    'CoinPrefStock': 0.0,
}
TRADE_RESEARCH_SOURCE = 'Config/AI/TradeCleric/Goals/'
TRADE_RESEARCH_GOALS = ('ChurchLvl0.xml', 'ChurchUpgrade.xml', 'ResearchTech.xml')


def cap_training_reserves(raw):
    """Lower the stock targets of training goods to TRAINING_RESERVE_CAPS."""
    def cap(match):
        name, value = match.group(1).decode(), match.group(2).decode()
        limit = TRAINING_RESERVE_CAPS.get(name)
        if limit is None or float(value.rstrip('f')) <= limit:
            return match.group(0)
        return preference(name, f'{limit:.2f}f')
    return re.sub(rb'<Name>\s*(\w+)\s*</Name>\s*<Value>\s*([0-9.]+f?)\s*</Value>', cap, raw)


def trade_research_goals(archive):
    """Princess Zoe's church (after the first merchant), its upgrade and research."""
    return {f'Goals/{name}': archive.read(TRADE_RESEARCH_SOURCE + name) for name in TRADE_RESEARCH_GOALS}


def add_goal_weights(raw, weights):
    """Add preferences with the names of goals.

    The original comment says they multiply the significance of the goal. They do not:
    the game never sets the reference this needs (docs/AI-NATIVE-REFERENCE.md, section 5).
    Kept because the shipped packs contain these entries and their digests are pinned."""
    present = {entry.findtext('Name') for entry in ET.fromstring(raw).findall('Variable')}
    entries = b''.join(b'    <Variable>' + preference(name, value) + b'</Variable>\n'
                       for name, value in weights.items() if name not in present)
    closing = b'</VariableList>'
    return replace_xml(raw, closing, entries + closing)


def replace_shared_goals(shr, additions):
    """Let own goals really replace the shared goals of the same file name.

    The game loads every shared goal and every goal of the strategy; equal names
    do not replace each other, and a preference with the goal's name has no effect
    (docs/AI-NATIVE-REFERENCE.md, section 4). So the shared goal gets a MinValidity
    it can never reach, and every strategy without an own version receives the
    original as Goals/Shared<Name>.xml; the original AIs keep all their goals.
    Returns (changed shared files, additions). Lab switch
    WEPLAY_REPLACE_SHARED_GOALS=1 or WEPLAY_PLAY_STYLES=1 (play_styles.py), off by default: it changes the balance and
    files that the original AIs use."""
    if '1' not in (os.environ.get('WEPLAY_REPLACE_SHARED_GOALS'), os.environ.get('WEPLAY_PLAY_STYLES')):
        return {}, additions
    shared = 'Config/AI/Shared/Goals/'
    names = {*shr.entries, *additions}
    folders = sorted({name.split('/')[2] for name in names
                      if name.startswith('Config/AI/') and name.endswith('/Functors.xml')} - {'Shared', 'Empty'})
    changed, result = {}, dict(additions)
    for name in sorted(shr.entries):
        goal = name.removeprefix(shared)
        if goal == name or not goal.endswith('.xml'):
            continue
        owners = {folder for folder in folders if f'Config/AI/{folder}/Goals/{goal}' in names}
        if not owners:
            continue
        raw = shr.read(name)
        off, count = re.subn(rb'(<MinValidity>)[^<]*(</MinValidity>)', rb'\g<1>99\g<2>', raw)
        if count == 0:
            off, count = re.subn(rb'(<Config[^>]*>)', rb'\g<1><MinValidity>99</MinValidity>', raw)
        if count != 1:
            raise ValueError(f'{name}: no single MinValidity')
        changed[name] = off
        for folder in folders:
            if folder not in owners:
                result[f'Config/AI/{folder}/Goals/Shared{goal}'] = raw
    return changed, result


STONE_RESERVE = 8  # stone below which church and well wait for a stonecutter (starting stock is 16)


def _stone_variables():
    return [ET.fromstring(
        '<FLV><Name>StonecuttersHutCount</Name><SetList>'
        '<Set><Type>3</Type><Name>Standing</Name><MinBound>0.5</MinBound><Peak>1</Peak>'
        '<MaxBound>9999</MaxBound></Set></SetList></FLV>'),
        ET.fromstring(
        '<FLV><Name>StoneStock</Name><SetList>'
        f'<Set><Type>3</Type><Name>Reserve</Name><MinBound>{STONE_RESERVE - 2}</MinBound>'
        f'<Peak>{STONE_RESERVE}</Peak><MaxBound>100000</MaxBound></Set></SetList></FLV>'),
        ET.fromstring(
        '<FLV><Name>StoneSourceNeed</Name><SetList>'
        '<Set><Type>3</Type><Name>NoSource</Name><MinBound>0.4</MinBound><Peak>0.7</Peak>'
        '<MaxBound>100000</MaxBound></Set></SetList></FLV>')]


def _stone_gate_term():
    sep = chr(92) * 2
    return ET.fromstring(
        '<Term class="CFuzzyOperatorOR"><TermList>'
        f'<Term class="CFuzzySetProxy"><Name>StonecuttersHutCount{sep}Standing</Name></Term>'
        f'<Term class="CFuzzySetProxy"><Name>StoneStock{sep}Reserve</Name></Term>'
        f'<Term class="CFuzzySetProxy"><Name>StoneSourceNeed{sep}NoSource</Name></Term>'
        '</TermList></Term>')


def stone_source_functor(raw):
    """A resource analysis for rocks only (variable StoneSourceNeed).

    CAnalyzeExpansionNeed reports how much the own sectors lack the listed resources
    (the shared MilitaryExpansionNeed lists all of them). With StonePile alone it
    says whether there is a stone source: a high value means none, so the stone gate
    must not hold the church and the well back for ever. Behaviour checked in the lab."""
    functors = ET.fromstring(raw)
    if any(f.findtext('./Config/VariableName') == 'StoneSourceNeed' for f in functors.findall('Functor')):
        return raw
    functors.append(ET.fromstring(
        '<Functor><Type>CAnalyzeExpansionNeed</Type><Config><VariableName>StoneSourceNeed</VariableName>'
        '<ResourceList><Resource>StonePile</Resource></ResourceList></Config></Functor>'))
    ET.indent(functors, space='    ')
    return ET.tostring(functors, encoding='utf-8', xml_declaration=True)


def stone_gate(raw):
    """Place a stone-consuming building only while stone is in reserve, a stonecutter stands
    or there is no stone source at all.

    Lab match 521 (Highpriest Fab): church and well used the starting stone (16 -> 3)
    before the stonecutter huts were placed, those never got built, and the housing
    limit froze for the whole match. Every rule's antecedent gets the gate."""
    goal = ET.fromstring(raw)
    setup = goal.find('./Config/RuleSet/VariableSetup')
    names = {flv.findtext('Name') for flv in setup.findall('FLV')}
    for flv in _stone_variables():
        if flv.findtext('Name') not in names:
            setup.insert(0, flv)
    for rule in goal.findall('./Config/RuleSet/RuleSetup/Rule'):
        antecedent = rule.find('Antecedent')
        old = list(antecedent)
        for child in old:
            antecedent.remove(child)
        terms = ET.SubElement(ET.SubElement(antecedent, 'Term', {'class': 'CFuzzyOperatorAND'}), 'TermList')
        for child in old:
            terms.append(child)
        terms.append(_stone_gate_term())
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def gated_well_goal(archive):
    """The shared water goal as a rule goal: a well only while water is short and stone allows."""
    sep = chr(92) * 2
    shared = ET.fromstring(archive.read('Config/AI/Shared/Goals/GoodWater.xml'))
    place = shared.find('./PlanList/Plan[@classname="EAI::CPlanPlaceBuilding"]')
    if shared.findtext('./Config/Good') != 'Water' or place is None             or place.findtext('./PlacementHelper/Group') != 'EcoBldgWell':
        raise ValueError('Unexpected shared water goal.')
    goal = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>High</Policy><MinValidity>0.5</MinValidity>'
        '<DecisionVariable>WellNeed</DecisionVariable><RuleSet><VariableSetup>'
        '<FLV><Name>WaterStock</Name><SetList>'
        '<Set><Type>2</Type><Name>Low</Name><MinBound>-1</MinBound><Peak>3</Peak><MaxBound>8</MaxBound></Set>'
        '</SetList></FLV>'
        '<FLV><Name>WellNeed</Name><SetList>'
        '<Set><Type>1</Type><Name>LowNeed</Name><MinBound>0</MinBound><Peak>0.1</Peak><MaxBound>0.3</MaxBound></Set>'
        '<Set><Type>1</Type><Name>HighNeed</Name><MinBound>0.6</MinBound><Peak>0.9</Peak><MaxBound>1</MaxBound></Set>'
        '</SetList></FLV></VariableSetup><RuleSetup>'
        '<Rule><Antecedent><Term class="CFuzzyOperatorAND"><TermList>'
        f'<Term class="CFuzzySetProxy"><Name>WaterStock{sep}Low</Name></Term>'
        '</TermList></Term></Antecedent><Consequence>'
        f'<Term class="CFuzzySetProxy"><Name>WellNeed{sep}HighNeed</Name></Term></Consequence></Rule>'
        '</RuleSetup></RuleSet></Config><PlanList/></Goal>')
    goal.find('PlanList').append(place)
    return stone_gate(ET.tostring(goal, encoding='utf-8', xml_declaration=True))


def apply_stone_gate(files, archive):
    """Church and well wait for the stonecutters (all AIs); files is the profile's file dict."""
    if 'Goals/ChurchLvl0.xml' in files:
        files['Goals/ChurchLvl0.xml'] = stone_gate(files['Goals/ChurchLvl0.xml'])
    files['Goals/GoodWater.xml'] = gated_well_goal(archive)
    files['Functors.xml'] = stone_source_functor(files['Functors.xml'])


OWNER_SETTINGS = Path(__file__).with_name('owner-settings.json')


def apply_owner_settings(folder, raw):
    """The owner's settings table (owner-settings.json, December 2026) applied last.

    Per strategy folder: preference name -> value, or null to remove the
    preference so the game default applies."""
    settings = json.loads(OWNER_SETTINGS.read_text(encoding='utf-8')).get(folder, {})
    added = b''
    for name, value in sorted(settings.items()):
        if name.startswith('_'):
            continue
        pattern = (rb'\s*<Variable>\s*<Name>\s*' + re.escape(name.encode()) +
                   rb'\s*</Name>\s*<Value>[^<]*</Value>\s*</Variable>')
        if value is None:
            raw = re.sub(pattern, b'', raw)
        elif re.search(pattern, raw):
            raw = re.sub(pattern, lambda _: b'\n    <Variable>' + preference(name, value) + b'</Variable>', raw)
        else:
            added += b'    <Variable>' + preference(name, value) + b'</Variable>\n'
    if added:
        closing = b'</VariableList>'
        raw = replace_xml(raw, closing, added + closing)
    ET.fromstring(raw)
    return raw


def apply_owner_goals(folder, files, archive):
    """Goal policies from the owner's table (owner-settings.json "_goal_policies").

    A goal the strategy lacks is copied from Config/AI/Shared/Goals first."""
    policies = json.loads(OWNER_SETTINGS.read_text(encoding='utf-8')).get(folder, {}).get('_goal_policies', {})
    for goal, policy in sorted(policies.items()):
        if policy not in ('Low', 'Normal', 'High'):
            raise ValueError(f'{folder}: unknown policy {policy!r} for {goal}')
        name = f'Goals/{goal}.xml'
        shared = f'Config/AI/Shared/Goals/{goal}.xml'
        if name not in files and shared not in archive.entries:
            continue  # a goal of another variant (e.g. KingfredoSmiths only in conqueror)
        raw = files.get(name) or archive.read(shared)
        if re.search(rb'<Policy>\s*\w+\s*</Policy>', raw):
            raw = re.sub(rb'<Policy>\s*\w+\s*</Policy>', b'<Policy>' + policy.encode() + b'</Policy>', raw, count=1)
        else:
            raw, count = re.subn(rb'(<Config[^>]*>)', rb'\1<Policy>' + policy.encode() + b'</Policy>', raw, count=1)
            if count != 1:
                raise ValueError(f'{folder}: {goal} has no Config')
        ET.fromstring(raw)
        files[name] = raw
    return files


def food_boost(archive, *, piggery=False, priorities=None):
    goal = ET.fromstring(archive.read(SHARED_FOOD_BOOST))
    plan = goal.find('./PlanList/Plan[@classname="EAI::CPlanFoodBoost"]')
    policy = goal.find('./Config/Policy')
    if plan is None or policy is None or policy.text != 'Low':
        raise ValueError('Unexpected shared food boost goal.')
    interval = plan.find('CheckIntervall')
    priorities = plan.find('FoodBoostData')
    if (interval is None or interval.text != '450' or priorities is None
            or {entry.findtext('GroupID') for entry in priorities} != {'Butchery', 'HuntersHut'}):
        raise ValueError('Unexpected shared food boost settings.')
    policy.text = 'High'
    interval.text = '150'
    priorities.clear()
    weights = priorities or FOOD_BOOST_PRIORITIES
    if piggery:
        weights = weights | {'Piggery': '21.0'}
    for group, weight in sorted(weights.items(), key=lambda item: -float(item[1])):
        entry = ET.SubElement(priorities, 'Entry')
        ET.SubElement(entry, 'GroupID').text = group
        ET.SubElement(entry, 'Value').text = weight
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def geologist_goal(archive):
    raw = archive.read(SHARED_GEOLOGIST_GOAL)
    goal = ET.fromstring(raw)
    plan = goal.find('./PlanList/Plan[@classname="EAI::CPlanToggleMinerMode"]')
    decision = b'SwitchOnGeologist'
    if (plan is None or plan.findtext('ToggleGeologistOn') != 'true'
            or goal.findtext('./Config/DecisionVariable') != decision.decode()
            or raw.count(decision) != 9):
        raise ValueError('Unexpected shared geologist goal.')
    raw = raw.replace(decision, b'KingfredoSwitchOnGeologist')
    return replace_xml(raw, b'<Policy>Normal</Policy>', b'<Policy>High</Policy>')


def research_opening(archive, goals):
    for name, (profile, expected_prerequisites, need) in RESEARCH_OPENING_RULES.items():
        goal = ET.fromstring(goals[name])
        donor = ET.fromstring(archive.read(f'Config/AI/{profile}/{name}'))
        config = goal.find('Config')
        stock_rules = config.find('RuleSet')
        opening_rules = donor.find('./Config/RuleSet')
        decision = config.findtext('DecisionVariable')
        if (stock_rules is None or opening_rules is None or not decision
                or decision != donor.findtext('./Config/DecisionVariable')):
            raise ValueError(f'Unexpected research opening goal: {name}')
        rules = opening_rules.findall('./RuleSetup/Rule')
        operator = 'CFuzzySetProxy' if len(expected_prerequisites) == 1 else 'CFuzzyOperatorAND'
        if (len(rules) != 1
                or rules[0].findtext('./Consequence/Term/Name') != decision + r'\\' + need
                or rules[0].find('./Antecedent/Term[@class="' + operator + '"]') is None
                or {term.text for term in rules[0].findall('./Antecedent//Name')} != expected_prerequisites):
            raise ValueError(f'Unexpected research opening prerequisites: {name}')
        config.remove(stock_rules)
        config.append(opening_rules)
        ET.indent(goal, space='    ')
        goals[name] = ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def capacity_goal(archive, name, decision):
    goal = ET.fromstring(archive.read(f'Config/AI/Shared/Goals/{name}.xml'))
    config = goal.find('Config')
    variable = config.find('DecisionVariable')
    if variable is None or variable.text != decision:
        raise ValueError(f'Unexpected shared capacity goal: {name}')
    scoped = 'Kingfredo' + decision
    variable.text = scoped
    for term in config.findall('./RuleSet//Name'):
        if term.text == decision or term.text.startswith(decision + r'\\'):
            term.text = scoped + term.text[len(decision):]
    return goal


def tune_capacity_sets(goal, variable, bounds):
    setup = goal.find('./Config/RuleSet/VariableSetup')
    fuzzy = next((item for item in setup.findall('FLV') if item.findtext('Name') == variable), None)
    if fuzzy is None:
        raise ValueError(f'Missing capacity variable: {variable}')
    sets = {item.findtext('Name'): item for item in fuzzy.findall('./SetList/Set')}
    for name, values in bounds.items():
        for tag, value in zip(('MinBound', 'Peak', 'MaxBound'), values, strict=True):
            sets[name].find(tag).text = str(value)


def housing_goal(archive, *, smaller_buffer=False):
    goal = capacity_goal(archive, 'Population', 'PopulationNeed')
    policy = goal.find('./Config/Policy')
    residence = goal.find('./PlanList/Plan[@classname="EAI::CPlanPlaceBuilding"]')
    if (policy.text != 'Normal' or residence is None
            or residence.findtext('./PlacementHelper/Group') != 'Residence'
            or residence.findtext('WaitForConstruction') != 'false'):
        raise ValueError('Unexpected shared residence placement plan.')
    policy.text = 'High'
    # No longer 'true' (one residence at a time): matches 520-528 had 13-24 residences after 90 minutes, population at
    # its limit, 2,400-4,100 free sites and plank/stone/wood piling up (owner, December 2026).
    residence.find('WaitForConstruction').text = 'false'
    # Free places: high need up to about 12, low need from about 16. With the
    # usual mid-game limit of 120-170 that is a buffer of roughly 10 percent.
    bounds = {
        'VeryLow': (-999, 3, 6),
        'Low': (3, 8, 12),
        'Normal': (8, 12, 16),
        'High': (12, 16, 22),
        'VeryHigh': (16, 22, 999),
    }
    if smaller_buffer:
        bounds = {
            'VeryLow': (-999, 2, 5),
            'Low': (2, 6, 10),
            'Normal': (6, 10, 14),
            'High': (10, 14, 20),
            'VeryHigh': (14, 20, 999),
        }
    tune_capacity_sets(goal, 'PopulationDiff', bounds)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def armament_goal(archive, *, conqueror=False):
    """Raise Kingfredo's armament when his military value falls far behind his opponents'.

    Lab probes measured MilitaryValue (his own) mostly at 5-20 and
    EnemyMilitaryValue at 50-100, and MilitaryDefendNeed between 0 and 1.
    The goal uses only original plans, so it runs in multiplayer games too.
    """
    separator = chr(92) * 2  # rule terms are written Variable\\Set in the original XML
    generals = ET.fromstring(archive.read('Config/AI/Shared/Goals/TrainGenerals.xml')).find(
        "./PlanList/Plan[@classname='EAI::CPlanTrainGeneral']")
    if generals is None:
        raise ValueError('Unexpected shared general training goal.')

    def flv(name, sets):
        return (f'<FLV><Name>{name}</Name><SetList>' + ''.join(
            f'<Set><Type>{kind}</Type><Name>{label}</Name><MinBound>{low}</MinBound><Peak>{peak}</Peak>'
            f'<MaxBound>{high}</MaxBound></Set>' for label, kind, low, peak, high in sets) + '</SetList></FLV>')

    def term(variable, label):
        return f'<Term class="CFuzzySetProxy"><Name>{variable}{separator}{label}</Name></Term>'

    def rule(conditions, result):
        antecedent = (term(*conditions[0]) if len(conditions) == 1 else
                      '<Term class="CFuzzyOperatorAND"><TermList>'
                      + ''.join(term(*condition) for condition in conditions) + '</TermList></Term>')
        return (f'<Rule><Antecedent>{antecedent}</Antecedent>'
                f'<Consequence>{term("KingfredoArmamentNeed", result)}</Consequence></Rule>')

    own = flv('MilitaryValue', (('Low', 2, -1000, 5, 12), ('Medium', 1, 5, 15, 30), ('High', 3, 20, 40, 100000)))
    enemy = flv('EnemyMilitaryValue', (('Low', 2, -1000, 20, 45), ('High', 3, 30, 70, 1000000)))
    defend = flv('MilitaryDefendNeed', (('Low', 2, -1, 0.2, 0.6), ('High', 3, 0.4, 0.9, 10)))
    need = flv('KingfredoArmamentNeed', (('LowNeed', 1, 0, 0.1, 0.3), ('NormalNeed', 1, 0.2, 0.5, 0.7),
                                         ('HighNeed', 1, 0.6, 0.75, 0.9), ('VeryHighNeed', 1, 0.8, 0.95, 1)))
    rules = ''.join((
        rule((('EnemyMilitaryValue', 'High'), ('MilitaryValue', 'Low')), 'VeryHighNeed'),
        rule((('EnemyMilitaryValue', 'High'), ('MilitaryValue', 'Medium')), 'HighNeed'),
        rule((('MilitaryDefendNeed', 'High'),), 'VeryHighNeed'),
        rule((('EnemyMilitaryValue', 'Low'), ('MilitaryValue', 'Low')), 'NormalNeed'),
        # The conqueror keeps arming while he is ahead; the others stop.
        rule((('MilitaryValue', 'High'),), 'NormalNeed' if conqueror else 'LowNeed'),
    ) + ((rule((('EnemyMilitaryValue', 'Low'), ('MilitaryValue', 'Medium')), 'NormalNeed'),) if conqueror else ()))
    plans = (
        '<Plan classname="EAI::CPlanPlaceWorkshop"><PlacementHelper classname="EAI::CPlacementHelperRefiner">'
        '<Group>BlacksmithsShop</Group><MapConfigs></MapConfigs></PlacementHelper></Plan>'
        '<Plan classname="EAI::CPlanToggleAlwaysProduction"><ToggleOn>true</ToggleOn>'
        '<Group>BlacksmithsShop</Group></Plan>'
        '<Plan classname="EAI::CPlanRaisePremiseNeeds"><NeededGood>Weapon</NeededGood></Plan>'
        '<Plan classname="EAI::CPlanUseConsumer"><ProducedGood>Weapon</ProducedGood></Plan>'
        '<Plan classname="EAI::CPlanUpgradeConsumer"><Group>Stronghold</Group></Plan>'
        + ET.tostring(generals, encoding='unicode'))
    goal = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>High</Policy><MinValidity>0.5</MinValidity>'
        '<DecisionVariable>KingfredoArmamentNeed</DecisionVariable><RuleSet><VariableSetup>'
        f'{own}{enemy}{defend}{need}</VariableSetup><RuleSetup>{rules}</RuleSetup></RuleSet></Config>'
        f'<PlanList>{plans}</PlanList></Goal>')
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


# Goods Kingfredo hoarded in the revision 3 lab matches (23-25), and the stock he
# keeps before offering the rest for coins.
SURPLUS_RESERVES = {
    'Wood': 150,
    'Coal': 150,
    'Grain': 150,
    'Stone': 120,
    'IronOre': 120,
}


def surplus_goal(good, reserve):
    """Sell a hoarded good for coins (lab only).

    EAI::CPlanKingfredoSurplus_<reserve> is a native lab class built on
    CPlanUseConsumer: it sets the trade offer that produces coins, but only
    while Kingfredo holds more than <reserve> of its SurplusGood.
    """
    goal = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>Normal</Policy><MinValidity>0.2</MinValidity>'
        '<DecisionVariable>DefaultONE</DecisionVariable></Config><PlanList>'
        f'<Plan classname="EAI::CPlanKingfredoSurplus_{reserve}"><ProducedGood>Coin</ProducedGood>'
        f'<SurplusGood>{good}</SurplusGood></Plan></PlanList></Goal>')
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def branch_office_first(raw, donor):
    """Give the missing branch office a high need and Princess Zoe's placement.

    With a normal need the branch office came at turns 6,017 to 11,539 in
    revision 7 matches, after the church, against turn 500 for Zoe and Ludowig;
    with a high need alone (revision 8) at turn 15,056. Zoe's placement checks
    the space and weighs forester areas; the inherited one does neither.
    """
    separator = chr(92) * 2
    before = f'<Name>BranchOfficeNeed{separator}NormalNeed</Name>'.encode()
    after = f'<Name>BranchOfficeNeed{separator}HighNeed</Name>'.encode()
    if raw.count(before) != 1:
        raise ValueError('Unexpected branch office opening rule.')
    goal = ET.fromstring(raw.replace(before, after))
    zoe = ET.fromstring(donor).find('PlanList')
    plans = goal.find('PlanList')
    if (zoe is None or plans is None or len(zoe) != 1 or len(plans) != 1
            or zoe.find("./Plan/PlacementHelper/Group").text != 'BranchOffice'
            or plans.find("./Plan/PlacementHelper/Group").text != 'BranchOffice'):
        raise ValueError('Unexpected branch office placement.')
    goal.remove(plans)
    goal.append(zoe)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def after_church(raw, church, building):
    """Place a building only once a church stands (December 2026, owner: research first).

    building is the count variable prefix (BranchOffice, Stronghold). With
    branch_office_first the branch office took the first consumer site at turn
    ~500, then the stronghold came, and his church came at turns 9,000 to 33,000
    (r19-r21), against 500 to 3,000 for the other WePlay AIs.
    """
    separator = chr(92) * 2
    goal = ET.fromstring(raw)
    rules = goal.findall('./Config/RuleSet/RuleSetup/Rule')
    antecedent = rules[0].find('Antecedent') if len(rules) == 1 else None
    office = antecedent.find('Term') if antecedent is not None else None
    missing = f'{building}Count{separator}NotAvailable'
    if office is not None and office.get('class') == 'CFuzzyOperatorAND':
        # research-first: the opening already waits for something else; add the church.
        terms = office.find('TermList')
        if terms is None or missing not in {term.findtext('Name') for term in terms}:
            raise ValueError(f'Unexpected {building} opening rule.')
    elif office is None or office.findtext('Name') != missing:
        raise ValueError(f'Unexpected {building} opening rule.')
    else:
        antecedent.remove(office)
        terms = ET.SubElement(ET.SubElement(antecedent, 'Term', {'class': 'CFuzzyOperatorAND'}), 'TermList')
        terms.append(office)
    count = next((flv for flv in ET.fromstring(church).findall('./Config/RuleSet/VariableSetup/FLV')
                  if flv.findtext('Name') == 'ChurchCount'), None)
    if count is None:
        raise ValueError('Unexpected church count variable.')
    goal.find('./Config/RuleSet/VariableSetup').insert(0, count)
    church_term = ET.SubElement(terms, 'Term', {'class': 'CFuzzySetProxy'})
    ET.SubElement(church_term, 'Name').text = f'ChurchCount{separator}Available'
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def material_goals(archive, prefix):
    """A second placing goal each for sawmills and woodcutters (December 2026).

    Owner: the AIs sometimes built no stonecutters and no plank production.
    The shared goals place only what fits at that moment and compete with every
    other high goal; as for mints and grain, a second goal adds the next workshop
    while the material is short. Placement and production plans only."""
    goals = {}
    for good, group in (('Plank', 'Sawmill'), ('Wood', 'WoodcuttersHut')):
        goal = ET.fromstring(archive.read(f'Config/AI/Shared/Goals/Good{good}.xml'))
        plans = goal.find('PlanList')
        place = plans.findall("./Plan[@classname='EAI::CPlanPlaceWorkshop']")
        if (goal.findtext('./Config/Good') != good or len(place) != 1
                or place[0].findtext('./PlacementHelper/Group') != group):
            raise ValueError(f'Unexpected shared {good} goal.')
        for plan in list(plans):
            if plan.get('classname') not in ('EAI::CPlanPlaceWorkshop', 'EAI::CPlanToggleAlwaysProduction'):
                plans.remove(plan)
        ET.indent(goal, space='    ')
        goals[f'Goals/{prefix}{good}.xml'] = ET.tostring(goal, encoding='utf-8', xml_declaration=True)
    return goals


def upgrade_goal(count, group, decision):
    """Order the upgrade of a standing building (December 2026, owner).

    The original goals wait for CAnalyzeTechnologies (church) or ask late (stronghold,
    branch office): the upgrade was possible at turn ~17,000 and ordered 4,000-12,000
    turns later. count is the strategy's own <Group>Count variable (building count
    from its placement goal); decision is this goal's own need variable."""
    sep = chr(92) * 2
    goal = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>High</Policy><MinValidity>0.2</MinValidity>'
        f'<DecisionVariable>{decision}</DecisionVariable><RuleSet><VariableSetup>'
        f'<FLV><Name>{decision}</Name><SetList>'
        '<Set><Type>2</Type><Name>LowNeed</Name><MinBound>0.0</MinBound><Peak>0.0</Peak><MaxBound>0.2</MaxBound></Set>'
        '<Set><Type>1</Type><Name>HighNeed</Name><MinBound>0.6</MinBound><Peak>0.9</Peak><MaxBound>1</MaxBound></Set>'
        '</SetList></FLV></VariableSetup><RuleSetup><Rule><Antecedent>'
        f'<Term class="CFuzzySetProxy"><Name>{group}Count{sep}Available</Name></Term></Antecedent>'
        f'<Consequence><Term class="CFuzzyHedgeVery"><Name>{decision}{sep}HighNeed</Name></Term></Consequence>'
        '</Rule></RuleSetup></RuleSet></Config><PlanList><Plan classname="EAI::CPlanUpgradeConsumer">'
        f'<Group>{group}</Group></Plan></PlanList></Goal>')
    goal.find('./Config/RuleSet/VariableSetup').insert(0, count)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def church_upgrade_early(church, decision):
    """Upgrade the church as soon as it stands; ChurchCount comes from the church goal."""
    count = next((flv for flv in ET.fromstring(church).findall('./Config/RuleSet/VariableSetup/FLV')
                  if flv.findtext('Name') == 'ChurchCount'), None)
    if count is None:
        raise ValueError('Unexpected church count variable.')
    return upgrade_goal(count, 'Church', decision)


def upgrade_goals(files, prefix):
    """Upgrade goals for church, stronghold and branch office, wherever the strategy
    has a goal that defines the building's count variable."""
    result = {}
    for group in ('Church', 'Stronghold', 'BranchOffice'):
        name = f'{prefix}{group}UpgradeEarly.xml'
        if f'Goals/{name}' in files:
            continue
        for raw in list(files.values()):
            if not isinstance(raw, bytes) or f'{group}Count'.encode() not in raw:
                continue
            count = next((flv for flv in ET.fromstring(raw).findall('./Config/RuleSet/VariableSetup/FLV')
                          if flv.findtext('Name') == f'{group}Count'), None)
            if count is not None:
                result[f'Goals/{name}'] = upgrade_goal(count, group, f'{prefix}{group}UpgradeEarlyNeed')
                break
    return result


def fish_first(archive):
    """Plain food from fishing grounds first (December 2026, owner: use the fishing grounds).

    The shared plain-food goal tries the bakery (grain, mill, water) before the
    fisher's hut; this copy, named like the shared goal so it takes its place,
    tries one fisher's hut per step first and keeps the bakery for maps without
    water. With two per step Kingfredo put three huts on one fishing ground until
    it was empty (owner, December 2026); the shared RemoveGatherer goal tears
    empty huts down."""
    return prioritize_workshop(archive, SHARED_PLAIN_FOOD_GOAL, good='PlainFood', group='FishersHut',
                               helper='EAI::CPlacementHelperGatherer', original_count='2', count='1')


def attacking_generals(raw):
    """Generals attack (December 2026, owner: every WePlay AI aggressive, none passive).

    Sets CAnalyzeGenerals to AttackMode 7 with Aggressive true, adding the
    functor where the strategy leaves the shared default (no config)."""
    setup = ET.fromstring(raw)
    functor = setup.find("./Functor[Type='CAnalyzeGenerals']")
    if functor is None:
        functor = ET.SubElement(setup, 'Functor')
        ET.SubElement(functor, 'Type').text = 'CAnalyzeGenerals'
    config = functor.find('Config')
    if config is None:
        config = ET.SubElement(functor, 'Config')
    for name, value in (('AttackMode', '7'), ('Aggressive', 'true')):
        element = config.find(name)
        if element is None:
            element = ET.SubElement(config, name)
        element.text = value
    ET.indent(setup, space='    ')
    return ET.tostring(setup, encoding='utf-8', xml_declaration=True)


def iron_boost_goal(archive, weight='30.0'):
    """Feed the iron smelters better food while iron is short.

    The goal copies the shared iron goal's configuration (a standard goal for
    the good Iron, valid while the AI's iron stock is below its need) and
    replaces its plans with a food boost for the smelters only, so they get
    food exactly while iron is scarce. The always-valid food boost goal keeps
    its own priorities.
    """
    shared = ET.fromstring(archive.read(SHARED_IRON_GOAL))
    config = shared.find('Config')
    if (config is None or config.findtext('Good') != 'Iron'
            or shared.find("./PlanList/Plan/PlacementHelper[Group='IronSmelt']") is None):
        raise ValueError('Unexpected shared iron goal.')
    goal = ET.Element('Goal')
    goal.append(config)
    plans = ET.SubElement(goal, 'PlanList')
    plan = ET.SubElement(plans, 'Plan', classname='EAI::CPlanFoodBoost')
    ET.SubElement(plan, 'CheckIntervall').text = '150'
    entry = ET.SubElement(ET.SubElement(plan, 'FoodBoostData'), 'Entry')
    ET.SubElement(entry, 'GroupID').text = 'IronSmelt'
    ET.SubElement(entry, 'Value').text = weight
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


# Grain for every WePlay AI (December 2026 revisions). In the rc4.17 baseline
# tournament (matches 2, 3 and 101-103, Gold lab at 20x) every AI held 0 to 7
# grain until turn 25,000 while water piled up to 15-50: grain feeds the
# brewery (novices 1 beer, brothers 2) and the mill and bakery (plain food for
# novices and workers). The original strategies keep no grain stock (0) with a
# low good value (0.15) and place one grain farm at a time, so the first
# technology came at turn ~20,000 and "most technologies" at 24,000-44,000.
GRAIN_RESERVES = {
    'GrainPrefStock': ('0.00f', '12.00f'),
    'GrainPrefValue': ('0.15f', '0.60f'),
}
SHARED_GRAIN_GOAL = 'Config/AI/Shared/Goals/GoodGrain.xml'


def grain_goals(archive):
    """The shared grain goal with two farms per step, and a second goal that places one more.

    Returns (replacement for Goals/GoodGrain.xml, extra placing goal). As with the
    mints (revision 12), a MultiBuild goal only places what fits at that moment,
    so the second goal adds the next farm while grain is still short.
    """
    goal = ET.fromstring(archive.read(SHARED_GRAIN_GOAL))
    farms = goal.findall("./PlanList/Plan[@classname='EAI::CPlanPlaceWorkshop']")
    if (goal.findtext('./Config/Good') != 'Grain' or goal.findtext('./Config/Policy') != 'High'
            or len(farms) != 1 or farms[0].findtext('./PlacementHelper/Group') != 'GrainBarn'
            or farms[0].find('MultiBuild') is not None):
        raise ValueError('Unexpected shared grain goal.')
    ET.SubElement(farms[0], 'MultiBuild').text = '2'
    ET.indent(goal, space='    ')
    first = ET.tostring(goal, encoding='utf-8', xml_declaration=True)
    plans = goal.find('PlanList')
    for plan in list(plans):
        if plan is not farms[0]:
            plans.remove(plan)
    farms[0].remove(farms[0].find('MultiBuild'))
    ET.indent(goal, space='    ')
    return first, ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def gold_mint_goal(archive, need_variable):
    """Place one more mint while gold piles up, up to four mints (all WePlay AIs).

    In the grain tournament (December 2026, matches 1-3 and 101-103) every AI
    kept one or two mints all game while gold rose to 20-86 and coal to 30-130
    from turn 30,000 on, and coins stayed at 0-10: soldiers, the coin victory
    point and merchant ranks all wait for coins. GoldStock and CoinageCount are
    the stock and building counts the original goals use (StoneStock, ChurchCount).
    Each time the goal acts it places one mint (no MultiBuild); the count gate
    stops it at four.
    """
    shared = ET.fromstring(mint_goal(archive))
    place = shared.findall("./PlanList/Plan[@classname='EAI::CPlanPlaceWorkshop']")
    toggle = shared.findall("./PlanList/Plan[@classname='EAI::CPlanToggleAlwaysProduction']")
    if len(place) != 1 or len(toggle) != 1:
        raise ValueError('Unexpected coin goal for the gold mint.')
    place[0].remove(place[0].find('MultiBuild'))
    return stock_workshop_goal(need_variable, 'GoldStock', (8, 14, 10, 18), 'CoinageCount', 4, place + toggle)


def stock_workshop_goal(need_variable, stock, bounds, count, limit, plans):
    """One more workshop while its input piles up, until `limit` workshops stand.

    stock and count are native variables (<Good>Stock, <Group>Count); bounds are
    (low peak, low max, high min, high peak) of the stock. Each time the goal acts
    it places one workshop (no MultiBuild); the count gate stops it at limit.
    """
    low_peak, low_max, high_min, high_peak = bounds
    sep = chr(92) * 2

    def term(name):
        return f'<Term class="CFuzzySetProxy"><Name>{name}</Name></Term>'

    goal = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>High</Policy><MinValidity>0.5</MinValidity>'
        f'<DecisionVariable>{need_variable}</DecisionVariable><RuleSet><VariableSetup>'
        f'<FLV><Name>{stock}</Name><SetList>'
        f'<Set><Type>2</Type><Name>Low</Name><MinBound>-1</MinBound><Peak>{low_peak}</Peak><MaxBound>{low_max}</MaxBound></Set>'
        f'<Set><Type>3</Type><Name>High</Name><MinBound>{high_min}</MinBound><Peak>{high_peak}</Peak><MaxBound>100000</MaxBound></Set>'
        f'</SetList></FLV><FLV><Name>{count}</Name><SetList>'
        f'<Set><Type>0</Type><Name>Few</Name><MinBound>0</MinBound><Peak>0</Peak><MaxBound>{limit - 0.5}</MaxBound></Set>'
        f'<Set><Type>0</Type><Name>Enough</Name><MinBound>{limit - 0.5}</MinBound><Peak>{limit}</Peak><MaxBound>9999</MaxBound></Set>'
        f'</SetList></FLV><FLV><Name>{need_variable}</Name><SetList>'
        '<Set><Type>1</Type><Name>LowNeed</Name><MinBound>0</MinBound><Peak>0.1</Peak><MaxBound>0.3</MaxBound></Set>'
        '<Set><Type>1</Type><Name>HighNeed</Name><MinBound>0.6</MinBound><Peak>0.9</Peak><MaxBound>1</MaxBound></Set>'
        '</SetList></FLV></VariableSetup><RuleSetup>'
        '<Rule><Antecedent><Term class="CFuzzyOperatorAND"><TermList>'
        f'{term(stock + sep + "High")}{term(count + sep + "Few")}'
        '</TermList></Term></Antecedent>'
        f'<Consequence>{term(need_variable + sep + "HighNeed")}</Consequence></Rule>'
        f'<Rule><Antecedent>{term(stock + sep + "Low")}</Antecedent>'
        f'<Consequence>{term(need_variable + sep + "LowNeed")}</Consequence></Rule>'
        f'<Rule><Antecedent>{term(count + sep + "Enough")}</Antecedent>'
        f'<Consequence>{term(need_variable + sep + "LowNeed")}</Consequence></Rule>'
        '</RuleSetup></RuleSet></Config><PlanList/></Goal>')
    goal.find('PlanList').extend(plans)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


# Late game (December 2026, owner: stock targets that grow during the game, for
# every good the AI needs). PrefStock cannot change at runtime (no Lua setter;
# AssignAIProfile only before the game), but <Good>Stock, <Good>Requests and
# <Group>Count are filled on every evaluation (lab probe, matches 401-410). Each
# goal places one more workshop while the stock is below a higher target, once
# `start` workshops stand (the shared goal built the first ones), up to `limit`.
# Building material always grows; every other good only while it is requested.
# Wood has no opening gate. Foresters come from balanced_forester_goal (one per woodcutter's hut). The
# game tears down woodcutters of cut-down forests, and the shared forester goal
# (Normal) waits for inefficient woodcutters; r25 match 215: Kingfredo had 0-1
# wood from turn 6,000 on with his wood goal off (fewer than two woodcutters).
# Plain food grows through bakeries only: more fisher's huts empty the fishing
# grounds (owner, December 2026). Hunters, coking plants and wells stay with the
# shared goals.
# good: (workshop group, stock bounds (low peak, low max, high min, high peak), start, limit, needs requests)
LATE_MATERIAL = {
    'Plank': ('Sawmill', (25, 40, 30, 50), 1, 5, False),
    # start 0: the three first stonecutters empty their rocks by turn 10,000-25,000 and are torn down; with
    # none left a goal that needs one standing never acts again (matches 520-527: no hut in 50 % of the runs).
    'Stone': ('StonecuttersHut', (25, 40, 30, 50), 0, 8, False),
    'Wood': ('WoodcuttersHut', (25, 40, 30, 50), 0, 6, False),
    'Grain': ('GrainBarn', (15, 30, 20, 35), 1, 6, False),
    'Tool': ('ToolmakersShop', (6, 12, 10, 16), 1, 3, True),
    'PlainFood': ('Bakery', (10, 20, 15, 25), 1, 3, True),
    'FancyFood': ('Butchery', (8, 15, 12, 20), 1, 3, True),
    'Animal': ('Piggery', (8, 15, 12, 20), 1, 3, True),
    'Flour': ('Windmill', (8, 15, 12, 20), 1, 3, True),
    'Beer': ('Brewery', (8, 15, 12, 20), 1, 3, True),
    'Coal': ('CoalMinersHut', (10, 20, 15, 25), 1, 4, True),
    'IronOre': ('IronMinersHut', (10, 20, 15, 25), 1, 4, True),
    'Iron': ('IronSmelt', (8, 15, 12, 20), 1, 3, True),
    'Gold': ('GoldMinersHut', (8, 15, 12, 20), 1, 4, True),
    'Coin': ('Coinage', (8, 15, 12, 20), 1, 3, True),
    'Weapon': ('BlacksmithsShop', (6, 12, 10, 16), 1, 3, True),
    'Wool': ('ShepherdsHut', (8, 15, 12, 20), 1, 3, True),
    'Cloth': ('WeavingMill', (8, 15, 12, 20), 1, 3, True),
    'Garment': ('TailorsShop', (6, 12, 10, 16), 1, 3, True),
    'Paper': ('PaperMill', (6, 12, 10, 16), 1, 3, True),
    'Book': ('Bookbindery', (6, 12, 10, 16), 1, 3, True),
    'Horse': ('Stable', (4, 8, 6, 10), 1, 2, True),
    'Wheel': ('WheelmakersShop', (4, 8, 6, 10), 1, 2, True),
    'Jewelery': ('GoldsmithsShop', (4, 8, 6, 10), 1, 2, True),
}
LATE_SOURCES = {'Book': 'Config/AI/Shared/Goals/GoodBooks.xml'}
# First 15 minutes (owner, December 2026): one iron mine and one smelter, on demand and not before the tool stock
# starts to fall (starting stock 20); later the late goals above take over. Tools need iron, and the
# smelter's own worker needs a tool: with stock 0 no smelter is staffed (Kingfredo's weak runs made 0 iron).
EARLY_IRON = {
    'IronOre': ('IronMinersHut', (10, 20, 15, 25), 0, 1, False),
    'Iron': ('IronSmelt', (8, 15, 12, 20), 0, 1, False),
    # Fancy food (sausage) is short for a long time: stock below 5 in 53 % of the samples to turn 10,000 and 60 % to
    # 30,000; the first pig came at turn 18,088 and the first sausage at 20,125 (108 AI runs). One pig farm and one
    # butcher from the start, on demand (owner, December 2026).
    'Animal': ('Piggery', (8, 15, 12, 20), 0, 1, False),
    # Owner (December 2026, from the economy screens): plain food is easiest through fish, one fisher per fishing
    # ground; meat through hunters, one per sector with game, and at least one butcher per hunter or pig farm.
    # Maps: game in 8-24 sectors and 40-62 spawns, fishing grounds in 6-12 sectors (4-5 in a home sector).
    'Animal#hunt': ('HuntersHut', (8, 15, 12, 20), 0, 3, False),
    'PlainFood#fish': ('FishersHut', (10, 20, 15, 25), 0, 4, False),
}



BUTCHER_LIMIT = 6


def butcher_per_source_goal(archive, prefix):
    """At least one butcher per hunter's hut or pig farm (owner, December 2026).

    Rule (h, p): at least h hunters' huts and p pig farms and fewer than h + p butchers -> a butcher is needed.
    The butcher placement and its production plan come from the shared fancy food goal."""
    sep = chr(92) * 2
    shared = ET.fromstring(archive.read('Config/AI/Shared/Goals/GoodFancyFood.xml'))
    plans = [plan for plan in shared.findall('./PlanList/Plan')
             if plan.get('classname') in ('EAI::CPlanPlaceWorkshop', 'EAI::CPlanToggleAlwaysProduction')
             and (plan.findtext('./PlacementHelper/Group') or plan.findtext('Group')) == 'Butchery']
    if len(plans) < 1 or plans[0].get('classname') != 'EAI::CPlanPlaceWorkshop':
        raise ValueError('Unexpected shared fancy food goal.')

    def term(name):
        return f'<Term class="CFuzzySetProxy"><Name>{name}</Name></Term>'

    def ge(variable, label, top):
        return ''.join(f'<Set><Type>3</Type><Name>{label}{k}</Name><MinBound>{k - 0.5}</MinBound><Peak>{k}</Peak>'
                       f'<MaxBound>9999</MaxBound></Set>' for k in range(1, top + 1))

    lt = ''.join(f'<Set><Type>2</Type><Name>Lt{k}</Name><MinBound>-1</MinBound><Peak>{k - 1}</Peak>'
                 f'<MaxBound>{k - 0.5}</MaxBound></Set>' for k in range(1, BUTCHER_LIMIT + 1))
    need = f'{prefix}ButcherNeed'
    rules = ''
    for h in range(0, 4):
        for p in range(0, 3):
            if h + p < 1:
                continue
            terms = ''.join((term(f'HuntersHutCount{sep}H{h}') if h else '', term(f'PiggeryCount{sep}P{p}') if p else '',
                             term(f'ButcheryCount{sep}Lt{h + p}')))
            rules += (f'<Rule><Antecedent><Term class="CFuzzyOperatorAND"><TermList>{terms}</TermList></Term></Antecedent>'
                      f'<Consequence>{term(need + sep + "HighNeed")}</Consequence></Rule>')
    goal = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>High</Policy><MinValidity>0.5</MinValidity>'
        f'<DecisionVariable>{need}</DecisionVariable><RuleSet><VariableSetup>'
        f'<FLV><Name>HuntersHutCount</Name><SetList>{ge("HuntersHutCount", "H", 3)}</SetList></FLV>'
        f'<FLV><Name>PiggeryCount</Name><SetList>{ge("PiggeryCount", "P", 2)}</SetList></FLV>'
        f'<FLV><Name>ButcheryCount</Name><SetList>{lt}</SetList></FLV>'
        f'<FLV><Name>{need}</Name><SetList>'
        '<Set><Type>1</Type><Name>LowNeed</Name><MinBound>0</MinBound><Peak>0.1</Peak><MaxBound>0.3</MaxBound></Set>'
        '<Set><Type>1</Type><Name>HighNeed</Name><MinBound>0.6</MinBound><Peak>0.9</Peak><MaxBound>1</MaxBound></Set>'
        f'</SetList></FLV></VariableSetup><RuleSetup>{rules}</RuleSetup></RuleSet></Config><PlanList/></Goal>')
    goal.find('PlanList').extend(plans)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


# Cleric AIs only (owner, December 2026): a brother is worth 91 points and a father 133 (training + use), but the
# paper mill came at turn 33,000-39,000, the bookbindery was still 0.1-0.3 at turn 30,000 and the book stock stayed
# at the starting 3 until then (brothers 4-7 and fathers about 1 per game). One mill and one bindery from the start.
EARLY_BOOKS = {
    'Paper': ('PaperMill', (6, 12, 10, 16), 0, 1, False),
    'Book': ('Bookbindery', (6, 12, 10, 16), 0, 1, False),
}


# Traders only (owner, December 2026): jewelry is 1 gold and feeds princes (12+30 points) and lords (26+52);
# it came at turn 30,000-40,000. One goldsmith on demand from the start.
EARLY_GOLDSMITH = {'Jewelery': ('GoldsmithsShop', (4, 8, 6, 10), 0, 1, False)}


def early_iron(archive, prefix, books=False, goldsmith=False):
    goals = late_material_goals(archive, prefix, EARLY_IRON, 'Early', always=False)
    if books:
        # Always producing: on demand the paper mill (placed at turn ~11,000) made nothing until the bookbindery stood
        # (turn 25,000+), and the bookbindery did not come while there was no paper (matches 520-528, early books).
        goals.update(late_material_goals(archive, prefix, EARLY_BOOKS, 'Early', always=True))
    if goldsmith:
        goals.update(late_material_goals(archive, prefix, EARLY_GOLDSMITH, 'Early', always=False))
    goals[f'Goals/{prefix}ButcherPerSource.xml'] = butcher_per_source_goal(archive, prefix)
    return goals


def late_material_goals(archive, prefix, table=None, suffix='Late', always=True, gated=()):
    """Late placing goals per good (table: LATE_MATERIAL). always: workshops of goods that are not
    requested run continuously; gated: goods whose goal only acts while the tool stock falls."""
    sep = chr(92) * 2
    toggle_path = "./PlanList/Plan[@classname='EAI::CPlanToggleAlwaysProduction']"
    sawmill_on = ET.fromstring(archive.read(SHARED_PLANK_GOAL)).find(toggle_path)
    if sawmill_on is None or sawmill_on.findtext('Group') != 'Sawmill' or sawmill_on.findtext('ToggleOn') != 'true':
        raise ValueError('Unexpected shared sawmill production plan.')

    def term(name):
        return f'<Term class="CFuzzySetProxy"><Name>{name}</Name></Term>'

    goals = {}
    for key, (group, (low_peak, low_max, high_min, high_peak), start, limit, requested) in (table or LATE_MATERIAL).items():
        good = key.split('#')[0]  # 'Animal#hunt': a second goal for the same good
        name = key.replace('#', '')
        shared = ET.fromstring(archive.read(LATE_SOURCES.get(good, f'Config/AI/Shared/Goals/Good{good}.xml')))
        place = [plan for plan in shared.findall("./PlanList/Plan[@classname='EAI::CPlanPlaceWorkshop']")
                 if plan.findtext('./PlacementHelper/Group') == group]
        if shared.findtext('./Config/Good') != good or len(place) != 1:
            raise ValueError(f'Unexpected shared {good} goal for the late target.')
        multi = place[0].find('MultiBuild')
        if multi is not None:
            place[0].remove(multi)  # one workshop each time the goal acts
        toggle = next((plan for plan in shared.findall(toggle_path) if plan.findtext('Group') == group), None)
        if toggle is None and not requested and always:
            # Building material: keep the new workshop producing (as the stone goal does).
            toggle = copy.deepcopy(sawmill_on)
            toggle.find('Group').text = group
        need, stock, count = f'{prefix}{name}{suffix}Need', f'{good}Stock', f'{group}Count'
        requests = f'{good}Requests'
        demand = (f'<FLV><Name>{requests}</Name><SetList>'
                  '<Set><Type>2</Type><Name>None</Name><MinBound>-1</MinBound><Peak>0</Peak><MaxBound>0.5</MaxBound></Set>'
                  '<Set><Type>3</Type><Name>Some</Name><MinBound>0</MinBound><Peak>0.5</Peak><MaxBound>100000</MaxBound></Set>'
                  '</SetList></FLV>') if requested else ''
        gate_var = ('<FLV><Name>ToolStock</Name><SetList><Set><Type>2</Type><Name>Falling</Name>'
                    '<MinBound>-1</MinBound><Peak>12</Peak><MaxBound>17</MaxBound></Set></SetList></FLV>'
                    ) if good in gated else ''
        opening = (f'<Set><Type>2</Type><Name>Opening</Name><MinBound>-1</MinBound><Peak>{start - 1}</Peak>'
                   f'<MaxBound>{start - 0.5}</MaxBound></Set>') if start > 0 else ''
        goal = ET.fromstring(
            '<Goal><Config type="Standard"><Policy>High</Policy><MinValidity>0.5</MinValidity>'
            f'<DecisionVariable>{need}</DecisionVariable><RuleSet><VariableSetup>'
            f'<FLV><Name>{stock}</Name><SetList>'
            f'<Set><Type>2</Type><Name>Low</Name><MinBound>-1</MinBound><Peak>{low_peak}</Peak><MaxBound>{low_max}</MaxBound></Set>'
            f'<Set><Type>3</Type><Name>High</Name><MinBound>{high_min}</MinBound><Peak>{high_peak}</Peak><MaxBound>100000</MaxBound></Set>'
            f'</SetList></FLV>{demand}{gate_var}<FLV><Name>{count}</Name><SetList>'
            + opening +
            f'<Set><Type>3</Type><Name>Started</Name><MinBound>{start - 0.5}</MinBound><Peak>{start}</Peak><MaxBound>9999</MaxBound></Set>'
            f'<Set><Type>2</Type><Name>Few</Name><MinBound>-1</MinBound><Peak>{limit - 1}</Peak><MaxBound>{limit - 0.5}</MaxBound></Set>'
            f'<Set><Type>3</Type><Name>Enough</Name><MinBound>{limit - 0.5}</MinBound><Peak>{limit}</Peak><MaxBound>9999</MaxBound></Set>'
            f'</SetList></FLV><FLV><Name>{need}</Name><SetList>'
            '<Set><Type>1</Type><Name>LowNeed</Name><MinBound>0</MinBound><Peak>0.1</Peak><MaxBound>0.3</MaxBound></Set>'
            '<Set><Type>1</Type><Name>HighNeed</Name><MinBound>0.6</MinBound><Peak>0.9</Peak><MaxBound>1</MaxBound></Set>'
            '</SetList></FLV></VariableSetup><RuleSetup>'
            '<Rule><Antecedent><Term class="CFuzzyOperatorAND"><TermList>'
            f'{term(stock + sep + "Low")}{term(count + sep + "Started")}{term(count + sep + "Few")}'
            f'{term(requests + sep + "Some") if requested else ""}'
            f'{term("ToolStock" + sep + "Falling") if good in gated else ""}'
            '</TermList></Term></Antecedent>'
            f'<Consequence>{term(need + sep + "HighNeed")}</Consequence></Rule>'
            + ''.join(f'<Rule><Antecedent>{term(name)}</Antecedent>'
                      f'<Consequence>{term(need + sep + "LowNeed")}</Consequence></Rule>'
                      for name in [stock + sep + 'High', count + sep + 'Enough']
                      + ([count + sep + 'Opening'] if start > 0 else [])
                      + ([requests + sep + 'None'] if requested else []))
            + '</RuleSetup></RuleSet></Config><PlanList/></Goal>')
        plans = [place[0]] + ([toggle] if toggle is not None else [])
        goal.find('PlanList').extend(plans)
        ET.indent(goal, space='    ')
        goals[f'Goals/{prefix}{name}{suffix}.xml'] = ET.tostring(goal, encoding='utf-8', xml_declaration=True)
    return goals


SHARED_IRON_GOAL = 'Config/AI/Shared/Goals/GoodIron.xml'
SHARED_WEAPON_GOAL = 'Config/AI/Shared/Goals/GoodWeapon.xml'


def armoury_goals(archive, prefix):
    """Iron smelters while ore piles up and smithies while iron piles up (all WePlay AIs).

    In the mint tournament (revision 15 and the round-2 AI revisions, December
    2026) the extra mints raised coins to 14-54 by turn 60,000, but armies stood
    at 0-8 in the same games: a unit needs a weapon as well as coins, and the
    teams held 0-6 weapons. Lord George II sat on 46 iron ore with 4 iron. The
    shared iron and weapon goals place one smelter and one smithy only when the
    good value demands it. Returns {file name: goal} for <prefix>IronSmelters.xml
    and <prefix>Smithies.xml with the decision variables <prefix>SmelterNeed and
    <prefix>SmithyNeed.
    """
    iron = ET.fromstring(archive.read(SHARED_IRON_GOAL))
    smelt = iron.findall("./PlanList/Plan[@classname='EAI::CPlanPlaceWorkshop']")
    smelt_on = iron.findall("./PlanList/Plan[@classname='EAI::CPlanToggleAlwaysProduction']")
    weapon = ET.fromstring(archive.read(SHARED_WEAPON_GOAL))
    smithy = weapon.findall("./PlanList/Plan[@classname='EAI::CPlanPlaceWorkshop']")
    smithy_on = weapon.findall("./PlanList/Plan[@classname='EAI::CPlanToggleAlwaysProduction']")
    if (len(smelt) != 1 or len(smelt_on) != 1 or smelt[0].findtext('./PlacementHelper/Group') != 'IronSmelt'
            or len(smithy) != 1 or len(smithy_on) != 1
            or smithy[0].findtext('./PlacementHelper/Group') != 'BlacksmithsShop'
            or smelt[0].find('MultiBuild') is not None or smithy[0].find('MultiBuild') is not None):
        raise ValueError('Unexpected shared iron or weapon goal.')
    return {
        f'{prefix}IronSmelters.xml': stock_workshop_goal(
            f'{prefix}SmelterNeed', 'IronOreStock', (6, 12, 10, 20), 'IronSmeltCount', 3, smelt + smelt_on),
        f'{prefix}Smithies.xml': stock_workshop_goal(
            f'{prefix}SmithyNeed', 'IronStock', (4, 8, 6, 12), 'BlacksmithsShopCount', 3, smithy + smithy_on),
    }


def extra_mint_goal(archive):
    """A second coin goal that places one more mint and keeps it producing."""
    goal = ET.fromstring(mint_goal(archive))
    plans = goal.find('PlanList')
    for plan in list(plans):
        if plan.get('classname') not in ('EAI::CPlanPlaceWorkshop', 'EAI::CPlanToggleAlwaysProduction'):
            plans.remove(plan)
    multi = plans.find("./Plan[@classname='EAI::CPlanPlaceWorkshop']/MultiBuild")
    if multi is None or len(plans) != 2:
        raise ValueError('Unexpected coin goal for the second mint.')
    plans.find("./Plan[@classname='EAI::CPlanPlaceWorkshop']").remove(multi)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def mint_goal(archive):
    """Turn gold into coins: two mints that run constantly."""
    goal = ET.fromstring(archive.read(SHARED_COIN_GOAL))
    plans = goal.find('PlanList')
    mints = plans.findall("./Plan[@classname='EAI::CPlanPlaceWorkshop']")
    toggles = plans.findall("./Plan[@classname='EAI::CPlanToggleAlwaysProduction']")
    if (goal.findtext('./Config/Good') != 'Coin' or goal.findtext('./Config/Policy') != 'High'
            or len(mints) != 1 or mints[0].findtext('./PlacementHelper/Group') != 'Coinage'
            or mints[0].find('MultiBuild') is not None or len(toggles) != 1
            or toggles[0].findtext('Group') != 'Coinage' or toggles[0].findtext('ToggleOn') != 'true'):
        raise ValueError('Unexpected shared coin goal.')
    ET.SubElement(mints[0], 'MultiBuild').text = '2'
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


# Revision 13: Kingfredo the conqueror. The owner found that he tried too much
# and achieved nothing (16 points and one win in his first 8 tournament matches,
# with a dozen goals at high policy). His focus is now conquest backed by a coin
# and weapon economy; trade and wide research step back.
CONQUEROR_PREFERENCES = {
    'WarfarePref': '2.4f',
    'SciencePref': '0.8f',
    'TradePref': '0.5f',
    'NovicePrefValue': '4.0f',
    'BrotherPrefValue': '3.0f',
    'StrongholdUpgradeBPPrefValue': '0.97f',
    'ChurchUpgradeBPPrefValue': '0.85f',
    'BranchOfficeUpgradeBPPrefValue': '0.3f',
    'FortificationUpgradeBPPrefValue': '0.5f',
    'CoinPrefStock': '30.00f',
    'WeaponPrefStock': '16.00f',
    'CoalPrefStock': '16.00f',
    'GarmentPrefStock': '0.00f',
    'JeweleryPrefStock': '0.00f',
    'BookPrefStock': '4.00f',
    'OrnamentationPrefValue': '0.2f',
    'Victory PointPrefValue': '1.5f',
}
# Military technologies (technologies.lua): Drill, Forced March, Charge Attack,
# Ballistics and Reinforcement, from the cleric profile's weights.
CONQUEROR_TECHNOLOGIES = {
    'DrillPrefValue': ('0.3f', '2.0f'),
    'Forced MarchPrefValue': ('0.3f', '1.8f'),
    'Charge AttackPrefValue': ('0.6f', '2.0f'),
    'BallisticsPrefValue': ('0.4f', '2.0f'),
    'ReinforcementPrefValue': ('0.7f', '1.5f'),
}
CONQUEROR_STOCKS = {'IronPrefStock': ('0.00f', '6.00f')}
# Better food for the war economy first: mints, smiths and smelters, then the
# meat chain that feeds them.
CONQUEROR_FOOD_BOOST = {
    'Coinage': '26.0',
    'BlacksmithsShop': '24.0',
    'IronSmelt': '22.0',
    'Butchery': '20.0',
    'HuntersHut': '18.0',
    'Brewery': '12.0',
    'ToolmakersShop': '19.5',  # right behind the butcher (owner, December 2026)
}
CONQUEROR_NORMAL_POLICY = (
    'Goals/SendExpeditions.xml', 'Goals/BranchOfficeLvl0.xml', 'Goals/ChurchUpgrade.xml', 'Goals/ResearchTech.xml',
)


def set_preference(raw, name, value):
    goal = ET.fromstring(raw)
    found = [entry for entry in goal.findall('Variable') if entry.findtext('Name') == name]
    if len(found) != 1:
        raise ValueError(f'Unexpected preference {name}')
    old = found[0].findtext('Value')
    return replace_xml(raw, preference(name, old), preference(name, value))


def extra_smith_goal(archive):
    """A second weapon goal that places one more blacksmith and keeps it producing."""
    goal = ET.fromstring(archive.read('Config/AI/Shared/Goals/GoodWeapon.xml'))
    plans = goal.find('PlanList')
    keep = [plan for plan in plans if plan.get('classname') in
            ('EAI::CPlanPlaceWorkshop', 'EAI::CPlanToggleAlwaysProduction')
            and plan.findtext('.//Group') == 'BlacksmithsShop']
    if goal.findtext('./Config/Good') != 'Weapon' or len(keep) != 2:
        raise ValueError('Unexpected shared weapon goal.')
    for plan in list(plans):
        if plan not in keep:
            plans.remove(plan)
    for plan in keep:
        multi = plan.find('MultiBuild')
        if multi is not None:
            plan.remove(multi)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def conqueror(archive, source, original_stronghold):
    """Turn the research-first build into the conqueror (revision 13)."""
    preferences = source['Preferences.xml']
    for name, value in CONQUEROR_PREFERENCES.items():
        preferences = set_preference(preferences, name, value)
    preferences = add_preferences(preferences, archive.read(CLERIC_PREFERENCES), CONQUEROR_TECHNOLOGIES)
    preferences = add_preferences(preferences, archive.read(SHARED_PREFERENCES), CONQUEROR_STOCKS)
    source['Preferences.xml'] = preferences
    for name in CONQUEROR_NORMAL_POLICY:
        source[name] = replace_xml(source[name], b'<Policy>High</Policy>', b'<Policy>Normal</Policy>')
    # The original stronghold rule (high need, no prerequisite) at high policy.
    source['Goals/StrongholdLvl0.xml'] = replace_xml(
        original_stronghold, b'<Policy>Normal</Policy>', b'<Policy>High</Policy>')
    source['Goals/KingfredoArmament.xml'] = armament_goal(archive, conqueror=True)
    source['Goals/KingfredoFoodBoost.xml'] = food_boost(archive, priorities=CONQUEROR_FOOD_BOOST)
    source['Goals/KingfredoSmiths.xml'] = extra_smith_goal(archive)
    return source


def threat_distance(raw):
    """Count enemy territory as a threat only within THREAT_DISTANCE sectors."""
    setup = ET.fromstring(raw)
    if setup.find("./Functor[Type='CAnalyzeSectorThreat']") is not None:
        raise ValueError('Unexpected strategy threat analysis.')
    functor = ET.SubElement(setup, 'Functor')
    ET.SubElement(functor, 'Type').text = 'CAnalyzeSectorThreat'
    config = ET.SubElement(functor, 'Config')
    ET.SubElement(config, 'CheckIntervall').text = '50'
    ET.SubElement(config, 'MaxThreatDist').text = str(THREAT_DISTANCE)
    # Revision 5 turned the inherited aggressive attack mode off after early
    # attacks wore the army out (match 39); a fully passive Kingfredo was the
    # wrong answer, so revision 7 keeps it on and instead raises the armament
    # goal's policy, so he attacks with an army that matches his opponents'.
    aggressive = setup.find("./Functor[Type='CAnalyzeGenerals']/Config/Aggressive")
    if aggressive is None or aggressive.text != 'true':
        raise ValueError('Unexpected strategy general analysis.')
    ET.indent(setup, space='    ')
    return ET.tostring(setup, encoding='utf-8', xml_declaration=True)


def threatened_fortifications(raw):
    """Build wooden walls only under threat; keep repairing existing ones.

    The original goal is always valid, so the AI spent wood on walls in the
    first minutes. The build plan moves to a goal that follows
    MilitaryDefendNeed (0 to 1 in the lab probes); repairs stay always valid
    with the lowest policy.
    """
    separator = chr(92) * 2
    goal = ET.fromstring(raw)
    plans = goal.find('PlanList')
    build = plans.find("./Plan[@classname='EAI::CPlanBuildFortifications']") if plans is not None else None
    if build is None or len(plans) != 2 or plans.find("./Plan[@classname='EAI::CPlanRepairFortifications']") is None:
        raise ValueError('Unexpected fortification goal.')
    plans.remove(build)
    repair = ET.fromstring(low_policy(ET.tostring(goal, encoding='utf-8')))
    ET.indent(repair, space='    ')

    def term(name):
        return f'<Term class="CFuzzySetProxy"><Name>{name}</Name></Term>'

    fortify = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>Normal</Policy><MinValidity>0.5</MinValidity>'
        '<DecisionVariable>KingfredoFortifyNeed</DecisionVariable><RuleSet><VariableSetup>'
        '<FLV><Name>MilitaryDefendNeed</Name><SetList>'
        '<Set><Type>2</Type><Name>Low</Name><MinBound>-1</MinBound><Peak>0.2</Peak><MaxBound>0.6</MaxBound></Set>'
        '<Set><Type>3</Type><Name>High</Name><MinBound>0.4</MinBound><Peak>0.9</Peak><MaxBound>10</MaxBound></Set>'
        '</SetList></FLV><FLV><Name>KingfredoFortifyNeed</Name><SetList>'
        '<Set><Type>1</Type><Name>LowNeed</Name><MinBound>0</MinBound><Peak>0.1</Peak><MaxBound>0.3</MaxBound></Set>'
        '<Set><Type>1</Type><Name>HighNeed</Name><MinBound>0.6</MinBound><Peak>0.9</Peak><MaxBound>1</MaxBound></Set>'
        '</SetList></FLV></VariableSetup><RuleSetup>'
        f'<Rule><Antecedent>{term("MilitaryDefendNeed" + separator + "High")}</Antecedent>'
        f'<Consequence>{term("KingfredoFortifyNeed" + separator + "HighNeed")}</Consequence></Rule>'
        f'<Rule><Antecedent>{term("MilitaryDefendNeed" + separator + "Low")}</Antecedent>'
        f'<Consequence>{term("KingfredoFortifyNeed" + separator + "LowNeed")}</Consequence></Rule>'
        '</RuleSetup></RuleSet></Config><PlanList/></Goal>')
    fortify.find('PlanList').append(build)
    ET.indent(fortify, space='    ')
    return (ET.tostring(repair, encoding='utf-8', xml_declaration=True),
            ET.tostring(fortify, encoding='utf-8', xml_declaration=True))


def low_policy(raw):
    """Give an always-valid goal the lowest policy so it yields to the economy."""
    goal = ET.fromstring(raw)
    config = goal.find('Config')
    if config is None or config.find('Policy') is not None or config.findtext('DecisionVariable') != 'DefaultONE':
        raise ValueError('Unexpected fortification goal.')
    policy = ET.Element('Policy')
    policy.text = 'Low'
    config.insert(0, policy)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def prioritize_workshop(archive, path, *, good, group, helper, original_count, count):
    goal = ET.fromstring(archive.read(path))
    plans = goal.find('PlanList')
    workshops = {plan.findtext('./PlacementHelper/Group'): plan
                 for plan in plans.findall("./Plan[@classname='EAI::CPlanPlaceWorkshop']")}
    plan = workshops.get(group)
    if (goal.findtext('./Config/Good') != good or plan is None or len(workshops) != 2
            or plan.find('PlacementHelper').get('classname') != helper
            or plan.findtext('MultiBuild') != original_count):
        raise ValueError(f'Unexpected shared {group} placement plan.')
    multi = plan.find('MultiBuild')
    if multi is None:
        multi = ET.SubElement(plan, 'MultiBuild')
    multi.text = count
    plans.remove(plan)
    plans.insert(0, plan)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def stone_goal(archive):
    goal = ET.fromstring(archive.read(SHARED_STONE_GOAL))
    plans = goal.find('PlanList')
    placement = plans.find("./Plan[@classname='EAI::CPlanPlaceWorkshop']")
    plank = ET.fromstring(archive.read(SHARED_PLANK_GOAL))
    toggle_path = "./Plan[@classname='EAI::CPlanToggleAlwaysProduction']"
    toggle = plank.find('./PlanList/' + toggle_path)
    if (goal.findtext('./Config/Good') != 'Stone' or placement is None
            or placement.findtext('./PlacementHelper/Group') != 'StonecuttersHut'
            or placement.find('PlacementHelper').get('classname') != 'EAI::CPlacementHelperGatherer'
            or plans.find(toggle_path) is not None or toggle is None
            or toggle.findtext('Group') != 'Sawmill' or toggle.findtext('ToggleOn') != 'true'):
        raise ValueError('Unexpected shared stone and sawmill plans.')
    toggle.find('Group').text = 'StonecuttersHut'
    plans.insert(1, toggle)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def constructor_goal(archive):
    goal = capacity_goal(archive, 'Constructor', 'ConstructorNeed')
    plans = goal.findall('./PlanList/Plan')
    if ([plan.get('classname') for plan in plans] != [
            'EAI::CPlanUpgradeConstructor', 'EAI::CPlanPlaceBuilding']
            or plans[1].findtext('./PlacementHelper/Group') != 'ConstructionBuilding'):
        raise ValueError('Unexpected shared constructor plans.')
    tune_capacity_sets(goal, 'ConstructorCount', {'Low': (0, 2, 3), 'Normal': (2, 6, 9)})
    rules = goal.find('./Config/RuleSet/RuleSetup')
    low_count = r'ConstructorCount\\Low'
    baseline = [rule for rule in rules.findall('Rule')
                if any(term.text == low_count for term in rule.findall('./Antecedent//Name'))]
    if len(baseline) != 4:
        raise ValueError('Unexpected shared low-constructor rules.')
    for rule in baseline:
        rules.remove(rule)
    rule = ET.Element('Rule')
    antecedent = ET.SubElement(rule, 'Antecedent')
    term = ET.SubElement(antecedent, 'Term', {'class': 'CFuzzySetProxy'})
    ET.SubElement(term, 'Name').text = low_count
    effect = ET.SubElement(rule, 'Consequence')
    term = ET.SubElement(effect, 'Term', {'class': 'CFuzzySetProxy'})
    ET.SubElement(term, 'Name').text = r'KingfredoConstructorNeed\\HighNeed'
    rules.insert(0, rule)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def strategy(archive, variant=DEFAULT_STRATEGY):
    if variant not in STRATEGIES:
        raise ValueError('Unknown Kingfredo strategy.')
    if any((name.casefold() + '/').startswith(STRATEGY_TARGET.casefold())
           for name in archive.entries):
        raise ValueError('Use an archive without a Kingfredo strategy.')
    source = {
        name.removeprefix(STRATEGY_SOURCE): archive.read(name)
        for name, entry in archive.entries.items()
        if name.startswith(STRATEGY_SOURCE) and entry.values[4] != 256
    }
    if len(source) != 12 or not all(name.endswith('.xml') for name in source):
        raise ValueError('Unexpected MilitaryTradeCleric strategy.')
    preferences = source['Preferences.xml']
    advanced = variant != 'balanced'
    frontier_defence = variant == 'frontier-defence'
    economy = variant == 'economy' or frontier_defence
    fishing = variant == 'fishing' or economy
    smaller_buffer = variant == 'smaller-housing-buffer' or fishing
    novice_supply = variant == 'novice-supply' or smaller_buffer
    research_first = (variant in ('research-first', 'variable-probe', 'native-noop', 'native-surplus', 'conqueror')
                      or novice_supply)
    food_economy = variant == 'sausage' or research_first
    weights = PREFERENCES | COMPETITIVE_PREFERENCES if advanced else PREFERENCES
    if research_first:
        weights = weights | RESEARCH_PREFERENCES
    for name, (old, new) in weights.items():
        preferences = replace_xml(preferences, preference(name, old), preference(name, new))
    if advanced:
        overrides = CONSTRUCTION_RESERVES if economy else COMPETITIVE_RESERVES
        if food_economy:
            overrides = overrides | SAUSAGE_PREFERENCES
            source['Goals/KingfredoFoodBoost.xml'] = food_boost(archive, piggery=economy)
        if novice_supply:
            overrides = overrides | NOVICE_SUPPLY_RESERVES
        if research_first:
            overrides = overrides | TRADE_RESERVES
            # Revision 14: grain (GRAIN_RESERVES) for beer, novices and plain food.
            overrides = overrides | GRAIN_RESERVES
        preferences = add_preferences(preferences, archive.read(SHARED_PREFERENCES), overrides)
    if research_first:
        preferences = add_preferences(preferences, archive.read(CLERIC_PREFERENCES), RESEARCH_TECH_WEIGHTS)
        source['Goals/KingfredoGeologistOn.xml'] = geologist_goal(archive)
        # Named like the shared goal so a strategy-level copy can take its place.
        source['Goals/Population.xml'] = housing_goal(archive, smaller_buffer=smaller_buffer)
        source['Functors.xml'] = threat_distance(source['Functors.xml'])
        source['Goals/BuildFortifications.xml'], source['Goals/KingfredoFortify.xml'] = threatened_fortifications(
            source['Goals/BuildFortifications.xml'])
        source['Goals/KingfredoConstructor.xml'] = constructor_goal(archive)
        source['Goals/KingfredoArmament.xml'] = armament_goal(archive)
        if fishing:
            source['Goals/KingfredoFishing.xml'] = prioritize_workshop(
                archive, SHARED_PLAIN_FOOD_GOAL, good='PlainFood', group='FishersHut',
                helper='EAI::CPlacementHelperGatherer', original_count='2', count='1',
            )
        if economy:
            source['Goals/KingfredoPiggery.xml'] = prioritize_workshop(
                archive, SHARED_ANIMAL_GOAL, good='Animal', group='Piggery',
                helper='EAI::CPlacementHelperRefiner', original_count=None, count='3',
            )
            source['Goals/KingfredoStone.xml'] = stone_goal(archive)
        original_stronghold = source['Goals/StrongholdLvl0.xml']
        research_opening(archive, source)
        source['Goals/BranchOfficeLvl0.xml'] = branch_office_first(
            source['Goals/BranchOfficeLvl0.xml'], archive.read('Config/AI/TradeCleric/Goals/BranchOfficeLvl0.xml'))
        # Named like the shared goal so the strategy-level copy takes its place.
        source['Goals/GoodCoin.xml'] = mint_goal(archive)
        # Revision 12: a MultiBuild goal places only what fits at that moment and
        # Kingfredo stayed at one mint; a second placing goal adds the next one
        # (Highpriest Fab got two smiths from two goals in the tournament).
        source['Goals/KingfredoMints.xml'] = extra_mint_goal(archive)
        # Revision 10: iron smelters get food while iron is short.
        source['Goals/KingfredoIronBoost.xml'] = iron_boost_goal(archive)
        source['Goals/GoodGrain.xml'], source['Goals/KingfredoGrain.xml'] = grain_goals(archive)
        # Revision 15: more mints while gold piles up.
        source['Goals/KingfredoGoldMints.xml'] = gold_mint_goal(archive, 'KingfredoGoldMintNeed')
        # Revision 16: smelters and smithies while ore and iron pile up (armoury_goals).
        source.update({f'Goals/{name}': goal for name, goal in armoury_goals(archive, 'Kingfredo').items()})
        for name, old in RESEARCH_GOALS.items():
            source[name] = replace_xml(source[name], b'<Policy>' + old + b'</Policy>', b'<Policy>High</Policy>')
    source['Preferences.xml'] = preferences
    for name, plan in PRIORITY_GOALS.items():
        goal = ET.fromstring(source[name])
        if goal.find(f'./PlanList/Plan[@classname="{plan}"]') is None:
            raise ValueError(f'Unexpected plan in {name}')
        # Expeditions claim trade posts; revision 4 tied them to novice production
        # and sent two per match against 25 to 33 by the original trade AIs.
        policy = b'<Policy>High</Policy>' if advanced else b'<Policy>Normal</Policy>'
        source[name] = replace_xml(source[name], b'<Policy>Low</Policy>', policy)
    if variant == 'conqueror':
        source = conqueror(archive, source, original_stronghold)
    if frontier_defence:
        # The offline match installs the distance-aware camp policy in place of these goals.
        del source['Goals/BuildFortifications.xml']
        source.pop('Goals/KingfredoFortify.xml', None)
        del source['Goals/GarrisonClerics.xml']
    if variant == 'native-noop':
        # Needs the Gold bot lab adapter (gold_ai_extensions.h); other adapters do not know the class.
        source['Goals/KingfredoNativeNoop.xml'] = (
            b'<?xml version="1.0" encoding="utf-8"?>'
            b'<Goal><Config type="Standard"><Policy>High</Policy>'
            b'<MinValidity>0.2</MinValidity><DecisionVariable>DefaultONE</DecisionVariable></Config>'
            b'<PlanList><Plan classname="EAI::CPlanKingfredoNoop"></Plan></PlanList></Goal>')
    if variant == 'native-surplus':
        # Needs the Gold bot lab adapter (gold_ai_extensions.h); other adapters do not know the class.
        for good, reserve in SURPLUS_RESERVES.items():
            source[f'Goals/KingfredoSurplus{good}.xml'] = surplus_goal(good, reserve)
    if 'Goals/BranchOfficeLvl0.xml' in source:
        source['Goals/BranchOfficeLvl0.xml'] = after_church(
            source['Goals/BranchOfficeLvl0.xml'], source['Goals/ChurchLvl0.xml'], 'BranchOffice')
    source['Goals/StrongholdLvl0.xml'] = after_church(
        source['Goals/StrongholdLvl0.xml'], source['Goals/ChurchLvl0.xml'], 'Stronghold')
    source['Functors.xml'] = attacking_generals(source['Functors.xml'])
    source['Goals/GoodPlainFood.xml'] = fish_first(archive)
    # December 2026 (owner: he runs out of building material): stonecutters as in 'economy'.
    source.setdefault('Goals/KingfredoStone.xml', stone_goal(archive))
    source.update(material_goals(archive, 'Kingfredo'))
    source.update(late_material_goals(archive, 'Kingfredo'))
    source.update(early_iron(archive, 'Kingfredo', books=True))
    source['Goals/Forester.xml'] = balanced_forester_goal(archive)
    # December 2026 (owner): tier-2 research needs brothers, brothers need books;
    # Queen Marry X's bookbindery right after the church (local import: ais imports this module).
    from ais.queen_marry_x import bookbindery_goal
    source['Goals/KingfredoBookbindery.xml'] = bookbindery_goal(archive).replace(
        b'QueenBookbinderyNeed', b'KingfredoBookbinderyNeed')
    source['Goals/KingfredoChurchUpgrade.xml'] = church_upgrade_early(
        source['Goals/ChurchLvl0.xml'], 'KingfredoChurchUpgradeNeed')
    # upgrade_goals (December 2026) tried and not used: docs/ai/WEPLAY-AIS.md, upgrade goals.
    source['Preferences.xml'] = cap_training_reserves(source['Preferences.xml'])
    # December 2026 (owner): he lacks prestige; the Highest Prestige goal is named Culture.
    source['Preferences.xml'] = add_goal_weights(source['Preferences.xml'], {'Culture': '3.0f'})
    apply_stone_gate(source, archive)
    source['Preferences.xml'] = apply_owner_settings('Kingfredo', source['Preferences.xml'])
    apply_owner_goals('Kingfredo', source, archive)
    if variant == DEFAULT_STRATEGY:
        import play_styles
        play_styles.apply('Kingfredo', source, archive)
    if variant == 'variable-probe':
        if os.environ.get('KINGFREDO_PROBE_SET') == 'vp':
            # Victory point status (CAnalyzeVPStatus, CAnalyzeTradeBoard): which
            # share of the evaluations each variable spends above 0.1 ... 0.9.
            for name in VP_PROBE_VARIABLES:
                for percent in VP_PROBE_PERCENTS:
                    source[f'Goals/KingfredoProbe{name}{percent}.xml'] = threshold_goal(
                        name, percent / 100, label=percent)
            return {STRATEGY_TARGET + name: raw for name, raw in source.items()}
        if os.environ.get('KINGFREDO_PROBE_SET') == 'fine':
            for name in FINE_PROBE_VARIABLES:
                for threshold in FINE_PROBE_THRESHOLDS:
                    source[f'Goals/KingfredoProbe{name}{threshold}.xml'] = threshold_goal(name, threshold)
            return {STRATEGY_TARGET + name: raw for name, raw in source.items()}
        # Lab bisection: KINGFREDO_PROBES=VarA,VarB limits the probes.
        selected = [name for name in os.environ.get('KINGFREDO_PROBES', '').split(',') if name]
        for name, ornament in PROBE_VARIABLES.items():
            if not selected or name in selected:
                source[f'Goals/KingfredoProbe{name}.xml'] = probe_goal(name, ornament)
    return {STRATEGY_TARGET + name: raw for name, raw in source.items()}


# Variables named in the executable that no original goal reads, plus two known
# controls. Each probe goal acts only while its variable is about 1 or more. Its
# plan is a native lab class (native/gold_ai_extensions.h, Gold bot lab adapter
# only) that reports each evaluation through the lab memory channel. The AI
# debug interface does not report goal values outside the developer panel, and
# ornament plans crash the game for every ornament the culture goals do not use.
PROBE_VARIABLES = {
    'MilitaryLvlDiff': 'Lantern_01',
    'VPRatio': 'Lantern_01',
    'EnemyMilitaryValue': 'Lantern_01',
    'MilitaryValue': 'Lantern_01',
    'MilitaryDefendNeed': 'Lantern_01',
    'TradePostNeed': 'Lantern_01',
    'SiegeWeaponNeed': 'Lantern_01',
    'EnemyAttacking': 'Lantern_01',
}
PROBE_BANDS = (  # input set: (type, min, peak, max) -> output peak
    ('Negative', 2, -100000, -1, 0, 0.05),
    ('Zero', 1, -0.5, 0, 0.5, 0.2),
    ('One', 1, 0, 1, 2, 0.6),
    ('Few', 1, 1, 5, 10, 0.7),
    ('Many', 1, 5, 20, 50, 0.8),
    ('Large', 1, 20, 100, 500, 0.9),
    ('Huge', 3, 100, 1000, 100000, 0.95),
)


# KINGFREDO_PROBE_SET=fine: one probe per variable and threshold, to find the
# value range of variables that the first probe found always active.
FINE_PROBE_VARIABLES = ('EnemyMilitaryValue', 'MilitaryValue', 'MilitaryDefendNeed', 'TradePostNeed')
FINE_PROBE_THRESHOLDS = (1, 2, 5, 10, 20, 50, 100, 500)


VP_PROBE_VARIABLES = ('MyVPNeed', 'EnemyVPNeed', 'VPRatio')
VP_PROBE_PERCENTS = (5, 25, 50, 75, 95)


def threshold_goal(variable, threshold, label=None):
    """A goal valid (0.9) above threshold and invalid (0.1) below; its native plan counts evaluations."""
    label = threshold if label is None else label
    output = f'KingfredoProbe{variable}{label}'
    low, high = threshold * 0.95, threshold * 1.05
    sets = (f'<Set><Type>2</Type><Name>Below</Name><MinBound>-1000000</MinBound><Peak>{low}</Peak>'
            f'<MaxBound>{high}</MaxBound></Set>'
            f'<Set><Type>3</Type><Name>Above</Name><MinBound>{low}</MinBound><Peak>{high}</Peak>'
            '<MaxBound>1000000000</MaxBound></Set>')
    outputs = ('<Set><Type>1</Type><Name>Below</Name><MinBound>0</MinBound><Peak>0.1</Peak><MaxBound>0.2</MaxBound></Set>'
               '<Set><Type>1</Type><Name>Above</Name><MinBound>0.8</MinBound><Peak>0.9</Peak><MaxBound>1</MaxBound></Set>')
    rules = ''.join(
        f'<Rule><Antecedent><Term class="CFuzzySetProxy"><Name>{variable}\\\\{name}</Name></Term></Antecedent>'
        f'<Consequence><Term class="CFuzzySetProxy"><Name>{output}\\\\{name}</Name></Term></Consequence></Rule>'
        for name in ('Below', 'Above'))
    goal = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>Normal</Policy><MinValidity>0.5</MinValidity>'
        f'<DecisionVariable>{output}</DecisionVariable><RuleSet><VariableSetup>'
        f'<FLV><Name>{variable}</Name><SetList>{sets}</SetList></FLV>'
        f'<FLV><Name>{output}</Name><SetList>{outputs}</SetList></FLV>'
        f'</VariableSetup><RuleSetup>{rules}</RuleSetup></RuleSet></Config><PlanList>'
        f'<Plan classname="EAI::CPlanKingfredoProbe_{variable}_{label}"></Plan></PlanList></Goal>')
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def probe_plan(variable, ornament):
    # KINGFREDO_PROBE_PLAN selects the probe action: native (default, needs the
    # Gold bot lab adapter), reward (no visible effect) or ornament.
    mode = os.environ.get('KINGFREDO_PROBE_PLAN', 'native')
    if mode == 'reward':
        return '<Plan classname="EAI::CPlanUseReward"></Plan>'
    if mode == 'ornament':
        ornament = os.environ.get('KINGFREDO_PROBE_ORNAMENT', ornament)
        return ('<Plan classname="EAI::CPlanPlaceDoodad"><PlacementHelper classname="EAI::CPlacementHelperOrnamental">'
                f'<Group>{ornament}</Group></PlacementHelper></Plan>')
    return f'<Plan classname="EAI::CPlanKingfredoProbe_{variable}"></Plan>'


def probe_goal(variable, ornament):
    output = f'KingfredoProbe{variable}'

    def flv(name, sets):
        xml = f'<FLV><Name>{name}</Name><SetList>'
        for set_name, kind, low, peak, high in sets:
            xml += (f'<Set><Type>{kind}</Type><Name>{set_name}</Name><MinBound>{low}</MinBound>'
                    f'<Peak>{peak}</Peak><MaxBound>{high}</MaxBound></Set>')
        return xml + '</SetList></FLV>'

    inputs = [(name, kind, low, peak, high) for name, kind, low, peak, high, _ in PROBE_BANDS]
    outputs = [(name, 1, round(level - 0.07, 2), level, round(level + 0.07, 2))
               for name, _, _, _, _, level in PROBE_BANDS]
    rules = ''.join(
        f'<Rule><Antecedent><Term class="CFuzzySetProxy"><Name>{variable}\\\\{name}</Name></Term></Antecedent>'
        f'<Consequence><Term class="CFuzzySetProxy"><Name>{output}\\\\{name}</Name></Term></Consequence></Rule>'
        for name, *_ in PROBE_BANDS)
    goal = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>Normal</Policy><MinValidity>0.5</MinValidity>'
        f'<DecisionVariable>{output}</DecisionVariable><RuleSet><VariableSetup>'
        f'{flv(variable, inputs)}{flv(output, outputs)}</VariableSetup><RuleSetup>{rules}</RuleSetup>'
        '</RuleSet></Config><PlanList>' + probe_plan(variable, ornament) + '</PlanList></Goal>')
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def build_interface(raw, profiles=()):
    archive = Archive(raw)
    profile = archive.read(PROFILE_ENTRY)
    if sha(profile) not in PROFILE_SOURCES:
        raise ValueError('Use Gold or History with the original AI-profile script.')
    icons = archive.read(ICON_FACTORY_ENTRY)
    if sha(icons) != ICON_FACTORY_SOURCE:
        raise ValueError('Use Gold or History with the original portrait lookup script.')
    extra_profiles = b''.join(weplay_ais.profile_lua(other) for other in profiles)
    extra_portraits = b''.join(weplay_ais.portrait_lua(other) for other in profiles)
    return archive.replace({PROFILE_ENTRY: profile + PROFILE + extra_profiles,
                            ICON_FACTORY_ENTRY: icons + PORTRAIT_LOOKUP + extra_portraits})


def extract_tree(archive, target):
    seen = set()
    for name, entry in archive.entries.items():
        if name == '.' and entry.values[4] == 256:
            continue
        parts = name.split('/')
        if (any(not part or part in ('.', '..') or ':' in part for part in parts)
                or name.casefold() in seen):
            raise ValueError(f'Unsafe or ambiguous archive member: {name}')
        seen.add(name.casefold())
        path = target.joinpath(*parts)
        if entry.values[4] == 256:
            path.mkdir(parents=True, exist_ok=True)
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            with path.open('xb') as stream:
                stream.write(archive.read(name))


def verify_shr(original, packed, added):
    files = {n for n, e in original.entries.items() if e.values[4] != 256}
    rebuilt = {n for n, e in packed.entries.items() if e.values[4] != 256}
    if rebuilt != files | added.keys():
        raise ValueError('Repacked Shr.bba has a different file inventory.')
    for name in sorted(files):
        if packed.read(name) != original.read(name):
            raise ValueError(f'S7Packer changed an existing file: {name}')
    for name, data in added.items():
        if packed.read(name) != data:
            raise ValueError(f'S7Packer changed a Kingfredo file: {name}')
    return len(files)


def pack(packer, tree, result, timeout=600):
    """Run S7Packer in its own minimized console and close it once the archive is complete.

    S7Packer needs a real console and waits for a keypress after packing, so it
    cannot run from a script's pipe. The archive counts as complete when it has
    stopped growing and parses as a BBA archive.
    """
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 7  # SW_SHOWMINNOACTIVE
    process = subprocess.Popen([str(packer), str(tree), str(result)], startupinfo=startup,
                               creationflags=subprocess.CREATE_NEW_CONSOLE)
    deadline, size, stable = time.monotonic() + timeout, -1, 0
    try:
        while process.poll() is None:
            if time.monotonic() > deadline:
                raise RuntimeError('S7Packer did not finish in time.')
            current = result.stat().st_size if result.exists() else -1
            stable = stable + 1 if current == size and current > 0 else 0
            size = current
            if stable >= 4:
                try:
                    Archive(result.read_bytes())
                    break
                except (OSError, ValueError, IndexError, struct.error):
                    stable = 0
            time.sleep(0.5)
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=15)
    if not result.exists():
        raise RuntimeError(f'S7Packer exited with {process.returncode} without an archive.')


def build(source, destination, packer=None, variant=DEFAULT_STRATEGY):
    """Build the archive pair. Without packer, bba.Archive.add writes Shr.bba (no external tool)."""
    source, destination = source.resolve(), destination.resolve()
    if destination.exists() or destination.is_relative_to(source):
        raise ValueError('Choose a new output directory outside the source archive directory.')
    if packer is not None:
        packer = packer.resolve(strict=True)
        pin = json.loads((ROOT / 'tools/s7packer/upstream.json').read_text(encoding='utf-8'))
        if sha(packer.read_bytes()) != pin['windows_asset']['executable_sha256']:
            raise ValueError('Use the verified Windows S7Packer 1.2 executable.')
    shr_raw = (source / 'Shr.bba').read_bytes()
    interface_raw = (source / 'Interface.bba').read_bytes()
    shr = Archive(shr_raw)
    strategy_files = strategy(shr, variant)
    if any(name.casefold() == PORTRAIT_ENTRY.casefold() for name in shr.entries):
        raise ValueError('The source already contains the Kingfredo portrait.')
    portrait = PORTRAIT_SOURCE.read_bytes()
    additions = strategy_files | {PORTRAIT_ENTRY: portrait}
    # The other WePlay AIs (weplay_ais.py) ship in the same archive pair.
    others = {}
    for other in weplay_ais.PROFILES:
        files, revision, base = weplay_ais.strategy_files(shr, other)
        if any(name.casefold() == other.portrait_entry.casefold() for name in shr.entries):
            raise ValueError(f'The source already contains the {other.name} portrait.')
        image = other.portrait_source.read_bytes()
        additions |= files | {other.portrait_entry: image}
        others[other.name] = {
            'folder': other.folder, 'base': base, 'revision': revision, 'files': sorted(files),
            'portrait': {'index': other.portrait_index, 'file': other.portrait_entry, 'sha256': sha(image)},
        }
    interface_mod = build_interface(interface_raw, weplay_ais.PROFILES)
    changed, additions = replace_shared_goals(shr, additions)
    if changed:
        shr = Archive(shr.replace(changed))
    work = ROOT / 'work'
    work.mkdir(exist_ok=True)
    with TemporaryDirectory(prefix='kingfredo-', dir=work) as temp:
        staging = Path(temp)
        payload = staging / 'ready'
        payload.mkdir()
        result = payload / 'Shr.bba'
        if packer is None:
            result.write_bytes(shr.add(additions))
        else:
            tree = staging / 'Shr'
            tree.mkdir()
            extract_tree(shr, tree)
            for name, raw in additions.items():
                path = tree.joinpath(*PurePosixPath(name).parts)
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(raw)
            pack(packer, tree, result)
        shr_mod = result.read_bytes()
        originals_checked = verify_shr(shr, Archive(shr_mod), additions)
        (payload / 'Interface.bba').write_bytes(interface_mod)
        receipt = {
            'profile': 'Kingfredo',
            'strategy': variant,
            'strategy_revision': STRATEGY_REVISION,
            'default_difficulty': 'hard',
            'writer': 'bba.Archive.add' if packer is None else 'S7Packer 1.2',
            'original_shr_files_verified': originals_checked,
            'added_strategy_files': sorted(strategy_files),
            'portrait': {'index': PORTRAIT_INDEX, 'file': PORTRAIT_ENTRY, 'sha256': sha(portrait)},
            'other_profiles': others,
            'input_sha256': {'Shr.bba': sha(shr_raw), 'Interface.bba': sha(interface_raw)},
            'output_sha256': {'Shr.bba': sha(shr_mod), 'Interface.bba': sha(interface_mod)},
        }
        (payload / 'build.json').write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf-8')
        destination.parent.mkdir(parents=True, exist_ok=True)
        payload.rename(destination)
    return receipt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source_bba_directory', type=Path, help='BBA directory of the separate game copy')
    parser.add_argument('output_directory', type=Path, help='New directory for the verified archive pair')
    parser.add_argument('--packer', type=Path,
                        help='Pack Shr.bba with the verified S7Packer 1.2 instead of the built-in writer')
    parser.add_argument('--strategy', choices=STRATEGIES, default=DEFAULT_STRATEGY)
    args = parser.parse_args()
    try:
        receipt = build(args.source_bba_directory, args.output_directory, args.packer, args.strategy)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f'{error}\n')
    print(f'Built Kingfredo ({receipt["strategy"]}) with {len(receipt["added_strategy_files"])} strategy files.')


if __name__ == '__main__':
    main()
