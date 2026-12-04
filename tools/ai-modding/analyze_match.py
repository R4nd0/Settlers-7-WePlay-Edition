"""Evaluate four-bot Kingfredo matches from their score and telemetry files.

Give one or more case directories written by run_bot_match.py (or the CSV
files themselves). The report lists, per AI: victory points, completed
research in order, trade posts and expeditions, production rates and stock,
military strength and territory with captured and lost sectors. With several cases it ends with a milestone comparison.
"""
import argparse
import csv
from collections import defaultdict
import json
from pathlib import Path
import sys

SCORE_FILE = 'scores.private.csv'
TELEMETRY_FILE = 'telemetry.private.csv'
DEFAULT_GOODS = ('Beer', 'Bread', 'Fish', 'Sausage', 'Plank', 'Stone', 'Tool', 'Coin')
DONE = 'Assigned'          # Technology slot owned by the player after research.
IN_RESEARCH = 'Researched'  # Status the game uses while a player researches a slot.
NO_OWNER = 0


def _int(value):
    try:
        return int(float(value))
    except (TypeError, ValueError):
        return None


def read_scores(path):
    """Return the score rows (start/progress/end) as dictionaries."""
    rows = []
    if not path or not path.is_file():
        return rows
    for fields in csv.reader(path.read_text(encoding='ascii', errors='replace').splitlines()):
        if not fields or fields[0] not in ('start', 'progress', 'end') or len(fields) < 9:
            continue
        numbers = [_int(value) for value in fields[1:]]
        rows.append({'event': fields[0], 'turn': numbers[0], 'turn_ms': numbers[1],
                     'needed': numbers[2], 'points': numbers[3:7], 'winner_team': numbers[7]})
    return rows


class Telemetry:
    def __init__(self):
        self.players = {}                  # team -> {'id', 'name'}
        self.goods = defaultdict(list)     # (team, good) -> [(turn, stock, produced, last, lost, rounds)]
        self.tech = []                     # (turn, slot, name, status, player_id)
        self.trade = []                    # (turn, slot, name, owner_id)
        self.expeditions = []              # (turn, team, slot)
        self.military = defaultdict(list)  # team -> [(turn, weighted, units, generals, strongholds, camps)]
        self.units = defaultdict(list)     # (team, group) -> [(turn, current, trained)]
        self.territory = defaultdict(list) # team -> [(turn, sectors)]
        self.sectors = []                  # (turn, sector, owner_id, previous_owner_id)
        self.defence = defaultdict(list)   # team -> [(turn, fortifications, fortified_camps, nearest_enemy)]
        self.workshops = defaultdict(list) # (team, group) -> [(turn, count)]
        self.victory_points = {}          # vp id -> (turn, name, [player ids]) latest
        self.civil = defaultdict(list)     # team -> [(turn, churches, branch_offices, novices, brothers,
                                           #           fathers, merchants, merchant_princes, merchant_lords)]
        self.errors = []
        self.last_turn = 0

    @classmethod
    def read(cls, path):
        data = cls()
        if not path or not path.is_file():
            return data
        for fields in csv.reader(path.read_text(encoding='utf-8', errors='replace').splitlines()):
            if len(fields) < 2:
                continue
            kind, turn = fields[0], _int(fields[1])
            if turn is None:
                continue
            data.last_turn = max(data.last_turn, turn)
            if kind == 'player' and len(fields) >= 5:
                data.players[_int(fields[2])] = {'id': _int(fields[3]), 'name': fields[4]}
            elif kind == 'goods' and len(fields) >= 9:
                values = [_int(value) for value in fields[4:9]]
                data.goods[(_int(fields[2]), fields[3])].append((turn, *values))
            elif kind == 'tech' and len(fields) >= 6:
                data.tech.append((turn, fields[2], fields[3], fields[4], _int(fields[5])))
            elif kind == 'trade' and len(fields) >= 5:
                data.trade.append((turn, fields[2], fields[3], _int(fields[4])))
            elif kind == 'expedition' and len(fields) >= 4:
                data.expeditions.append((turn, _int(fields[2]), _int(fields[3])))
            elif kind == 'military' and len(fields) >= 8:
                data.military[_int(fields[2])].append((turn, *(_int(value) for value in fields[3:8])))
            elif kind == 'units' and len(fields) >= 6:
                data.units[(_int(fields[2]), fields[3])].append((turn, _int(fields[4]), _int(fields[5])))
            elif kind == 'territory' and len(fields) >= 4:
                data.territory[_int(fields[2])].append((turn, _int(fields[3])))
            elif kind == 'sector' and len(fields) >= 5:
                data.sectors.append((turn, fields[2], _int(fields[3]), _int(fields[4])))
            elif kind == 'defence' and len(fields) >= 6:
                data.defence[_int(fields[2])].append((turn, *(_int(value) for value in fields[3:6])))
            elif kind == 'vp' and len(fields) >= 5:
                holders = [_int(value) for value in fields[4].split(';') if value.strip()]
                data.victory_points[fields[2]] = (turn, fields[3], holders)
            elif kind == 'workshops' and len(fields) >= 5:
                data.workshops[(_int(fields[2]), fields[3])].append((turn, _int(fields[4])))
            elif kind == 'civil' and len(fields) >= 11:
                data.civil[_int(fields[2])].append((turn, *(_int(value) for value in fields[3:11])))
            elif kind == 'error':
                data.errors.append(fields[1:])
        return data

    def team_of(self, player_id):
        for team, player in self.players.items():
            if player['id'] == player_id:
                return team
        return None

    def name(self, team):
        return self.players.get(team, {}).get('name') or f'Team {team}'


