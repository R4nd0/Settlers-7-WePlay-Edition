"""Lady Ute: victory point hunter on a defensive base.

Owned by this AI's agent. See weplay_ais.py for the module contract.

Since revision 5 every economy and military choice serves a victory point
(victorypoints.lua), preferring the ones the other AIs leave lying around:
culture (most, at least 5: ornaments, which no original AI builds), most coins
(at least 25), population (most, at least 25), army (most, at least 20: her
entrenched army is often the largest), trade posts and the trade quests at the
victory point sites (merchants, expeditions), and sectors she holds or retakes.
Science points (technologies, the victory point technology, cathedral) are left
to Queen Marry X and Highpriest Fab: she has no church.

Native behaviour this strategy relies on (Gold executable, read-only analysis;
details in lady_ute.md in the agents' notes folder):

- CAnalyzeGenerals hands AttackMode and Aggressive to every general's state
  machine (CPlanGeneralFSM). A general looking for an attack target checks the
  sector owner's player type against AttackMode (1 = neutral, type 4 as tested by
  IsNeutralPlayer; 2 = human players, cleared when the profile does not attack
  humans; 4 = all other owners, i.e. AI players, type 2). With Aggressive false it
  attacks a sector only while that sector's MilitaryExpansionNeed
  (CAnalyzeExpansionNeed) is above 0.2. AttackMode 0 turns the attack state off.
- Defence (moving to threatened own sectors, "Enemy sighted") and the
  "check for counter attack possibility" transition do not read Aggressive or
  AttackMode. Revision 2 kept Aggressive false ("attack only land she needs") as a
  proxy for retaking lost sectors; she lost none in match 54, took 5 neutral
  sectors and kept 59 pikemen idle. Revision 3 attacked neutral sectors freely
  and never players (AttackMode 1, Aggressive true) without gaining more sectors.
  Revision 4 returns to AttackMode 7 / Aggressive false by owner decision, so she
  can retake land from players (seen in matches 53 and 55).
- CPlanUseDeliveryQuest and CPlanSendExpedition are both built on
  CPlanFullfillQuest and need merchants: delivery quests are trade-post trades,
  expeditions claim trade posts. Both count for the trade/quest victory points.
"""
import os
import xml.etree.ElementTree as ET

from build_kingfredo import (GRAIN_RESERVES, gold_mint_goal, armoury_goals, grain_goals, add_preferences, armament_goal, food_boost, housing_goal,
                             preference, replace_xml, threatened_fortifications, trade_research_goals,
                             add_goal_weights)

BASE = 'TradeMilitaryNonAgg'
REVISION = 13
# Victory point goals (CAnalyzeVPStatus) are named after the statistic (AI.GetGoals(player, 2)
# in the global state); a goal's name as a preference multiplies its significance.
# One target per WePlay AI so teammates do not chase the same point (December 2026).
VP_GOAL_WEIGHTS = {'TradePosts': '3.0f'}  # most trading outposts

SEP = chr(92) * 2  # rule terms are written Variable\\Set in the original XML
SHARED = 'Config/AI/Shared/'

