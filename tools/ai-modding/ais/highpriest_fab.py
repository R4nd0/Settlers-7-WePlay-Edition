"""Highpriest Fab: strong military focus, military research only, no trade.

Owned by this AI's agent. See weplay_ais.py for the module contract.

He wins by conquest. His economy exists to pay for soldiers: coins (mint),
weapons (blacksmith, iron, coal), coal and horses. The stronghold comes first,
right after the Consumers blueprint, and its upgrades follow; generals are hired
early and the generals attack (CAnalyzeGenerals Aggressive). The church is only
there for the clerics that the military technologies cost (Drill, Forced March,
Charge Attack, Ballistics, Reinforcement); every other technology has weight
zero. He never trades: no branch office, no expeditions, no merchants.
"""
import xml.etree.ElementTree as ET

from build_kingfredo import (GRAIN_RESERVES, gold_mint_goal, armoury_goals, grain_goals, 
    add_preferences, armament_goal, constructor_goal, food_boost, geologist_goal,
    housing_goal, mint_goal, preference, replace_xml, threatened_fortifications,
)

BASE = 'MilitaryCleric'
REVISION = 14

SHARED_PREFERENCES = 'Config/AI/Shared/Preferences.xml'
SEP = chr(92) * 2  # rule terms are written Variable\\Set in the original XML

# Weight of non-military technologies. Revision 2 used 0.0f and the research
# plan still picked them; it evidently accepts a best score of 0. A negative
# weight may drop them below that threshold. Owner: military research only.
NO_RESEARCH = '-1.0f'
# Victory point goals (CAnalyzeVPStatus) are named after the statistic (AI.GetGoals(player, 2)
# in the global state); a goal's name as a preference multiplies its significance.
# One target per WePlay AI so teammates do not chase the same point (December 2026).
VP_GOAL_WEIGHTS = {'Army': '3.0f', 'MostKilledSoldiers': '3.0f'}  # largest army, generalissimo

# Values already in MilitaryCleric/Preferences.xml: (original, new).
PREFERENCES = {
    # Relative branch weights: warfare first, science only as much as the
    # military technologies need, trade nearly off (no branch office anyway).
    'WarfarePref': ('0.5f', '1.75f'),
    # Revision 3: 0.9 -> 1.2; research only started at turn 39,654 in match 51.
    'SciencePref': ('1.5f', '1.2f'),
    'TradePref': ('0.5f', '0.1f'),
    # Clerics for the military technologies: 19 novices, 5 brothers and one
    # father in total (Charge Attack needs the father).
    'NovicePrefValue': ('2.0f', '4.0f'),
    'BrotherPrefValue': ('1.0f', '2.5f'),
    # Revision 3: the father is needed for Charge Attack (came at turn 66,247).
    'FatherPrefValue': ('1.0f', '2.0f'),
    # Revision 3: beer stood at 0 from turn 10,000 to 30,000 in match 51.
    'BeerPrefStock': ('5.00f', '8.00f'),
    # Blueprints: Consumers (stronghold, church) alone at the top. Revision 2 had
    # stronghold upgrade 0.97 and street/geologist 0.95 close behind it; the
    # church came at turn 9,027 (Kingfredo 1,506 with Consumers alone on top).
    'StrongholdUpgradeBPPrefValue': ('0.875f', '0.88f'),
    'ChurchUpgradeBPPrefValue': ('0.9f', '0.9f'),
    'StreetUpgradeBPPrefValue': ('0.95f', '0.85f'),
    'GeologistBPPrefValue': ('0.95f', '0.85f'),
    'StorehouseUpgradeBPPrefValue': ('0.95f', '0.8f'),
    'BranchOfficeUpgradeBPPrefValue': ('0.1f', '0.0f'),
    'FortificationUpgradeBPPrefValue': ('0.8f', '0.4f'),
    # Technologies: military only. Spyglass has no game effect (information
    # only); Dictionary, Victory Point and the economy technologies are not
    # military. Weight 0 did not stop them in match 51 (Victory Point,
    # Dictionary, Pisciculture, Scarecrow, Architecture once the military ones
    # were gone); revision 3 tries a negative weight (see NO_RESEARCH).
    'DrillPrefValue': ('0.9f', '1.0f'),
    'Forced MarchPrefValue': ('0.9f', '0.9f'),
    'Charge AttackPrefValue': ('0.9f', '1.0f'),
    'BallisticsPrefValue': ('0.9f', '1.0f'),
    'ReinforcementPrefValue': ('0.25f', '0.8f'),
    'SpyglassPrefValue': ('0.1f', NO_RESEARCH),
    'ScarecrowPrefValue': ('0.5f', NO_RESEARCH),
    'ForestryPrefValue': ('0.3f', NO_RESEARCH),
    'Animal HusbandryPrefValue': ('0.25f', NO_RESEARCH),
    'PisciculturePrefValue': ('0.25f', NO_RESEARCH),
    'ReinheitsgebotPrefValue': ('0.5f', NO_RESEARCH),
    'HygienePrefValue': ('0.5f', NO_RESEARCH),
    'ArchitecturePrefValue': ('0.5f', NO_RESEARCH),
    'GeologyPrefValue': ('0.5f', NO_RESEARCH),
    'EngineeringPrefValue': ('0.5f', NO_RESEARCH),
    'PieceworkPrefValue': ('0.9f', NO_RESEARCH),
    'OrnamentationPrefValue': ('0.5f', NO_RESEARCH),
    'DictionaryPrefValue': ('0.9f', NO_RESEARCH),
    # Revision 10: the Victory Point technology stays researchable (Special Technology point).
}

