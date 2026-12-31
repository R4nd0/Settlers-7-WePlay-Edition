"""Fixed groups of buildings for the five WePlay AIs, applied to the finished pack (docs/ai/WEPLAY-AIS.md).

Owner, 2026-12-31, from own matches: a meat chain that feeds itself. Every stage adds one pig farm on a farm of
its own, two grain barns, a well and three butchers; a hunter goes with two butchers on a lodge without other
workshops. Butcher, pig farm and hunter get fancy food first, because fancy food triples what they make.

What the lab taught about writing such groups (measured in whole matches, Gold):

- Two `High` goals run at a time and about 45 share that group; `Low` has ten places. The chain uses `Low`.
- The helper for refining workshops refuses a second butcher while the first works below 75 %, so three butchers
  are one plan with MultiBuild. MultiBuild only fills slots of a base building that the same plan starts.
- A plan locks the map of every group its rules name until its base building stands: few rules, less waiting.
- A CPlanFoodBoost never ends. The second food list therefore never sits in `High` or `Normal`, and both lists
  give the same workshops the same value.
- Above about 25 planks of open demand building sites hang, so other buildings wait below that.

Everything is XML from the player's own files, the same in every edition and on every copy of a multiplayer
game. The original AIs keep every goal they had. The new members keep the order of the matches they were tested in.
"""
import copy
import re
import xml.etree.ElementTree as ET

AIS = ('HighpriestFab', 'Kingfredo', 'LadyUte', 'LordGeorgeII', 'QueenMarryX')
SHARED = 'Config/AI/Shared/Goals/'
KEEP_SHARED = {'Constructor.xml', 'Culture.xml', 'Storehouse.xml'}
STAGES = 3
STAGE_FOOD = {2: 18, 3: 30}    # fancy food in stock before the next stage starts
STAGE_GRAIN = 25               # or this much grain while the butchers of the stage nearly stand
FOOD_RESERVE = 8
ANIMAL_RESERVE = 6             # with 0 the game sets an idle pig farm back to work on demand
SITE_LIMIT = 22                # open demand for planks above which no further building is started
# Workshops outside the chain get fancy food from this many butchers or this stock on (a match starts with 15).
FOOD_LATE = {'ButcheryCount': 3, 'FancyFoodStock': 20}
FED_FIRST = (('Butchery', '30.0'), ('Piggery', '29.0'), ('HuntersHut', '28.0'), ('ToolmakersShop', '27.0'),
             ('IronSmelt', '26.0'))
# Goals that end a shortage never wait for the open sites.
NEVER_WAIT = {'Sawmill', 'WoodcuttersHut', 'ForestersHut', 'StonecuttersHut', 'Storehouse', 'ConstructionBuilding',
              'ToolmakersShop', 'IronSmelt', 'InvalidID'}
CHAIN_GOAL = re.compile(r'Chain|AnimalEarly$|ButcherPerSource$|^GoodWater$')
# Food is set per base building, so a farm with pigs and a lodge with a hunter carry nothing else.
# (mode, value, low filter, other group): mode 4 refuses ground near the other group, mode 1 prefers it.
PLACEMENT = {
    'Piggery': (('4', '1.0', '0.4', 'GrainBarn'), ('4', '1.0', '0.4', 'ShepherdsHut'), ('4', '1.0', '0.2', 'Windmill'),
                ('4', '1.0', '0.4', 'Stable'), ('1', '1.0', '0.0', 'Piggery')),
    'GrainBarn': (('4', '1.0', '0.4', 'Piggery'),),
    'ShepherdsHut': (('4', '1.0', '0.4', 'Piggery'),),
    'Windmill': (('4', '1.0', '0.2', 'Piggery'),),
    'Stable': (('4', '1.0', '0.4', 'Piggery'),),
    'Butchery': (('1', '1.0', '0.0', 'Butchery'),),
    'HuntersHut': (('4', '1.0', '0.5', 'FishersHut'), ('4', '1.0', '0.5', 'Sawmill'),
                   ('4', '1.0', '0.5', 'WoodcuttersHut'), ('4', '1.0', '0.5', 'ForestersHut')),
    'FishersHut': (('4', '1.0', '0.5', 'HuntersHut'),),
    'ForestersHut': (('4', '1.0', '0.5', 'HuntersHut'),),
}
OWN_BARN_FARM = (('1', '1.0', '0.0', 'Piggery'), ('4', '1.0', '0.5', 'GrainBarn'))
SEPARATOR = '\\\\'             # variable\\set, as the original files write it