def research(data):
    """Per team: completed technologies in order with start and finish turns."""
    started = {}
    done = defaultdict(list)
    for turn, slot, name, status, player in sorted(data.tech, key=lambda row: row[0]):
        team = data.team_of(player)
        if status == IN_RESEARCH and team is not None:
            started[(team, slot)] = turn
        elif status == DONE and team is not None:
            done[team].append({'technology': name, 'slot': slot, 'turn': turn,
                               'started': started.get((team, slot))})
    return done


def trade(data):
    """Per team: trade posts gained and lost in order, and expedition starts."""
    owner = {}
    events = defaultdict(list)
    for turn, slot, name, new in sorted(data.trade, key=lambda row: row[0]):
        old = owner.get(slot, NO_OWNER)
        owner[slot] = new
        if old == new:
            continue
        if old not in (NO_OWNER, None) and data.team_of(old) is not None:
            events[data.team_of(old)].append({'turn': turn, 'post': name, 'change': 'lost'})
        if new not in (NO_OWNER, None) and data.team_of(new) is not None:
            events[data.team_of(new)].append({'turn': turn, 'post': name, 'change': 'gained'})
    expeditions = defaultdict(int)
    for _, team, slot in data.expeditions:
        if slot is not None and slot >= 0:
            expeditions[team] += 1
    held = defaultdict(int)
    for slot, player in owner.items():
        team = data.team_of(player)
        if team is not None:
            held[team] += 1
    return events, expeditions, held


def _at(samples, checkpoint, index=1):
    before = [sample for sample in samples if sample[0] <= checkpoint]
    return before[-1][index] if before else None


def military(data, checkpoints):
    """Per team: weighted soldier strength over time and units by type."""
    result = {}
    for team, samples in data.military.items():
        samples = sorted(samples)
        peak = max(samples, key=lambda sample: sample[1] or 0)
        final = samples[-1]
        units = {}
        for (unit_team, group), rows in data.units.items():
            if unit_team == team and rows:
                rows = sorted(rows)
                current, trained = rows[-1][1] or 0, rows[-1][2] or 0
                units[group] = {'current': current, 'peak': max(row[1] or 0 for row in rows),
                                'trained': trained, 'gone': max(trained - current, 0)}
        result[team] = {
            'peak_strength': peak[1], 'peak_turn': peak[0], 'final_strength': final[1],
            'final_units': final[2], 'final_generals': final[3],
            'final_strongholds': final[4], 'final_camps': final[5],
            'strength': {turn: _at(samples, turn) for turn in checkpoints},
            'units': units,
        }
    return result


