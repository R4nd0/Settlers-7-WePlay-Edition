"""The in-game join of a running plain game: one session state, no window, seat, hand-over; no restart for a first lobby."""
import json
import os
from pathlib import Path
import sys
import tempfile
import threading
import time
import types
from types import SimpleNamespace
import unittest
import unittest.mock
from unittest.mock import Mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/installer'))
import crossplay_late_join as late
import online_session
from crossplay_lobby import LobbyError

GAME_ID = 'a' * 32


class Backend:
    def __init__(self):
        self.events = []

    def emit(self, kind, **values):
        self.events.append((kind, values))

    def lobby_command(self):
        raise AssertionError('the late join must not wait for a launcher dialog')

    def states(self):
        return [(values['state'], values['reason']) for kind, values in self.events if kind == 'online_session']

    def details(self):
        return [values['detail'] for kind, values in self.events if kind == 'online_session']


class Game:
    def __init__(self):
        self.ended = False

    def poll(self):
        return 0 if self.ended else None


class Bridge:
    """The directory bridge as LateJoin uses it: requests are taken once, the status is written at once."""
    def __init__(self, *requests, listed=(GAME_ID,), kind='public'):
        self.pending, self.requests, self.listed, self.kind = None, list(requests), set(listed), kind
        self.status, self.blocked, self.locks = [], [], []

    def take_request(self):
        return self.requests.pop(0) if self.requests else None

    def take_lock(self):
        return self.locks.pop(0) if self.locks else None

    def joinable(self, identifier):
        return identifier in self.listed

    def kind_of(self, identifier):
        return self.kind

    def set_status(self, state, reason=''):
        self.status.append((state, reason))

    def block(self, identifier, version=False):
        self.blocked.append((identifier, 'version') if version else identifier)


class Steps:
    def __init__(self, failure=None, takes=True, connects=None):
        self.failure, self.handed, self.opened, self.takes = failure, [], [], takes
        # takes: the game read the handoff file. connects: its room channel reached this launcher (the real proof).
        self.connects = takes if connects is None else connects
        self.withdrawn, self.published, self.titles = [], [], []
        self.runtime = Mock()
        self.service = types.SimpleNamespace(failure=None, launched=Mock(),
                                             next_start=lambda check: (check(), (types.SimpleNamespace(slot=2), self.runtime))[1],
                                             close=Mock())

    def open(self, game_id, name, resources, alive):
        self.report(online_session.VERIFYING)
        self.opened.append((game_id, name))
        if self.failure:
            raise self.failure
        self.report(online_session.CONNECTING)
        resources.append(lambda: self.opened.append('closed'))
        return Mock(), self.service, Mock()

    def open_host(self, name, humans, resources, alive, map_path=None, title=None):
        self.report(online_session.VERIFYING)
        self.opened.append(('host', name, humans))
        self.maps = getattr(self, 'maps', []) + [map_path]
        self.titles.append(title)
        if self.failure:
            raise self.failure
        self.report(online_session.CONNECTING)
        resources.append(lambda: self.opened.append('closed'))
        return Mock(), self.service, Mock()

    def hand_over(self, binding):
        self.handed.append(binding.slot)
        return 'handoff'

    def taken(self, handle):
        return self.takes

    def confirmed(self, runtime, binding):
        return self.connects

    def withdraw(self, handle=None):
        self.withdrawn.append(handle)

    def publish(self, service):
        self.published.append(service)


def until(condition, seconds=5):
    deadline = time.monotonic() + seconds
    while not condition():
        if time.monotonic() > deadline:
            raise AssertionError('bounded test deadline exceeded')
        time.sleep(.01)