def _xml(goal):
    return ("<?xml version='1.0' encoding='utf-8'?>\n" + ET.tostring(goal, encoding='unicode')).encode()


def _term(variable, label):
    return f'<Term class="CFuzzySetProxy"><Name>{variable}{SEPARATOR}{label}</Name></Term>'


def _set(kind, name, low, peak, high):
    return (f'<Set><Type>{kind}</Type><Name>{name}</Name><MinBound>{low}</MinBound><Peak>{peak}</Peak>'
            f'<MaxBound>{high}</MaxBound></Set>')


def _config(need, cases, soft=(), limits=None):
    """Goal rules. cases: lists of (variable, 'ge' or 'lt', number); one list that holds is enough.

    A variable in `soft` starts to count four below its number. `limits` replaces the number of a variable but not
    the name of its set."""
    used, limits = {}, limits or {}
    for case in cases:
        for variable, relation, number in case:
            used.setdefault(variable, set()).add((relation, number))
    variables = ''
    for variable, sets in used.items():
        variables += f'<FLV><Name>{variable}</Name><SetList>'
        for relation, number in sorted(sets):
            value = limits.get(variable, number)
            if relation == 'ge':
                variables += _set(3, f'Ge{number}', value - (4 if variable in soft else .5), value, 100000)
            else:
                variables += _set(2, f'Lt{number}', -1, value - 1, value - .5)
        variables += '</SetList></FLV>'
    variables += (f'<FLV><Name>{need}</Name><SetList>' + _set(1, 'LowNeed', 0, 0.1, 0.3) + _set(1, 'HighNeed', 0.6, 0.9, 1)
                  + '</SetList></FLV>')
    rules = ''
    for case in cases:
        terms = ''.join(_term(variable, ('Ge' if relation == 'ge' else 'Lt') + str(number))
                        for variable, relation, number in case)
        rules += (f'<Rule><Antecedent><Term class="CFuzzyOperatorAND"><TermList>{terms}</TermList></Term></Antecedent>'
                  f'<Consequence>{_term(need, "HighNeed")}</Consequence></Rule>')
    return (f'<Config type="Standard"><Policy>Low</Policy><MinValidity>0.5</MinValidity><DecisionVariable>{need}'
            f'</DecisionVariable><RuleSet><VariableSetup>{variables}</VariableSetup><RuleSetup>{rules}</RuleSetup>'
            '</RuleSet></Config>')


def _goal(config, plans):
    goal = ET.fromstring(f'<Goal>{config}<PlanList/></Goal>')
    goal.find('PlanList').extend(copy.deepcopy(list(plans)))
    return _xml(goal)


def _block(plan, count):
    """The plan of one workshop as an order for `count` of them on one base building."""
    plan = copy.deepcopy(plan)
    for tag, value in (('MultiBuild', str(count)), ('DefaultProductionMode', '3')):
        element = plan.find(tag)
        if element is None:
            element = ET.SubElement(plan, tag)
        element.text = value
    return plan


def _places(plan, group=None):
    return (plan.get('classname') == 'EAI::CPlanPlaceWorkshop'
            and (group is None or plan.findtext('./PlacementHelper/Group') == group))


