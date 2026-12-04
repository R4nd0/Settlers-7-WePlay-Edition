"""Lady Ute: passive military that entrenches, retakes sectors she once held, trades actively and goes for the victory points from sectors and quests.

Owned by this AI's agent. See weplay_ais.py for the module contract.

Native behaviour this strategy relies on (Gold executable, read-only analysis;
details in lady_ute.md in the agents' notes folder):

- CAnalyzeGenerals hands AttackMode and Aggressive to every general's state
  machine (CPlanGeneralFSM). A general looking for an attack target checks the
  sector owner against AttackMode (1 = owner type 4, 2 = human players, cleared
  when the profile does not attack humans, 4 = all other owners, i.e. AI players).
  With Aggressive false it attacks a sector only while that sector's
  MilitaryExpansionNeed (CAnalyzeExpansionNeed) is above 0.2. AttackMode 0 turns
  the attack state off completely.
- Defence (moving to threatened own sectors, "Enemy sighted") and the
  "check for counter attack possibility" transition do not read Aggressive or
  AttackMode. Aggressive false is therefore not fully passive: it is "attack only
  land she needs", which is the closest XML can get to "retake lost sectors".
- CPlanUseDeliveryQuest and CPlanSendExpedition are both built on
  CPlanFullfillQuest and need merchants: delivery quests are trade-post trades,
  expeditions claim trade posts. Both count for the trade/quest victory points.
"""
import xml.etree.ElementTree as ET

from build_kingfredo import (add_preferences, armament_goal, food_boost, housing_goal, mint_goal,
                             preference, replace_xml, threatened_fortifications)

BASE = 'TradeMilitaryNonAgg'
REVISION = 2

SEP = chr(92) * 2  # rule terms are written Variable\\Set in the original XML
SHARED = 'Config/AI/Shared/'

# Weights TradeMilitaryNonAgg already sets: (original, new).
PREFERENCES = {
    # Branch weights act relative to each other. She has no church, so science
    # carriers would idle; warfare up for a strong standing defence.
    'TradePref': ('1.5f', '1.6f'),
    'WarfarePref': ('0.66f', '1.1f'),
    'SciencePref': ('0.5f', '0.2f'),
    # Merchant princes and lords claim more trade posts than a merchant.
    'MerchantPrincePrefValue': ('4.0f', '5.0f'),
    'MerchantLordPrefValue': ('3.0f', '4.5f'),
}
# Values from the shared preferences: (shared default, new).
RESERVES = {
    # Merchant = garment; prince + jewellery; lord + horse + 2 wheels.
    'GarmentPrefStock': ('0.00f', '6.00f'),
    'ClothPrefStock': ('0.00f', '3.00f'),
    'WoolPrefStock': ('0.00f', '3.00f'),
    'JeweleryPrefStock': ('0.00f', '3.00f'),
    'HorsePrefStock': ('0.00f', '2.00f'),
    'WheelPrefStock': ('0.00f', '2.00f'),
    # Coins pay every soldier and win the coin victory point; gold only feeds
    # the mints and the goldsmith (Kingfredo revisions 8 and 9).
    'CoinPrefStock': ('0.00f', '30.00f'),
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
    'Garment': ('TailorsShop', '2'),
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
}
# Enemy land counts as a threat within this many sectors (Kingfredo uses 2).
THREAT_DISTANCE = '2'


def _xml(goal):
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def _scoped(raw, old, new):
    if old.encode() not in raw:
        raise ValueError(f'Missing variable {old!r}')
    return raw.replace(old.encode(), new.encode())


def functors(raw):
    """Keep the non-aggressive generals (attack only needed land) and limit threats."""
    setup = ET.fromstring(raw)
    config = setup.find("./Functor[Type='CAnalyzeGenerals']/Config")
    if (config is None or config.findtext('Aggressive') != 'false' or config.findtext('AttackMode') != '7'
            or setup.find("./Functor[Type='CAnalyzeSectorThreat']") is not None):
        raise ValueError('Unexpected TradeMilitaryNonAgg functors.')
    functor = ET.SubElement(setup, 'Functor')
    ET.SubElement(functor, 'Type').text = 'CAnalyzeSectorThreat'
    threat = ET.SubElement(functor, 'Config')
    ET.SubElement(threat, 'CheckIntervall').text = '50'
    ET.SubElement(threat, 'MaxThreatDist').text = THREAT_DISTANCE
    return _xml(setup)


def stronghold_first(raw):
    """Build the stronghold as soon as there is none, without waiting for merchants.

    The original rule needs MerchantProduction; soldiers need the stronghold, so
    her defence would wait for the whole garment chain. The branch office keeps
    the higher need, so it still comes first after the Consumers blueprint.
    """
    goal = ET.fromstring(raw)
    rules = goal.findall('./Config/RuleSet/RuleSetup/Rule')
    names = {term.text for term in rules[0].findall('./Antecedent//Name')} if len(rules) == 1 else set()
    if names != {'StrongholdCount' + SEP + 'NotAvailable', 'MerchantProduction' + SEP + 'Available'}:
        raise ValueError('Unexpected stronghold opening rule.')
    antecedent = rules[0].find('Antecedent')
    antecedent.clear()
    term = ET.SubElement(antecedent, 'Term', {'class': 'CFuzzySetProxy'})
    ET.SubElement(term, 'Name').text = 'StrongholdCount' + SEP + 'NotAvailable'
    policy = goal.find('./Config/Policy')
    if policy is None or policy.text != 'Normal':
        raise ValueError('Unexpected stronghold policy.')
    policy.text = 'High'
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
        'TradeLvlDiff' + SEP + 'NormalCount': 'HighNeed',
        'TradeLvlDiff' + SEP + 'HighCount': 'NormalNeed',
        'TradeLvlDiff' + SEP + 'VeryHighCount': 'LowNeed',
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
    files['Preferences.xml'] = add_preferences(preferences, archive.read(SHARED + 'Preferences.xml'), RESERVES)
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
    files['Goals/GoodCoin.xml'] = mint_goal(archive)
    files['Goals/LadyUteFoodBoost.xml'] = ute_food_boost(archive)
    files['Goals/Population.xml'] = _scoped(
        housing_goal(archive, smaller_buffer=True), 'KingfredoPopulationNeed', 'LadyUtePopulationNeed')

    # Military: stronghold early, a standing army that grows whenever she falls
    # behind or a sector needs defence, walls and camps only under threat.
    files['Goals/StrongholdLvl0.xml'] = stronghold_first(files['Goals/StrongholdLvl0.xml'])
    files['Goals/LadyUteArmament.xml'] = _scoped(armament_goal(archive), 'KingfredoArmamentNeed', 'LadyUteArmamentNeed')
    repair, fortify = threatened_fortifications(files['Goals/BuildFortifications.xml'])
    files['Goals/BuildFortifications.xml'] = repair
    files['Goals/LadyUteFortify.xml'] = _scoped(fortify, 'KingfredoFortifyNeed', 'LadyUteFortifyNeed')
    return files