class LateJoinTests(unittest.TestCase):
    def setUp(self):
        # The waits of the product (one second of a stable room channel, five without one) are shortened.
        for name, value in (('CONFIRM_SECONDS', .05), ('LOST_SECONDS', .3)):
            patcher = unittest.mock.patch.object(late, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def run_join(self, steps, *requests, consent=True, title='', name='Player', **bridge):
        backend, game, link = Backend(), Game(), Bridge(*requests, **bridge)
        self.restarts = []
        join = late.LateJoin(backend, Path('root'), game, link, name=name, steps=steps,
                             settings=lambda: (consent, title), remember_restart=lambda: self.restarts.append(1)).start()
        self.addCleanup(join.close)
        return backend, game, link, join

    def bound(self, backend):
        return any(kind == 'late_join_bound' for kind, _ in backend.events)

    def test_a_join_with_remembered_consent_reports_every_step_and_hands_the_seat_to_the_running_game(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(lambda: self.bound(backend) and backend.states()[-1][0] == 'in_lobby')
        # No dialog, no consent event: the launcher asked before the game started.
        self.assertNotIn('directory_switch', [kind for kind, _ in backend.events])
        self.assertNotIn('warning', [kind for kind, _ in backend.events])
        self.assertEqual(backend.states(), [('consent', ''), ('verifying', ''), ('connecting', ''), ('waiting', ''),
                                            ('binding', ''), ('in_lobby', '')])
        # The panel sees the same states, written at once.
        self.assertEqual(bridge.status, backend.states())
        self.assertEqual((steps.opened[0], steps.handed), ((GAME_ID, 'Player'), [2]))
        steps.runtime.attach.assert_called_once_with(game)
        steps.service.launched.assert_called_once_with(True)
        game.ended = True
        until(lambda: 'closed' in steps.opened and not join.joining)
        self.assertIsNone(bridge.pending)

    def test_a_missing_consent_fails_at_once_without_a_network_and_the_next_click_works(self):
        steps = Steps()
        allowed = [False]
        backend, game, bridge = Backend(), Game(), Bridge(late.CREATE_ID)
        join = late.LateJoin(backend, Path('root'), game, bridge, name='Player', steps=steps,
                             settings=lambda: (allowed[0], '')).start()
        self.addCleanup(join.close)
        until(lambda: backend.states()[-1:] == [('failed', 'consent_missing')])
        self.assertEqual((steps.opened, steps.handed), ([], []))
        # The state is reported before the attempt's thread has returned.
        until(lambda: not join.joining)
        # The player gives the permission in the launcher's settings and clicks again: no restart of anything.
        allowed[0] = True
        bridge.requests.append(late.CREATE_ID)
        until(lambda: self.bound(backend))
        self.assertEqual((steps.opened[0], steps.handed), (('host', 'Player', 8), [2]))

    def test_a_lan_row_needs_no_internet_consent(self):
        steps = Steps()
        calls = []
        steps.open_lan = lambda game_id, name, resources, alive: (calls.append(game_id), (Mock(), steps.service, Mock()))[1]
        backend, game, bridge, join = self.run_join(steps, GAME_ID, consent=False, kind='lan')
        until(lambda: self.bound(backend))
        self.assertEqual((calls, steps.opened), ([GAME_ID], []))

    def test_a_name_the_lobby_protocol_cannot_carry_is_a_reason_not_a_dialog(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID, name='Jürgen')
        until(lambda: backend.states()[-1:] == [('failed', 'name_invalid')])
        self.assertEqual(steps.opened, [])

    def test_a_lobby_that_left_the_list_fails_at_once_before_any_connection(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, GAME_ID, listed=())
        until(lambda: backend.states()[-1:] == [('failed', 'lobby_gone')])
        self.assertEqual(backend.states(), [('consent', ''), ('failed', 'lobby_gone')])
        self.assertEqual(steps.opened, [])

    def test_each_failure_shows_its_reason_keeps_the_code_for_the_history_and_allows_a_retry(self):
        for failure, reason in ((LobbyError('crossplay_lobby_full'), 'lobby_full'),
                                (ValueError('crossplay_content_changed'), 'files_changed'),
                                (ValueError('directory_unavailable'), 'directory_down'),
                                (ValueError('internet_connect_timeout'), 'overlay_failed'),
                                (ValueError('internet_elevation_cancelled'), 'overlay_failed'),
                                (LobbyError('crossplay_lobby_closed'), 'host_left'),
                                (LobbyError('crossplay_lobby_started'), 'started'),
                                (LobbyError('crossplay_lobby_kicked'), 'kicked')):
            with self.subTest(reason=reason, code=str(failure)):
                steps = Steps(failure=failure)
                backend, game, bridge, join = self.run_join(steps, GAME_ID)
                until(lambda: backend.states()[-1:] == [('failed', reason)])
                self.assertEqual(backend.details()[-1], str(failure))
                self.assertEqual(bridge.status[-1], ('failed', reason))
                self.assertNotIn('warning', [kind for kind, _ in backend.events])
                self.assertEqual(steps.handed, [])
                steps.failure = None
                bridge.requests.append(GAME_ID)
                until(lambda: self.bound(backend))
                join.close()

    def test_a_host_that_does_not_answer_is_not_joinable_for_a_while(self):
        steps = Steps(failure=ValueError('directory_join_unavailable'))
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(lambda: backend.states()[-1:] == [('failed', 'no_answer')])
        # Blocked right after the failure is shown.
        until(lambda: bridge.blocked == [GAME_ID])

    def test_a_room_with_other_versions_says_so_in_the_list(self):
        steps = Steps(failure=ValueError('crossplay_lobby_version'))
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(lambda: backend.states()[-1:] == [('failed', 'files_changed')])
        until(lambda: bridge.blocked == [(GAME_ID, 'version')])

    def test_an_unexpected_failure_does_not_end_the_thread_and_the_player_may_click_again(self):
        steps = Steps(failure=KeyError('boom'))
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(lambda: backend.states()[-1:] == [('failed', 'internal')])
        self.assertEqual(backend.details()[-1], 'late_join_KeyError')
        self.assertTrue(join.thread.is_alive())
        steps.failure = None
        bridge.requests.append(GAME_ID)
        until(lambda: self.bound(backend))

    def test_a_failure_of_the_status_channel_itself_does_not_end_the_thread(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps)
        bridge.set_status = Mock(side_effect=OSError('snapshot locked'))
        bridge.requests.append(late.CREATE_ID)
        until(lambda: self.bound(backend))
        self.assertTrue(join.thread.is_alive())

    def test_a_game_that_never_takes_the_room_fails_with_its_reason_and_leaves_no_handoff(self):
        steps = Steps(takes=False)
        with unittest.mock.patch.object(late, 'BIND_SECONDS', .2):
            backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
            until(lambda: backend.states()[-1:] == [('failed', 'game_not_bound')])
        self.assertFalse(join.bound)
        self.assertEqual(steps.published, [])
        self.assertIn('handoff', steps.withdrawn)
        steps.service.launched.assert_called_once_with(False, 'crossplay_launch_failed')
        self.assertIn('closed', steps.opened)
        # The next click works.
        steps.takes = steps.connects = True
        bridge.requests.append(late.CREATE_ID)
        until(lambda: self.bound(backend))

    def test_a_handoff_the_game_read_without_binding_is_not_a_bound_room(self):
        # The dead end of dev.13: the adapter deletes the handoff when it reads it, valid or not, and its bind can
        # fail afterwards (for Gold: a login port it refuses). The file is gone, the game is still a plain game.
        steps = Steps(takes=True, connects=False)
        with unittest.mock.patch.object(late, 'GONE_SECONDS', .3):
            backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
            until(lambda: backend.states()[-1:] == [('failed', 'game_not_bound')])
        # Never "room ready", never listed, the room is closed, and nothing waits for ever.
        self.assertNotIn(('in_lobby', ''), backend.states())
        self.assertEqual(steps.published, [])
        self.assertFalse(join.bound or join.hosting)
        self.assertIn('closed', steps.opened)
        steps.service.launched.assert_called_once_with(False, 'crossplay_launch_failed')
        until(lambda: not join.joining)
        # The next click works; this time the game's room channel arrives.
        steps.connects = True
        bridge.requests.append(late.CREATE_ID)
        until(lambda: self.bound(backend))
        self.assertEqual(backend.states()[-1], ('in_lobby', ''))
        self.assertEqual(steps.published, [steps.service])

    def test_a_room_channel_that_drops_again_at_once_is_not_a_bound_room(self):
        # The runtime came up and was closed in the same bind (a login that could not start).
        steps = Steps(takes=True, connects=False)
        flicker = iter([True, False, True, False, False])
        steps.confirmed = lambda runtime, binding: next(flicker, False)
        with unittest.mock.patch.object(late, 'CONFIRM_SECONDS', .5), unittest.mock.patch.object(late, 'GONE_SECONDS', .6):
            backend, game, bridge, join = self.run_join(steps, GAME_ID)
            until(lambda: backend.states()[-1:] == [('failed', 'game_not_bound')])
        self.assertNotIn(('in_lobby', ''), backend.states())

    def test_a_bound_game_whose_room_channel_stays_away_has_left_its_room(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: self.bound(backend))
        # A short gap is not the end of the room.
        steps.connects = False
        time.sleep(.1)
        steps.connects = True
        time.sleep(.5)
        self.assertEqual(backend.states()[-1], ('in_lobby', ''))
        # The channel stays away: the host left the lobby and no "left" request came (an older adapter, or the
        # launcher list was not fresh). The public row must not stay until the game exits.
        steps.connects = False
        until(lambda: backend.states()[-1] == ('idle', ''))
        self.assertIn('closed', steps.opened)
        self.assertFalse(join.bound)

    def test_while_an_ended_room_is_being_closed_the_panel_does_not_show_a_live_room(self):
        steps = Steps()
        release = threading.Event()
        original = steps.open_host

        def slow_close(name, humans, resources, alive, map_path=None, title=None):
            result = original(name, humans, resources, alive, map_path=map_path, title=title)
            resources.append(lambda: release.wait(5))  # the lobby service takes its time to stop
            return result
        steps.open_host = slow_close
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: self.bound(backend))
        bridge.requests.append(late.LEFT_ID)
        until(lambda: backend.states()[-1] == ('closing', ''))
        time.sleep(.3)
        self.assertEqual(backend.states()[-1], ('closing', ''))
        # A click during the cleanup is consumed at once (no request file stays behind) ...
        bridge.requests.append(late.CREATE_ID)
        until(lambda: not bridge.requests, seconds=1)
        release.set()
        until(lambda: backend.states()[-1] == ('idle', ''))
        # ... and the next one after it runs like the first.
        until(lambda: not join.joining)
        bridge.requests.append(late.CREATE_ID)
        until(lambda: len([1 for kind, _ in backend.events if kind == 'late_join_bound']) == 2)

    def test_cancel_is_read_within_a_second_while_a_connection_step_blocks(self):
        steps = Steps()
        entered, leave = threading.Event(), threading.Event()

        def blocking(game_id, name, resources, alive):
            steps.report(online_session.CONNECTING)
            entered.set()
            leave.wait(5)  # a step without any cancel hook (for example the catalog check)
            steps.check()
            return Mock(), steps.service, Mock()
        steps.open = blocking
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(entered.is_set)
        started = time.monotonic()
        bridge.requests.append(late.CANCEL_ID)
        until(lambda: not bridge.requests and backend.states()[-1] == ('cancelling', ''), seconds=1)
        self.assertLess(time.monotonic() - started, 1)
        # Further clicks in that time are consumed too: no "request not accepted" for the rest of the game.
        bridge.requests += [late.CANCEL_ID, late.CREATE_ID]
        until(lambda: not bridge.requests, seconds=1)
        self.assertEqual(backend.states()[-1], ('cancelling', ''))
        leave.set()
        until(lambda: backend.states()[-1] == ('idle', '') and not join.joining)
        self.assertEqual(steps.handed, [])
        # And the panel works again.
        steps.open = lambda game_id, name, resources, alive: (Mock(), steps.service, Mock())
        bridge.requests.append(GAME_ID)
        until(lambda: self.bound(backend))

    def test_a_step_that_asks_its_cancel_hook_ends_within_a_second_of_the_cancel(self):
        steps = Steps()
        entered = threading.Event()

        def polling(game_id, name, resources, alive):
            steps.report(online_session.CONNECTING)
            entered.set()
            while True:  # the directory grant wait and the EasyTier start ask their hook several times a second
                steps.check()
                time.sleep(.05)
        steps.open = polling
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(entered.is_set)
        started = time.monotonic()
        bridge.requests.append(late.CANCEL_ID)
        until(lambda: backend.states()[-1] == ('idle', ''), seconds=1.5)
        self.assertLess(time.monotonic() - started, 1.5)
        self.assertFalse(steps.handed)

    def test_the_cancel_hook_of_the_real_steps_asks_the_panel_first_then_the_launcher(self):
        calls = []
        backend = types.SimpleNamespace(progress=lambda phase: calls.append(('launcher', phase)))
        steps = late.Steps(backend, Path('root'))
        steps.check = lambda: calls.append(('panel',))
        steps.cancellable('internet_connect')()
        self.assertEqual(calls, [('panel',), ('launcher', 'internet_connect')])
        import inspect
        source = inspect.getsource(late.Steps)
        self.assertEqual(source.count("self.cancellable('internet_connect')"), 2)
        self.assertEqual(source.count("self.cancellable('directory_join')"), 1)
        self.assertNotIn("lambda: backend.progress(", source)

    def test_a_restart_that_cannot_be_remembered_leaves_no_restart_behind_and_the_next_click_works(self):
        steps = Steps()
        backend, game, bridge = Backend(), Game(), Bridge(late.CREATE_ID)
        fail = [True]

        def remember():
            if fail[0]:
                raise OSError('state folder not writable')
        join = late.LateJoin(backend, Path('root'), game, bridge, name='Player', steps=steps,
                             settings=lambda: (True, ''), remember_restart=remember).start()
        self.addCleanup(join.close)
        until(lambda: self.bound(backend))
        # Asked for inside the live room: the room closes, the marker cannot be written.
        bridge.requests.append(late.RESTART_ID)
        until(lambda: backend.states()[-1] == ('failed', 'internal') and not join.joining)
        self.assertFalse(join.restart)
        # Dev.13 kept a flag set here and threw every later Create and Join away.
        bridge.requests.append(late.CREATE_ID)
        until(lambda: len([1 for kind, _ in backend.events if kind == 'late_join_bound']) == 2)
        steps.connects = False
        until(lambda: backend.states()[-1] == ('idle', '') and not join.joining)
        steps.connects = True
        # The same outside a room.
        bridge.requests.append(late.RESTART_ID)
        until(lambda: backend.states()[-1] == ('failed', 'internal'))
        self.assertFalse(join.restart)
        fail[0] = False
        bridge.requests.append(late.RESTART_ID)
        until(lambda: backend.states()[-1] == ('restarting', ''))
        self.assertTrue(join.restart)

    def test_restart_is_the_session_state_and_cannot_outlive_it(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps)
        self.assertIsInstance(type(join).restart, property)
        self.assertFalse(join.restart)
        join.session.set(online_session.RESTARTING)
        self.assertTrue(join.restart)
        join.session.fail('something_new')
        self.assertFalse(join.restart)

    def test_a_guest_whose_seat_could_not_be_prepared_fails_with_the_reason_instead_of_waiting(self):
        steps = Steps()

        def refused(check):
            raise LobbyError('crossplay_content_changed')
        steps.service.next_start = refused
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(lambda: backend.states()[-1:] == [('failed', 'files_changed')])
        self.assertEqual(backend.states()[-2], ('waiting', ''))
        self.assertIn('closed', steps.opened)

    def test_a_gold_game_whose_login_service_is_gone_is_told_to_restart(self):
        steps = Steps(failure=LobbyError('gold_restart_needed'))
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: backend.states()[-1:] == [('failed', 'restart_needed')])
        self.assertEqual(backend.details()[-1], 'gold_restart_needed')

    def test_a_leftover_handoff_of_an_earlier_run_is_removed_when_the_game_starts(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps)
        self.assertEqual(steps.withdrawn, [None])

    def test_a_new_lobby_is_published_only_after_the_hosts_game_took_the_room(self):
        steps = Steps(takes=False)
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: ('binding', '') in backend.states())
        self.assertEqual(steps.published, [])
        steps.takes = steps.connects = True
        until(lambda: self.bound(backend))
        self.assertEqual(steps.published, [steps.service])
        self.assertEqual(backend.states()[-1], ('in_lobby', ''))

    def test_a_new_lobby_has_every_seat_no_map_and_only_a_typed_title(self):
        from crossplay_lobby import HOST_CHOICE_MAP
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID, title='Friday round')
        until(lambda: self.bound(backend))
        self.assertEqual(steps.opened[0], ('host', 'Player', 8))  # the map takes away what it has no castle for
        self.assertEqual((steps.maps, steps.titles), ([HOST_CHOICE_MAP], ['Friday round']))
        self.assertEqual(backend.states(), [('consent', ''), ('verifying', ''), ('connecting', ''), ('binding', ''), ('in_lobby', '')])

    def test_a_new_lobby_without_a_map_is_listed_only_after_the_hosts_game_reported_its_map(self):
        steps = Steps()
        steps.service.listable = False
        steps.service.choose_map = Mock(return_value=True)
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: self.bound(backend))
        time.sleep(.4)
        self.assertEqual(steps.published, [])  # bound, but the host has no map yet: nobody can join a lobby without one
        bridge.locks.append((late.MAP_ANNOUNCE + 'Maps\\Skirmish\\s00_m04_Amber_Coast', 3))
        until(lambda: steps.published == [steps.service])
        steps.service.choose_map.assert_called_once_with('Maps\\Skirmish\\s00_m04_Amber_Coast', 3)
        self.assertIn(('lobby_listed', {'players': 3}), backend.events)
        self.assertEqual(backend.states()[-1], ('in_lobby', ''))

    def test_the_seats_the_hosts_game_has_left_for_people_reach_the_room(self):
        steps = Steps()
        steps.service.offer = Mock()
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: self.bound(backend))
        for value in ('2:Maps\\a', '9:Maps\\a', '0:Maps\\a'):  # the one in the middle is none
            bridge.locks.append((late.PLACES_ANNOUNCE + value, 4))
        until(lambda: steps.service.offer.call_count == 2)
        self.assertEqual([call.args for call in steps.service.offer.call_args_list], [(2,), (0,)])
        # A lobby service that is busy at this moment costs nobody the room.
        steps.service.offer.side_effect = late.LobbyError('crossplay_lobby_busy')
        bridge.locks.append((late.PLACES_ANNOUNCE + '1:Maps\\a', 4))
        until(lambda: ('online_note', {'code': 'crossplay_lobby_busy'}) in backend.events)
        self.assertEqual(backend.states()[-1], ('in_lobby', ''))

    def test_the_hosts_game_is_told_who_joined_its_lobby(self):
        steps = Steps()
        steps.service.roster = {'members': [{'slot': 1, 'name': 'Player'}, {'slot': 2, 'name': 'Guest'}]}
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        names = []
        bridge.set_members = lambda value: names.append(list(value))
        until(lambda: ['Player', 'Guest'] in names)
        game.ended = True
        until(lambda: names and names[-1] == [])

    def test_the_hosts_lock_button_locks_the_room_of_a_new_lobby(self):
        steps = Steps()
        steps.service.lock = Mock(return_value=2)
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        closed = []
        bridge.set_closed = closed.append
        until(lambda: self.bound(backend))
        bridge.locks.append(('Maps\\Skirmish\\s00_m04_Amber_Coast', 3))
        until(lambda: any(kind == 'room_locked' for kind, _ in backend.events))
        self.assertIn(('room_locked', {'humans': 2}), backend.events)
        steps.service.lock.assert_called_once_with('Maps\\Skirmish\\s00_m04_Amber_Coast', 3)
        # The host's game starts the match only once the room is reported closed; the flag goes with the room.
        self.assertEqual(closed, [True])
        game.ended = True
        until(lambda: closed[-1] is False)

    def test_a_guest_lost_after_start_opens_the_room_for_the_hosts_game_again(self):
        steps = Steps()
        steps.service.lock = Mock(return_value=2)
        steps.service.roster = {'members': []}
        steps.service.takes_players = False
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        closed = []
        bridge.set_closed = closed.append
        until(lambda: self.bound(backend))
        for closings in (1, 2):
            steps.service.takes_players = False
            bridge.locks.append(('Maps\\Skirmish\\x', 2))
            until(lambda: closed.count(True) == closings)
            steps.service.takes_players = True
            until(lambda: closed == [True, False]*closings)
        game.ended = True

    def test_a_refused_lock_goes_to_the_history_and_the_room_stays_open(self):
        steps = Steps()
        steps.service.lock = Mock(side_effect=LobbyError('crossplay_lobby_lock_refused'))
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        closed = []
        bridge.set_closed = closed.append
        until(lambda: self.bound(backend))
        bridge.locks.append(('Maps\\Skirmish\\x', 2))
        until(lambda: ('online_note', {'code': 'crossplay_lobby_lock_refused'}) in backend.events)
        self.assertNotIn(True, closed)  # the host's START stays a closing START, it is not replayed
        self.assertNotIn('warning', [kind for kind, _ in backend.events])
        self.assertTrue(join.thread.is_alive())
        self.assertEqual(backend.states()[-1], ('in_lobby', ''))

    def test_the_host_takes_its_start_back_and_tells_the_list_about_the_game(self):
        steps = Steps()
        closed, listed, info = [], [], []
        steps.service.lock = lambda *args: 2
        steps.service.unlock = Mock(return_value=True)
        steps.service.describe = lambda *args: info.append(args)
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        bridge.set_closed, bridge.set_listed = closed.append, listed.append
        until(lambda: self.bound(backend))
        steps.listed('p')
        # Nothing to take back while the room is open.
        bridge.locks.append((online_session.OPEN_ANNOUNCE + 'm', 2))
        bridge.locks.append((online_session.INFO_ANNOUNCE + 'sn:1:m', 2))
        until(lambda: info == [('sn', 1)])
        # A map with eight castles: one person and seven computer players; an eighth one is no answer of the game.
        for computers in (8, 7):
            bridge.locks.append((online_session.INFO_ANNOUNCE + ':%d:m' % computers, 8))
        until(lambda: info == [('sn', 1), ('', 7)])
        steps.service.unlock.assert_not_called()
        bridge.locks.append(('Maps\\Skirmish\\x', 2))
        until(lambda: closed == [True])
        bridge.locks.append((online_session.OPEN_ANNOUNCE + 'm', 2))
        until(lambda: closed == [True, False])
        steps.service.unlock.assert_called_once_with()
        bridge.requests.append(late.LEFT_ID)
        until(lambda: backend.states()[-1] == ('idle', ''))
        self.assertEqual(listed, ['p', ''])

    def test_a_guest_never_reads_the_lock_file(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        bridge.take_lock = Mock(side_effect=AssertionError('only the host of a bound room has a lock button'))
        until(lambda: self.bound(backend))
        time.sleep(.7)
        self.assertTrue(join.thread.is_alive())
        self.assertEqual(backend.states()[-1], ('in_lobby', ''))

    def test_the_player_can_cancel_while_waiting_for_the_host_and_join_again(self):
        steps = Steps()
        waiting = threading.Event()

        def never(check):
            waiting.set()
            while True:
                check()
                time.sleep(.02)
        started = steps.service.next_start
        steps.service.next_start = never
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(waiting.is_set)
        self.assertEqual(backend.states()[-1], ('waiting', ''))
        bridge.requests.append(late.CANCEL_ID)
        until(lambda: backend.states()[-1] == ('idle', ''))
        self.assertIn('closed', steps.opened)
        self.assertEqual(steps.handed, [])
        steps.service.next_start = started
        bridge.requests.append(GAME_ID)
        until(lambda: self.bound(backend))

    def test_a_click_while_busy_is_consumed_and_answered_by_the_status_only(self):
        steps = Steps()
        release = threading.Event()

        def wait(check):
            while not release.is_set():
                check()
                time.sleep(.02)
            return types.SimpleNamespace(slot=2), steps.runtime
        steps.service.next_start = wait
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(lambda: backend.states()[-1:] == [('waiting', '')])
        bridge.requests += [late.CREATE_ID, GAME_ID]
        until(lambda: not bridge.requests)
        self.assertEqual(len(steps.opened), 1)
        release.set()
        until(lambda: self.bound(backend))
        self.assertEqual(len([entry for entry in steps.opened if entry != 'closed']), 1)

    def rooms(self, steps):
        return len([entry for entry in steps.opened if entry != 'closed'])

    def test_the_left_request_frees_the_room_and_a_second_create_binds_the_same_game_again(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: self.bound(backend))
        self.assertEqual(steps.published, [steps.service])
        # The player left the lobby, the adapter unbound the room (unbind-room answered 1) and the menu says so.
        bridge.requests.append(late.LEFT_ID)
        until(lambda: backend.states()[-1] == ('idle', ''))
        # The room is closed now, not when the game exits: directory entry, lobby service and overlay are gone.
        self.assertIn('closed', steps.opened)
        self.assertFalse(join.bound or join.hosting or join.restart)
        self.assertNotIn('closed', [state for state, _ in backend.states()])
        self.assertTrue(join.thread.is_alive())
        # A second lobby in the same game process runs like the first.
        bridge.requests.append(late.CREATE_ID)
        until(lambda: len([1 for kind, _ in backend.events if kind == 'late_join_bound']) == 2)
        self.assertEqual((self.rooms(steps), steps.handed), (2, [2, 2]))
        self.assertEqual(backend.states()[-5:], [('consent', ''), ('verifying', ''), ('connecting', ''), ('binding', ''), ('in_lobby', '')])
        self.assertTrue(join.bound)
        self.assertEqual(self.restarts, [])

    def test_a_join_after_a_hosted_lobby_works_as_well(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: self.bound(backend))
        bridge.requests.append(late.LEFT_ID)
        until(lambda: backend.states()[-1] == ('idle', ''))
        bridge.requests.append(GAME_ID)
        until(lambda: len([1 for kind, _ in backend.events if kind == 'late_join_bound']) == 2)
        self.assertEqual(steps.opened[-1], (GAME_ID, 'Player'))
        self.assertTrue(join.bound and not join.hosting)

    def test_a_room_connection_that_closes_without_the_request_frees_the_room_the_same_way(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(lambda: self.bound(backend))
        steps.service.failure = LobbyError('crossplay_lobby_closed')
        until(lambda: backend.states()[-1] == ('failed', 'host_left'))
        self.assertIn('closed', steps.opened)
        self.assertFalse(join.bound)
        self.assertEqual(self.restarts, [])
        steps.service.failure = None
        bridge.requests.append(late.CREATE_ID)
        until(lambda: len([1 for kind, _ in backend.events if kind == 'late_join_bound']) == 2)
        self.assertEqual(self.rooms(steps), 2)

    def test_a_room_pump_that_stopped_while_the_game_keeps_running_frees_the_room(self):
        # The game's room channel closed (the player left the lobby); the "left" request may come later or never.
        steps = Steps()
        steps.runtime.closed = False
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: self.bound(backend))
        time.sleep(.6)
        self.assertEqual(backend.states()[-1], ('in_lobby', ''))
        steps.runtime.closed = True
        until(lambda: backend.states()[-1] == ('idle', ''))
        self.assertIn('closed', steps.opened)
        steps.runtime.closed = False
        bridge.requests.append(late.CREATE_ID)
        until(lambda: len([1 for kind, _ in backend.events if kind == 'late_join_bound']) == 2)
        # The late "left" of the first room, arriving in the second one, would end that second room: the script
        # sends it within five seconds of the unbind, long before a new room can be bound, so it is consumed in idle.

    def test_what_outlives_a_room_is_closed_with_the_game_process_not_with_the_room(self):
        steps = Steps()
        steps.close = Mock()
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: self.bound(backend))
        bridge.requests.append(late.LEFT_ID)
        until(lambda: backend.states()[-1] == ('idle', ''))
        steps.close.assert_not_called()
        join.close()
        steps.close.assert_called_once_with()

    def test_every_late_room_of_one_game_process_gets_the_same_gold_process_service(self):
        import crossplay_lobby
        steps = late.Steps(Backend(), Path('root'))
        self.assertIsInstance(steps.gold, crossplay_lobby.GoldProcessService)
        self.assertIs(steps.gold, steps.gold)
        steps.close()
        with self.assertRaises(LobbyError):
            steps.gold.room(lambda: None)
        import inspect
        source = inspect.getsource(late.Steps)
        self.assertEqual(source.count('late=True, gold_service=self.gold)'), 4)
        self.assertNotIn('late=True)', source)

    def test_an_unexpected_failure_in_a_live_room_frees_it_and_keeps_its_code_for_the_history(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: self.bound(backend))
        steps.confirmed = Mock(side_effect=KeyError('boom'))
        until(lambda: backend.states()[-1] == ('failed', 'connection_lost'))
        self.assertEqual(backend.details()[-1], 'late_join_KeyError')
        self.assertIn('closed', steps.opened)
        self.assertTrue(join.thread.is_alive())

    def test_a_left_request_without_a_room_is_consumed_and_changes_nothing(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, late.LEFT_ID)
        until(lambda: not bridge.requests)
        time.sleep(.4)
        self.assertEqual((backend.states(), steps.opened), ([], []))

    def test_a_process_that_stays_bound_still_gets_its_restart(self):
        # An older adapter, or unbind-room answered 0: no "left" request comes; the panel of the bound game asks
        # for the restart instead, and the launcher agrees to it also after the room ended.
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(lambda: self.bound(backend))
        steps.service.failure = LobbyError('crossplay_lobby_closed')
        until(lambda: backend.states()[-1] == ('failed', 'host_left'))
        self.assertFalse(join.restart)
        bridge.requests.append(late.RESTART_ID)
        until(lambda: backend.states()[-1] == ('restarting', ''))
        self.assertTrue(join.restart)
        self.assertEqual(self.restarts, [1])
        # While the restart is pending nothing else starts.
        bridge.requests.append(late.CREATE_ID)
        until(lambda: not bridge.requests)
        time.sleep(.4)
        self.assertEqual(self.rooms(steps), 1)

    def test_a_restart_request_during_a_live_lobby_closes_the_room_first(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: self.bound(backend))
        bridge.requests.append(late.RESTART_ID)
        until(lambda: backend.states()[-1] == ('restarting', ''))
        self.assertIn('closed', steps.opened)
        self.assertTrue(join.restart)

    def test_a_gold_host_that_stays_bound_asks_for_the_restart_through_the_lock_file(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
        until(lambda: self.bound(backend))
        steps.service.failure = LobbyError('crossplay_lobby_closed')
        until(lambda: backend.states()[-1] == ('failed', 'host_left'))
        bridge.locks.append((late.RESTART_LOCK, 2))
        until(lambda: backend.states()[-1] == ('restarting', ''))
        self.assertEqual(self.restarts, [1])
        # A real lock without a room is consumed and ignored.
        steps2 = Steps()
        backend2, game2, bridge2, join2 = self.run_join(steps2, late.CREATE_ID)
        until(lambda: self.bound(backend2))
        steps2.service.failure = LobbyError('crossplay_lobby_closed')
        until(lambda: backend2.states()[-1] == ('failed', 'host_left'))
        bridge2.locks.append(('Maps\\Skirmish\\x', 2))
        until(lambda: not bridge2.locks)
        self.assertEqual(backend2.states()[-1], ('failed', 'host_left'))

    def test_a_game_that_does_not_exit_after_the_restart_answer_is_not_restarted_later(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps, GAME_ID)
        until(lambda: self.bound(backend))
        steps.service.failure = LobbyError('crossplay_lobby_closed')
        until(lambda: backend.states()[-1] == ('failed', 'host_left'))
        with unittest.mock.patch.object(late, 'RESTART_SECONDS', .2):
            bridge.requests.append(late.RESTART_ID)
            until(lambda: backend.states()[-2:] == [('restarting', ''), ('idle', '')])
        self.assertFalse(join.restart)

    def test_reserved_ids_are_no_lobby_ids(self):
        self.assertIsNone(late.create_index('0' * 30 + '09'))
        self.assertIsNone(late.create_index('1' + '0' * 31))
        self.assertIsNone(late.create_index(late.RESTART_ID))
        self.assertIsNone(late.create_index(late.CANCEL_ID))
        self.assertIsNone(late.create_index(late.LEFT_ID))
        self.assertEqual(late.create_index(late.CREATE_ID), 0)
        self.assertEqual((late.RESTART_ID, late.CANCEL_ID, late.LEFT_ID), ('0' * 31 + '1', '0' * 31 + '2', '0' * 31 + '3'))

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

    def test_a_game_that_ends_stops_the_thread(self):
        steps = Steps()
        backend, game, bridge, join = self.run_join(steps)
        game.ended = True
        join.thread.join(timeout=5)
        self.assertFalse(join.thread.is_alive())
        self.assertEqual(steps.opened, [])

    def test_the_handoff_is_taken_when_the_game_deleted_it_and_a_leftover_never_blocks_the_next_one(self):
        import tempfile
        import crossplay_session
        with tempfile.TemporaryDirectory() as folder:
            for suffix in ('Profiles', 'THE SETTLERS 7 - History Edition'):
                profile = Path(folder) / 'LocalData/ProfileRoot' / suffix
                profile.mkdir(parents=True)
                handle = profile / crossplay_session.HANDOFF_NAME
                steps = late.Steps(Backend(), Path(folder))
                handle.write_text('room')
                self.assertFalse(steps.taken(handle))
                # Without a path (game start, before a hand-over): whatever an earlier room left in the profile.
                self.assertTrue(steps.withdraw())
                self.assertTrue(steps.taken(handle))
                handle.write_text('room')
                steps.withdraw(handle)
                self.assertTrue(steps.taken(handle))
                self.assertFalse(steps.withdraw(handle))  # nothing left: no error

    def test_publish_turns_on_the_listing_of_the_lobby_service(self):
        listing = Mock()
        late.Steps(Backend(), Path('root')).publish(types.SimpleNamespace(listing=listing))
        listing.publish.assert_called_once_with()
        late.Steps(Backend(), Path('root')).publish(types.SimpleNamespace())  # a guest has no listing


class BrokerWatchTests(unittest.TestCase):
    """rc4.18-dev.20: the broker's drop reasons and frame counts reach weplay-online.jsonl as codes."""
    class Log:
        def __init__(self):
            self.rows = []

        def write(self, kind, **fields):
            self.rows.append(dict(fields, kind=kind))

    class Broker:
        def __init__(self):
            self.members, self.connections, self.relayed, self.retired = {}, {}, 7, False
            self.dropped = []

        def _drop(self, connection):
            if connection.sock not in self.connections:
                return
            self.connections.pop(connection.sock)
            self.dropped.append(connection.slot)
            if connection.authenticated:
                self.retired = True
                self.members.pop(connection.slot, None)
                for other in tuple(self.members.values()):
                    if not other.output:
                        self._drop(other)

        def _reject(self, connection):
            self._drop(connection)

        def fail(self, connection, error):
            try:
                raise error
            except (ValueError, OSError):
                self._reject(connection)

    def make(self):
        from crossplay_broker import Connection
        broker, log, now = self.Broker(), self.Log(), [10.0]
        members = []
        for slot in (1, 2):
            connection = Connection(object(), '127.0.0.%d' % (slot + 1), 0.0, slot=slot, authenticated=True)
            broker.members[slot] = broker.connections[connection.sock] = connection
            members.append(connection)
        return broker, log, now, members, late.BrokerWatch(broker, log, clock=lambda: now[0])

    def test_a_rejected_host_names_the_reason_and_the_cascade(self):
        broker, log, now, (host, guest), watch = self.make()
        guest.output.extend(b'x' * 3000)
        host.sequence_in, guest.sequence_out = 40, 39
        watch.flush()
        broker.fail(host, ValueError('Room fanout would exceed a bound'))
        broker._drop(guest)
        watch.flush(final=True)
        rows = [(r['kind'], r.get('t'), r.get('code'), r.get('slot')) for r in log.rows]
        self.assertIn(('broker', 'stat', 'i40-o0-q0', 1), rows)
        self.assertIn(('broker', 'stat', 'i0-o39-q2', 2), rows)
        self.assertIn(('broker', 'reject', 'broker_fanout_budget', 1), rows)
        self.assertIn(('broker', 'drop', 'broker_closed', 2), rows)
        self.assertEqual(rows[-1], ('broker', 'end', 'retired', None))
        self.assertEqual(log.rows[-1]['players'], 7)
        self.assertEqual(broker.dropped, [1, 2])

    def test_codes_samples_and_failures_stay_bounded(self):
        broker, log, now, (host, guest), watch = self.make()
        self.assertEqual(late.broker_reason(None), 'broker_auth_timeout')
        self.assertEqual(late.broker_reason(ConnectionResetError(10054, 'reset')), 'broker_os_10054')
        self.assertEqual(late.broker_reason(ValueError('Invalid room frame')), 'broker_bad_frame')
        self.assertEqual(late.broker_reason(KeyError('x')), 'broker_keyerror')
        watch.flush(); count = len(log.rows)
        now[0] += 1; watch.flush()
        self.assertEqual(len(log.rows), count)  # not due yet
        now[0] += 5; watch.flush()
        self.assertEqual(len(log.rows), count)  # due, but nothing changed
        host.sequence_in = 3; now[0] += 5; watch.flush()
        self.assertEqual(len(log.rows), count + 2)
        broker.members = None  # a broken broker never breaks the room loop
        now[0] += 5; watch.flush(); watch.flush(final=True)
        for row in log.rows:
            self.assertTrue(late.LOG_TEXT.fullmatch(row.get('code') or 'x'))

    def test_the_host_room_writes_the_watch_into_the_online_log(self):
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / 'LocalData').mkdir()
            log = late.OnlineLog(folder)
            broker, _, now, (host, guest), _ = self.make()
            watch = late.BrokerWatch(broker, log, clock=lambda: now[0])
            broker.fail(guest, ConnectionAbortedError(10053, 'aborted'))
            watch.flush(final=True)
            rows = [json.loads(line) for line in (Path(folder) / 'LocalData' / late.LOG_NAME).read_text().splitlines()]
            self.assertIn({'kind': 'broker', 't': 'reject', 'code': 'broker_os_10053', 'slot': 2, 'players': 1},
                          [{k: v for k, v in r.items() if k != 'time'} for r in rows])