def _map_rule(rule):
    element = ET.Element('Map')
    mode, value, low, group = rule
    for tag, text in (('Mode', mode), ('Value', value), ('LowFilter', low), ('MapLayer', '1'), ('MapID', group)):
        ET.SubElement(element, tag).text = text
    return element


class _Pack:
    """The members of the archive with the pack: originals, changed originals and additions."""

    def __init__(self, shr, changed, files):
        self.shr, self.changed, self.files = shr, dict(changed), dict(files)

    def names(self):
        return [*self.shr.entries, *self.files]

    def read(self, name):
        return self.files[name] if name in self.files else self.changed.get(name) or self.shr.read(name)

    def goal(self, name):
        return ET.fromstring(self.read(name))

    def write(self, name, data):
        if name in self.files:
            self.files[name] = data
        elif name in self.shr.entries:
            self.changed[name] = data
        else:
            raise ValueError(f'fixed_layouts: no member {name}')

    def add(self, name, data):
        if name in self.files or name in self.shr.entries:
            raise ValueError(f'fixed_layouts: {name} exists')
        self.files[name] = data

    def goals(self, ai, pattern=r'\w+'):
        return [name for name in self.names() if re.fullmatch(rf'Config/AI/{ai}/Goals/{pattern}\.xml', name)]

    def one(self, ai, pattern):
        found = self.goals(ai, pattern)
        if len(found) != 1:
            raise ValueError(f'fixed_layouts: {ai} {pattern}: {found}')
        return found[0]


def _only(items, what):
    items = list(items)
    if len(items) != 1:
        raise ValueError(f'fixed_layouts: {what}: {len(items)} instead of one')
    return items[0]


def _own_building_goals(pack):
    """Every WePlay AI gets its own copy of the shared goals that place buildings, so rules can be theirs alone.

    The shared goal leaves reach and the original AIs get it as Shared<Name>.xml (build_kingfredo.replace_shared_goals)."""
    names = set(pack.names())
    folders = sorted({name.split('/')[2] for name in names
                      if name.startswith('Config/AI/') and name.endswith('/Functors.xml')} - {'Shared', 'Empty'})
    for name in sorted(names):
        goal = name.removeprefix(SHARED)
        if goal == name or not goal.endswith('.xml') or goal in KEEP_SHARED:
            continue
        raw = pack.read(name)
        if b'PlacementHelper' not in raw or b'<MinValidity>99</MinValidity>' in raw:
            continue
        off, count = re.subn(rb'(<MinValidity>)[^<]*(</MinValidity>)', rb'\g<1>99\g<2>', raw)
        if count != 1:
            raise ValueError(f'fixed_layouts: {name}: no single MinValidity')
        pack.write(name, off)
        for folder in folders:
            pack.add(f'Config/AI/{folder}/Goals/' + (goal if folder in AIS else 'Shared' + goal), raw)


def _pig_farms(pack, ai):
    name = pack.one(ai, r'\w*AnimalEarly')
    cases = [[('PiggeryCount', 'lt', 1)]]
    cases += [[('PiggeryCount', 'lt', p), ('ButcheryCount', 'ge', 3 * (p - 1)), ('FancyFoodStock', 'ge', STAGE_FOOD[p])]
              for p in range(2, STAGES + 1)]
    # The third butcher waits for animals and the next pig farm for the third butcher; grain in stock breaks the tie.
    cases += [[('PiggeryCount', 'ge', p - 1), ('PiggeryCount', 'lt', p), ('ButcheryCount', 'ge', 2 * (p - 1)),
               ('GrainStock', 'ge', STAGE_GRAIN)] for p in range(2, STAGES + 1)]
    pack.write(name, _goal(_config(f'{ai}ChainPigNeed', cases, soft=('FancyFoodStock',)),
                           pack.goal(name).findall('./PlanList/Plan')))
    # No pig farms outside the stages.
    name = pack.one(ai, r'\w*AnimalLate')
    goal = pack.goal(name)
    goal.find('./Config/MinValidity').text = '99'
    pack.write(name, _xml(goal))
    name = pack.one(ai, 'GoodAnimal')
    goal = pack.goal(name)
    plans = goal.find('PlanList')
    plans.remove(_only((p for p in plans if p.findtext('./PlacementHelper/Group') == 'Piggery'), name))
    pack.write(name, _xml(goal))


