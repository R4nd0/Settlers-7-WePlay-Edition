"""Queen Marry X: research focus with active trade.

Owned by this AI's agent. See weplay_ais.py for the module contract.

She plays for the science and trade victory points: most technologies, the
victory point technology, the first cathedral, most trade posts and most coins.
Research is a race (each technology goes to one player only), so the church,
novices and the church upgrade come first, and the branch office is placed at
once so merchants and expeditions start early. Her army is a defence that grows
only when she falls far behind her opponents.
"""
import xml.etree.ElementTree as ET

from build_kingfredo import (
    add_preferences, armament_goal, branch_office_first, constructor_goal, food_boost,
    housing_goal, preference, replace_xml, threatened_fortifications,
)

BASE = 'ClericTrade'
REVISION = 2

SHARED_PREFERENCES = 'Config/AI/Shared/Preferences.xml'

# Values already in ClericTrade/Preferences.xml: (original, new).
PREFERENCES = {
    # Relative goal weights: science and trade first, warfare stays at the original 0.75.
    'TradePref': ('0.5f', '1.5f'),
    # Clerics: more novices and brothers; fathers for the victory point technology.
    'NovicePrefValue': ('4.0f', '6.0f'),
    'BrotherPrefValue': ('2.0f', '4.0f'),
    'FatherPrefValue': ('1.0f', '2.5f'),
    # Blueprints: Consumers (church, branch office, stronghold) stays alone at the top.
    'ChurchUpgradeBPPrefValue': ('0.99f', '0.97f'),
    'CathedralUpgradeBPPrefValue': ('0.85f', '0.92f'),  # fathers and the first-cathedral point
    'BranchOfficeUpgradeBPPrefValue': ('0.90f', '0.93f'),
    'StreetUpgradeBPPrefValue': ('0.95f', '0.9f'),
    'GeologistBPPrefValue': ('0.95f', '0.85f'),
    'StorehouseUpgradeBPPrefValue': ('0.85f', '0.8f'),
    'ResidenceUpgradeBPPrefValue': ('0.4f', '0.75f'),
    'FortificationUpgradeBPPrefValue': ('0.4f', '0.2f'),
    'StrongholdUpgradeBPPrefValue': ('0.1f', '0.3f'),
    # Technologies: flat weights (Princess Zoe researches ten or more with about 0.9;
    # a single heavy weight pinned Kingfredo on one technology). Every technology
    # counts for "most technologies" and is lost to the others once taken, so the
    # cheap three-novice ones and the military ones get full weight too.
    'ForestryPrefValue': ('0.8f', '1.0f'),
    'Animal HusbandryPrefValue': ('0.5f', '1.0f'),
    'PisciculturePrefValue': ('0.5f', '0.7f'),
    'ReinheitsgebotPrefValue': ('0.5f', '0.8f'),
    'GeologyPrefValue': ('0.3f', '1.0f'),
    'EngineeringPrefValue': ('0.4f', '0.8f'),
    'OrnamentationPrefValue': ('0.9f', '1.0f'),
    'DrillPrefValue': ('0.9f', '1.0f'),
    'Forced MarchPrefValue': ('0.9f', '1.0f'),
    'Charge AttackPrefValue': ('0.1f', '0.6f'),
    'SpyglassPrefValue': ('0.1f', '0.8f'),
    'BallisticsPrefValue': ('0.6f', '0.8f'),
    'Victory PointPrefValue': ('2.0f', '2.5f'),
    # Gold feeds the mint for coins (most-coins point, trade offers).
    'GoldPrefStock': ('5.00f', '8.00f'),
    # Novice 1 beer, brother 2, father 3.
    'BeerPrefStock': ('5.00f', '8.00f'),
}

# Stock targets that are only in the shared preferences (default 0): (shared default, new).
RESERVES = {
    'PlainFoodPrefStock': ('0.00f', '10.00f'),  # novices and brothers: 2 plain food each
    'BookPrefStock': ('0.00f', '4.00f'),        # brother 1 book, father 3
    'GarmentPrefStock': ('0.00f', '6.00f'),     # every merchant rank needs a garment
    'JeweleryPrefStock': ('0.00f', '3.00f'),    # fathers and merchant princes
    'FancyFoodPrefStock': ('0.00f', '6.00f'),   # fathers: 2 fancy food
    'AnimalPrefStock': ('0.00f', '3.00f'),
    'CoinPrefStock': ('0.00f', '30.00f'),       # most-coins point needs at least 25
}

# Goals that should win against the economy goals.
HIGH_POLICY = ('Goals/ChurchLvl0.xml', 'Goals/ChurchUpgrade.xml', 'Goals/BranchOfficeLvl0.xml',
               'Goals/BranchOfficeUpgrade.xml')
# Always-valid goals without a policy in ClericTrade.
ALWAYS_HIGH = {
    'Goals/ResearchTech.xml': 'EAI::CPlanResearchTechnology',
    'Goals/SendExpeditions.xml': 'EAI::CPlanSendExpedition',
}


def set_policy(raw, policy, plan=None):
    goal = ET.fromstring(raw)
    config = goal.find('Config')
    if plan is not None and goal.find(f'./PlanList/Plan[@classname="{plan}"]') is None:
        raise ValueError(f'Unexpected plan, expected {plan}')
    node = config.find('Policy')
    if node is None:
        node = ET.Element('Policy')
        config.insert(0, node)
    node.text = policy
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def strategy(archive, files):
    preferences = files['Preferences.xml']
    for name, (old, new) in PREFERENCES.items():
        preferences = replace_xml(preferences, preference(name, old), preference(name, new))
    preferences = add_preferences(preferences, archive.read(SHARED_PREFERENCES), RESERVES)
    files['Preferences.xml'] = preferences

    # Branch office at once: TradeCleric's rule (no wait for novices) with a high need,
    # as Princess Zoe, who has hers at turn ~500.
    zoe = archive.read('Config/AI/TradeCleric/Goals/BranchOfficeLvl0.xml')
    files['Goals/BranchOfficeLvl0.xml'] = branch_office_first(zoe, zoe)
    for name in HIGH_POLICY:
        files[name] = set_policy(files[name], 'High')
    for name, plan in ALWAYS_HIGH.items():
        files[name] = set_policy(files[name], 'High', plan)

    # Economy for clerics: housing buffer, constructors, food boosting (brewery, butcher,
    # goldsmith, mint) from Kingfredo's winning revisions.
    files['Goals/Population.xml'] = housing_goal(archive)
    files['Goals/QueenConstructor.xml'] = constructor_goal(archive)
    files['Goals/QueenFoodBoost.xml'] = food_boost(archive)

    # Defence: a stronghold once merchants exist (TradeMilitary's rule, after the church
    # and branch office), armament only when far behind, walls only under threat.
    files['Goals/StrongholdLvl0.xml'] = archive.read('Config/AI/TradeMilitary/Goals/StrongholdLvl0.xml')
    files['Goals/QueenArmament.xml'] = replace_xml(
        armament_goal(archive), b'<Policy>High</Policy>', b'<Policy>Normal</Policy>')
    # ClericTrade gives the always-valid wall goal a Normal policy; the helper sets Low.
    walls = replace_xml(files['Goals/BuildFortifications.xml'], b'<Policy>Normal</Policy>', b'')
    files['Goals/BuildFortifications.xml'], files['Goals/QueenFortify.xml'] = threatened_fortifications(walls)
    return files