class SteadyOverlayTests(unittest.TestCase):
    """rc4.18-dev.18: a helper call that ran past its 15 s while the game loaded its map ended the room."""
    class Overlay:
        def __init__(self):
            self.calls, self.answers, self.living, self.closed = 0, [], True, False
            self.address, self.host = '10.144.3.1', True

        def alive(self):
            return self.living

        def snapshot(self, wait_for_initial_state=False):
            self.calls += 1
            answer = self.answers.pop(0) if self.answers else ('eth', {'10.144.3.2': 'relay'})
            if isinstance(answer, BaseException):
                raise answer
            return answer

        def close(self):
            self.closed = True

    def make(self):
        now = [100.0]
        inner = self.Overlay()
        return inner, late.SteadyOverlay(inner, clock=lambda: now[0]), now

    def test_reads_the_overlay_at_most_every_two_seconds_and_passes_everything_else_through(self):
        inner, steady, now = self.make()
        first = steady.snapshot()
        now[0] += 1.9
        self.assertIs(steady.snapshot(), first)
        self.assertEqual(inner.calls, 1)
        now[0] += 0.2
        steady.snapshot()
        self.assertEqual(inner.calls, 2)
        self.assertEqual((steady.address, steady.host), ('10.144.3.1', True))
        steady.close()
        self.assertTrue(inner.closed)

    def test_a_slow_helper_keeps_the_last_verified_state_for_a_while_then_fails(self):
        import subprocess
        inner, steady, now = self.make()
        verified = steady.snapshot()
        for _ in range(3):
            now[0] += 10
            inner.answers.append(subprocess.TimeoutExpired('WePlay.WindowsHelper.exe', 15))
            self.assertIs(steady.snapshot(), verified)
        now[0] += 16  # 46 s since the last verified state
        inner.answers.append(subprocess.TimeoutExpired('WePlay.WindowsHelper.exe', 15))
        with self.assertRaises(subprocess.TimeoutExpired):
            steady.snapshot()

    def test_a_late_state_file_counts_as_slow_but_a_reported_error_does_not(self):
        from easytier_elevation import StateDelayed
        from internet_room import InternetError
        inner, steady, now = self.make()
        verified = steady.snapshot()
        now[0] += 10
        inner.answers.append(StateDelayed('internet_disconnected'))
        self.assertIs(steady.snapshot(), verified)
        now[0] += 10
        inner.answers.append(InternetError('internet_disconnected'))
        with self.assertRaises(InternetError):
            steady.snapshot()

    def test_a_peer_missing_for_a_moment_keeps_its_connection_and_a_lost_one_goes(self):
        inner, steady, now = self.make()
        steady.snapshot()
        for seconds, expected in ((3, {'10.144.3.2': 'relay'}), (10, {'10.144.3.2': 'relay'}), (10, {})):
            now[0] += seconds
            inner.answers.append(('eth', {}))
            self.assertEqual(steady.snapshot(), ('eth', expected))

    def test_a_hanging_check_does_not_stop_the_thread_that_relays_the_guests(self):
        import threading
        import time
        inner, steady, now = self.make()
        verified = steady.snapshot()
        go = threading.Event()
        self.addCleanup(go.set)
        inner.snapshot = lambda: (go.wait(10), ('eth', {'10.144.3.3': 'p2p'}))[1]
        now[0] += 3
        begun = time.monotonic()
        for _ in range(20):
            self.assertIs(steady.snapshot(), verified)
        self.assertLess(time.monotonic() - begun, 2)
        go.set()
        steady._check['thread'].join(5)
        self.assertIn('10.144.3.3', steady.snapshot()[1])

    def test_without_a_verified_state_a_dead_overlay_or_a_real_error_is_raised_at_once(self):
        import subprocess
        inner, steady, now = self.make()
        inner.answers.append(subprocess.TimeoutExpired('helper', 15))
        with self.assertRaises(subprocess.TimeoutExpired):
            steady.snapshot()
        steady.snapshot()
        now[0] += 3
        inner.answers.append(ValueError('internet_disconnected'))
        with self.assertRaises(ValueError):
            steady.snapshot()
        # A dead overlay is read every time (no cached answer hides it).
        inner.living = False
        before = inner.calls
        steady.snapshot(); steady.snapshot()
        self.assertEqual(inner.calls, before + 2)


