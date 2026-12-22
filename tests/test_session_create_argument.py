"""Every script that creates a multiplayer session passes the original page's literal 2, never a seat or player count.

The original sessionCreation.lua calls SessionCreate(map, private, lanMode, 2, positions, teams, template, coop) on
History; Gold has no lanMode. The first mixed helper kept that literal, the room menu written three days later passed
the map's seat count instead, and its own test expected the count (field dev.21 to dev.23: the guest lost its seat).
"""
from pathlib import Path
import re
import unittest

TOOLS = Path(__file__).resolve().parent.parent / 'tools'
CALL = re.compile(r'(?<![\w=.])(?:G\.)?Network\.SessionCreate\(([^()]*(?:\([^()]*\)[^()]*)*)\)')
# Loading a multiplayer save passes the number of humans and then applies every seat itself (Resume.applyRoster). The
# original has no page for this. Known difference: change it only with a three-player reload in the game.
# An open room (WePlay Online) passes the 2 like every other room.
KNOWN = {('multiplayer-resume/session_list.lua', 'mixedRoomHost and 2 or humans')}


def arguments(text):
    """The top-level arguments of one call."""
    found, depth, current = [], 0, ''
    for char in text:
        if char == ',' and not depth:
            found.append(current.strip()); current = ''
            continue
        depth += (char in '({') - (char in ')}')
        current += char
    return found + [current.strip()]


class SessionCreateArgumentTests(unittest.TestCase):
    def test_every_multiplayer_session_uses_the_original_literal(self):
        calls, known = [], set()
        for path in sorted(TOOLS.rglob('*.lua')):
            name = path.relative_to(TOOLS).as_posix()
            code = '\n'.join(line.split('--', 1)[0] for line in path.read_text(encoding='utf-8').splitlines())
            for match in CALL.finditer(code):
                values = arguments(match[1])
                if values == ['']:
                    continue
                # Eight arguments: History (with lanMode). Seven: Gold.
                self.assertIn(len(values), (7, 8), f'{name}: {values}')
                mode = values[len(values) - 5]
                if (name, mode) in KNOWN:
                    known.add((name, mode))
                    continue
                calls.append(name)
                self.assertEqual(mode, '2', f'{name}: {match[0]}')
        self.assertEqual(known, KNOWN)
        self.assertGreaterEqual(calls.count('gold/mixed_room_menu.lua'), 2)
        self.assertIn('gold/mixed_guest_prepare.lua', calls)
        self.assertIn('gold/mixed_browser.lua', calls)


if __name__ == '__main__':
    unittest.main()
