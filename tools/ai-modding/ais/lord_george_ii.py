"""Lord George II: trade focus with active trade.

Owned by this AI's agent. See weplay_ais.py for the module contract.

He wins through trade: the branch office first, a strong garment chain for
merchants, jewellery, horses and wheels for merchant princes and lords, branch
office upgrades, constant expeditions and a coin hoard (most coins is a trade
victory point). He keeps a defensive army that grows only when he falls far
behind or a sector needs defence. Notes and lab results: lord_george_ii.md in
the agents' notes folder.
"""
import os
import xml.etree.ElementTree as ET

from build_kingfredo import (GRAIN_RESERVES, gold_mint_goal, armoury_goals, grain_goals, add_preferences, armament_goal, constructor_goal, food_boost, housing_goal, mint_goal,
                             stone_goal,
                             preference, replace_xml, threatened_fortifications, trade_research_goals,
                             add_goal_weights)

BASE = 'Trade'
REVISION = 13

SEP = chr(92) * 2  # rule terms are written Variable\\Set in the original XML
SHARED = 'Config/AI/Shared/'

# Weights the Trade strategy already sets: (original, new).
PREFERENCES = {
    # Branch weights act relative to each other. He has no church, so science
    # carriers would idle; warfare a little higher than Ramirez for defence.
    'TradePref': ('1.5f', '1.8f'),
    # Revision 9: a church after the first merchant and research (Princess Zoe's
    # goals); the original AIs took 'most technologies' while he researched nothing.
    'SciencePref': ('0.5f', '0.6f'),
    'WarfarePref': ('0.5f', '0.75f'),
    # Merchant princes and lords claim 3 and 5 trade posts (QuestCapacity in
    # settlers.lua) against 1 for a merchant.
    'MerchantPrincePrefValue': ('4.0f', '5.0f'),
    'MerchantLordPrefValue': ('3.0f', '5.0f'),
    # Revision 3: the BranchOfficeUpgrade blueprint is clearly second behind
    # Consumers; in match 51 he never trained a merchant prince.
    'StreetUpgradeBPPrefValue': ('0.90f', '0.85f'),
    'GeologistBPPrefValue': ('0.9f', '0.85f'),
    'StorehouseUpgradeBPPrefValue': ('0.9f', '0.85f'),
}
# Revision 5: a goal's name used as a preference multiplies its significance
# (comment in the original Preferences.xml). The branch office came at 4,000
# to 27,627 in revision-4 matches against 1,000 for Queen Marry X.
GOAL_WEIGHTS = {
    'BranchOfficeLvl0': '3.0f',
    'BranchOfficeUpgrade': '1.5f',
}
# Values from the shared preferences: (shared default, new).
RESERVES = {
    # Merchant = garment; prince + jewellery; lord + horse + 2 wheels.
    'GarmentPrefStock': ('0.00f', '6.00f'),
    'ClothPrefStock': ('0.00f', '4.00f'),
    # Revision 4: wool ran out from turn 50,000 in match 54 (garments 2 at the end).
    'WoolPrefStock': ('0.00f', '6.00f'),
    'JeweleryPrefStock': ('0.00f', '4.00f'),
    'HorsePrefStock': ('0.00f', '2.00f'),
    'WheelPrefStock': ('0.00f', '4.00f'),
    'GarmentPrefValue': ('3.75f', '5.0f'),
    'ClothPrefValue': ('1.5f', '2.5f'),
    'WoolPrefValue': ('0.75f', '1.25f'),
    'HorsePrefValue': ('1.5f', '2.5f'),
    # Gold feeds jewellery and the mints; coins win the "most coins" trade
    # victory point (at least 25) and pay for defenders.
    # Revision 4: coins stayed at 0 to 5 all of match 54 (60 gold in the whole
    # game) and he lost "most coins" to Ute (54) and Kingfredo (51). More gold,
    # gold sectors worth more when expanding, coins valued higher.
    'GoldPrefStock': ('0.00f', '12.00f'),
    # Revision 5: one mint stood for most of every revision-4 match although the
    # coin goal asks for two; gold piled to 340-370 in the long matches while
    # coins rose only after turn 60,000. A higher coin demand should place more mints.
    'CoinPrefStock': ('0.00f', '60.00f'),
    'CoinPrefValue': ('6.00f', '10.00f'),
    'GoldMineResourcePrefValue': ('0.75f', '1.5f'),
    # Branch office upgrades cost 2 and 3 iron besides planks and stone.
    'IronPrefStock': ('0.00f', '6.00f'),
    # Revision 3: no plank/stone reserves above the default 10. With 16/16 and
    # six chain workshops (revision 2) the branch office came at turn 11,532
    # in match 51 against 1,004 for Queen Marry X with the same opening goal.
    # Coal: the mints stalled (gold 44, coins 5 at turn 30,000) when coal fell
    # from 91 to 3; musketeers take 2 coal each.
    # Revision 4: 15 was not enough; coal fell from 48 to 0 after turn 40,000
    # while 99 iron ore waited for the smelter.
    'CoalPrefStock': ('0.00f', '25.00f'),
    'CoalMineResourcePrefValue': ('1.00f', '1.25f'),
    # Defenders cost a weapon and coins.
    'WeaponPrefStock': ('0.00f', '4.00f'),
    # Food for the workers and the food boost.
    'PlainFoodPrefStock': ('0.00f', '8.00f'),
    'FancyFoodPrefStock': ('0.00f', '8.00f'),
    'AnimalPrefStock': ('0.00f', '3.00f'),
}
# Revision 3: no paired chain workshops. One per trigger made 248 garments in
# match 51 (stock 10 to 27, more than his 14 merchants needed); the pairs only
# cost planks and stone in the opening.
# Revision 4: shepherds in pairs again; wool is now the raw bottleneck.
CHAIN = {'Wool': ('ShepherdsHut', '2')}
# Fancy food goes to the trade chain first, after the meat chain that makes it.
FOOD_BOOST = {
    'Butchery': '24.0',
    'HuntersHut': '22.0',
    'TailorsShop': '20.0',
    'GoldsmithsShop': '19.0',
    'Coinage': '23.0',  # revision 5: the mint is the coin bottleneck
    'WeavingMill': '16.0',
    'WheelmakersShop': '14.0',
    'Stable': '12.0',
    'ToolmakersShop': '23.5',  # right behind the butcher (owner, December 2026)
}