class DiskWarmerTests(unittest.TestCase):
    """rc4.18-dev.15: a sleeping hard disk made 30 of the 37 s of a lobby start; the warmer reads ahead, never writes."""
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT'))
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        for name, size in (('Runtime/easytier/easytier-core.exe', 3 * 1024 * 1024 + 5), ('Launcher/a.py', 10),
                           ('Runtime/dotnet/sub/helper.dll', 8192), ('Base/Bin/game.exe', 99)):
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'x' * size)

    def test_reads_every_file_of_the_lobby_start_folders_only(self):
        warmer = late.DiskWarmer(self.root)
        before = {path: path.stat().st_mtime_ns for path in self.root.rglob('*') if path.is_file()}
        names = sorted(path.relative_to(self.root).as_posix() for path in warmer.files())
        self.assertEqual(names, ['Launcher/a.py', 'Runtime/dotnet/sub/helper.dll', 'Runtime/easytier/easytier-core.exe'])
        self.assertEqual(warmer.warm(), 3 * 1024 * 1024 + 5 + 10 + 8192)
        self.assertEqual({path: path.stat().st_mtime_ns for path in self.root.rglob('*') if path.is_file()}, before)
        # A copy without the folders (or no copy at all) is simply nothing to read.
        self.assertEqual(late.DiskWarmer(self.root / 'missing').warm(), 0)

    @unittest.skipUnless(os.name == 'nt', 'unbuffered reads are a Windows API')
    def test_keep_awake_read_bypasses_the_cache_without_changing_files(self):
        self.assertTrue(late.DiskWarmer(self.root).awake())
        self.assertFalse(late.DiskWarmer(self.root / 'missing').awake())

    def test_no_full_read_while_an_attempt_runs_and_the_thread_ends_with_the_game(self):
        now = [0.0]
        busy = [True]
        alive = [True]
        warmer = late.DiskWarmer(self.root, busy=lambda: busy[0], alive=lambda: alive[0], clock=lambda: now[0])
        warmer.awake = lambda: None
        warmer.stop.wait = lambda seconds: alive.__setitem__(0, False) if now[0] >= 1000 else now.__setitem__(0, now[0] + 100)
        thread = threading.Thread(target=warmer._run)
        thread.start(); thread.join(5)
        self.assertEqual(warmer.reads, 0)
        busy[0] = False; alive[0] = True; now[0] = 0.0
        thread = threading.Thread(target=warmer._run)
        thread.start(); thread.join(5)
        # At once, then every WARM_SECONDS (300): 0, 300, 600, 900.
        self.assertEqual(warmer.reads, 4)

    def test_late_join_starts_and_stops_its_warmer(self):
        game = SimpleNamespace(poll=lambda: None)
        join = late.LateJoin(SimpleNamespace(state=self.root, emit=lambda *a, **k: None), self.root, game,
                             SimpleNamespace(set_status=lambda *a: None, take_request=lambda: None),
                             name='Player', steps=SimpleNamespace(withdraw=lambda: None))
        self.assertIsNotNone(join.warmer)
        join.start(); join.close()
        self.assertFalse(join.warmer.thread.is_alive())
        self.assertIsNone(late.LateJoin(SimpleNamespace(state=self.root, emit=lambda *a, **k: None), self.root, game,
                                        None, name='Player', steps=SimpleNamespace(), warm=False).warmer)