# Weights TradeMilitaryNonAgg already sets: (original, new).
PREFERENCES = {
    # Branch weights act relative to each other. She has no church, so science
    # carriers would idle; warfare up for a strong standing defence.
    'TradePref': ('1.5f', '1.6f'),
    # Revision 3: 1.1 in revision 2 gave 70 pikemen (peak army 66, idle) but only
    # 2 merchants until turn 50,000 in match 54.
    'WarfarePref': ('0.66f', '0.9f'),
    # Revision 9: a church after the first merchant and research (Princess Zoe's
    # goals); the original AIs took 'most technologies' while he researched nothing.
    'SciencePref': ('0.5f', '0.6f'),
    # Merchants first among the settlers she trains (revision 3).
    'MerchantPrefValue': ('5.0f', '7.0f'),
    # Merchant princes and lords claim more trade posts than a merchant.
    'MerchantPrincePrefValue': ('4.0f', '5.0f'),
    'MerchantLordPrefValue': ('3.0f', '4.5f'),
}
# Values from the shared preferences: (shared default, new).
RESERVES = {
    # Merchant = garment; prince + jewellery; lord + horse + 2 wheels.
    'GarmentPrefStock': ('0.00f', '8.00f'),
    'ClothPrefStock': ('0.00f', '3.00f'),
    'WoolPrefStock': ('0.00f', '3.00f'),
    'JeweleryPrefStock': ('0.00f', '4.00f'),
    'HorsePrefStock': ('0.00f', '2.00f'),
    'WheelPrefStock': ('0.00f', '2.00f'),
    # Coins pay every soldier and win the coin victory point; gold only feeds
    # the mints and the goldsmith (Kingfredo revisions 8 and 9).
    # Revision 5 (victory point hunter): "most coins" needs at least 25 and the
    # most of all players; Marry targets 30 and George 40. Ornaments cost a coin.
    'CoinPrefStock': ('0.00f', '50.00f'),
    'GoldPrefStock': ('0.00f', '6.00f'),
    # Soldiers: weapon + coins; musketeers also 2 coal.
    'WeaponPrefStock': ('0.00f', '6.00f'),
    'CoalPrefStock': ('0.00f', '4.00f'),
    'IronPrefStock': ('0.00f', '4.00f'),
    # Walls, camps and branch office upgrades.
    'PlankPrefStock': ('10.00f', '14.00f'),
    'StonePrefStock': ('10.00f', '16.00f'),
    # Workers and food boost.
    'PlainFoodPrefStock': ('0.00f', '8.00f'),
    'FancyFoodPrefStock': ('0.00f', '6.00f'),
    'AnimalPrefStock': ('0.00f', '3.00f'),
}
# Workshops of the merchant chain, built in pairs.
CHAIN = {
    'Wool': ('ShepherdsHut', '2'),
    'Cloth': ('WeavingMill', '2'),
    # Revision 4: three tailors. Cloth stayed at about 10 while garments sat at 1
    # for 50,000 turns (match 60) with two merchants.
    'Garment': ('TailorsShop', '3'),
}
# Fancy food: meat chain, then merchants, soldiers' weapons and coins.
FOOD_BOOST = {
    'Butchery': '24.0',
    'HuntersHut': '22.0',
    'TailorsShop': '20.0',
    'BlacksmithsShop': '19.0',
    'Coinage': '18.0',
    'GoldsmithsShop': '16.0',
    'WeavingMill': '14.0',
    'ToolmakersShop': '23.5',  # right behind the butcher (owner, December 2026)
}
# Enemy land counts as a threat within this many sectors. With 2 (revision 2)
# Glacier Vale counted as threatened from turn 2,005 on, so walls and the
# armament goal ran from the start and the branch office came at turn 10,029.
THREAT_DISTANCE = '1'
# CAnalyzeGenerals: AttackMode bit 1 = neutral owner (player type 4, the type
# IsNeutralPlayer tests), 2 = humans, 4 = other AI players. Aggressive false only
# lets a general attack sectors with MilitaryExpansionNeed > 0.2; in match 54 that
# left 59 pikemen idle and 6 sectors. Revision 3 attacked neutral sectors freely
# (AttackMode 1, Aggressive true): 4-9 sectors in nine matches, no better than
# revision 2. Revision 4, owner decision: keep retaking lost land, so back to
# AttackMode 7 with Aggressive false (players' sectors too, but only with an
# expansion need above 0.2).
ATTACK_MODE = '7'
AGGRESSIVE = 'false'


def _xml(goal):
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def _scoped(raw, old, new):
    if old.encode() not in raw:
        raise ValueError(f'Missing variable {old!r}')
    return raw.replace(old.encode(), new.encode())


def functors(raw):
    """Generals attack only land she needs (players' too, so she can retake); near threats only."""
    setup = ET.fromstring(raw)
    config = setup.find("./Functor[Type='CAnalyzeGenerals']/Config")
    if (config is None or config.findtext('Aggressive') != 'false' or config.findtext('AttackMode') != '7'
            or setup.find("./Functor[Type='CAnalyzeSectorThreat']") is not None):
        raise ValueError('Unexpected TradeMilitaryNonAgg functors.')
    config.find('Aggressive').text = AGGRESSIVE
    config.find('AttackMode').text = ATTACK_MODE
    functor = ET.SubElement(setup, 'Functor')
    ET.SubElement(functor, 'Type').text = 'CAnalyzeSectorThreat'
    threat = ET.SubElement(functor, 'Config')
    ET.SubElement(threat, 'CheckIntervall').text = '50'
    ET.SubElement(threat, 'MaxThreatDist').text = THREAT_DISTANCE
    return _xml(setup)