def _butchers(pack, ai):
    """Three per pig farm in one order; single ones only fill up such a block or serve hunters (two each)."""
    name = pack.one(ai, r'\w*ButcherPerSource')
    cases = [[('PiggeryCount', 'ge', p), ('PiggeryCount', 'lt', p + 1),
              *([('HuntersHutCount', 'ge', h)] if h else []), *([('ButcheryCount', 'ge', 3 * p - 2)] if p else []),
              ('ButcheryCount', 'lt', 3 * p + 2 * h)] for p in range(STAGES + 1) for h in range(4) if p + h]
    plans = pack.goal(name).findall('./PlanList/Plan')
    pack.write(name, _goal(_config(f'{ai}ChainButcherNeed', cases), plans))
    place = _only((p for p in plans if _places(p)), name)
    cases = [[('PiggeryCount', 'ge', p), ('ButcheryCount', 'lt', 3 * p - 2)] for p in range(1, STAGES + 1)]
    block = f'Config/AI/{ai}/Goals/{ai}ChainButcherBlock.xml'
    pack.add(block, _goal(_config(f'{ai}ChainButcherBlockNeed', cases), [_block(place, 3)]))
    for other in pack.goals(ai):  # nothing else places butchers
        if other in (name, block):
            continue
        goal = pack.goal(other)
        plans = goal.find('PlanList')
        gone = [p for p in plans if p.findtext('./PlacementHelper/Group') == 'Butchery'] if plans is not None else []
        if not gone:
            continue
        for plan in gone:
            plans.remove(plan)
        if not len(plans):
            plans.extend(gone)
            goal.find('./Config/MinValidity').text = '99'
        pack.write(other, _xml(goal))


def _grain(pack, ai):
    """Two barns per pig farm and one per windmill and brewery, three in an order: one order is planned at a time."""
    barn = _only((p for p in pack.goal(pack.one(ai, 'GoodGrain')).findall('./PlanList/Plan')
                  if p.findtext('./PlacementHelper/Group') == 'GrainBarn'), f'{ai} GoodGrain')
    for name in pack.goals(ai, r'\w+Grain'):
        goal = pack.goal(name)
        plans = goal.find('PlanList')
        for index, plan in enumerate(list(plans)):
            if _places(plan, 'GrainBarn'):
                plans.remove(plan)
                plans.insert(index, _block(plan, 3))
        pack.write(name, _xml(goal))
    cases = [[('PiggeryCount', 'ge', p), ('GrainBarnCount', 'lt', 2 * p + 2)] for p in range(1, STAGES + 1)]
    cases += [[('PiggeryCount', 'ge', p), *([('WindmillCount', 'ge', w)] if w else []),
               *([('BreweryCount', 'ge', b)] if b else []), ('GrainBarnCount', 'lt', 2 * p + w + b)]
              for p in range(1, STAGES + 1) for w in range(4) for b in range(4) if 2 < w + b <= 5]
    pack.add(f'Config/AI/{ai}/Goals/{ai}ChainGrain.xml', _goal(_config(f'{ai}ChainGrainNeed', cases), [_block(barn, 2)]))


def _water(pack, ai):
    name = pack.one(ai, 'GoodWater')
    goal = pack.goal(name)
    stock = _only((s for v in goal.iter('FLV') if v.findtext('Name') == 'WaterStock' for s in v.iter('Set')), name)
    stock.find('Peak').text, stock.find('MaxBound').text = '6', '14'
    pack.write(name, _xml(goal))


