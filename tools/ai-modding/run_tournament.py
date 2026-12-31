"""Run the WePlay AI tournament in the Gold bot lab, several matches side by side.

Each game copy under work/ runs one match at a time; with two copies two
matches run in parallel. Before every match the archive pair is rebuilt from
the current strategy sources (Kingfredo and the WePlay AIs), so every match
uses the latest revision of each AI. Seats and maps rotate:

- the five WePlay AIs play four at a time, one sits out, seats rotate;
- the map changes with every match (skirmish maps with four player slots).

With --teams two WePlay AIs play as a team against two original AIs
(Ludowig, Zoe, Balderus) as the other team: every pair of WePlay AIs in
turn, and the two teams swap slots every four matches.

A match ends when the game declares a winner, when no victory point changed
for --stalemate-turns turns, or after --max-minutes. After each match the
analysis goes to --results-dir and one line to tournament.private.jsonl.
Create work/stop-tournament to stop after the running matches.

    python tools/ai-modding/run_tournament.py work/kingfredo-gold work/kingfredo-gold-2 --first-match 53
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import itertools
import threading
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
import lab_container  # noqa: E402
PLAYERS = ('Kingfredo', 'Queen Marry X', 'Highpriest Fab', 'Lord George II', 'Lady Ute')
STOCK_PLAYERS = ('Field Marshal Ludowig', 'Princess Zoe', 'King Balderus')
MAPS = (
    'Maps/Skirmish/s02_m06_Grassland_Mesa',
    'Maps/Skirmish/s00_m03_Glacier_Vale',
    'Maps/Skirmish/s02_m05_Twin_Peaks',
    'Maps/Skirmish/s05_m02_Tower_Island',
)


def roster(index, players=PLAYERS):
    """Four of the players: one sits out in turn, and the seats rotate."""
    count = len(players)
    out = index % count
    seated = [players[(out + 1 + step) % count] for step in range(count - 1)]
    shift = (index // count) % len(seated)
    return seated[shift:] + seated[:shift]


def team_roster(index, players=PLAYERS, stock=STOCK_PLAYERS):
    """Two WePlay AIs (team 1) against two original AIs (team 2): (seats, teams).

    Every pair of WePlay AIs plays in turn; the teams swap slots every four
    matches, so each map sees both sides.
    """
    ours = list(itertools.combinations(players, 2))
    theirs = list(itertools.combinations(stock, 2))
    mod, original = list(ours[index % len(ours)]), list(theirs[index % len(theirs)])
    if (index // 4) % 2:
        return original + mod, [2, 2, 1, 1]
    return mod + original, [1, 1, 2, 2]


class Tournament:
    def __init__(self, args):
        self.args = args
        self.lock = threading.Lock()
        self.build_lock = threading.Lock()
        self.next = args.first_match
        self.matches = (ROOT / args.matches_dir).resolve()
        self.matches.mkdir(parents=True, exist_ok=True)
        # The case directories stage the restored archives; a file moved from an
        # ungranted folder keeps that folder's ACL and the container cannot read it
        # ("Access denied for file ...Shr.bba" in the next match).
        lab_container.grant([self.matches])
        self.log = self.matches / 'tournament.private.jsonl'
        self.stop = ROOT / 'work/stop-tournament'

    def claim(self):
        with self.lock:
            if self.stop.exists() or (self.args.count and self.next >= self.args.first_match + self.args.count):
                return None
            number = self.next
            self.next += 1
            return number

    def write(self, entry):
        with self.lock:
            with self.log.open('a', encoding='utf-8') as stream:
                stream.write(json.dumps(entry) + '\n')
            print(json.dumps(entry), flush=True)

    def build(self, number):
        target = self.matches.parent / f'builds/tournament-m{number}'
        target.parent.mkdir(parents=True, exist_ok=True)
        if target.exists():
            shutil.rmtree(target)
        command = [sys.executable, str(HERE / 'build_kingfredo.py'), str(self.args.source_archives), str(target),
                   '--strategy', self.args.strategy]
        if self.args.packer:
            command += ['--packer', str(self.args.packer)]
        with self.build_lock:  # one build at a time
            done = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
        if done.returncode:
            raise RuntimeError(f'build failed: {(done.stdout + done.stderr).strip().splitlines()[-1:]}')
        return target

    def play(self, copy, number, attempt=0):
        index = number - self.args.first_match + self.args.rotation_offset
        seats, teams = team_roster(index) if self.args.teams else (roster(index), None)
        if self.args.seats:
            # Fixed seats, one list per match (';' between matches): e.g. original AIs only.
            lists = [item.split(',') for item in self.args.seats.split(';')]
            seats, teams = lists[(number - self.args.first_match) % len(lists)], None
        map_name = self.args.maps[index % len(self.args.maps)]
        case = self.matches / f'match-{number}'
        entry = {'match': number, 'copy': str(copy), 'map': map_name.rsplit('/', 1)[-1], 'roster': seats}
        if teams:
            entry['teams'] = teams
        try:
            build = self.build(number)
        except (OSError, RuntimeError) as error:
            self.write(entry | {'error': str(error)})
            return
        revisions = json.loads((build / 'build.json').read_text(encoding='utf-8'))
        entry['revisions'] = {'Kingfredo': revisions['strategy_revision'],
                              **{name: info['revision'] for name, info in revisions['other_profiles'].items()}}
        command = [sys.executable, '-u', str(HERE / 'run_bot_match.py'), str(copy), str(self.args.adapter),
                   str(build), str(case), '--speed', str(self.args.speed), '--native-renderer', '--no-lab-policies',
                   '--roster', ','.join(seats), '--map', map_name,
                   '--max-minutes', str(self.args.max_minutes), '--stalemate-turns', str(self.args.stalemate_turns)]
        if self.args.hidden:
            command += ['--hidden']
        if self.args.max_turns:
            command += ['--max-turns', str(self.args.max_turns)]
        if teams:
            command += ['--teams', ','.join(map(str, teams))]
        if self.args.global_script:
            command += ['--global-script', self.args.global_script]
            entry['global_script'] = self.args.global_script
        if self.args.town_focus:
            command += ['--town-focus', str(self.args.town_focus)]
            entry['town_focus'] = self.args.town_focus
        with (self.matches / f'match-{number}.supervisor.private.log').open('w', encoding='utf-8') as log:
            code = subprocess.run(command, cwd=ROOT, stdout=log, stderr=subprocess.STDOUT).returncode
        result_file = case / 'result.private.json'
        result = json.loads(result_file.read_text(encoding='utf-8')) if result_file.exists() else {}
        entry |= {'runner_exit': code, 'restored': result.get('restored', False),
                  'last': result.get('last_observation'), 'stalemate': result.get('stalemate', False),
                  'time_limit': result.get('time_limit', False)}
        if case.exists():
            shutil.copy2(build / 'build.json', case / 'tournament-build.json')
            if self.args.results_dir:
                report = Path(self.args.results_dir) / f'match-{number}.md'
                subprocess.run([sys.executable, str(HERE / 'analyze_match.py'), str(case), '--goods', 'all',
                                '--output', str(report)], cwd=ROOT, capture_output=True)
        shutil.rmtree(build, ignore_errors=True)
        # The game sometimes stops at turn 1 right after the start (about one match in three):
        # keep that case aside and play the match again, at most twice.
        last = entry.get('last') or ''
        stalled = (not last or last.startswith('progress,0,')) and not entry.get('stalemate')             and not entry.get('time_limit')
        if stalled and entry['restored'] and attempt < 2 and not self.stop.exists():
            if case.exists():
                case.rename(case.with_name(f'{case.name}-stalled{attempt + 1}'))
            self.write(entry | {'stalled_start': True, 'retry': attempt + 1})
            return self.play(copy, number, attempt + 1)
        self.write(entry)
        if not entry['restored']:
            # Never start another match on a copy whose archives may still be modified.
            raise RuntimeError(f'match {number} did not restore {copy}')

    def worker(self, copy, delay):
        time.sleep(delay)
        while (number := self.claim()) is not None:
            try:
                self.play(copy, number)
            except RuntimeError as error:
                self.write({'match': number, 'copy': str(copy), 'worker_stopped': str(error)})
                return


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('copies', nargs='+', type=Path, help='Gold test copies under work/, one match each')
    parser.add_argument('--adapter', type=Path, default=ROOT / 'work/gold-bot-build-guard')
    parser.add_argument('--source-archives', type=Path,
                        default=ROOT / 'work/kingfredo-matches/match-08/archive-before')
    parser.add_argument('--packer', type=Path, help='Pack Shr.bba with S7Packer 1.2 instead of the built-in writer')
    parser.add_argument('--matches-dir', type=Path, default=Path('work/kingfredo-matches'),
                        help='Case directories, builds next to it and tournament.private.jsonl (under work/)')
    parser.add_argument('--first-match', type=int, required=True)
    parser.add_argument('--count', type=int, help='Number of matches (default: until work/stop-tournament)')
    parser.add_argument('--strategy', default='conqueror', help="Kingfredo's strategy (build_kingfredo.py)")
    parser.add_argument('--maps', nargs='+', default=list(MAPS))
    parser.add_argument('--rotation-offset', type=int, default=0)
    parser.add_argument('--teams', action='store_true',
                        help='Two WePlay AIs as a team against two original AIs (Ludowig, Zoe, Balderus)')
    parser.add_argument('--speed', type=int, choices=(20, 50), default=20, help='Game speed: 20x or 50x')
    parser.add_argument('--max-minutes', type=float, default=28)
    parser.add_argument('--max-turns', type=int, help='Stop every match at this turn (AI points scenario: 36000)')
    parser.add_argument('--seats', help="Fixed seats instead of the rotation: 'A,B,C,D;E,F,G,H' (one list per match)")
    parser.add_argument('--stalemate-turns', type=int, default=60000)
    parser.add_argument('--global-script', help='Lua module run each turn in the global state (see run_bot_match.py)')
    parser.add_argument('--town-focus', type=float, help='Lab only: town sector value factor for every AI')
    parser.add_argument('--results-dir', help='Write each match analysis (Markdown) here')
    parser.add_argument('--hidden', action='store_true', help='Matches run on a desktop that is never shown')
    parser.add_argument('--stagger', type=float, default=90, help='Seconds between starting the copies')
    args = parser.parse_args()
    if args.hidden and len(args.copies) != 1:
        parser.error('--hidden runs one match at a time: name one copy.')
    tournament = Tournament(args)
    threads = [threading.Thread(target=tournament.worker, args=(copy, i * args.stagger))
               for i, copy in enumerate(args.copies)]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()


if __name__ == '__main__':
    main()
