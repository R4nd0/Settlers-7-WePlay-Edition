"""Exclusive use of the one test PC for game runs and timings (REMASTER-PLAN.md).

    python tools/remaster/lease.py run --holder F1 [--wait 1800] -- <command ...>
    python tools/remaster/lease.py idle [--wait 1800]     # before a heavy build
    python tools/remaster/lease.py status

`run` holds an operating system file lock for the command's lifetime, so a
crashed agent frees it. It also waits while a game started by someone else is
running; it never stops that game. All worktrees of a clone share one lock.
"""
import argparse
import contextlib
import json
import msvcrt
import os
import subprocess
import sys
import time
from pathlib import Path

BUDGET = 120  # seconds per hold
HOLDER = 'S7_REMASTER_HOLDER'


def folder():
    common = subprocess.run(['git', 'rev-parse', '--path-format=absolute', '--git-common-dir'], cwd=Path(__file__).parent,
                            capture_output=True, text=True, check=True).stdout.strip()
    path = Path(os.environ.get('S7_REMASTER_LEASE') or Path(common).parent / 'work/remaster')
    path.mkdir(parents=True, exist_ok=True)
    return path


def games():
    rows = subprocess.run(['tasklist', '/fo', 'csv', '/nh'], capture_output=True, text=True, errors='replace').stdout.splitlines()
    return [row.split('","')[1] for row in rows if row.lower().startswith('"settlers7r.exe"')]


def acquire(stream):
    stream.seek(0)
    try:
        msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
        return True
    except OSError:
        return False


def release(stream):
    stream.seek(0)
    msvcrt.locking(stream.fileno(), msvcrt.LK_UNLCK, 1)


def wait(stream, seconds, probe=games):
    """Take the lock with no foreign game running, or return False in time."""
    deadline = time.monotonic() + seconds
    while True:
        if acquire(stream):
            if not probe():
                return True
            release(stream)
        if time.monotonic() >= deadline:
            return False
        time.sleep(min(2, max(0, deadline - time.monotonic())))


@contextlib.contextmanager
def hold(holder, command, seconds):
    """Exclusive use for the block; for tools that free the PC before they evaluate."""
    directory, asked = folder(), time.monotonic()
    with open(directory / 'lease.lock', 'a+b') as stream:
        if not wait(stream, seconds):
            raise TimeoutError('Lease not available in time.')
        begun = time.monotonic()
        try:
            (directory / 'lease.json').write_text(json.dumps(dict(holder=holder, command=command[:6], since=time.strftime('%Y-%m-%d %H:%M:%S'))))
            os.environ[HOLDER] = holder  # the fixtures take the test card only from a holder (fixture_card.h)
            yield
        finally:
            os.environ.pop(HOLDER, None)
            release(stream)
            held = round(time.monotonic() - begun)
            with open(directory / 'lease-log.jsonl', 'a', encoding='utf-8') as log:
                log.write(json.dumps(dict(holder=holder, seconds=held, waited=round(begun - asked), command=command[:4])) + '\n')
            if held > BUDGET:
                print(f'Lease held {held} s, budget {BUDGET} s (REMASTER-PLAN.md).', file=sys.stderr)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('action', choices=('run', 'idle', 'status'))
    parser.add_argument('--holder', default='')
    parser.add_argument('--wait', type=int, default=1800)
    argv = list(sys.argv[1:] if argv is None else argv)
    command = argv[argv.index('--') + 1:] if '--' in argv else []
    args = parser.parse_args(argv[:argv.index('--')] if '--' in argv else argv)
    if args.action == 'run' and not (args.holder and command):
        parser.error('run needs --holder and a command after --')
    if args.action == 'run':
        try:
            with hold(args.holder, command, args.wait):
                return subprocess.call(command)
        except TimeoutError as error:
            print(error, file=sys.stderr)
            return 75
    directory = folder()
    note = directory / 'lease.json'
    with open(directory / 'lease.lock', 'a+b') as stream:
        free = acquire(stream) if args.action == 'status' else wait(stream, args.wait)
        if free:
            release(stream)
    if args.action == 'status':
        print(json.dumps(dict(free=free, foreign_games=games() if free else [], last=json.loads(note.read_text()) if note.exists() else None)))
        return 0
    if not free:
        print('Lease not available in time.', file=sys.stderr)
    return 0 if free else 75


if __name__ == '__main__':
    sys.exit(main())
