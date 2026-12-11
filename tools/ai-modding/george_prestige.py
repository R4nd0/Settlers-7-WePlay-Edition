"""George per match: prestige level 5, branch office built / level 1, points, traders (usage: dirs...)."""
import csv, statistics, sys, os
NAME = os.environ.get('SEAT_NAME', 'Lord George II')
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import ai_points

for series in sys.argv[1:]:
    rows_out = []
    for case in sorted(Path(series).glob('match-5??')):
        if not (case / 'telemetry.private.csv').exists():
            continue
        m = ai_points.Match(case)
        if m.last_turn < 50000 or not m.score(54000):
            continue
        seat = next((k for k, v in m.players.items() if v == NAME), None)
        if seat is None:
            continue
        rows = list(csv.reader((case / 'telemetry.private.csv').read_text(errors='replace').splitlines()))
        l5 = next((int(r[1]) for r in rows if r[0] == 'prestige' and r[2] == str(seat) and r[4].isdigit() and int(r[4]) >= 5), None)
        up = [(int(r[1]), int(r[4]), int(r[5])) for r in rows if r[0] == 'upgrades' and r[2] == str(seat) and r[3] == 'BranchOffice']
        built = next((t for t, c, l in up if c > 0), None)
        l1 = next((t for t, c, l in up if l >= 1), None)
        last = m.counters[max(t for t in m.turns if t <= 54000)][seat]
        sc = m.score(54000)[seat]
        rows_out.append((l5, built, l1, sc['total'] if isinstance(sc, dict) else sc,
                         last.get(('u', 'Merchant'), (0, 0))[0], last.get(('u', 'MerchantPrince'), (0, 0))[0],
                         last.get(('u', 'MerchantLord'), (0, 0))[0], last.get(('u', 'Novice'), (0, 0))[0]))
    med = lambda i: statistics.median([r[i] for r in rows_out if r[i] is not None]) if any(r[i] is not None for r in rows_out) else None
    print(series, len(rows_out), 'L5', med(0), 'BO built', med(1), 'BO L1', med(2), 'pts', round(statistics.mean(r[3] for r in rows_out)),
          'merch', round(statistics.mean(r[4] for r in rows_out), 1), 'princes', round(statistics.mean(r[5] for r in rows_out), 1),
          'lords', round(statistics.mean(r[6] for r in rows_out), 1), 'novices', round(statistics.mean(r[7] for r in rows_out), 1))