# Values not in MilitaryCleric/Preferences.xml, checked against Shared: (shared, new).
ADDED_PREFERENCES = {
    # Every unit costs coins (pikeman 1, musketeer 2, cavalier 2, cannon 2,
    # standard bearer 10) and a weapon; gold only feeds the two mints.
    'CoinPrefStock': ('0.00f', '30.00f'),
    'GoldPrefStock': ('0.00f', '6.00f'),
    'WeaponPrefStock': ('0.00f', '10.00f'),
    'IronPrefStock': ('0.00f', '6.00f'),
    'CoalPrefStock': ('0.00f', '12.00f'),   # musketeer and cannon 2 coal each, smelter, smith
    'HorsePrefStock': ('0.00f', '6.00f'),   # cavaliers
    'WheelPrefStock': ('0.00f', '4.00f'),   # cannons
    'PlainFoodPrefStock': ('0.00f', '10.00f'),  # novices, cavaliers
    'AnimalPrefStock': ('0.00f', '3.00f'),
    'FancyFoodPrefStock': ('0.00f', '10.00f'),  # food boost, cannons, the father
    # Revision 5: wood stood at 1 to 3 and planks at 0 to 7 for the first 20,000
    # to 30,000 turns in matches 58, 62 and 66; the church needs planks.
    'WoodPrefStock': ('10.00f', '16.00f'),
    'PlankPrefStock': ('10.00f', '18.00f'),
    'StonePrefStock': ('10.00f', '14.00f'),
    # Revision 3: brothers need a book, the father 3 books and a jewel. Match 51
    # had 0 to 3 books, no paper until turn 70,000, and 5 novices idle from
    # turn 20,000 to 40,000 waiting for brothers.
    'BookPrefStock': ('0.00f', '6.00f'),
    'PaperPrefStock': ('0.00f', '4.00f'),
    'JeweleryPrefStock': ('0.00f', '2.00f'),
    'FancyFoodPrefValue': ('2.0f', '3.0f'),
    'CoalPrefValue': ('0.5f', '1.0f'),
    'IronPrefValue': ('1.75f', '2.5f'),
    'HorsePrefValue': ('1.5f', '2.5f'),
    # Expansion: sectors with the military raw materials are worth more.
    'CoalMineResourcePrefValue': ('1.00f', '1.5f'),
    'IronMineResourcePrefValue': ('1.5f', '2.0f'),
    'GoldMineResourcePrefValue': ('0.75f', '1.0f'),
    # No trade: no merchants.
    'MerchantPrefValue': ('1.0f', '0.0f'),
    'MerchantPrincePrefValue': ('1.0f', '0.0f'),
    'MerchantLordPrefValue': ('1.0f', '0.0f'),
}

# Fancy food first to the meat chain (it feeds itself), then coins and weapons.
FOOD_BOOST = {
    'Butchery': '24.0',
    'HuntersHut': '22.0',
    'Coinage': '20.0',
    'BlacksmithsShop': '19.0',
    'Brewery': '16.0',
    'ToolmakersShop': '23.5',  # right behind the butcher (owner, December 2026)
}