def stronghold_after_branch_office(raw, branch_office):
    """Build the stronghold once the branch office stands, without waiting for merchants.

    The original rule needs MerchantProduction, so her defence would wait for the
    whole garment chain. Revision 2 dropped every condition and gave it high
    policy; the branch office then came at turn 10,029 (match 54) against 5,012
    for Lord George. Revision 3 waits for the branch office, normal policy.
    """
    goal = ET.fromstring(raw)
    rules = goal.findall('./Config/RuleSet/RuleSetup/Rule')
    names = {term.text for term in rules[0].findall('./Antecedent//Name')} if len(rules) == 1 else set()
    if names != {'StrongholdCount' + SEP + 'NotAvailable', 'MerchantProduction' + SEP + 'Available'}:
        raise ValueError('Unexpected stronghold opening rule.')
    count = next((flv for flv in ET.fromstring(branch_office).findall('./Config/RuleSet/VariableSetup/FLV')
                  if flv.findtext('Name') == 'BranchOfficeCount'), None)
    setup = goal.find('./Config/RuleSet/VariableSetup')
    if count is None or goal.findtext('./Config/Policy') != 'Normal':
        raise ValueError('Unexpected stronghold or branch office goal.')
    setup.insert(0, count)
    for term in rules[0].findall('./Antecedent//Name'):
        if term.text == 'MerchantProduction' + SEP + 'Available':
            term.text = 'BranchOfficeCount' + SEP + 'Available'
    return _xml(goal)


def armament(archive, branch_office):
    """Kingfredo's armament goal at high policy, but only once the branch office stands.

    Revision 2 (high policy) trained 70 pikemen from turn 2,005 while merchants
    waited; revision 3 (normal policy) lost every sector to Kingfredo and Fab in
    matches 56 and 61 with blacksmiths, mints and smelters already at turn ~5,000
    and the branch office at 5,000-15,500. Revision 4 restores the high policy and
    ANDs every rule with BranchOfficeCount Available, so the opening goes to trade.
    """
    goal = ET.fromstring(_scoped(armament_goal(archive), 'KingfredoArmamentNeed', 'LadyUteArmamentNeed'))
    policy = goal.find('./Config/Policy')
    count = next((flv for flv in ET.fromstring(branch_office).findall('./Config/RuleSet/VariableSetup/FLV')
                  if flv.findtext('Name') == 'BranchOfficeCount'), None)
    rules = goal.findall('./Config/RuleSet/RuleSetup/Rule')
    if policy is None or policy.text != 'High' or count is None or len(rules) != 5:
        raise ValueError('Unexpected armament goal.')
    goal.find('./Config/RuleSet/VariableSetup').insert(0, count)
    for rule in rules:
        antecedent = rule.find('Antecedent')
        old = list(antecedent)
        if len(old) != 1:
            raise ValueError('Unexpected armament rule.')
        terms = list(old[0].find('TermList')) if old[0].get('class') == 'CFuzzyOperatorAND' else [old[0]]
        antecedent.clear()
        both = ET.SubElement(antecedent, 'Term', {'class': 'CFuzzyOperatorAND'})
        terms_list = ET.SubElement(both, 'TermList')
        gate = ET.SubElement(terms_list, 'Term', {'class': 'CFuzzySetProxy'})
        ET.SubElement(gate, 'Name').text = 'BranchOfficeCount' + SEP + 'Available'
        terms_list.extend(terms)
    return _xml(goal)


def branch_office_upgrade(raw):
    """Upgrade the branch office unless already ahead on the trade board."""
    goal = ET.fromstring(raw)
    policy = goal.find('./Config/Policy')
    rules = {rule.findtext('./Antecedent/Term/Name'): rule.find('./Consequence/Term/Name')
             for rule in goal.findall('./Config/RuleSet/RuleSetup/Rule')}
    targets = {
        'TradeLvlDiff' + SEP + 'VeryLowCount': 'VeryHighNeed',
        'TradeLvlDiff' + SEP + 'LowCount': 'VeryHighNeed',
        # Revision 4: also when level or ahead. Horses stayed at 4 and few posts
        # were claimed (63: 87 expeditions, 4 trade posts); lords need level 2.
        'TradeLvlDiff' + SEP + 'NormalCount': 'VeryHighNeed',
        'TradeLvlDiff' + SEP + 'HighCount': 'HighNeed',
        'TradeLvlDiff' + SEP + 'VeryHighCount': 'NormalNeed',
    }
    if policy is None or policy.text != 'Normal' or set(rules) != set(targets):
        raise ValueError('Unexpected branch office upgrade goal.')
    policy.text = 'High'
    for name, need in targets.items():
        rules[name].text = 'BranchOfficeUpgrade' + SEP + need
    return _xml(goal)