THREAT_STEPS = 2  # Kingfredo's intended threshold: enemy territory within two sectors.


def defence(data):
    """Per team: when fortifications first appeared and how close the enemy was then."""
    result = {}
    for team, samples in data.defence.items():
        samples = sorted(samples)
        # The castle counts as a fortified camp from the start; only an increase is a new wall.
        start = (samples[0][1] or 0) + (samples[0][2] or 0)
        first = next((sample for sample in samples if (sample[1] or 0) + (sample[2] or 0) > start), None)
        threatened = next((sample[0] for sample in samples if (sample[3] or 4) <= THREAT_STEPS), None)
        result[team] = {
            'first_fortification_turn': first[0] if first else None,
            'enemy_steps_at_first_fortification': first[3] if first else None,
            'early': bool(first and (first[3] or 4) > THREAT_STEPS),
            'first_threat_turn': threatened,
            'final_fortifications': samples[-1][1],
            'final_fortified_camps': samples[-1][2],
        }
    return result


CIVIL_FIELDS = ('churches', 'branch_offices', 'novices', 'brothers', 'fathers',
                'merchants', 'merchant_princes', 'merchant_lords')


def civil(data, checkpoints):
    """Per team: when the first church and branch office stood, and clerics and merchants over time."""
    result = {}
    for team, samples in data.civil.items():
        samples = sorted(samples)
        info = {}
        for index, field in enumerate(CIVIL_FIELDS, start=1):
            info[f'first_{field}_turn'] = next((sample[0] for sample in samples if (sample[index] or 0) > 0), None)
            info[f'peak_{field}'] = max((sample[index] or 0 for sample in samples), default=0)
        info['clerics'] = {turn: _at(samples, turn, 3) for turn in checkpoints}
        info['merchants'] = {turn: _at(samples, turn, 6) for turn in checkpoints}
        result[team] = info
    return result


def territory(data, checkpoints):
    """Per team: sector count over time and sectors gained or lost, with the other party."""
    events = defaultdict(list)
    for turn, sector, owner, previous in sorted(data.sectors, key=lambda row: row[0]):
        if previous is None or previous < 0 or owner == previous:
            continue  # The first observation of a sector is its starting owner.
        new_team, old_team = data.team_of(owner), data.team_of(previous)
        if new_team is not None:
            events[new_team].append({'turn': turn, 'sector': sector, 'change': 'gained',
                                     'from': data.name(old_team) if old_team else 'neutral'})
        if old_team is not None:
            events[old_team].append({'turn': turn, 'sector': sector, 'change': 'lost',
                                     'to': data.name(new_team) if new_team else 'neutral'})
    result = {}
    for team in set(data.territory) | set(events):
        samples = sorted(data.territory.get(team, []))
        peak = max(samples, key=lambda sample: sample[1] or 0) if samples else (None, None)
        result[team] = {
            'final_sectors': samples[-1][1] if samples else None,
            'peak_sectors': peak[1], 'peak_turn': peak[0],
            'sectors': {turn: _at(samples, turn) for turn in checkpoints},
            'events': events.get(team, []),
        }
    return result


def produced_total(samples):
    """Units produced over the series and the turn span it covers.

    The game keeps production per statistics round. A round is complete when
    the number of stored rounds grows or the running round value drops; the
    completed total is then the previous-round value. If the running value
    never drops and the round count never changes, it is treated as a
    running total.
    """
    if not samples:
        return 0, 0
    samples = sorted(samples)
    total = 0
    boundaries = 0
    for before, after in zip(samples, samples[1:]):
        _, _, produced, _, _, rounds = before
        _, _, new_produced, last, _, new_rounds = after
        if (new_rounds or 0) > (rounds or 0) or (new_produced or 0) < (produced or 0):
            total += last or 0
            boundaries += 1
    span = samples[-1][0] - samples[0][0]
    if boundaries == 0:
        return (samples[-1][2] or 0) - (samples[0][2] or 0), span
    return total + (samples[-1][2] or 0), span