def own_names(raw):
    """Kingfredo's helpers name their decision variables Kingfredo...; use Fab's own."""
    return raw.replace(b'Kingfredo', b'Fab')


def dump(goal):
    ET.indent(goal, space='    ')
    return ET.tostring(goal, encoding='utf-8', xml_declaration=True)


def set_policy(goal, value):
    config = goal.find('Config')
    policy = config.find('Policy')
    if policy is None:
        policy = ET.Element('Policy')
        config.insert(0, policy)
    policy.text = value


def proxy(name):
    term = ET.Element('Term', {'class': 'CFuzzySetProxy'})
    ET.SubElement(term, 'Name').text = name
    return term


def stronghold_after_church(raw, church):
    """Stronghold with high need and high policy right after the church.

    Revisions 2 and 3 placed it with high need as soon as Consumers allowed
    it; it competed with the church for planks and stone, and the church came
    at turns 9,027 (match 51) and 7,023 (match 54). His army stayed at 5 to 20
    until turn 30,000 on both maps anyway, held back by coins, so the stronghold
    loses little by waiting for the church; research gains the early race.
    """
    goal = ET.fromstring(raw)
    rules = goal.findall('./Config/RuleSet/RuleSetup/Rule')
    effect = rules[0].find('./Consequence/Term/Name') if len(rules) == 1 else None
    if effect is None or effect.text != 'StrongholdNeed' + SEP + 'NormalNeed':
        raise ValueError('Unexpected stronghold opening rule.')
    effect.text = 'StrongholdNeed' + SEP + 'HighNeed'
    count = next((flv for flv in ET.fromstring(church).findall('./Config/RuleSet/VariableSetup/FLV')
                  if flv.findtext('Name') == 'ChurchCount'), None)
    if count is None:
        raise ValueError('Unexpected church count variable.')
    goal.find('./Config/RuleSet/VariableSetup').insert(0, count)
    antecedent = rules[0].find('Antecedent')
    stronghold = antecedent.find('Term')
    if stronghold is None or stronghold.findtext('Name') != 'StrongholdCount' + SEP + 'NotAvailable':
        raise ValueError('Unexpected stronghold opening prerequisites.')
    antecedent.remove(stronghold)
    both = ET.SubElement(antecedent, 'Term', {'class': 'CFuzzyOperatorAND'})
    terms = ET.SubElement(both, 'TermList')
    terms.append(stronghold)
    terms.append(proxy('ChurchCount' + SEP + 'Available'))
    # Revision 5: on Twin Peaks the church came at turns 19,597 to 21,084 and in
    # match 63 he never had a stronghold. Without a church the stronghold now
    # still gets the original MilitaryCleric need (very normal) instead of none.
    fallback = ET.SubElement(goal.find('./Config/RuleSet/RuleSetup'), 'Rule')
    ET.SubElement(fallback, 'Antecedent').append(proxy('StrongholdCount' + SEP + 'NotAvailable'))
    normal = ET.SubElement(ET.SubElement(fallback, 'Consequence'), 'Term', {'class': 'CFuzzyHedgeVery'})
    ET.SubElement(normal, 'Name').text = 'StrongholdNeed' + SEP + 'NormalNeed'
    set_policy(goal, 'High')
    return dump(goal)


def church_without_waiting(raw):
    """The church no longer waits for the stronghold; both follow Consumers.

    Research is a race; the original rule placed the church only once a
    stronghold stood, which costs the early military technologies.
    """
    goal = ET.fromstring(raw)
    rules = goal.findall('./Config/RuleSet/RuleSetup/Rule')
    if len(rules) != 1:
        raise ValueError('Unexpected church opening rule.')
    antecedent = rules[0].find('Antecedent')
    names = {term.text for term in antecedent.findall('.//Name')}
    if names != {'ChurchCount' + SEP + 'NotAvailable', 'StrongholdCount' + SEP + 'Available'}:
        raise ValueError('Unexpected church opening prerequisites.')
    antecedent.clear()
    antecedent.append(proxy('ChurchCount' + SEP + 'NotAvailable'))
    set_policy(goal, 'High')
    return dump(goal)


def high_policy(raw):
    goal = ET.fromstring(raw)
    set_policy(goal, 'High')
    return dump(goal)