def chain_goal(archive, good, group, count):
    """Shared good goal with its workshop built `count` at a time."""
    goal = ET.fromstring(archive.read(f'{SHARED}Goals/Good{good}.xml'))
    plans = goal.findall("./PlanList/Plan[@classname='EAI::CPlanPlaceWorkshop']")
    if (goal.findtext('./Config/Good') != good or len(plans) != 1
            or plans[0].findtext('./PlacementHelper/Group') != group or plans[0].find('MultiBuild') is not None):
        raise ValueError(f'Unexpected shared {good} goal.')
    ET.SubElement(plans[0], 'MultiBuild').text = count
    return _xml(goal)


# Ornaments the shared culture goal already places (others crash the game, see
# build_kingfredo PROBE notes). doodads.lua: each adds 1 culture; Globe_01 costs
# 3 stones, Flowerarrangement_04 1 stone + 1 coin, Lantern_01 1 iron + 1 coin.
ORNAMENTS = ('Globe_01', 'Flowerarrangement_04', 'Lantern_01')


def culture_goal(archive):
    """Place ornaments whenever stone piles up.

    victorypoints.lua has a "culture" statistic point (most culture, at least 5).
    The shared culture goal follows CultureNeed, which no original analyzer or
    plan sets (the only writer, a CPlanModifyVariable, is commented out), so no
    AI builds ornaments and the point is left lying around. Ornaments also add
    culture, which presumably counts toward prestige (blueprints). Stone piled
    up to 30-290 in revision 3 matches. The goal acts only while StoneStock is
    high and leaves out the culture objects (parks), which cost culture.
    """
    shared = ET.fromstring(archive.read(SHARED + 'Goals/Culture.xml'))
    plans = [plan for plan in shared.findall('./PlanList/Plan')
             if plan.get('classname') == 'EAI::CPlanPlaceDoodad'
             and plan.findtext('./PlacementHelper/Group') in ORNAMENTS]
    if shared.findtext('./Config/DecisionVariable') != 'CultureNeed' or len(plans) != len(ORNAMENTS):
        raise ValueError('Unexpected shared culture goal.')

    def term(name):
        return f'<Term class="CFuzzySetProxy"><Name>{name}</Name></Term>'

    goal = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>Normal</Policy><MinValidity>0.5</MinValidity>'
        '<DecisionVariable>LadyUteCultureNeed</DecisionVariable><RuleSet><VariableSetup>'
        '<FLV><Name>StoneStock</Name><SetList>'
        '<Set><Type>2</Type><Name>Low</Name><MinBound>-1</MinBound><Peak>15</Peak><MaxBound>24</MaxBound></Set>'
        '<Set><Type>3</Type><Name>High</Name><MinBound>18</MinBound><Peak>30</Peak><MaxBound>100000</MaxBound></Set>'
        '</SetList></FLV><FLV><Name>LadyUteCultureNeed</Name><SetList>'
        '<Set><Type>1</Type><Name>LowNeed</Name><MinBound>0</MinBound><Peak>0.1</Peak><MaxBound>0.3</MaxBound></Set>'
        '<Set><Type>1</Type><Name>HighNeed</Name><MinBound>0.6</MinBound><Peak>0.9</Peak><MaxBound>1</MaxBound></Set>'
        '</SetList></FLV></VariableSetup><RuleSetup>'
        f'<Rule><Antecedent>{term("StoneStock" + SEP + "High")}</Antecedent>'
        f'<Consequence>{term("LadyUteCultureNeed" + SEP + "HighNeed")}</Consequence></Rule>'
        f'<Rule><Antecedent>{term("StoneStock" + SEP + "Low")}</Antecedent>'
        f'<Consequence>{term("LadyUteCultureNeed" + SEP + "LowNeed")}</Consequence></Rule>'
        '</RuleSetup></RuleSet></Config><PlanList/></Goal>')
    goal.find('PlanList').extend(plans)
    return _xml(goal)