def economy(data, goods, checkpoints):
    result = defaultdict(dict)
    for (team, good), samples in data.goods.items():
        if goods and good not in goods:
            continue
        total, span = produced_total(samples)
        stock = {}
        ordered = sorted(samples)
        for checkpoint in checkpoints:
            before = [sample for sample in ordered if sample[0] <= checkpoint]
            stock[checkpoint] = before[-1][1] if before else None
        result[team][good] = {
            'produced': total,
            'per_1000_turns': round(1000 * total / span, 1) if span else None,
            # The game's loss counter sometimes reports wrapped 32-bit values; skip those.
            'lost': sum(sample[4] for sample in ordered if sample[4] and 0 < sample[4] < 2 ** 31),
            'stock': stock,
            'final_stock': ordered[-1][1],
        }
    return result


def load_case(path):
    path = Path(path)
    if path.is_dir():
        scores, telemetry = path / SCORE_FILE, path / TELEMETRY_FILE
    elif path.name.endswith('telemetry.private.csv') or 'telemetry' in path.name:
        scores, telemetry = path.with_name(SCORE_FILE), path
    else:
        scores, telemetry = path, path.with_name(TELEMETRY_FILE)
    return path.name if path.is_dir() else path.parent.name, read_scores(scores), Telemetry.read(telemetry)


def summarize(name, scores, data, goods, step):
    end = scores[-1] if scores else None
    last_turn = max(data.last_turn, end['turn'] if end else 0)
    checkpoints = list(range(step, last_turn + 1, step)) if step else []
    teams = sorted(set(data.players) | ({1, 2, 3, 4} if scores else set()))
    done = research(data)
    trade_events, expeditions, held = trade(data)
    rates = economy(data, goods, checkpoints)
    army = military(data, checkpoints)
    land = territory(data, checkpoints)
    walls = defence(data)
    clergy = civil(data, checkpoints)
    summary = {'case': name, 'last_turn': last_turn, 'teams': {}, 'errors': data.errors}
    finished = [row for row in scores if row['event'] == 'end']
    summary['winner_team'] = finished[-1]['winner_team'] if finished else None
    summary['points_needed'] = scores[-1]['needed'] if scores else None
    for team in teams:
        points = end['points'][team - 1] if end and team <= len(end['points']) else None
        first_point = next((row['turn'] for row in scores if (row['points'][team - 1] or 0) > 0), None)
        techs = done.get(team, [])
        gained = [event for event in trade_events.get(team, []) if event['change'] == 'gained']
        summary['teams'][team] = {
            'name': data.name(team),
            'final_points': points,
            'first_point_turn': first_point,
            'research': techs,
            'third_research_turn': techs[2]['turn'] if len(techs) >= 3 else None,
            'trade_events': trade_events.get(team, []),
            'trade_posts_held': held.get(team, 0),
            'fifth_trade_post_turn': gained[4]['turn'] if len(gained) >= 5 else None,
            'expeditions': expeditions.get(team, 0),
            'economy': rates.get(team, {}),
            'military': army.get(team),
            'territory': land.get(team),
            'defence': walls.get(team),
            'civil': clergy.get(team),
            'victory_points': sorted(f'{name} (since {turn})' for turn, name, holders in data.victory_points.values()
                                     if data.players.get(team, {}).get('id') in holders),
            'workshops': {group: {sample[0]: sample[1] for sample in sorted(samples)}
                          for (owner, group), samples in data.workshops.items() if owner == team},
        }
    summary['checkpoints'] = checkpoints
    summary['has_vp'] = bool(data.victory_points)
    return summary


def _cell(value):
    return '-' if value is None else str(value)