def _xml(goal):
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def _scoped(raw, old, new):
    if old.encode() not in raw:
        raise ValueError(f'Missing variable {old!r}')
    return raw.replace(old.encode(), new.encode())


def chain_goal(archive, good, group, count):
    """Shared good goal with its workshop built `count` at a time."""
    goal = ET.fromstring(archive.read(f'{SHARED}Goals/Good{good}.xml'))
    plans = goal.findall("./PlanList/Plan[@classname='EAI::CPlanPlaceWorkshop']")
    if (goal.findtext('./Config/Good') != good or len(plans) != 1
            or plans[0].findtext('./PlacementHelper/Group') != group or plans[0].find('MultiBuild') is not None):
        raise ValueError(f'Unexpected shared {good} goal.')
    ET.SubElement(plans[0], 'MultiBuild').text = count
    return _xml(goal)


def branch_office_upgrade(raw):
    """Upgrade the branch office whenever the blueprint allows it.

    The original upgrades only while TradeLvlDiff is below zero. Revision 2
    also raised the need at parity, but in match 51 the office never reached
    level 1 (no merchant prince; jewellery idle at 9 from turn 50,000), likely
    because TradeLvlDiff fell into the gaps between its sets. Revision 3 makes
    the goal always valid (DefaultONE) with high policy. Merchant princes need
    level 1 and lords level 2.
    """
    goal = ET.fromstring(raw)
    config = goal.find('Config')
    plans = goal.findall('./PlanList/Plan')
    if (config.findtext('Policy') != 'Normal' or config.findtext('DecisionVariable') != 'BranchOfficeUpgrade'
            or len(plans) != 1 or plans[0].get('classname') != 'EAI::CPlanUpgradeConsumer'
            or plans[0].findtext('Group') != 'BranchOffice'):
        raise ValueError('Unexpected branch office upgrade goal.')
    config.find('Policy').text = 'High'
    config.find('DecisionVariable').text = 'DefaultONE'
    config.remove(config.find('RuleSet'))
    return _xml(goal)


