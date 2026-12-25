"""Which graphics card a D3D9 fixture may use; the check itself is in fixture_card.h.

    --card "RX 9070 XT"          the test card (default), only below lease.py
    --card "Radeon(TM) Graphics" the graphics in the processor, no lease
    --card warp                  the software adapter of Windows, no lease
"""
import os
from pathlib import Path

HERE = Path(__file__).resolve().parent
TEST_CARD = 'RX 9070 XT'


def option(parser):
    parser.add_argument('--card', '--adapter', default=TEST_CARD, help='part of the name of one graphics card, or "warp"')


def environment(card, program):
    """For the fixture's process. A program from before the guard, or before a change of it, does not run."""
    program = Path(program)
    sources = [HERE / 'fixture_card.h', HERE / f'{program.stem}.cpp']
    if program.stat().st_mtime < max(s.stat().st_mtime for s in sources):
        raise SystemExit(f'{program.name} is older than its source: use a fresh output folder.')
    if not card.strip():
        raise SystemExit('Name a graphics card.')
    return os.environ | {'S7_FIXTURE_CARD': card}