def markdown(summary):
    lines = [f"## {summary['case']}", '']
    winner = summary['winner_team']
    teams = summary['teams']
    lines.append(f"Last turn {summary['last_turn']}. Points needed: {_cell(summary['points_needed'])}. "
                 f"Winner: {teams[winner]['name'] if winner in teams else 'no result recorded'}.")
    lines += ['', '| AI | Points | First point | Research done | 3rd research | Trade posts | '
              '5th trade post | Expeditions | Peak army | Final army | Sectors (peak) |',
              '| --- ' * 11 + '|']
    for team, info in teams.items():
        army, land = info['military'] or {}, info['territory'] or {}
        lines.append(f"| {info['name']} | {_cell(info['final_points'])} | {_cell(info['first_point_turn'])} | "
                     f"{len(info['research'])} | {_cell(info['third_research_turn'])} | "
                     f"{info['trade_posts_held']} | {_cell(info['fifth_trade_post_turn'])} | "
                     f"{info['expeditions']} | {_cell(army.get('peak_strength'))} | "
                     f"{_cell(army.get('final_strength'))} | {_cell(land.get('final_sectors'))} "
                     f"({_cell(land.get('peak_sectors'))}) |")
    for team, info in teams.items():
        lines += ['', f"### {info['name']}", '']
        if info['research']:
            order = ', '.join(f"{tech['technology']} ({tech['turn']}"
                              + (f", started {tech['started']})" if tech['started'] is not None else ')')
                              for tech in info['research'])
            lines.append(f'Research order: {order}.')
        else:
            lines.append('Research order: none recorded.')
        gained = [f"{event['post']} ({event['turn']}{', lost' if event['change'] == 'lost' else ''})"
                  for event in info['trade_events']]
        lines.append('Trade posts: ' + (', '.join(gained) if gained else 'none recorded') + '.')
        checkpoints = summary['checkpoints']
        army = info['military']
        if army:
            units = ', '.join(f"{group} {values['current']} (peak {values['peak']}, trained {values['trained']}, "
                              f"gone {values['gone']})" for group, values in sorted(army['units'].items()))
            lines.append(f"Military: weighted strength peak {_cell(army['peak_strength'])} at turn "
                         f"{_cell(army['peak_turn'])}, final {_cell(army['final_strength'])}; "
                         f"{_cell(army['final_units'])} units, {_cell(army['final_generals'])} generals, "
                         f"{_cell(army['final_strongholds'])} strongholds, {_cell(army['final_camps'])} camps."
                         + (f' Units: {units}.' if units else ''))
            if checkpoints:
                lines.append('Strength over time: ' + ', '.join(
                    f"{turn}: {_cell(army['strength'].get(turn))}" for turn in checkpoints) + '.')
        walls = info.get('defence')
        if walls:
            timing = ('before any threat' if walls['early'] else 'under threat') if walls[
                'first_fortification_turn'] is not None else 'never'
            lines.append(f"Defence: first fortification at turn {_cell(walls['first_fortification_turn'])} "
                         f"({timing}, enemy {_cell(walls['enemy_steps_at_first_fortification'])} sectors away); "
                         f"first enemy within {THREAT_STEPS} sectors at turn {_cell(walls['first_threat_turn'])}; "
                         f"{_cell(walls['final_fortifications'])} fortifications and "
                         f"{_cell(walls['final_fortified_camps'])} fortified camps at the end.")
        clergy = info.get('civil')
        if clergy:
            lines.append(f"Church first at turn {_cell(clergy['first_churches_turn'])}, branch office first at turn "
                         f"{_cell(clergy['first_branch_offices_turn'])}; first novice at turn "
                         f"{_cell(clergy['first_novices_turn'])} (peak {clergy['peak_novices']}), first merchant at "
                         f"turn {_cell(clergy['first_merchants_turn'])} (peak {clergy['peak_merchants']}).")
            if checkpoints:
                lines.append('Novices and merchants over time: ' + ', '.join(
                    f"{turn}: {_cell(clergy['clerics'].get(turn))}/{_cell(clergy['merchants'].get(turn))}"
                    for turn in checkpoints) + '.')
        if info.get('victory_points') is not None and summary.get('has_vp'):
            lines.append('Victory points held at the end: ' + (', '.join(info['victory_points']) or 'none') + '.')
        if info.get('workshops'):
            lines.append('Workshops over time: ' + '; '.join(
                f"{group} " + ', '.join(f"{turn}: {count}" for turn, count in samples.items())
                for group, samples in sorted(info['workshops'].items())) + '.')
        land = info['territory']
        if land:
            lines.append(f"Territory: {_cell(land['final_sectors'])} sectors at the end, peak "
                         f"{_cell(land['peak_sectors'])} at turn {_cell(land['peak_turn'])}.")
            if checkpoints:
                lines.append('Sectors over time: ' + ', '.join(
                    f"{turn}: {_cell(land['sectors'].get(turn))}" for turn in checkpoints) + '.')
            changes = [f"{event['turn']} {event['change']} sector {event['sector']} "
                       + (f"from {event['from']}" if event['change'] == 'gained' else f"to {event['to']}")
                       for event in land['events']]
            lines.append('Sector changes: ' + ('; '.join(changes) if changes else 'none recorded') + '.')
        if info['economy']:
            header = '| Good | Produced | Per 1000 turns | Lost | ' + ' | '.join(
                f'Stock @{turn}' for turn in checkpoints) + ' | Final stock |'
            lines += ['', header, '| --- ' * (5 + len(checkpoints)) + '|']
            for good, values in sorted(info['economy'].items()):
                stock = ' | '.join(_cell(values['stock'].get(turn)) for turn in checkpoints)
                lines.append(f"| {good} | {values['produced']} | {_cell(values['per_1000_turns'])} | "
                             f"{values['lost']} | " + (stock + ' | ' if checkpoints else '')
                             + f"{values['final_stock']} |")
    if summary['errors']:
        lines += ['', 'Telemetry errors: ' + '; '.join(' '.join(error) for error in summary['errors'])]
    return '\n'.join(lines)


