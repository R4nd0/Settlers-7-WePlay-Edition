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

from build_kingfredo import (church_upgrade_early, GRAIN_RESERVES, gold_mint_goal, armoury_goals, grain_goals, 
    add_preferences, armament_goal, branch_office_first, constructor_goal, food_boost,
    housing_goal, mint_goal, preference, replace_xml, threatened_fortifications,
)

BASE = 'ClericTrade'
REVISION = 12
# Victory point goals (CAnalyzeVPStatus) are named after the statistic (AI.GetGoals(player, 2)
# in the global state); a goal's name as a preference multiplies its significance.
# One target per WePlay AI so teammates do not chase the same point (December 2026).
VP_GOAL_WEIGHTS = {'MostTechnologies': '3.0f', 'ChurchUpgrade': '2.0f'}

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
    # Revision 3: 0.2 -> 0.5. She ended match 51 with no fortification and was
    # conquered; walls and towers are built only under threat (QueenFortify).
    'FortificationUpgradeBPPrefValue': ('0.4f', '0.5f'),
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
    # Revision 4: 10 -> 16. On Tower Island and Twin Peaks (matches 55, 56, 60) the
    # first novice came 10,000 to 16,000 turns after the church while plain food
    # stood at 0 to 7; novices and brothers cost 2 plain food each.
    'PlainFoodPrefStock': ('0.00f', '16.00f'),
    # Revision 3: books 4 -> 6 and a paper target. Match 51 produced 0 books and no
    # paper; brothers (1 book) never came, so only Piecework was researched.
    'BookPrefStock': ('0.00f', '6.00f'),        # brother 1 book, father 3
    'PaperPrefStock': ('0.00f', '4.00f'),
    # Revision 4: the targets alone did not start the bookbindery. In matches 60,
    # 61 and 65 paper lay idle (5 to 9) while books stayed at 0 to 3 for 30,000 to
    # 100,000 turns and 10 to 12 novices waited for brothers. Higher good values
    # raise the weight of the book and paper goals.
    'BookPrefValue': ('3.00f', '5.00f'),
    'PaperPrefValue': ('0.75f', '2.00f'),
    # Revision 4: construction reserves (Kingfredo's competitive values, more wood).
    # On Grassland Mesa (matches 61, 65, both lost) wood stood at 1 to 12 and stone
    # at 3 for most of the game; the paper mill and the church upgrades need them.
    'WoodPrefStock': ('10.00f', '20.00f'),
    'PlankPrefStock': ('10.00f', '14.00f'),
    'StonePrefStock': ('10.00f', '14.00f'),
    'GarmentPrefStock': ('0.00f', '6.00f'),     # every merchant rank needs a garment
    'JeweleryPrefStock': ('0.00f', '3.00f'),    # fathers and merchant princes
    'FancyFoodPrefStock': ('0.00f', '6.00f'),   # fathers: 2 fancy food
    'AnimalPrefStock': ('0.00f', '3.00f'),
    'CoinPrefStock': ('0.00f', '30.00f'),       # most-coins point needs at least 25
    # Revision 3: merchant lords need a horse and 2 wheels. In match 51 her trade
    # posts 3 to 9 came only after turn 36,000, once horses (60k) and wheels (70k)
    # appeared, while 9 to 11 merchants waited.
    'HorsePrefStock': ('0.00f', '3.00f'),
    'WheelPrefStock': ('0.00f', '4.00f'),
    # Revision 3: musketeers need 2 coal; coal fell from 108 to 0 by turn 60,000
    # and her army with it.
    'CoalPrefStock': ('0.00f', '10.00f'),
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


def own_names(raw):
    """Kingfredo's helpers name their decision variables Kingfredo...; use her own."""
    return raw.replace(b'Kingfredo', b'Queen')


