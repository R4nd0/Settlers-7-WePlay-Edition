"""Compare the first turn of upgrade level >= 1 and points per AI across lab series (usage: dirs...)."""
import csv, statistics, sys
from collections import defaultdict
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import ai_points

for series in sys.argv[1:]:
    first, pts = defaultdict(list), defaultdict(list)
    for case in sorted(Path(series).glob('match-5??')):
        if not (case / 'telemetry.private.csv').exists():
            continue
        m = ai_points.Match(case)
        if m.last_turn < 50000:
            continue
        seat_name = m.players
        seen = {}
        for f in csv.reader((case / 'telemetry.private.csv').read_text(errors='replace').splitlines()):
            if f[0] == 'upgrades' and len(f) >= 8:
                team, grp, lvl = int(f[2]), f[3], int(f[5])
                if lvl >= 1 and (team, grp) not in seen:
                    seen[(team, grp)] = int(f[1])
        for (team, grp), t in seen.items():
            first[(seat_name.get(team), grp)].append(t)
        for seat, name in seat_name.items():
            pts[name].append(m.score(54000)[seat]['total'] if isinstance(m.score(54000), dict) and seat in m.score(54000) else 0)
    print(series)
    for k in sorted(first, key=str):
        v = first[k]
        print(' ', k, len(v), int(statistics.median(v)))
