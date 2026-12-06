"""How fast do the AIs collect and hold victory points? One table per tournament.

Reads the case directories of run_bot_match.py / run_tournament.py (scores and
telemetry) and reports, per match and summed over all matches:

- the points all players hold together at fixed turns (the AIs' combined
  speed; in an AI-only match every point an AI holds counts),
- the area under that curve per 10,000 turns (points held on average),
- the winner and the turn of the win, or the end of the match,
- per AI: points at fixed turns, final points, wins, and which victory points
  (telemetry `vp` rows) each AI held at the end and how often points changed owner.

Team matches (run_tournament.py --teams: two WePlay AIs against two original
AIs) also get the points of each side at the same turns and the side that won;
an AI counts a win when its team wins.

    python tools/ai-modding/vp_speed.py work/ai-lab/matches-baseline work/ai-lab/matches-baseline-b --json out.json
"""
import argparse
from collections import Counter, defaultdict
import csv
import json
from pathlib import Path
import statistics

CHECKPOINTS = (10000, 20000, 30000, 40000, 60000)
ORIGINAL_AIS = ('Field Marshal Ludowig', 'Princess Zoe', 'King Balderus')


def _int(value):
    try:
        return int(float(value))
    except (TypeError, ValueError):
        return None


def cases(paths):
    for path in map(Path, paths):
        if (path / 'scores.private.csv').is_file():
            yield path
        elif path.is_dir():
            yield from sorted((p for p in path.glob('match-*') if (p / 'scores.private.csv').is_file()),
                              key=lambda p: _int(p.name.split('-')[-1]) or 0)


def read_case(case):
    rows = []
    for fields in csv.reader((case / 'scores.private.csv').read_text(encoding='ascii', errors='replace').splitlines()):
        if fields and fields[0] in ('start', 'progress', 'end') and len(fields) >= 9:
            n = [_int(v) for v in fields[1:]]
            rows.append({'event': fields[0], 'turn': n[0], 'needed': n[2], 'points': n[3:7], 'winner': n[7]})
    players, vps = {}, []  # team -> name ; (turn, vp_id, name, holders)
    telemetry = case / 'telemetry.private.csv'
    if telemetry.is_file():
        for fields in csv.reader(telemetry.read_text(encoding='utf-8', errors='replace').splitlines()):
            if not fields:
                continue
            if fields[0] == 'player' and len(fields) >= 5:
                players[_int(fields[2])] = (_int(fields[3]), fields[4])
            elif fields[0] == 'vp' and len(fields) >= 4:
                holders = [_int(h) for h in (fields[4] if len(fields) > 4 else '').split(';') if h]
                vps.append((_int(fields[1]), fields[2], fields[3], holders))
    return rows, players, vps


def points_at(rows, turn):
    """Points per slot at the last score row not after turn.

    Past the end of a decided match the final points carry on (the game is
    won); past the end of an undecided one there is no value."""
    if not rows:
        return None
    if rows[-1]['turn'] < turn:
        return rows[-1]['points'] if any(r['winner'] for r in rows) else None
    last = None
    for row in rows:
        if row['turn'] <= turn:
            last = row
    return last['points'] if last else None


def area(rows):
    """Average number of points held by all players together over the match."""
    total, previous = 0.0, None
    for row in rows:
        if previous is not None and row['turn'] > previous['turn']:
            total += sum(previous['points']) * (row['turn'] - previous['turn'])
        previous = row
    span = rows[-1]['turn'] - rows[0]['turn'] if len(rows) > 1 else 0
    return total / span if span else 0.0


def analyse(case):
    rows, players, vps = read_case(case)
    rows = [r for r in rows if r['turn'] is not None]
    if not rows:
        return None
    meta = {}
    entry_file = case.parent / 'tournament.private.jsonl'
    name = case.name
    if entry_file.is_file():
        for line in entry_file.read_text(encoding='utf-8').splitlines():
            entry = json.loads(line)
            if f"match-{entry.get('match')}" == name:
                meta = entry
    roster = [players.get(team, (None, f'slot {team}'))[1] for team in range(1, 5)]
    by_id = {pid: pname for team, (pid, pname) in players.items()}
    winner_team = next((r['winner'] for r in rows if r['winner']), 0)
    teams = meta.get('teams')
    debug = case / 'debug.private.log'
    if teams and debug.is_file():
        # Observers before the fix wrote a player for the team the game reported;
        # the debug stream keeps the game's own value (the winning team).
        for line in debug.read_text(encoding='utf-8', errors='replace').splitlines():
            if line.startswith('winning info: ') and (_int(line.split(': ', 1)[1]) or 0) in teams:
                winner_team = _int(line.split(': ', 1)[1])
    if teams:
        # The winner column holds the winning team; each seat's team is in the entry.
        winners = [name for name, team in zip(roster, teams) if team == winner_team]
        ours = [i for i, name in enumerate(roster) if name not in ORIGINAL_AIS]
        sides = {'WePlay': ours, 'original': [i for i in range(4) if i not in ours]}
        winner = ('WePlay' if set(winners) & {roster[i] for i in ours} else 'original') if winners else None
    else:
        winners = [roster[winner_team - 1]] if 1 <= winner_team <= 4 else []
        sides, winner = None, (winners[0] if winners else None)
    end = rows[-1]
    final_vps = {}
    changes = Counter()
    for turn, vp_id, vp_name, holders in vps:
        if vp_id in final_vps and final_vps[vp_id][1] != holders:
            changes[vp_name] += 1
        final_vps[vp_id] = (vp_name, holders, turn)
    held = defaultdict(list)
    for vp_name, holders, turn in final_vps.values():
        for holder in holders:
            held[by_id.get(holder, f'id {holder}')].append(vp_name)
    return {
        'case': str(case), 'map': meta.get('map'), 'needed': end['needed'], 'end_turn': end['turn'],
        'winner': winner, 'winners': winners,
        'win_turn': end['turn'] if winners else None,
        'sides_at': {t: ({side: sum(p[i] for i in seats) for side, seats in sides.items()}
                         if (p := points_at(rows, t)) else None) for t in CHECKPOINTS} if sides else None,
        'stopped': 'stalemate' if meta.get('stalemate') else 'time limit' if meta.get('time_limit') else None,
        'roster': roster, 'final': dict(zip(roster, end['points'])),
        'at': {t: (dict(zip(roster, p)) if (p := points_at(rows, t)) else None) for t in CHECKPOINTS},
        'total_at': {t: (sum(p) if (p := points_at(rows, t)) else None) for t in CHECKPOINTS},
        'area': round(area(rows), 2), 'held_at_end': {k: sorted(v) for k, v in held.items()},
        'owner_changes': dict(changes),
    }