def ute_food_boost(archive):
    goal = ET.fromstring(food_boost(archive))
    priorities = goal.find('./PlanList/Plan[@classname="EAI::CPlanFoodBoost"]/FoodBoostData')
    priorities.clear()
    for group, weight in FOOD_BOOST.items():
        entry = ET.SubElement(priorities, 'Entry')
        ET.SubElement(entry, 'GroupID').text = group
        ET.SubElement(entry, 'Value').text = weight
    return _xml(goal)


def strategy(archive, files):
    preferences = files['Preferences.xml']
    for name, (old, new) in PREFERENCES.items():
        preferences = replace_xml(preferences, preference(name, old), preference(name, new))
    files['Preferences.xml'] = add_preferences(preferences, archive.read(SHARED + 'Preferences.xml'), RESERVES | GRAIN_RESERVES)
    files['Functors.xml'] = functors(files['Functors.xml'])

    # Trade: the original goal already places the branch office with the high
    # opening need and Zoe's placement; give it high policy. Expeditions and
    # branch office upgrades with high policy, merchant chain in pairs.
    files['Goals/BranchOfficeLvl0.xml'] = replace_xml(
        files['Goals/BranchOfficeLvl0.xml'], b'<Policy>Normal</Policy>', b'<Policy>High</Policy>')
    files['Goals/BranchOfficeUpgrade.xml'] = branch_office_upgrade(files['Goals/BranchOfficeUpgrade.xml'])
    files['Goals/SendExpeditions.xml'] = replace_xml(
        files['Goals/SendExpeditions.xml'], b'<Policy>Low</Policy>', b'<Policy>High</Policy>')
    for good, (group, count) in CHAIN.items():
        # Named like the shared goals so these copies replace them.
        files[f'Goals/Good{good}.xml'] = chain_goal(archive, good, group, count)
    # Revision 4: the shared coin goal (one mint) again. Kingfredo's two constant
    # mints stood at turn ~5,000 before the branch office; coins still piled up to
    # 60-140 later in long matches.
    files['Goals/LadyUteFoodBoost.xml'] = ute_food_boost(archive)
    files['Goals/Population.xml'] = _scoped(
        # Revision 5: the larger buffer; "population" is a victory point (most, at least 25).
        housing_goal(archive), 'KingfredoPopulationNeed', 'LadyUtePopulationNeed')
    files['Goals/LadyUteCulture.xml'] = culture_goal(archive)
    # Revision 6: grain reserve and two grain farm goals (build_kingfredo.GRAIN_RESERVES).
    files['Goals/GoodGrain.xml'], files['Goals/LadyUteGrain.xml'] = grain_goals(archive)

    # Military: stronghold after the branch office, a standing army that grows
    # when she falls behind or a sector needs defence, walls only under threat.
    files['Goals/StrongholdLvl0.xml'] = stronghold_after_branch_office(
        files['Goals/StrongholdLvl0.xml'], files['Goals/BranchOfficeLvl0.xml'])
    files['Goals/LadyUteArmament.xml'] = armament(archive, files['Goals/BranchOfficeLvl0.xml'])
    repair, fortify = threatened_fortifications(files['Goals/BuildFortifications.xml'])
    files['Goals/BuildFortifications.xml'] = repair
    files['Goals/LadyUteFortify.xml'] = _scoped(fortify, 'KingfredoFortifyNeed', 'LadyUteFortifyNeed')
    # Revision 7: more mints while gold piles up (build_kingfredo.gold_mint_goal).
    files['Goals/LadyUteGoldMints.xml'] = gold_mint_goal(archive, 'LadyUteGoldMintNeed')
    # Revision 8: smelters and smithies while ore and iron pile up (build_kingfredo.armoury_goals).
    files.update({f'Goals/{name}': goal for name, goal in armoury_goals(archive, 'LadyUte').items()})
    # Revision 9: church after the first merchant, its upgrade and research.
    if os.environ.get('WEPLAY_NO_CHURCH') != '1':  # lab switch, December 2026: Ute without church
        files.update(trade_research_goals(archive))
        files['Preferences.xml'] = add_goal_weights(files['Preferences.xml'], {'NovicePrefValue': '3.0f'})
    return files
