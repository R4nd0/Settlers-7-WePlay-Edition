"""The in-game join of a running plain History game: consent, seat, hand-over; no restart."""
from pathlib import Path
import sys
import threading
import time
import types
import unittest
from unittest.mock import Mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/installer'))
import crossplay_late_join as late
from crossplay_lobby import LobbyError

GAME_ID = 'a' * 32


class Backend:
    def __init__(self, commands=()):
        self.events, self.commands = [], list(commands)

    def emit(self, kind, **values):
        self.events.append((kind, values))

    def lobby_command(self):
        return self.commands.pop(0) if self.commands else None


class Game:
    def __init__(self):
        self.ended = False

    def poll(self):
        return 0 if self.ended else None


class Bridge:
    def __init__(self, pending=GAME_ID):
        self.pending, self.requests = None, [pending]

    def check_request(self):
        if self.requests:
            self.pending = self.requests.pop(0)
        return self.pending


class Steps:
    def __init__(self, failure=None):
        self.failure, self.handed, self.opened = failure, [], []
        self.runtime = Mock()
        self.service = types.SimpleNamespace(failure=None, launched=Mock(),
                                             next_start=lambda check: (types.SimpleNamespace(slot=2), self.runtime),
                                             close=Mock())

    def open(self, game_id, name, resources, alive):
        self.opened.append((game_id, name))
        if self.failure:
            raise self.failure
        resources.append(lambda: self.opened.append('closed'))
        return Mock(), self.service, Mock()

    def hand_over(self, binding):
        self.handed.append(binding.slot)


def until(condition, seconds=5):
    deadline = time.monotonic() + seconds
    while not condition():
        if time.monotonic() > deadline:
            raise AssertionError('bounded test deadline exceeded')
        time.sleep(.01)


class LateJoinTests(unittest.TestCase):
    def run_join(self, commands, steps):
        backend, game, bridge = Backend(commands), Game(), Bridge()
        join = late.LateJoin(backend, Path('root'), game, bridge, name='Player', steps=steps).start()
        self.addCleanup(join.close)
        return backend, game, bridge, join

    def test_consent_joins_the_lobby_and_hands_the_seat_to_the_running_game(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(['late-join:yes'], steps)
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))
        self.assertEqual(backend.events[0], ('directory_switch', {'game_id': GAME_ID, 'late': True}))
        self.assertEqual((steps.opened[0], steps.handed), ((GAME_ID, 'Player'), [2]))
        steps.runtime.attach.assert_called_once_with(game)
        steps.service.launched.assert_called_once_with(True)
        game.ended = True
        until(lambda: 'closed' in steps.opened)
        self.assertIsNone(bridge.pending)

    def test_declined_consent_never_opens_a_network_or_touches_the_game(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(['late-join:no'], steps)
        until(lambda: bridge.pending is None and not join.joining and backend.events)
        self.assertEqual((steps.opened, steps.handed), ([], []))
        self.assertEqual([kind for kind, _ in backend.events], ['directory_switch'])

    def test_a_failed_join_reports_a_warning_and_leaves_the_game_plain(self):
        steps = Steps(failure=LobbyError('crossplay_lobby_full'))
        backend, game, bridge, join = self.run_join(['late-join:yes'], steps)
        until(lambda: any(kind == 'warning' for kind, _ in backend.events))
        self.assertEqual(backend.events[-1], ('warning', {'code': 'crossplay_lobby_full'}))
        self.assertEqual(steps.handed, [])
        self.assertIsNone(bridge.pending)

    def test_a_game_that_ends_while_waiting_for_consent_stops_the_thread(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join([], steps)
        until(lambda: backend.events)
        game.ended = True
        join.thread.join(timeout=5)
        self.assertFalse(join.thread.is_alive())
        self.assertEqual(steps.opened, [])


if __name__ == '__main__':
    unittest.main()