def summary(results):
    per_ai = defaultdict(lambda: {'matches': 0, 'wins': 0, 'final': [], 'at': defaultdict(list), 'held': Counter()})
    for r in results:
        for ai in r['roster']:
            s = per_ai[ai]
            s['matches'] += 1
            s['wins'] += ai in r['winners']
            s['final'].append(r['final'][ai])
            for t, points in r['at'].items():
                if points is not None:
                    s['at'][t].append(points[ai])
            s['held'].update(r['held_at_end'].get(ai, []))
    totals = {t: [r['total_at'][t] for r in results if r['total_at'][t] is not None] for t in CHECKPOINTS}
    team = [r for r in results if r.get('sides_at')]
    sides = {side: {t: round(statistics.mean(v), 2) for t in CHECKPOINTS
                    if (v := [r['sides_at'][t][side] for r in team if r['sides_at'][t]])}
             for side in ('WePlay', 'original')} if team else None
    return {
        'matches': len(results),
        'team_matches': len(team),
        'team_wins': dict(Counter(r['winner'] or 'none' for r in team)) if team else None,
        'mean_side_at': sides,
        'decided': sum(1 for r in results if r['winner']),
        'mean_win_turn': round(statistics.mean(w), 0) if (w := [r['win_turn'] for r in results if r['win_turn']]) else None,
        'mean_area': round(statistics.mean(r['area'] for r in results), 2) if results else None,
        'mean_total_at': {t: (round(statistics.mean(v), 2), len(v)) if v else None for t, v in totals.items()},
        'ai': {ai: {'matches': s['matches'], 'wins': s['wins'], 'mean_final': round(statistics.mean(s['final']), 2),
                    'mean_at': {t: round(statistics.mean(v), 2) for t, v in s['at'].items() if v},
                    'held_at_end': dict(s['held'].most_common())}
               for ai, s in sorted(per_ai.items())},
    }


def markdown(results, total):
    out = ['| Match | Map | Needed | Winner | End turn | Total points at ' + ' / '.join(f'{t // 1000}k' for t in CHECKPOINTS)
           + ' | Mean held |', '| --- | --- | --- | --- | --- | --- | --- |']
    for r in results:
        totals = ' / '.join('-' if r['total_at'][t] is None else str(r['total_at'][t]) for t in CHECKPOINTS)
        out.append(f"| {Path(r['case']).name} | {r['map']} | {r['needed']} | {r['winner'] or r['stopped'] or 'none'} | "
                   f"{r['end_turn']} | {totals} | {r['area']} |")
    out += ['', f"{total['matches']} matches, {total['decided']} decided, mean win turn {total['mean_win_turn']}, "
            f"mean points held {total['mean_area']}.", '']
    if total['team_matches']:
        out += [f"Team matches: {total['team_matches']}, won by {total['team_wins']}.", '',
                '| Side | Mean points at ' + ' / '.join(f'{t // 1000}k' for t in CHECKPOINTS) + ' |',
                '| --- | --- |']
        for side, at in total['mean_side_at'].items():
            out.append(f"| {side} | {' / '.join(str(at.get(t, '-')) for t in CHECKPOINTS)} |")
        out.append('')
    out += [
            '| AI | Matches | Wins | Mean final | Mean at ' + ' / '.join(f'{t // 1000}k' for t in CHECKPOINTS)
            + ' | Points held at the end |', '| --- | --- | --- | --- | --- | --- |']
    for ai, s in total['ai'].items():
        at = ' / '.join(str(s['mean_at'].get(t, '-')) for t in CHECKPOINTS)
        held = ', '.join(f'{k} {v}' for k, v in s['held_at_end'].items())
        out.append(f"| {ai} | {s['matches']} | {s['wins']} | {s['mean_final']} | {at} | {held} |")
    return '\n'.join(out) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('paths', nargs='+', help='Case directories or directories of match-* cases')
    parser.add_argument('--json')
    parser.add_argument('--output')
    args = parser.parse_args()
    results = [r for case in cases(args.paths) if (r := analyse(case))]
    total = summary(results)
    text = markdown(results, total)
    if args.output:
        Path(args.output).write_text(text, encoding='utf-8')
    print(text)
    if args.json:
        Path(args.json).write_text(json.dumps({'matches': results, 'summary': total}, indent=1, default=str),
                                   encoding='utf-8')


if __name__ == '__main__':
    main()