def defence_goal(archive):
    """Kingfredo's armament goal, tuned for a trader: arm only when far behind."""
    raw = armament_goal(archive)
    raw = _scoped(raw, 'KingfredoArmamentNeed', 'LordGeorgeDefenceNeed')
    goal = ET.fromstring(raw)
    policy = goal.find('./Config/Policy')
    if policy is None or policy.text != 'High':
        raise ValueError('Unexpected armament goal policy.')
    policy.text = 'Normal'
    # Enemy strong and his own army medium: keep a normal need, not a high one.
    # Enemy weak and his own army small: no extra need.
    for rule in goal.findall('./Config/RuleSet/RuleSetup/Rule'):
        names = {term.text for term in rule.findall('./Antecedent//Name')}
        result = rule.find('./Consequence/Term/Name')
        if names == {'EnemyMilitaryValue' + SEP + 'High', 'MilitaryValue' + SEP + 'Medium'}:
            result.text = 'LordGeorgeDefenceNeed' + SEP + 'NormalNeed'
        elif names == {'EnemyMilitaryValue' + SEP + 'Low', 'MilitaryValue' + SEP + 'Low'}:
            result.text = 'LordGeorgeDefenceNeed' + SEP + 'LowNeed'
    return _xml(goal)


def after_branch_office(raw, branch_office):
    """AND every rule of a goal with BranchOfficeCount Available (as Ute's armament).

    Country Bumpkin Rupert places his branch office by turn 504 and it stands at
    about 2,005; George's own early goals (constructors, housing) put 31
    buildings down by 2,008 against Rupert's 21 and the office stood at 7,500.
    """
    goal = ET.fromstring(raw)
    count = next((flv for flv in ET.fromstring(branch_office).findall('./Config/RuleSet/VariableSetup/FLV')
                  if flv.findtext('Name') == 'BranchOfficeCount'), None)
    setup = goal.find('./Config/RuleSet/VariableSetup')
    if count is None or setup is None:
        raise ValueError('Unexpected goal for the branch office gate.')
    if all(flv.findtext('Name') != 'BranchOfficeCount' for flv in setup.findall('FLV')):
        setup.insert(0, count)
    for rule in goal.findall('./Config/RuleSet/RuleSetup/Rule'):
        antecedent = rule.find('Antecedent')
        old = list(antecedent)
        if len(old) != 1:
            raise ValueError('Unexpected rule antecedent.')
        antecedent.clear()
        both = ET.SubElement(antecedent, 'Term', {'class': 'CFuzzyOperatorAND'})
        terms = ET.SubElement(both, 'TermList')
        gate = ET.SubElement(terms, 'Term', {'class': 'CFuzzySetProxy'})
        ET.SubElement(gate, 'Name').text = 'BranchOfficeCount' + SEP + 'Available'
        terms.append(old[0])
    return _xml(goal)


def trade_food_boost(archive):
    goal = ET.fromstring(food_boost(archive))
    priorities = goal.find('./PlanList/Plan[@classname="EAI::CPlanFoodBoost"]/FoodBoostData')
    priorities.clear()
    for group, weight in FOOD_BOOST.items():
        entry = ET.SubElement(priorities, 'Entry')
        ET.SubElement(entry, 'GroupID').text = group
        ET.SubElement(entry, 'Value').text = weight
    return _xml(goal)


def functors(raw):
    """Enemy land counts as a threat only within two sectors; stay non-aggressive."""
    setup = ET.fromstring(raw)
    aggressive = setup.find("./Functor[Type='CAnalyzeGenerals']/Config/Aggressive")
    if aggressive is None or aggressive.text != 'false' or setup.find("./Functor[Type='CAnalyzeSectorThreat']") is not None:
        raise ValueError('Unexpected Trade functors.')
    functor = ET.SubElement(setup, 'Functor')
    ET.SubElement(functor, 'Type').text = 'CAnalyzeSectorThreat'
    config = ET.SubElement(functor, 'Config')
    ET.SubElement(config, 'CheckIntervall').text = '50'
    ET.SubElement(config, 'MaxThreatDist').text = '2'
    return _xml(setup)