def _food(pack, ai):
    name = pack.one(ai, 'FoodBoost')
    goal = pack.goal(name)
    data = goal.find('.//FoodBoostData')
    entries = {entry.findtext('GroupID'): entry for entry in data}
    for group, value in FED_FIRST:
        if group not in entries:
            entry = ET.SubElement(data, 'Entry')
            ET.SubElement(entry, 'GroupID').text = group
            ET.SubElement(entry, 'Value')
            entries[group] = entry
        entries[group].find('Value').text = value
    data[:] = sorted(data, key=lambda entry: -float(entry.findtext('Value')))
    late = copy.deepcopy(goal)
    old = late.find('Config')
    index = list(late).index(old)
    late.remove(old)
    # The sets keep the names of the first lab version (6 butchers, 30 in stock).
    late.insert(index, ET.fromstring(_config(f'{ai}ChainFoodLateNeed', [[('ButcheryCount', 'ge', 6)],
                                                                         [('FancyFoodStock', 'ge', 30)]], limits=FOOD_LATE)))
    pack.add(f'Config/AI/{ai}/Goals/{ai}ChainFoodLate.xml', _xml(late))
    first = {group for group, _ in FED_FIRST}
    for entry in list(data):
        if entry.findtext('GroupID').strip() not in first:
            data.remove(entry)
    pack.write(name, _xml(goal))


def _always_run(pack, ai):
    """The goals that place a workshop end once it stands and their second plan, always produce, with them."""
    for tag, source, group, case in (
            ('Pig', r'\w*AnimalEarly', 'Piggery', [('PiggeryCount', 'ge', 1), ('AnimalStock', 'lt', 12)]),
            ('Butcher', r'\w*ButcherPerSource', 'Butchery', [('ButcheryCount', 'ge', 1), ('FancyFoodStock', 'lt', 60)])):
        plan = _only((p for p in pack.goal(pack.one(ai, source)).findall('./PlanList/Plan')
                      if p.get('classname') == 'EAI::CPlanToggleAlwaysProduction' and p.findtext('Group') == group), group)
        pack.add(f'Config/AI/{ai}/Goals/{ai}Chain{tag}Run.xml', _goal(_config(f'{ai}Chain{tag}RunNeed', [case]), [plan]))


def _first_tools(pack, ai):
    """Toolmaker and first smelter right after the first sawmill; both run while iron or ore is there."""
    for tag, good, group, stock, own, most in (('Tool', 'GoodTool', 'ToolmakersShop', 'IronStock', 'ToolStock', 30),
                                               ('Smelter', 'GoodIron', 'IronSmelt', 'IronOreStock', 'IronStock', 15)):
        names = set(pack.names())
        source = next(name for name in (f'Config/AI/{ai}/Goals/{good}.xml', f'Config/AI/{ai}/Goals/Shared{good}.xml',
                                        f'{SHARED}{good}.xml') if name in names)
        plans = pack.goal(source).findall('./PlanList/Plan')
        for end, kind, case in (
                ('', 'CPlanPlaceWorkshop', [('SawmillCount', 'ge', 1), (group + 'Count', 'lt', 1), (stock, 'ge', 1)]),
                ('Run', 'CPlanToggleAlwaysProduction', [(group + 'Count', 'ge', 1), (stock, 'ge', 1), (own, 'lt', most)])):
            plan = next(p for p in plans if p.get('classname') == 'EAI::' + kind
                        and (p.findtext('./PlacementHelper/Group') or p.findtext('Group')) == group)
            pack.add(f'Config/AI/{ai}/Goals/{ai}Opening{tag}{end}.xml',
                     _goal(_config(f'{ai}Opening{tag}{end}Need', [case]), [plan]))