class OnlineLogTests(unittest.TestCase):
    """A failed join or an ended room can be read afterwards (owner request 2026-12-20)."""
    def setUp(self):
        import tempfile
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        (self.root / 'LocalData').mkdir()

    def rows(self, name=late.LOG_NAME):
        import json
        return [json.loads(line) for line in (self.root / 'LocalData' / name).read_text(encoding='utf-8').splitlines()]

    def test_only_states_codes_slots_and_counts_are_written(self):
        log = late.OnlineLog(self.root)
        log.write('session', state='failed', reason='lobby_gone', detail='directory_join_unavailable')
        log.write('lobby', t='joined', slot=2, code=None, name='Player Two', token='secret')
        log.write('note', code='has spaces and @mail')
        rows = self.rows()
        self.assertEqual([row['kind'] for row in rows], ['session', 'lobby', 'note'])
        self.assertEqual(rows[0]['detail'], 'directory_join_unavailable')
        self.assertEqual({k: v for k, v in rows[1].items() if k != 'time'}, {'kind': 'lobby', 't': 'joined', 'slot': 2})
        self.assertNotIn('code', rows[2])
        self.assertNotIn('Player', (self.root / 'LocalData' / late.LOG_NAME).read_text(encoding='utf-8'))

    def test_a_full_log_moves_aside_and_a_missing_folder_writes_nothing(self):
        log = late.OnlineLog(self.root)
        (self.root / 'LocalData' / late.LOG_NAME).write_text('x' * (late.LOG_LIMIT + 1), encoding='utf-8')
        log.write('note', code='first_after_rotation')
        self.assertEqual([row['code'] for row in self.rows()], ['first_after_rotation'])
        self.assertTrue((self.root / 'LocalData' / 'weplay-online.1.jsonl').is_file())
        late.OnlineLog(self.root / 'missing').write('note', code='x')
        self.assertFalse((self.root / 'missing').exists())

    def test_the_end_of_a_room_and_its_reason_are_logged(self):
        steps = Steps()
        backend, game, bridge = Backend(), Game(), Bridge()
        join = late.LateJoin(backend, self.root, game, bridge, name='Host', steps=steps,
                             settings=lambda: (True, ''), remember_restart=lambda: None)
        for name, value in (('CONFIRM_SECONDS', .05), ('LOST_SECONDS', .3)):
            patcher = unittest.mock.patch.object(late, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        join.start()
        self.addCleanup(join.close)
        bridge.requests.append(late.CREATE_ID)
        until(lambda: any(kind == 'late_join_bound' for kind, _ in backend.events))
        bridge.requests.append(late.LEFT_ID)
        until(lambda: backend.states()[-1] == ('idle', ''))
        self.assertIn('room_left', backend.details())
        until(lambda: any(row['kind'] == 'room_end' for row in self.rows()))
        ends = [row for row in self.rows() if row['kind'] == 'room_end']
        self.assertEqual([row['reason'] for row in ends], ['room_left'])
        states = [row['state'] for row in self.rows() if row['kind'] == 'session']
        self.assertEqual(states[:2], ['consent', 'verifying'])
        self.assertIn('in_lobby', states)


if __name__ == '__main__':
    unittest.main()
