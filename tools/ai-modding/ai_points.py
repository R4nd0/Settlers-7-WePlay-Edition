"""AI points score: how much do the mod AIs achieve in a fixed 60-minute scenario?

Instead of victory points or wins, every AI earns points for what it does
(table: ai_points.json, from the owner's AI_Points_Training.xlsx):

- goods produced (every good, intermediate goods included),
- units trained (soldiers, clerics, merchants, generals, workers, carriers),
- enemy soldiers killed (the victims' soldier losses, valued by unit type),
- clerics and merchants used up in research and trade.

Read the telemetry of the case directories of run_bot_match.py /
run_tournament.py (rows gtotal / utotal, cumulative game statistics). The
scenario ends at 36,000 turns = 60 game minutes (100 ms per turn at speed x1,
5 ms at x20); run the lab with --max-turns 36000. The report shows each
AI's total at 10 / 20 / 30 / 40 / 60 minutes and, at 60 minutes, the single
values behind it (category sums, goods, units) so a weakness is visible.

Kills: the game counts losses per victim, not per killer. A lost soldier is
credited to the opposing AIs in equal shares (the other team in a team match,
all other AIs in a free-for-all). Team totals are exact; the split between the
two AIs of a team is an estimate.

    python tools/ai-modding/ai_points.py work/ai-lab/matches-r27 [--turns 36000] [--json out.json]
"""
import argparse
import csv
from collections import defaultdict
import json
from pathlib import Path
import statistics

HERE = Path(__file__).resolve().parent
TABLE = json.loads((HERE / 'ai_points.json').read_text(encoding='utf-8'))
MINUTE = 600  # turns per game minute (100 ms)
CHECK_MINUTES = (10, 20, 30, 40, 60)
CATEGORIES = ('goods', 'military_training', 'civil_training', 'general_training', 'worker_training',
              'kills', 'research_trade_use')
SOLDIERS = TABLE['military']
CIVIL = TABLE['civil']
GENERALS = TABLE['generals_trained']
WORKERS = TABLE['workers_trained']
# Telemetry names the group of all generals Settler_General; the nine named generals are counted one by one.
GOODS = TABLE['goods_produced']


def _int(value):
    try:
        return int(float(value))
    except (TypeError, ValueError):
        return None


def cases(paths):
    for path in map(Path, paths):
        if (path / 'telemetry.private.csv').is_file():
            yield path
        elif path.is_dir():
            yield from sorted((p for p in path.glob('match-*') if (p / 'telemetry.private.csv').is_file()),
                              key=lambda p: _int(p.name.split('-')[-1]) or 0)


class Match:
    """Cumulative counters per sample turn: counters[turn][team][('g'|'u', name)] = (made, lost)."""

    def __init__(self, case):
        self.case = case
        self.players, self.team_of = {}, {}  # seat -> name ; seat -> team affiliation
        self.counters = defaultdict(lambda: defaultdict(dict))
        self.errors = []
        text = (case / 'telemetry.private.csv').read_text(encoding='utf-8', errors='replace').splitlines()
        for fields in csv.reader(text):
            if len(fields) < 2 or (turn := _int(fields[1])) is None:
                continue
            kind = fields[0]
            if kind == 'player' and len(fields) >= 6:
                seat = _int(fields[2])
                self.players[seat] = fields[4]
                self.team_of[seat] = _int(fields[5])
            elif kind in ('gtotal', 'utotal') and len(fields) >= 6:
                self.counters[turn][_int(fields[2])][(kind[0], fields[3])] = (_int(fields[4]), _int(fields[5]))
            elif kind == 'error':
                self.errors.append(fields[1:])
        self.turns = sorted(self.counters)
        self.last_turn = self.turns[-1] if self.turns else 0

    def at(self, turn):
        """Counters of the last sample not after turn (None if the match ended before it)."""
        use = [t for t in self.turns if t <= turn]
        if not use:
            return None
        if use[-1] < turn and self.last_turn < turn and turn - use[-1] > 2 * 500:
            return None  # the match ended well before this checkpoint
        return self.counters[use[-1]]

    def enemies(self, seat):
        return [other for other in self.players if self.team_of.get(other) != self.team_of.get(seat)]

    def score(self, turn):
        """Per seat: {'total', categories..., 'goods': {name: points}, 'units': {name: points}} or None."""
        data = self.at(turn)
        if data is None:
            return None
        result = {}
        for seat in self.players:
            own = data.get(seat, {})
            out = {category: 0.0 for category in CATEGORIES}
            out['goods_detail'], out['unit_detail'] = {}, {}
            for (kind, name), (made, lost) in own.items():
                if kind == 'g' and name in GOODS:
                    points = made * GOODS[name]
                    out['goods'] += points
                    out['goods_detail'][name] = points
                elif kind == 'u':
                    if name in SOLDIERS:
                        points = made * SOLDIERS[name]['train']
                        out['military_training'] += points
                    elif name in CIVIL:
                        points = made * CIVIL[name]['train']
                        out['civil_training'] += points
                        use = lost * CIVIL[name]['use']
                        out['research_trade_use'] += use
                        out['unit_detail'][name + ' use'] = use
                    elif name in GENERALS:
                        points = made * GENERALS[name]
                        out['general_training'] += points
                    elif name in WORKERS:
                        points = made * WORKERS[name]
                        out['worker_training'] += points
                    else:
                        continue
                    out['unit_detail'][name] = points
            result[seat] = out
        # Kills: a soldier lost by a player is credited in equal shares to the opposing players.
        for victim in self.players:
            for (kind, name), (made, lost) in data.get(victim, {}).items():
                if kind == 'u' and name in SOLDIERS and lost:
                    killers = self.enemies(victim)
                    for killer in killers:
                        share = lost * SOLDIERS[name]['kill'] / len(killers)
                        result[killer]['kills'] += share
                        key = name + ' kills'
                        result[killer]['unit_detail'][key] = result[killer]['unit_detail'].get(key, 0) + share
        for out in result.values():
            out['total'] = sum(out[category] for category in CATEGORIES)
        return result