def _barns_on_own_farms(pack, ai):
    """An order for barns starts a farm of its own near the pig farm; GoodGrain stays free as the way out."""
    for name in pack.goals(ai, r'(?!Good)\w*Grain'):
        goal = pack.goal(name)
        found = False
        for helper in goal.iter('PlacementHelper'):
            if helper.findtext('Group') == 'GrainBarn':
                for rule in OWN_BARN_FARM:
                    helper.find('MapConfigs').insert(0, _map_rule(rule))
                found = True
        if found:
            for element in goal.iter('MultiBuild'):
                element.text = '3'
            pack.write(name, _xml(goal))


def _reserves(pack, ai):
    name = f'Config/AI/{ai}/Preferences.xml'
    text = pack.read(name).decode()
    for preference, value in (('FancyFoodPrefStock', FOOD_RESERVE), ('AnimalPrefStock', ANIMAL_RESERVE)):
        text, count = re.subn(rf'(<Name>{preference}</Name><Value>)[\d.]+f', rf'\g<1>{value:.2f}f', text)
        if count != 1:
            raise ValueError(f'fixed_layouts: {name}: {preference}')
    pack.write(name, text.encode())


def _pure_base_buildings(pack, ai):
    for name in pack.goals(ai):
        raw = pack.read(name)
        if b'PlacementHelper' not in raw:
            continue
        goal = ET.fromstring(raw)
        found = False
        for helper in goal.iter('PlacementHelper'):
            rules = PLACEMENT.get(helper.findtext('Group'))
            if not rules:
                continue
            maps = helper.find('MapConfigs')
            if maps is None:
                maps = ET.SubElement(helper, 'MapConfigs')
            maps.extend(_map_rule(rule) for rule in rules)
            found = True
        if found:
            pack.write(name, _xml(goal))


def _wait_for_sites(pack, ai):
    """Every rule for a high need in a goal that places a building gets "and the open demand for planks is low"."""
    low = _set(2, 'SitesOpen', -1, SITE_LIMIT - 1, SITE_LIMIT)
    proxy = _term('PlankRequests', 'SitesOpen')
    for name in pack.goals(ai):
        raw = pack.read(name)
        if (b'PlacementHelper' not in raw or b'<RuleSet' not in raw
                or CHAIN_GOAL.search(name.rsplit('/', 1)[1].removesuffix('.xml'))):
            continue
        goal = ET.fromstring(raw)
        if {helper.findtext('Group') for helper in goal.iter('PlacementHelper')} & NEVER_WAIT:
            continue
        rules = goal.find('./Config/RuleSet')
        found = False
        for rule in rules.iter('Rule'):
            if re.search(r'Low\w*$', rule.findtext('./Consequence/Term/Name').strip()):
                continue
            antecedent = rule.find('Antecedent')
            old = _only(antecedent, name)
            if old.get('class') == 'CFuzzyOperatorAND':
                old.find('TermList').append(ET.fromstring(proxy))
            else:
                antecedent.remove(old)
                both = ET.fromstring(f'<Term class="CFuzzyOperatorAND"><TermList>{proxy}</TermList></Term>')
                both.find('TermList').insert(0, old)
                antecedent.append(both)
            found = True
        if not found:
            continue
        variables = rules.find('VariableSetup')
        present = [v for v in variables.findall('FLV') if v.findtext('Name').strip() == 'PlankRequests']
        if present:
            present[0].find('SetList').append(ET.fromstring(low))
        else:
            variables.insert(0, ET.fromstring(f'<FLV><Name>PlankRequests</Name><SetList>{low}</SetList></FLV>'))
        pack.write(name, _xml(goal))


def apply(shr, changed, files):
    """Return (changed, files) of the pack with the fixed groups; see build_kingfredo.replace_shared_goals."""
    pack = _Pack(shr, changed, files)
    _own_building_goals(pack)
    for ai in AIS:
        for step in (_pig_farms, _butchers, _grain, _water, _food, _always_run, _first_tools, _barns_on_own_farms, _reserves):
            step(pack, ai)
    for ai in AIS:
        _pure_base_buildings(pack, ai)
        _wait_for_sites(pack, ai)
    return pack.changed, pack.files