def strategy(archive, files):
    preferences = files['Preferences.xml']
    for name, (old, new) in PREFERENCES.items():
        preferences = replace_xml(preferences, preference(name, old), preference(name, new))
    preferences = add_preferences(preferences, archive.read(SHARED + 'Preferences.xml'), RESERVES | GRAIN_RESERVES)
    closing = b'</VariableList>'
    weights = b''.join(b'    <Variable>' + preference(name, value) + b'</Variable>' + chr(10).encode()
                       for name, value in GOAL_WEIGHTS.items())
    files['Preferences.xml'] = replace_xml(preferences, closing, weights + closing)
    files['Functors.xml'] = functors(files['Functors.xml'])

    # Branch office first: the Trade goal already has the high opening need and
    # Princess Zoe's placement (CheckSpace, forester map); give it high policy.
    files['Goals/BranchOfficeLvl0.xml'] = replace_xml(
        files['Goals/BranchOfficeLvl0.xml'], b'<Policy>Normal</Policy>', b'<Policy>High</Policy>')
    files['Goals/BranchOfficeUpgrade.xml'] = branch_office_upgrade(files['Goals/BranchOfficeUpgrade.xml'])
    # Expeditions claim trade posts: always valid, high policy.
    files['Goals/SendExpeditions.xml'] = replace_xml(
        files['Goals/SendExpeditions.xml'], b'<Policy>Low</Policy>', b'<Policy>High</Policy>')

    # Garment chain and coins. Named like the shared goals so these copies replace them.
    for good, (group, count) in CHAIN.items():
        files[f'Goals/Good{good}.xml'] = chain_goal(archive, good, group, count)
    files['Goals/GoodCoin.xml'] = mint_goal(archive)
    files['Goals/LordGeorgeFoodBoost.xml'] = trade_food_boost(archive)
    # Revision 4: constructors early, as Queen Marry X (branch office at 1,004)
    # and Kingfredo; his office came at 5,012 in match 54.
    # Revision 14 (owner idea, December 2026): the constructor and housing goals wait for the branch office
    # (lab switch WEPLAY_GEORGE_GATE=1; measured, not better, so off by default).
    gate = (lambda raw: raw) if os.environ.get('WEPLAY_GEORGE_GATE') != '1' else (
        lambda raw: after_branch_office(raw, files['Goals/BranchOfficeLvl0.xml']))
    files['Goals/LordGeorgeConstructor.xml'] = gate(_scoped(
        constructor_goal(archive), 'KingfredoConstructorNeed', 'LordGeorgeConstructorNeed'))
    # Revision 5: stonecutters placed first and always producing (Kingfredo's
    # stone goal). On Twin Peaks stone sat at 9 for about 30,000 turns while
    # planks piled up, and the branch office (10 stone) waited until 19,093 and 27,627.
    files['Goals/LordGeorgeStone.xml'] = stone_goal(archive)
    # Merchants take population places; build housing ahead of need.
    files['Goals/Population.xml'] = gate(_scoped(
        housing_goal(archive, smaller_buffer=True), 'KingfredoPopulationNeed', 'LordGeorgePopulationNeed'))

    # Defence: walls only under threat, repairs always; arm when far behind.
    repair, fortify = threatened_fortifications(files['Goals/BuildFortifications.xml'])
    files['Goals/BuildFortifications.xml'] = repair
    files['Goals/LordGeorgeFortify.xml'] = _scoped(
        fortify, 'KingfredoFortifyNeed', 'LordGeorgeFortifyNeed')
    files['Goals/LordGeorgeDefence.xml'] = defence_goal(archive)
    # Revision 6: grain reserve and two grain farm goals (build_kingfredo.GRAIN_RESERVES).
    files['Goals/GoodGrain.xml'], files['Goals/LordGeorgeGrain.xml'] = grain_goals(archive)
    # Revision 7: more mints while gold piles up (build_kingfredo.gold_mint_goal).
    files['Goals/LordGeorgeGoldMints.xml'] = gold_mint_goal(archive, 'LordGeorgeGoldMintNeed')
    # Revision 8: smelters and smithies while ore and iron pile up (build_kingfredo.armoury_goals).
    files.update({f'Goals/{name}': goal for name, goal in armoury_goals(archive, 'LordGeorge').items()})
    # Revision 10 (owner, December 2026): no church, upgrade or research for George; whoever does not
    # research needs no church (novices were never trained, the church only took stone, planks and iron).
    return files