def comparison(summaries, focus):
    lines = ['## Comparison', '', f'Milestones of {focus} in each case.', '',
             '| Case | Winner | Points | First point | 3rd research | 5th trade post | Research done | '
             'Peak army | Peak sectors | Sectors gained/lost |',
             '| --- ' * 10 + '|']
    for summary in summaries:
        team = next((team for team, info in summary['teams'].items() if info['name'] == focus), None)
        info = summary['teams'].get(team, {})
        winner = summary['teams'].get(summary['winner_team'], {}).get('name')
        army, land = info.get('military') or {}, info.get('territory') or {}
        gained = sum(event['change'] == 'gained' for event in land.get('events', []))
        lost = sum(event['change'] == 'lost' for event in land.get('events', []))
        lines.append(f"| {summary['case']} | {_cell(winner)} | {_cell(info.get('final_points'))} | "
                     f"{_cell(info.get('first_point_turn'))} | {_cell(info.get('third_research_turn'))} | "
                     f"{_cell(info.get('fifth_trade_post_turn'))} | {len(info.get('research', []))} | "
                     f"{_cell(army.get('peak_strength'))} | {_cell(land.get('peak_sectors'))} | "
                     f"{gained}/{lost} |")
    return '\n'.join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('cases', nargs='+', type=Path, help='Case directories or their CSV files')
    parser.add_argument('--goods', default=','.join(DEFAULT_GOODS),
                        help="Comma-separated goods for the economy tables, or 'all'")
    parser.add_argument('--checkpoint', type=int, default=10000, help='Stock checkpoint interval in turns')
    parser.add_argument('--focus', default='Kingfredo', help='AI name for the comparison table')
    parser.add_argument('--json', type=Path, help='Also write the full summary as JSON')
    parser.add_argument('--output', type=Path, help='Write the Markdown report here instead of stdout')
    args = parser.parse_args(argv)
    goods = None if args.goods == 'all' else set(filter(None, args.goods.split(',')))
    summaries = [summarize(*load_case(path), goods, args.checkpoint) for path in args.cases]
    parts = ['# Four-bot match analysis', ''] + [markdown(summary) + '\n' for summary in summaries]
    if len(summaries) > 1:
        parts.append(comparison(summaries, args.focus))
    report = '\n'.join(parts).rstrip() + '\n'
    if args.output:
        args.output.write_text(report, encoding='utf-8')
    else:
        sys.stdout.write(report)
    if args.json:
        args.json.write_text(json.dumps(summaries, indent=2, default=str) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