def aggressive_generals(raw):
    """Generals attack in every mode (MilitaryCleric leaves the shared default)."""
    setup = ET.fromstring(raw)
    if setup.find("./Functor[Type='CAnalyzeGenerals']") is not None:
        raise ValueError('Unexpected general analysis in MilitaryCleric.')
    if setup.find("./Functor[Type='CAnalyzeTradeBoard']") is None:
        raise ValueError('Unexpected MilitaryCleric functors.')
    functor = ET.SubElement(setup, 'Functor')
    ET.SubElement(functor, 'Type').text = 'CAnalyzeGenerals'
    config = ET.SubElement(functor, 'Config')
    ET.SubElement(config, 'AttackMode').text = '7'
    ET.SubElement(config, 'Aggressive').text = 'true'
    return dump(setup)


def armament(archive):
    """Kingfredo's armament goal, but Fab keeps arming while he is ahead.

    Kingfredo's rules lower the need once his military value is high; Fab
    wants an army that is large enough to attack, so a high or medium own
    value against weak enemies still means a normal need.
    """
    goal = ET.fromstring(own_names(armament_goal(archive)))
    rules = goal.find('./Config/RuleSet/RuleSetup')
    high_own = [rule for rule in rules.findall('Rule')
                if rule.findtext('./Antecedent/Term/Name') == 'MilitaryValue' + SEP + 'High']
    if len(high_own) != 1:
        raise ValueError('Unexpected armament rules.')
    high_own[0].find('./Consequence/Term/Name').text = 'FabArmamentNeed' + SEP + 'NormalNeed'
    rule = ET.SubElement(rules, 'Rule')
    both = ET.SubElement(ET.SubElement(rule, 'Antecedent'), 'Term', {'class': 'CFuzzyOperatorAND'})
    terms = ET.SubElement(both, 'TermList')
    terms.append(proxy('EnemyMilitaryValue' + SEP + 'Low'))
    terms.append(proxy('MilitaryValue' + SEP + 'Medium'))
    ET.SubElement(rule, 'Consequence').append(proxy('FabArmamentNeed' + SEP + 'NormalNeed'))
    goal.find('./Config/MinValidity').text = '0.4'
    return dump(goal)


def more_workshops(archive, name, group, count):
    """A strategy copy of a shared goods goal that builds `count` of one workshop."""
    goal = ET.fromstring(archive.read(f'Config/AI/Shared/Goals/{name}.xml'))
    plans = [plan for plan in goal.findall("./PlanList/Plan[@classname='EAI::CPlanPlaceWorkshop']")
             if plan.findtext('./PlacementHelper/Group') == group]
    if len(plans) != 1 or plans[0].find('MultiBuild') is not None:
        raise ValueError(f'Unexpected shared {group} placement plan.')
    ET.SubElement(plans[0], 'MultiBuild').text = count
    return dump(goal)


def extra_mints():
    """A second goal that places mints (always valid, high policy).

    Revision 3 asked the coin goal for three mints (MultiBuild 3). The workshop
    telemetry of matches 56 to 67 shows one mint from turn 5,000 in most matches;
    only match 64 got three (at turn 20,000) and his army reached 123 there. Two
    goals that each place a blacksmith gave him two smiths everywhere, so a
    separate placement goal should add mints where the first placement stopped
    at one. Coins were the army's limit in every report; gold sat idle at 20 to 60.
    """
    goal = ET.fromstring(
        '<Goal><Config type="Standard"><Policy>High</Policy><MinValidity>0.2</MinValidity>'
        '<DecisionVariable>DefaultONE</DecisionVariable></Config><PlanList>'
        '<Plan classname="EAI::CPlanPlaceWorkshop"><PlacementHelper classname="EAI::CPlacementHelperRefiner">'
        '<Group>Coinage</Group><MapConfigs></MapConfigs></PlacementHelper><MultiBuild>2</MultiBuild></Plan>'
        '<Plan classname="EAI::CPlanToggleAlwaysProduction"><ToggleOn>true</ToggleOn>'
        '<Group>Coinage</Group></Plan></PlanList></Goal>')
    return dump(goal)


def fab_food_boost(archive):
    goal = ET.fromstring(food_boost(archive))
    data = goal.find('./PlanList/Plan/FoodBoostData')
    data.clear()
    for group, weight in sorted(FOOD_BOOST.items(), key=lambda item: -float(item[1])):
        entry = ET.SubElement(data, 'Entry')
        ET.SubElement(entry, 'GroupID').text = group
        ET.SubElement(entry, 'Value').text = weight
    return dump(goal)