def analyse(paths, turns):
    matches = []
    for case in cases(paths):
        match = Match(case)
        if match.turns:
            matches.append(match)
    checks = [minute * MINUTE for minute in CHECK_MINUTES if minute * MINUTE <= turns]
    if turns not in checks:
        checks.append(turns)
    per_ai = defaultdict(lambda: {'matches': 0, 'at': defaultdict(list), 'final': []})
    per_side = defaultdict(lambda: defaultdict(list))
    for match in matches:
        for turn in checks:
            scored = match.score(turn)
            if scored is None:
                continue
            for seat, out in scored.items():
                entry = per_ai[match.players[seat]]
                entry['at'][turn].append(out['total'])
                if turn == turns:
                    entry['matches'] += 1
                    entry['final'].append(out)
            if len({match.team_of[seat] for seat in scored}) < len(scored):
                sides = defaultdict(float)
                for seat, out in scored.items():
                    sides[match.team_of[seat]] += out['total']
                for team, total in sides.items():
                    members = ' + '.join(sorted(match.players[s] for s in scored if match.team_of[s] == team))
                    per_side[members][turn].append(total)
    return matches, checks, per_ai, per_side


def mean(values):
    return statistics.fmean(values) if values else float('nan')


def report(paths, turns):
    matches, checks, per_ai, per_side = analyse(paths, turns)
    lines = [f'# AI points after {turns} turns ({turns // MINUTE} game minutes), {len(matches)} matches', '']
    short = [m for m in matches if m.last_turn < turns - 1000]
    if short:
        lines += [f'Matches shorter than the scenario (count only up to their end): '
                  f'{", ".join(m.case.name for m in short)}', '']
    head = ' | '.join(f'{turn // MINUTE} min' for turn in checks)
    lines += ['## Mean points per AI over time', '', f'| AI | matches | {head} |',
              '| --- | --- | ' + ' | '.join('---' for _ in checks) + ' |']
    for name, entry in sorted(per_ai.items(), key=lambda kv: -mean(kv[1]['at'].get(turns, []))):
        cells = ' | '.join(f'{mean(entry["at"].get(turn, [])):.0f}' for turn in checks)
        lines.append(f'| {name} | {entry["matches"]} | {cells} |')
    lines += ['', '## Single values at the end (mean per match)', '',
              '| AI | ' + ' | '.join(CATEGORIES) + ' | total |', '| --- | ' + ' | '.join('---' for _ in range(len(CATEGORIES) + 1)) + ' |']
    for name, entry in sorted(per_ai.items(), key=lambda kv: -mean(kv[1]['at'].get(turns, []))):
        finals = entry['final']
        if not finals:
            continue
        cells = ' | '.join(f'{mean([f[c] for f in finals]):.0f}' for c in CATEGORIES)
        lines.append(f'| {name} | {cells} | {mean([f["total"] for f in finals]):.0f} |')
    for name, entry in sorted(per_ai.items()):
        finals = entry['final']
        if not finals:
            continue
        goods, units = defaultdict(list), defaultdict(list)
        for f in finals:
            for key in set(goods) | set(f['goods_detail']):
                goods[key].append(f['goods_detail'].get(key, 0))
            for key in set(units) | set(f['unit_detail']):
                units[key].append(f['unit_detail'].get(key, 0))
        top_goods = sorted(goods.items(), key=lambda kv: -mean(kv[1]))[:8]
        top_units = sorted(units.items(), key=lambda kv: -mean(kv[1]))[:8]
        lines += ['', f'### {name}', '',
                  'Goods: ' + ', '.join(f'{k} {mean(v):.0f}' for k, v in top_goods),
                  '', 'Units: ' + ', '.join(f'{k} {mean(v):.0f}' for k, v in top_units)]
    if per_side:
        lines += ['', '## Team sides (sum of both AIs)', '', f'| Side | {head} |',
                  '| --- | ' + ' | '.join('---' for _ in checks) + ' |']
        for side, values in sorted(per_side.items()):
            lines.append(f'| {side} | ' + ' | '.join(f'{mean(values.get(t, [])):.0f}' for t in checks) + ' |')
    errors = sorted({' '.join(e) for m in matches for e in m.errors})
    if errors:
        lines += ['', '## Telemetry errors', ''] + [f'- {e}' for e in errors]
    return '\n'.join(lines) + '\n', per_ai


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('paths', nargs='+')
    parser.add_argument('--turns', type=int, default=TABLE['scenario']['turns'])
    parser.add_argument('--json', help='Write the per-AI final values here')
    args = parser.parse_args()
    text, per_ai = report(args.paths, args.turns)
    print(text)
    if args.json:
        Path(args.json).write_text(json.dumps(
            {name: {'matches': e['matches'], 'final': [{k: v for k, v in f.items()} for f in e['final']]}
             for name, e in per_ai.items()}, indent=1), encoding='utf-8')


if __name__ == '__main__':
    main()
