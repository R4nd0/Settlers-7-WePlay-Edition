"""The in-game join of a running plain History game: consent, seat, hand-over; no restart."""
from pathlib import Path
import sys
import threading
import time
import types
import unittest
import unittest.mock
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

    def take_lock(self):
        return False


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

    def open_host(self, name, humans, resources, alive, map_path=None):
        self.opened.append(('host', name, humans))
        self.maps = getattr(self, 'maps', []) + [map_path]
        resources.append(lambda: self.opened.append('closed'))
        return Mock(), self.service, Mock()

    def hand_over(self, binding):
        self.handed.append(binding.slot)

    def discard_handoff(self):
        self.discarded = getattr(self, 'discarded', 0) + 1


def until(condition, seconds=5):
    deadline = time.monotonic() + seconds
    while not condition():
        if time.monotonic() > deadline:
            raise AssertionError('bounded test deadline exceeded')
        time.sleep(.01)


class LateJoinTests(unittest.TestCase):
    def run_join(self, commands, steps, pending=GAME_ID, kind=None):
        backend, game, bridge = Backend(commands), Game(), Bridge(pending)
        bridge.pending_kind = kind
        join = late.LateJoin(backend, Path('root'), game, bridge, name='Player', steps=steps).start()
        self.addCleanup(join.close)
        return backend, game, bridge, join

    def test_consent_joins_the_lobby_and_hands_the_seat_to_the_running_game(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(['late-join:yes'], steps)
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))
        self.assertEqual(backend.events[0], ('directory_switch', {'game_id': GAME_ID, 'late': True, 'create': False, 'lobby_kind': 'public', 'lan_create': False}))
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

    def test_a_declined_consent_lets_the_player_click_again(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(['late-join:no'], steps, pending=late.CREATE_ID)
        until(lambda: bridge.pending is None and not join.joining and backend.events)
        self.assertEqual(steps.opened, [])
        backend.commands.append('late-join:yes')
        bridge.requests.append(late.CREATE_ID)
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))
        self.assertEqual((steps.opened[0], steps.handed), (('host', 'Player', 4), [2]))

    def test_a_room_that_ends_removes_a_handoff_the_game_did_not_take(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(['late-join:yes'], steps)
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))
        self.assertEqual(getattr(steps, 'discarded', 0), 0)
        game.ended = True
        until(lambda: 'closed' in steps.opened)
        # Removed before the room's resources close, so a game that is still polling cannot bind a closing room.
        self.assertEqual(steps.discarded, 1)

    def test_a_failed_join_reports_a_warning_and_leaves_the_game_plain(self):
        steps = Steps(failure=LobbyError('crossplay_lobby_full'))
        backend, game, bridge, join = self.run_join(['late-join:yes'], steps)
        until(lambda: any(kind == 'warning' for kind, _ in backend.events))
        self.assertEqual(backend.events[-1], ('warning', {'code': 'crossplay_lobby_full'}))
        self.assertEqual(steps.handed, [])
        self.assertIsNone(bridge.pending)

    def test_an_unexpected_failure_does_not_end_the_thread_and_the_player_may_click_again(self):
        steps = Steps(failure=KeyError('boom'))
        backend, game, bridge, join = self.run_join(['late-join:yes'], steps)
        until(lambda: ('warning', {'code': 'late_join_KeyError'}) in backend.events and bridge.pending is None)
        self.assertTrue(join.thread.is_alive())
        steps.failure = None
        backend.commands.append('late-join:yes')
        bridge.requests.append(GAME_ID)
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))

    def test_a_new_lobby_takes_its_seats_from_the_map_and_binds_the_game_as_the_host(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(['late-join:yes:3'], steps, pending=late.CREATE_ID)
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))
        self.assertEqual(backend.events[0], ('directory_switch', {'game_id': late.CREATE_ID, 'late': True, 'create': True, 'lobby_kind': 'public', 'lan_create': False}))
        self.assertEqual((steps.opened[0], steps.handed), (('host', 'Player', 4), [2]))
        steps.runtime.attach.assert_called_once_with(game)

    def test_a_new_lobby_without_a_seat_count_takes_the_first_maps_seats(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(['late-join:yes'], steps, pending=late.CREATE_ID)
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))
        self.assertEqual(steps.opened[0], ('host', 'Player', 4))

    def test_a_stray_seat_count_in_the_answer_is_ignored(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(['late-join:yes:2'], steps, pending=late.CREATE_ID)
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))
        self.assertEqual(steps.opened[0], ('host', 'Player', 4))

    def test_the_hosts_lock_button_locks_the_room_of_a_new_lobby_only(self):
        steps = Steps()
        steps.service.lock = Mock(return_value=2)
        locks = [None, None, ('Maps\\Skirmish\\s00_m04_Amber_Coast', 3)]
        backend, game, bridge, join = self.run_join(['late-join:yes'], steps, pending=late.CREATE_ID)
        bridge.take_lock = lambda: locks.pop(0) if locks else False
        until(lambda: any(kind == 'room_locked' for kind, _ in backend.events))
        self.assertIn(('room_locked', {'humans': 2}), backend.events)
        steps.service.lock.assert_called_once_with('Maps\\Skirmish\\s00_m04_Amber_Coast', 3)

    def test_a_refused_lock_is_a_warning_and_the_room_stays_open(self):
        steps = Steps()
        steps.service.lock = Mock(side_effect=LobbyError('crossplay_lobby_lock_refused'))
        backend, game, bridge, join = self.run_join(['late-join:yes'], steps, pending=late.CREATE_ID)
        bridge.take_lock = lambda: ('Maps\\Skirmish\\x', 2)
        until(lambda: any(kind == 'warning' for kind, _ in backend.events))
        self.assertIn(('warning', {'code': 'crossplay_lobby_lock_refused'}), backend.events)
        self.assertTrue(join.thread.is_alive())

    def test_a_new_lobby_is_always_public_and_a_lan_answer_is_ignored(self):
        steps = Steps()
        steps.lan_supported = True
        steps.open_host_lan = lambda name, humans, resources, alive, map_path=None: (steps.opened.append(('lan-host', name, humans)),
                                                                      (Mock(), steps.service, Mock()))[1]
        backend, game, bridge, join = self.run_join(['late-join:yes:lan'], steps, pending=late.CREATE_ID)
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))
        self.assertFalse(backend.events[0][1]['lan_create'])
        self.assertEqual(steps.opened[0], ('host', 'Player', 4))

    def test_a_lan_row_joins_over_the_lan_and_a_public_row_ignores_a_lan_answer(self):
        steps = Steps()
        calls = []
        steps.open_lan = lambda game_id, name, resources, alive: (calls.append(game_id), (Mock(), steps.service, Mock()))[1]
        backend, game, bridge, join = self.run_join(['late-join:yes'], steps, kind='lan')
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))
        self.assertEqual((calls, steps.opened), ([GAME_ID], []))
        self.assertEqual(backend.events[0][1]['lobby_kind'], 'lan')

    def test_a_new_lobby_has_four_seats_and_no_map_until_the_host_closes_the_room(self):
        from crossplay_lobby import HOST_CHOICE_MAP
        steps = Steps()
        backend, game, bridge, join = self.run_join(['late-join:yes'], steps, pending=late.CREATE_ID)
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))
        self.assertEqual(steps.opened[0], ('host', 'Player', 4))
        self.assertEqual(steps.maps, [HOST_CHOICE_MAP])

    def test_create_ids_outside_the_map_list_are_ordinary_lobby_ids(self):
        self.assertIsNone(late.create_index('0' * 30 + '09'))
        self.assertIsNone(late.create_index('1' + '0' * 31))
        self.assertEqual(late.create_index(late.CREATE_ID), 0)

    def test_lan_steps_are_offered_only_with_a_listener_and_a_lan_interface(self):
        import crossplay_lan
        steps = late.Steps(Backend(), Path('root'))
        self.assertFalse(steps.lan_supported)
        steps = late.Steps(Backend(), Path('root'), lan=object())
        with unittest.mock.patch.object(crossplay_lan, 'default_interface', return_value=object()):
            self.assertTrue(steps.lan_supported)
        with unittest.mock.patch.object(crossplay_lan, 'default_interface', side_effect=crossplay_lan.LanError('x')):
            self.assertFalse(steps.lan_supported)

    def test_a_lan_row_that_vanished_is_refused_cleanly(self):
        steps = late.Steps(Backend(), Path('root'), lan=types.SimpleNamespace(host_of=lambda identifier: None))
        with self.assertRaisesRegex(ValueError, 'crossplay_lobby_gone'):
            steps.open_lan(GAME_ID, 'P', [], None)
        with self.assertRaisesRegex(ValueError, 'lan_lobby_unavailable'):
            late.Steps(Backend(), Path('root')).open_lan(GAME_ID, 'P', [], None)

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