def church_placement(raw, donor):
    """Kingfredo's church placement (MilitaryTradeCleric: CheckSpace false, no map).

    With ClericTrade's placement (CheckSpace true, forester map) her church came
    at turn 16,060 in match 51, two turns after she gained a new sector; Kingfredo
    places his with this one at turn ~1,500 in every match.
    """
    goal, plans = ET.fromstring(raw), ET.fromstring(donor).find('PlanList')
    old = goal.find('PlanList')
    if (plans is None or old is None or len(plans) != 1 or len(old) != 1
            or plans.findtext('./Plan/PlacementHelper/Group') != 'Church'
            or plans.findtext('./Plan/PlacementHelper/CheckSpace') != 'false'
            or old.findtext('./Plan/PlacementHelper/Group') != 'Church'):
        raise ValueError('Unexpected church placement.')
    goal.remove(old)
    goal.append(plans)
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def bookbindery_goal(archive):
    """Place the first bookbindery as soon as the church stands (revision 5).

    Brothers need a book and fathers three; without them she researches only
    the three-novice technologies. Higher book and paper values (revision 4) did
    not start the bookbindery: in baseline match 3 (rc4.17, 20x) her paper mill
    stood at turn 10,000, the bookbindery only at 40,000, and her first
    technology came at 42,000. ChurchCount and BookbinderyCount are building
    counts as in the original church and bread goals.
    """
    shared = ET.fromstring(archive.read('Config/AI/Shared/Goals/GoodBooks.xml'))
    place = shared.findall("./PlanList/Plan[@classname='EAI::CPlanPlaceWorkshop']")
    toggle = shared.findall("./PlanList/Plan[@classname='EAI::CPlanToggleAlwaysProduction']")
    if (shared.findtext('./Config/Good') != 'Book' or len(place) != 1 or len(toggle) != 1
            or place[0].findtext('./PlacementHelper/Group') != 'Bookbindery'):
        raise ValueError('Unexpected shared book goal.')

    def count(name):
        return (f'<FLV><Name>{name}</Name><SetList>'
                '<Set><Type>0</Type><Name>NotAvailable</Name><MinBound>0.0</MinBound><Peak>0.0</Peak>'
                '<MaxBound>0.5</MaxBound></Set>'
                '<Set><Type>0</Type><Name>Available</Name><MinBound>0.5</MinBound><Peak>1</Peak>'
                '<MaxBound>9999.0</MaxBound></Set></SetList></FLV>')

    def term(name):
        return f'<Term class="CFuzzySetProxy"><Name>{name}</Name></Term>'

    sep = chr(92) * 2
    goal = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>High</Policy><MinValidity>0.5</MinValidity>'
        '<DecisionVariable>QueenBookbinderyNeed</DecisionVariable><RuleSet><VariableSetup>'
        f'{count("ChurchCount")}{count("BookbinderyCount")}'
        '<FLV><Name>QueenBookbinderyNeed</Name><SetList>'
        '<Set><Type>1</Type><Name>LowNeed</Name><MinBound>0</MinBound><Peak>0.1</Peak><MaxBound>0.3</MaxBound></Set>'
        '<Set><Type>1</Type><Name>HighNeed</Name><MinBound>0.6</MinBound><Peak>0.9</Peak><MaxBound>1</MaxBound></Set>'
        '</SetList></FLV></VariableSetup><RuleSetup>'
        '<Rule><Antecedent><Term class="CFuzzyOperatorAND"><TermList>'
        f'{term("ChurchCount" + sep + "Available")}{term("BookbinderyCount" + sep + "NotAvailable")}'
        '</TermList></Term></Antecedent>'
        f'<Consequence>{term("QueenBookbinderyNeed" + sep + "HighNeed")}</Consequence></Rule>'
        f'<Rule><Antecedent>{term("BookbinderyCount" + sep + "Available")}</Antecedent>'
        f'<Consequence>{term("QueenBookbinderyNeed" + sep + "LowNeed")}</Consequence></Rule>'
        '</RuleSetup></RuleSet></Config><PlanList/></Goal>')
    goal.find('PlanList').extend([place[0], toggle[0]])
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def strategy(archive, files):
    preferences = files['Preferences.xml']
    for name, (old, new) in PREFERENCES.items():
        preferences = replace_xml(preferences, preference(name, old), preference(name, new))
    preferences = add_preferences(preferences, archive.read(SHARED_PREFERENCES), RESERVES | GRAIN_RESERVES)
    files['Preferences.xml'] = preferences

    # Branch office at once: TradeCleric's rule (no wait for novices) with a high need,
    # as Princess Zoe, who has hers at turn ~500.
    zoe = archive.read('Config/AI/TradeCleric/Goals/BranchOfficeLvl0.xml')
    files['Goals/BranchOfficeLvl0.xml'] = branch_office_first(zoe, zoe)
    files['Goals/ChurchLvl0.xml'] = church_placement(
        files['Goals/ChurchLvl0.xml'], archive.read('Config/AI/MilitaryTradeCleric/Goals/ChurchLvl0.xml'))
    for name in HIGH_POLICY:
        files[name] = set_policy(files[name], 'High')
    for name, plan in ALWAYS_HIGH.items():
        files[name] = set_policy(files[name], 'High', plan)

    # Economy for clerics: housing buffer, constructors, food boosting (brewery, butcher,
    # goldsmith, mint) from Kingfredo's winning revisions.
    files['Goals/Population.xml'] = own_names(housing_goal(archive))
    # Revision 5: grain reserve and two grain farm goals (build_kingfredo.GRAIN_RESERVES).
    files['Goals/GoodGrain.xml'], files['Goals/QueenGrain.xml'] = grain_goals(archive)
    # Revision 5: the first bookbindery right after the church.
    files['Goals/QueenBookbindery.xml'] = bookbindery_goal(archive)
    # December 2026 (owner): brothers need the upgraded church; upgrade it at once.
    files['Goals/QueenChurchUpgrade.xml'] = church_upgrade_early(files['Goals/ChurchLvl0.xml'], 'QueenChurchUpgradeNeed')
    files['Goals/QueenConstructor.xml'] = own_names(constructor_goal(archive))
    files['Goals/QueenFoodBoost.xml'] = food_boost(archive)
    # Revision 4: two mints that run constantly (named like the shared goal, so it
    # replaces it). Gold piled up to 136-256 in matches 55, 56 and 60 while coins
    # stayed at 1-60; coins pay units and count for the most-coins point.
    files['Goals/GoodCoin.xml'] = mint_goal(archive)

    # Defence: a stronghold once merchants exist (TradeMilitary's rule, after the church
    # and branch office), armament only when far behind, walls only under threat.
    files['Goals/StrongholdLvl0.xml'] = archive.read('Config/AI/TradeMilitary/Goals/StrongholdLvl0.xml')
    files['Goals/QueenArmament.xml'] = own_names(replace_xml(
        armament_goal(archive), b'<Policy>High</Policy>', b'<Policy>Normal</Policy>'))
    # ClericTrade gives the always-valid wall goal a Normal policy; the helper sets Low.
    walls = replace_xml(files['Goals/BuildFortifications.xml'], b'<Policy>Normal</Policy>', b'')
    repair, fortify = threatened_fortifications(walls)
    files['Goals/BuildFortifications.xml'] = repair
    # Revision 3: under threat the walls win against the economy (policy High).
    files['Goals/QueenFortify.xml'] = own_names(replace_xml(
        fortify, b'<Policy>Normal</Policy>', b'<Policy>High</Policy>'))
    # Revision 6: more mints while gold piles up (build_kingfredo.gold_mint_goal).
    files['Goals/QueenGoldMints.xml'] = gold_mint_goal(archive, 'QueenGoldMintNeed')
    # Revision 7: smelters and smithies while ore and iron pile up (build_kingfredo.armoury_goals).
    files.update({f'Goals/{name}': goal for name, goal in armoury_goals(archive, 'Queen').items()})
    return files
