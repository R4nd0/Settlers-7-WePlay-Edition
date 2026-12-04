"""Inventory the AI XML vocabulary in a local Shr.bba (names and keys only).

Lists every analyzer (functor) with its configuration keys, every plan and
placement helper class with the child elements it is given, the decision and
fuzzy variables the goals use, the policies, and the preference variable names.
The output contains no game data beyond these identifiers and counts.

    python tools/ai-modding/xml_inventory.py work/my-gold-copy/Data/Base/BBA/Shr.bba --json work/ai-inventory.json
"""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/lan'))
from bba import Archive

PREFIX = 'Config/AI/'


def child_keys(element):
    return sorted({child.tag for child in element})


def inventory(archive):
    functors = defaultdict(lambda: {'files': set(), 'config': set()})
    plans = defaultdict(lambda: {'files': set(), 'keys': set()})
    helpers = defaultdict(lambda: {'files': set(), 'keys': set()})
    decision, fuzzy, policies, preferences = Counter(), Counter(), Counter(), Counter()
    configs = Counter()
    strategies = set()
    for name, entry in archive.entries.items():
        if not name.startswith(PREFIX) or not name.endswith('.xml') or entry.values[4] == 256:
            continue
        relative = name[len(PREFIX):]
        strategies.add(relative.split('/')[0])
        root = ET.fromstring(archive.read(name))
        if root.tag == 'FunctorSetup':
            for functor in root.findall('Functor'):
                kind = functor.findtext('Type')
                functors[kind]['files'].add(relative)
                config = functor.find('Config')
                if config is not None:
                    functors[kind]['config'].update(child_keys(config))
        elif root.tag == 'VariableList':
            for variable in root.findall('Variable'):
                preferences[variable.findtext('Name')] += 1
        for plan in root.iter('Plan'):
            kind = plan.get('classname')
            if kind:
                plans[kind]['files'].add(relative)
                plans[kind]['keys'].update(child_keys(plan))
        for helper in root.iter('PlacementHelper'):
            kind = helper.get('classname')
            if kind:
                helpers[kind]['files'].add(relative)
                helpers[kind]['keys'].update(child_keys(helper))
        for config in root.iter('Config'):
            if config.get('type'):
                configs[config.get('type')] += 1
        for value in root.iter('DecisionVariable'):
            decision[value.text] += 1
        for value in root.iter('Policy'):
            policies[value.text] += 1
        for flv in root.iter('FLV'):
            fuzzy[flv.findtext('Name')] += 1

    def table(items, key):
        return {name: {'files': len(data['files']), key: sorted(data[key])}
                for name, data in sorted(items.items())}

    return {
        'strategies': sorted(strategies),
        'functors': table(functors, 'config'),
        'plans': table(plans, 'keys'),
        'placement_helpers': table(helpers, 'keys'),
        'goal_config_types': dict(configs),
        'decision_variables': dict(sorted(decision.items())),
        'fuzzy_variables': dict(sorted(fuzzy.items())),
        'policies': dict(policies),
        'preferences': sorted(preferences),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('shr', type=Path, help='Shr.bba of a local game copy')
    parser.add_argument('--json', type=Path, help='Write the inventory as JSON')
    args = parser.parse_args()
    result = inventory(Archive(args.shr.read_bytes()))
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    for section in ('functors', 'plans', 'placement_helpers'):
        print(f'{section}: {len(result[section])}')
    print(f"decision variables: {len(result['decision_variables'])}, fuzzy variables: "
          f"{len(result['fuzzy_variables'])}, preferences: {len(result['preferences'])}")


if __name__ == '__main__':
    main()