def strategy(archive, files):
    prefs = files['Preferences.xml']
    for name, (old, new) in PREFERENCES.items():
        prefs = replace_xml(prefs, preference(name, old), preference(name, new))
    files['Preferences.xml'] = add_preferences(prefs, archive.read(SHARED_PREFERENCES), ADDED_PREFERENCES | GRAIN_RESERVES)

    # No trade: the expedition goal goes (Shared has none); MilitaryCleric and
    # Shared have no branch office goal. CAnalyzeTradeBoard stays because it
    # publishes VPRatio for research and the sector conquest values.
    del files['Goals/SendExpeditions.xml']
    files['Functors.xml'] = aggressive_generals(files['Functors.xml'])

    # Military opening: stronghold right after the church, generals early, upgrades with high policy.
    files['Goals/StrongholdLvl0.xml'] = stronghold_after_church(
        files['Goals/StrongholdLvl0.xml'], files['Goals/ChurchLvl0.xml'])
    files['Goals/StrongholdUpgrade.xml'] = high_policy(files['Goals/StrongholdUpgrade.xml'])
    generals = ET.fromstring(archive.read('Config/AI/Shared/Goals/TrainGenerals.xml'))
    if generals.findtext('./Config/Policy') != 'Low':
        raise ValueError('Unexpected shared general training goal.')
    set_policy(generals, 'Normal')
    files['Goals/TrainGenerals.xml'] = dump(generals)
    files['Goals/FabArmament.xml'] = armament(archive)

    # Clerics only for the military technologies, but early: research is a race.
    files['Goals/ChurchLvl0.xml'] = church_without_waiting(files['Goals/ChurchLvl0.xml'])
    files['Goals/ChurchUpgrade.xml'] = high_policy(files['Goals/ChurchUpgrade.xml'])
    files['Goals/ResearchTech.xml'] = high_policy(files['Goals/ResearchTech.xml'])

    # War economy: two mints, two blacksmiths, two smelters, busy mines.
    # Revision 3: three mints. In match 51 coins stayed at 0 to 4 until turn
    # 60,000 while gold piled up to 61 and coal to 99; the army stood at 9 to 29.
    files['Goals/GoodCoin.xml'] = mint_goal(archive).replace(
        b'<MultiBuild>2</MultiBuild>', b'<MultiBuild>3</MultiBuild>')
    files['Goals/FabMints.xml'] = extra_mints()
    # Revision 5: two breweries. Beer stood at 0 to 3 for 30,000 turns in matches
    # 58 and 66; the first novice (1 beer) came 10,000 turns after the church.
    files['Goals/GoodBeer.xml'] = more_workshops(archive, 'GoodBeer', 'Brewery', '2')
    files['Goals/GoodWeapon.xml'] = more_workshops(archive, 'GoodWeapon', 'BlacksmithsShop', '2')
    files['Goals/GoodIron.xml'] = more_workshops(archive, 'GoodIron', 'IronSmelt', '2')
    files['Goals/FabGeologistOn.xml'] = own_names(geologist_goal(archive))
    files['Goals/FabFoodBoost.xml'] = fab_food_boost(archive)
    files['Goals/Population.xml'] = own_names(housing_goal(archive))
    # Revision 6: grain reserve and two grain farm goals (build_kingfredo.GRAIN_RESERVES).
    files['Goals/GoodGrain.xml'], files['Goals/HighpriestFabGrain.xml'] = grain_goals(archive)
    files['Goals/FabConstructor.xml'] = own_names(constructor_goal(archive))

    # Wooden walls only under threat; repairs stay always valid with low policy.
    walls = files['Goals/BuildFortifications.xml']
    if walls.count(b'<Policy>Normal</Policy>') != 1:
        raise ValueError('Unexpected fortification goal.')
    repair, fortify = threatened_fortifications(walls.replace(b'<Policy>Normal</Policy>', b''))
    files['Goals/BuildFortifications.xml'] = repair
    files['Goals/FabFortify.xml'] = own_names(fortify)
    # Revision 7: more mints while gold piles up (build_kingfredo.gold_mint_goal).
    files['Goals/HighpriestFabGoldMints.xml'] = gold_mint_goal(archive, 'HighpriestFabGoldMintNeed')
    # Revision 8: smelters and smithies while ore and iron pile up (build_kingfredo.armoury_goals).
    files.update({f'Goals/{name}': goal for name, goal in armoury_goals(archive, 'HighpriestFab').items()})
    return files
