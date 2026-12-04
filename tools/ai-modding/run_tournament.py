"""Run the WePlay AI tournament in the Gold bot lab, several matches side by side.

Each game copy under work/ runs one match at a time; with two copies two
matches run in parallel. Before every match the archive pair is rebuilt from
the current strategy sources (Kingfredo and the WePlay AIs), so every match
uses the latest revision of each AI. Seats and maps rotate:

- the five WePlay AIs play four at a time, one sits out, seats rotate;
- the map changes with every match (skirmish maps with four player slots).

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
import threading
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PLAYERS = ('Kingfredo', 'Queen Marry X', 'Highpriest Fab', 'Lord George II', 'Lady Ute')
MAPS = (
    'Maps/Skirmish/s02_m06_Grassland_Mesa',
    'Maps/Skirmish/s00_m03_Glacier_Vale',
    'Maps/Skirmish/s02_m05_Twin_Peaks',
    'Maps/Skirmish/s05_m02_Tower_Island',
)
PACKER = ROOT.parent.parent.parent / 'outputs/S7Packer-1.2/S7Packer.exe'


def roster(index, players=PLAYERS):
    """Four of the players: one sits out in turn, and the seats rotate."""
    count = len(players)
    out = index % count
    seated = [players[(out + 1 + step) % count] for step in range(count - 1)]
    shift = (index // count) % len(seated)
    return seated[shift:] + seated[:shift]


class Tournament:
    def __init__(self, args):
        self.args = args
        self.lock = threading.Lock()
        self.build_lock = threading.Lock()
        self.next = args.first_match
        self.matches = ROOT / 'work/kingfredo-matches'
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
        target = ROOT / f'work/kingfredo-builds/tournament-m{number}'
        if target.exists():
            shutil.rmtree(target)
        with self.build_lock:  # one S7Packer at a time
            done = subprocess.run(
                [sys.executable, str(HERE / 'build_kingfredo.py'), str(self.args.source_archives), str(target),
                 '--strategy', self.args.strategy, '--packer', str(self.args.packer)],
                cwd=ROOT, capture_output=True, text=True)
        if done.returncode:
            raise RuntimeError(f'build failed: {(done.stdout + done.stderr).strip().splitlines()[-1:]}')
        return target

    def play(self, copy, number):
        index = number - self.args.first_match + self.args.rotation_offset
        seats = roster(index)
        map_name = self.args.maps[index % len(self.args.maps)]
        case = self.matches / f'match-{number}'
        entry = {'match': number, 'copy': str(copy), 'map': map_name.rsplit('/', 1)[-1], 'roster': seats}
        try:
            build = self.build(number)
        except (OSError, RuntimeError) as error:
            self.write(entry | {'error': str(error)})
            return
        revisions = json.loads((build / 'build.json').read_text(encoding='utf-8'))
        entry['revisions'] = {'Kingfredo': revisions['strategy_revision'],
                              **{name: info['revision'] for name, info in revisions['other_profiles'].items()}}
        command = [sys.executable, '-u', str(HERE / 'run_bot_match.py'), str(copy), str(self.args.adapter),
                   str(build), str(case), '--speed', '20', '--native-renderer', '--no-lab-policies',
                   '--roster', ','.join(seats), '--map', map_name,
                   '--max-minutes', str(self.args.max_minutes), '--stalemate-turns', str(self.args.stalemate_turns)]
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
    parser.add_argument('--packer', type=Path, default=PACKER)
    parser.add_argument('--first-match', type=int, required=True)
    parser.add_argument('--count', type=int, help='Number of matches (default: until work/stop-tournament)')
    parser.add_argument('--strategy', default='conqueror', help="Kingfredo's strategy (build_kingfredo.py)")
    parser.add_argument('--maps', nargs='+', default=list(MAPS))
    parser.add_argument('--rotation-offset', type=int, default=0)
    parser.add_argument('--max-minutes', type=float, default=28)
    parser.add_argument('--stalemate-turns', type=int, default=60000)
    parser.add_argument('--town-focus', type=float, help='Lab only: town sector value factor for every AI')
    parser.add_argument('--results-dir', help='Write each match analysis (Markdown) here')
    parser.add_argument('--stagger', type=float, default=90, help='Seconds between starting the copies')
    args = parser.parse_args()
    tournament = Tournament(args)
    threads = [threading.Thread(target=tournament.worker, args=(copy, i * args.stagger))
               for i, copy in enumerate(args.copies)]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()


if __name__ == '__main__':
    main()
