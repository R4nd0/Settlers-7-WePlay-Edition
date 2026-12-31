"""Public crossplay lobby: seat routing, control protocol and waiting room.

Real loopback sockets stand in for the overlay (no VPN, no game). The end-to-end
case uses the real room broker and two simulated native WPX2 launches.
"""
from contextlib import ExitStack
import hashlib
import hmac
import ipaddress
from pathlib import Path
import re
import socket
import subprocess
import sys
import time
import types
import unittest
from unittest.mock import MagicMock, Mock, patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools/gold'), str(ROOT / 'tools/installer')]
import crossplay_content  # noqa: E402
import crossplay_lobby as lobby  # noqa: E402
from crossplay_broker import HEADER, PINS  # noqa: E402
from internet_room import Room  # noqa: E402

HOST, GUEST = '127.0.0.1', '127.0.0.9'
CONTENT = hashlib.sha256(b'catalog').digest()


def free_port():
    with socket.socket() as probe:
        probe.bind(('127.0.0.1', 0))
        return probe.getsockname()[1]


def overlay(host):
    own = HOST if host else GUEST
    peer = GUEST if host else HOST
    room = types.SimpleNamespace(network=ipaddress.IPv4Network('127.0.0.0/24'), coordinator=HOST)
    result = types.SimpleNamespace(host=host, crossplay=True, address=own, device_name='WePlay-test',
                                   room=room, alive=lambda: True)
    result.peers = {peer: 'p2p'}
    result.snapshot = lambda: (types.SimpleNamespace(address=own, prefix_length=24, name='WePlay-test'), dict(result.peers))
    return result


def until(predicate, *pumps, seconds=5):
    deadline = time.monotonic() + seconds
    while True:
        for pump in pumps:
            pump()
        value = predicate()
        if value:
            return value
        if time.monotonic() > deadline:
            raise AssertionError('bounded test deadline exceeded')
        time.sleep(.002)


class Fixture(unittest.TestCase):
    def setUp(self):
        self.stack = ExitStack()
        self.port = free_port()
        self.stack.enter_context(patch.object(lobby, 'PORT', self.port))
        self.stack.enter_context(patch.object(lobby, 'pin_interface', lambda sock, interface: None))
        self.addCleanup(self.stack.close)


class PrefaceTests(unittest.TestCase):
    def test_kind_slot_and_token_are_bounded(self):
        token = bytes(range(32))
        self.assertEqual(len(lobby.preface(lobby.SEAT, 2, token)), lobby.PREFACE.size)
        for kind, slot, value in ((lobby.CONTROL, 1, token), (lobby.SEAT, 0, token), (3, 1, token),
                                  (lobby.SEAT, 9, token), (lobby.SEAT, 1, token[:31])):
            with self.assertRaises(lobby.LobbyError):
                lobby.preface(kind, slot, value)

    def test_map_positions_put_the_host_first(self):
        self.assertEqual(lobby.map_slots(1, 3), (1, 2, 3))
        self.assertEqual(lobby.map_slots(2, 3), (2, 1, 3))
        self.assertEqual(lobby.map_slots(3, 3), (2, 3, 1))

    def test_any_edition_mix_starts_with_two_to_eight_players(self):
        for editions in ([1, 2], [2, 1, 3, 3], [2, 3], [2, 2], [3, 3], [1, 1], [1, 1, 1, 1],
                         [1, 2, 3, 2, 3], [3, 1, 1, 2, 3, 1], [2] * 7, [1, 2, 3, 1, 2, 3, 1, 2]):
            self.assertTrue(lobby.startable(editions), editions)
        for editions in ([], [1], [2], [1, 2, 3] * 3):
            self.assertFalse(lobby.startable(editions), editions)


class InvitationTests(unittest.TestCase):
    def test_round_trip_and_tampering(self):
        room = Room('a' * 32, 'b' * 64, '10.203.77.0/24')
        control = bytes(range(1, 33))
        token = lobby.invitation(room, control, CONTENT)
        self.assertTrue(token.startswith('weplayx2.'))
        self.assertEqual(lobby.parse_invitation(token), (room, control, CONTENT))
        for bad in (token + 'A', token.replace('weplayx2.', 'weplayx1.'), 'weplayx2.!', None):
            with self.assertRaises(lobby.LobbyError):
                lobby.parse_invitation(bad)


def released(tag):
    """crossplay_lobby.py exactly as a release shipped it."""
    root = Path(__file__).resolve().parents[1]
    shown = subprocess.run(['git', '-C', str(root), 'show', tag + ':tools/installer/crossplay_lobby.py'], capture_output=True)
    if shown.returncode:
        raise unittest.SkipTest(tag + ' is not in this checkout')
    module = types.ModuleType('crossplay_lobby_' + re.sub(r'\W', '_', tag))
    module.__file__ = str(root / 'tools/installer/crossplay_lobby.py')
    exec(compile(shown.stdout.decode('utf-8'), module.__file__, 'exec'), module.__dict__)
    return module


class RosterTests(unittest.TestCase):
    def roster(self, edition=2, capacity=4):
        return lobby.Roster(edition=edition, name='Host', content=CONTENT, map_path=r'Maps\Skirmish\m', capacity=capacity)

    def hello(self, edition, name, content=CONTENT):
        return {'t': 'hello', 'v': lobby.PROTOCOL, 'edition': edition, 'name': name, 'content': content.hex()}

    def test_open_seats_are_taken_in_the_lowest_free_slot_and_leaving_keeps_the_others(self):
        roster = lobby.Roster(edition=2, name='Host', content=CONTENT, map_path=r'Maps\Skirmish\m', capacity=4, seats=3)
        first = roster.join(None, self.hello(1, 'Gold'))
        second = roster.join(None, self.hello(3, 'Steam'))
        self.assertEqual((first.slot, second.slot), (2, 3))
        with self.assertRaisesRegex(lobby.LobbyError, 'full'):
            roster.join(None, self.hello(2, 'Late'))
        roster.leave(2)
        self.assertEqual(sorted(roster.members), [1, 3])  # the others do not move
        again = roster.join(None, self.hello(2, 'Late'))
        self.assertEqual(again.slot, 2)
        public = roster.public()
        self.assertEqual((public['seats'], public['startable']), (3, False))
        for seats in (1, 5, True, 0):
            with self.assertRaises(lobby.LobbyError):
                lobby.Roster(edition=2, name='Host', content=CONTENT, map_path=r'Maps\Skirmish\m', seats=seats)

    def test_any_edition_hosts_and_slots_follow_join_order(self):
        for host in (1, 2, 3):
            roster = self.roster(host)
            a = roster.join(None, dict(self.hello(1, 'A'), gold_rooms=True))
            b = roster.join(None, dict(self.hello(3, 'B'), gold_rooms=True))
            self.assertEqual((a.slot, b.slot), (2, 3))
            self.assertEqual([m['edition'] for m in roster.public()['members']], [host, 1, 3])

    def test_an_older_version_never_shares_a_gold_hosts_room_with_a_second_gold(self):
        new = lambda edition, name: dict(self.hello(edition, name), gold_rooms=True)
        old_text, new_text = 'crossplay_content_changed', 'crossplay_lobby_version'
        for code, *order in ((old_text, self.hello(1, 'A')), (old_text, new(1, 'A'), self.hello(2, 'B')),
                             (new_text, self.hello(2, 'A'), new(1, 'B')), (old_text, dict(self.hello(1, 'A'), gold_rooms=1))):
            roster = self.roster(1)
            for message in order[:-1]:
                roster.join(None, message)
            before = dict(roster.members)
            with self.assertRaisesRegex(lobby.LobbyError, code):
                roster.join(None, order[-1])
            self.assertEqual(roster.members, before)  # nobody moves, the seat stays free
            self.assertEqual(roster.join(None, new(2, 'C')).slot, len(order) + 1)
        roster = self.roster(1)  # without a second Gold, and at a History host, older versions play as before
        roster.join(None, self.hello(2, 'A')); roster.join(None, self.hello(3, 'B'))
        roster = self.roster(2)
        roster.join(None, self.hello(1, 'A')); roster.join(None, self.hello(1, 'B'))

    def test_rc4_20_and_this_version_share_every_room_without_a_second_gold(self):
        old = released('rc4.20')
        self.assertFalse(hasattr(old, 'GOLD_ROOMS'))
        def launch(edition):
            return types.SimpleNamespace(edition=edition, key=b'k' * 32, native_identity=b'i' * 16, content=CONTENT)
        for host in (1, 2, 3):
            for guests in ((2,), (3,), (2, 3)) if host == 1 else ((1,), (1, 2), (1, 1), (3, 2)):
                for mine, theirs, word in ((old, lobby, {'gold_rooms': True}), (lobby, old, {})):
                    roster = mine.Roster(edition=host, name='Host', content=CONTENT, map_path=r'Maps\m')
                    for n, edition in enumerate(guests, 2):
                        member = roster.join(None, dict(self.hello(edition, f'P{n}'), renames=True, **word))
                        self.assertEqual(member.slot, n)
                        extra = {'gold_host': host == 1} if mine is lobby else {}
                        start = mine.start_message(member, launch=launch(edition), session=b's' * 16, generation=4, host_slot=1,
                            map_path=r'Maps\m', map_slots_=(1, 2, 3), capacity=4, seat=b't' * 32, **extra)
                        self.assertNotIn('gold_rooms', start)
                        self.assertEqual(theirs.parse_start(start, edition=edition, content=CONTENT)['slot'], n)
                    self.assertTrue(theirs.valid_roster(roster.public()))
        # What a refused rc4.20 player reads: a code its launcher knows.
        self.assertEqual(old.refusal_code('crossplay_content_changed'), 'crossplay_content_changed')
        self.assertEqual(old.refusal_code('crossplay_lobby_version'), 'crossplay_lobby_refused')

    def test_only_a_gold_hosts_start_message_to_a_gold_guest_carries_the_word(self):
        for host in (True, False):
            for edition in (1, 2, 3):
                launch = types.SimpleNamespace(edition=edition, key=b'k' * 32, native_identity=b'i' * 16, content=CONTENT)
                message = lobby.start_message(lobby.Member(2, edition, 'B'), launch=launch, session=b's' * 16, generation=4,
                    host_slot=1, map_path=r'Maps\m', map_slots_=(1, 2), capacity=4, seat=b't' * 32, gold_host=host)
                self.assertEqual('gold_rooms' in message, host and edition == 1)
                lobby.parse_start(message, edition=edition, content=CONTENT)

    def test_join_refusals(self):
        roster = self.roster(capacity=3)
        for message, code in ((self.hello(2, 'A', bytes(32)), 'crossplay_content_changed'),
                              (self.hello(4, 'A'), 'crossplay_lobby_invalid'),
                              (self.hello(2, 'H\u00e9'), 'crossplay_lobby_invalid'),
                              (dict(self.hello(2, 'A'), v=1), 'crossplay_lobby_invalid'),
                              (self.hello(2, 'Host'), 'crossplay_lobby_name_taken')):
            with self.assertRaisesRegex(lobby.LobbyError, code):
                roster.join(None, message)
        roster.join(None, self.hello(1, 'A'))
        roster.join(None, self.hello(3, 'B'))
        with self.assertRaisesRegex(lobby.LobbyError, 'crossplay_lobby_full'):
            roster.join(None, self.hello(3, 'C'))

    def test_as_many_humans_as_the_map_has_castles(self):
        for capacity in range(2, 9):
            roster = self.roster(capacity=capacity)
            for index in range(capacity - 1):
                roster.join(None, self.hello(1 + index % 3, f'P{index}'))
            with self.assertRaisesRegex(lobby.LobbyError, 'full'):
                roster.join(None, self.hello(1, 'P9'))
            self.assertEqual(len(roster.freeze()), capacity)
        for capacity in (1, 9):
            with self.assertRaises(lobby.LobbyError):
                self.roster(capacity=capacity)

    def test_open_seats_are_taken_and_left_in_any_order_up_to_eight(self):
        for seats in (5, 6, 7, 8):
            roster = lobby.Roster(edition=1, name='Host', content=CONTENT, map_path='WIPMaps\\Skirmish\\WP_Example (4vs4)', capacity=seats, seats=seats)
            for index in range(2, seats + 1):
                self.assertEqual(roster.join(None, self.hello(2, f'P{index}')).slot, index)
            for slot in (seats, 3, 5):
                roster.leave(slot)
            free = sorted({seats, 3, 5})
            self.assertEqual([roster.join(None, self.hello(3, f'N{slot}')).slot for slot in free], free)
            with self.assertRaisesRegex(lobby.LobbyError, 'full'):
                roster.join(None, self.hello(1, 'P9'))
            self.assertTrue(lobby.valid_roster(roster.public()) and roster.public()['full'])
        for capacity, seats in ((8, 9), (6, 7), (9, 9)):
            with self.assertRaises(lobby.LobbyError):
                lobby.Roster(edition=1, name='Host', content=CONTENT, map_path='Maps\\Skirmish\\a', capacity=capacity, seats=seats)

    def test_leave_keeps_slots_dense_and_host_stays(self):
        roster = self.roster()
        roster.join(None, self.hello(1, 'A'))
        roster.join(None, self.hello(3, 'B'))
        self.assertIsNone(roster.leave(1))
        self.assertEqual(roster.leave(2).name, 'A')
        self.assertEqual([(m['slot'], m['name']) for m in roster.public()['members']], [(1, 'Host'), (2, 'B')])

    def test_freeze_needs_two_players_of_any_edition_then_generations_advance(self):
        roster = self.roster(2)
        with self.assertRaisesRegex(lobby.LobbyError, 'editions'):
            roster.freeze()
        roster.join(None, self.hello(3, 'B'))
        self.assertEqual(len(roster.freeze()), 2)
        roster.reopen(map_path=roster.map_path)
        roster.join(None, self.hello(1, 'A'))
        self.assertEqual(len(roster.freeze()), 3)
        self.assertEqual(roster.generation, 2)
        with self.assertRaises(lobby.LobbyError):
            roster.join(None, self.hello(1, 'C'))
        roster.reopen(map_path=r'Maps\Skirmish\other')
        roster.freeze()
        self.assertEqual((roster.generation, roster.map_path), (3, r'Maps\Skirmish\other'))
        with self.assertRaises(lobby.LobbyError):
            roster.reopen(map_path='C:/escape')

    def test_start_message_round_trip_and_checks(self):
        member = lobby.Member(2, 3, 'B')
        launch = types.SimpleNamespace(edition=3, key=b'k' * 32, native_identity=b'i' * 16, content=CONTENT)
        message = lobby.start_message(member, launch=launch, session=b's' * 16, generation=4, host_slot=1,
                                      map_path=r'Maps\m', map_slots_=(1, 2), capacity=4, seat=b't' * 32)
        values = lobby.parse_start(message, edition=3, content=CONTENT)
        self.assertEqual((values['slot'], values['map_slots'], values['seat']), (2, (1, 2), b't' * 32))
        for bad in (dict(message, edition=2), dict(message, key='00' * 32), dict(message, map_path='..\\x'),
                    dict(message, content='11' * 32)):
            with self.assertRaises(lobby.LobbyError):
                lobby.parse_start(bad, edition=3, content=CONTENT)


class ChannelTests(unittest.TestCase):
    def pair(self):
        listener = socket.socket()
        listener.bind(('127.0.0.1', 0))
        listener.listen(1)
        client = socket.create_connection(listener.getsockname(), timeout=2)
        server, _ = listener.accept()
        listener.close()
        left, right = lobby.Channel(client), lobby.Channel(server)
        self.addCleanup(left.close)
        self.addCleanup(right.close)
        return left, right

    def test_messages_round_trip_in_order(self):
        left, right = self.pair()
        for index in range(100):
            left.send({'t': 'n', 'i': index})
        got = []
        until(lambda: len(got) == 100, left.pump, lambda: got.extend(right.pump()))
        self.assertEqual([m['i'] for m in got], list(range(100)))

    def test_pings_are_hidden_and_silence_closes(self):
        left, right = self.pair()
        left.spoke -= left.PING_SECONDS
        left.pump()
        got = []
        until(lambda: right.heard > left.spoke - 1 and not left.output, left.pump, lambda: got.extend(right.pump()))
        self.assertEqual(got, [])
        self.assertFalse(right.closed)
        right.heard -= right.SILENCE_SECONDS + 1
        right.pump()
        self.assertTrue(right.closed)

    def test_oversized_or_malformed_frames_close(self):
        for raw in ((lobby.MAX_MESSAGE + 1).to_bytes(4, 'big'), (3).to_bytes(4, 'big') + b'[1]',
                    (0).to_bytes(4, 'big')):
            left, right = self.pair()
            left.sock.sendall(raw)
            until(lambda: right.closed, right.pump)
        left, _ = self.pair()
        with self.assertRaises(lobby.LobbyError):
            left.send({'t': 'x', 'data': 'y' * lobby.MAX_MESSAGE})


class PeerIsolationTests(unittest.TestCase):
    """One peer that leaves, or never reads, costs only its own connection: the host's room goes on."""
    def host(self):
        owner = object.__new__(lobby.LobbyHost)
        owner.roster = lobby.Roster(edition=1, name='Host', content=CONTENT, map_path=lobby.ROOM_MAPS[0], seats=3)
        owner.gateway = types.SimpleNamespace(pump=lambda: None, take_controls=lambda: [], release_route=lambda slot: None)
        owner.unidentified, owner.events, owner.room, owner.launches, owner.held_starts = [], [], None, {}, {}
        owner.closed, owner.open_seats, owner.deferred, owner.chosen, owner.removed = False, False, False, None, []
        return owner

    def channels(self):
        left, right = socket.socketpair()
        result = lobby.Channel(left, GUEST), lobby.Channel(right, HOST)
        for channel in result:
            self.addCleanup(channel.close)
        return result

    def hello(self, **change):
        return {'t': 'hello', 'v': lobby.PROTOCOL, 'edition': 2, 'name': 'Guest', 'content': CONTENT.hex(), **change}

    def test_a_guest_that_says_hello_and_closes_leaves_the_room_running(self):
        for change in ({}, {'content': 'f' * 64}, {'name': 'Host'}):
            with self.subTest(change=change):
                owner = self.host()
                server, client = self.channels()
                client.send(self.hello(**change))
                client.pump()
                client.close()
                owner.unidentified.append((server, time.monotonic() + 15))
                until(lambda: not owner.unidentified, owner.pump)
                self.assertEqual((list(owner.roster.members), owner.roster.state), ([1], 'open'))
                self.assertTrue(server.closed)

    def test_a_member_that_never_reads_loses_only_its_own_seat(self):
        owner = self.host()
        stuck, _ = self.channels()
        reader, client = self.channels()
        owner.roster.join(stuck, self.hello(name='Stuck'))
        owner.roster.join(reader, self.hello(name='Reader'))
        stuck.output += b'x' * lobby.MAX_OUTPUT
        owner._broadcast()
        self.assertTrue(stuck.closed)
        self.assertFalse(reader.closed)
        owner.pump()
        self.assertEqual([m.name for m in owner.roster.members.values()], ['Host', 'Reader'])

    def test_a_deeply_nested_message_and_a_free_text_code_do_no_harm(self):
        server, client = self.channels()
        raw = b'[' * lobby.MAX_MESSAGE
        client.sock.sendall(len(raw).to_bytes(4, 'big') + raw)
        until(lambda: server.closed, server.pump)
        self.assertEqual(lobby.member_code('crossplay_content_changed'), 'crossplay_content_changed')
        for value in (None, 7, ['x'], 'free text', 'x' * 65):
            self.assertEqual(lobby.member_code(value), 'crossplay_launch_failed')


    def test_a_second_player_with_the_default_name_gets_a_number(self):
        roster = lobby.Roster(edition=1, name='LocalPlayer', content=CONTENT, map_path=lobby.ROOM_MAPS[0], seats=4)
        with self.assertRaisesRegex(lobby.LobbyError, 'crossplay_lobby_name_taken'):
            roster.join(None, self.hello(name='LocalPlayer'))  # an older launcher plays under the name it sent
        members = [roster.join(None, self.hello(name='LocalPlayer', renames=True)) for _ in range(2)]
        self.assertEqual([m.name for m in members], ['LocalPlayer 2', 'LocalPlayer 3'])
        self.assertEqual({m.asked for m in members}, {'LocalPlayer'})
        self.assertEqual(lobby.numbered_name('A' * 24, {'A' * 24}), 'A' * 22 + ' 2')

    def test_a_refused_older_gold_leaves_the_seated_players_alone(self):
        owner = self.host()
        seated, seated_client = self.channels()
        owner.roster.join(seated, self.hello(name='Seated', gold_rooms=True))
        server, client = self.channels()
        client.send(self.hello(edition=1, name='Older'))
        client.pump()
        owner.unidentified.append((server, time.monotonic() + 15))
        until(lambda: not owner.unidentified, owner.pump)
        self.assertEqual(client.pump(), [{'t': 'refused', 'code': 'crossplay_content_changed'}])
        self.assertEqual(([m.name for m in owner.roster.members.values()], owner.roster.state), (['Host', 'Seated'], 'open'))
        self.assertFalse(seated.closed or seated_client.closed)
        self.assertEqual(owner.roster.join(None, self.hello(edition=1, name='Newer', gold_rooms=True)).slot, 3)

    def test_a_gold_guest_of_an_older_gold_host_stops_with_a_text(self):
        for host_edition, own, word, starts in ((1, 1, False, False), (1, 1, True, True), (2, 1, False, True), (1, 2, False, True)):
            for start_first in (True, False):
                with self.subTest(host=host_edition, own=own, word=word, start_first=start_first):
                    host, client = self.channels()
                    guest = object.__new__(lobby.LobbyGuest)
                    guest.channel, guest.closed, guest.roster, guest.edition, guest.content = client, False, None, own, CONTENT
                    launch = types.SimpleNamespace(edition=own, key=b'k' * 32, native_identity=b'i' * 16, content=CONTENT)
                    start = lobby.start_message(lobby.Member(2, own, 'B'), launch=launch, session=b's' * 16, generation=4,
                        host_slot=1, map_path=r'Maps\m', map_slots_=(1, 2), capacity=4, seat=b't' * 32, gold_host=word)
                    roster = lobby.Roster(edition=host_edition, name='Host', content=CONTENT, map_path=r'Maps\m').public()
                    for message in (start, roster) if start_first else (roster, start):
                        host.send(message)
                    host.pump()
                    events = []
                    until(lambda: len(events) >= 2, lambda: events.extend(guest.pump()))
                    self.assertEqual({e['t'] for e in events}, {'roster', 'start' if starts else 'refused'})
                    if not starts:
                        self.assertEqual(events[-1]['code'], 'crossplay_lobby_version')

    def test_the_guest_takes_only_well_formed_rosters_and_known_refusals(self):
        host, client = self.channels()
        guest = object.__new__(lobby.LobbyGuest)
        guest.channel, guest.closed, guest.roster = client, False, None
        good = dict(self.host().roster.public(), you=2)
        odd = {'edition': float('nan')}, {'capacity': float('nan')}, {'members': []}, {'members': 5}, {'map': None}, \
            {'state': 'x'}, {'members': [dict(slot=1, edition=1, name=['x'])]}
        for change in odd:
            host.send(dict(good, **change))
        host.send(dict(good, later='field', members=[dict(good['members'][0], later=float('nan'))]))
        host.send({'t': 'abort', 'code': float('nan')})
        host.send({'t': 'refused', 'code': 'crossplay_lobby_full'})
        host.send({'t': 'refused', 'code': 'some text'})
        host.pump()
        events = []
        until(lambda: len(events) >= 5, lambda: events.extend(guest.pump()))
        # Only the edition of the roster itself is no field of it; everything unknown is left out.
        self.assertEqual(events, [good, good, {'t': 'abort', 'code': 'crossplay_launch_failed'},
                                  {'t': 'refused', 'code': 'crossplay_lobby_full'},
                                  {'t': 'refused', 'code': 'crossplay_lobby_refused'}])

    def test_a_removed_player_does_not_come_back_at_once(self):
        owner = self.host()
        first, _ = self.channels()
        owner.roster.join(first, self.hello())
        owner.kick(2)
        owner.pump()
        for peer, name, refused in ((GUEST, 'Other', True), ('127.0.0.8', 'Guest', True), ('127.0.0.8', 'Other', False)):
            channel = types.SimpleNamespace(peer=peer)
            self.assertIs(owner._was_removed(channel, self.hello(name=name)), refused)
        with patch.object(lobby.time, 'monotonic', return_value=time.monotonic() + lobby.KICK_SECONDS + 1):
            self.assertFalse(owner._was_removed(types.SimpleNamespace(peer=GUEST), self.hello()))


class GatewayTests(Fixture):
    def test_idle_connections_of_one_peer_leave_room_for_the_others(self):
        host = overlay(True)
        host.peers['127.0.0.8'] = 'p2p'
        control = bytes(range(1, 33))
        gateway = lobby.LobbyGateway(host, control_token=control)
        self.addCleanup(gateway.close)
        for _ in range(lobby.MAX_PENDING):
            idle = socket.create_connection(('127.0.0.1', self.port), timeout=2, source_address=(GUEST, 0))
            self.addCleanup(idle.close)
            gateway.pump()
        until(lambda: len(gateway.pending) == lobby.PEER_PENDING, gateway.pump)
        other = socket.create_connection(('127.0.0.1', self.port), timeout=2, source_address=('127.0.0.8', 0))
        self.addCleanup(other.close)
        other.sendall(lobby.preface(lobby.CONTROL, 0, control))
        controls = until(gateway.take_controls, gateway.pump)
        self.assertEqual(controls[0][1], '127.0.0.8')
        controls[0][0].close()

    def test_control_and_seat_streams_share_one_port(self):
        host = overlay(True)
        control = bytes(range(1, 33))
        gateway = lobby.LobbyGateway(host, control_token=control)
        self.addCleanup(gateway.close)
        broker = socket.socket()
        broker.bind(('127.0.0.1', 0))
        broker.listen(2)
        self.addCleanup(broker.close)
        seat = bytes(range(2, 34))
        gateway.route(3, seat, broker.getsockname()[1])
        channel = lobby.connect_control(overlay(False), control)
        self.addCleanup(channel.close)
        controls = until(gateway.take_controls, gateway.pump)
        self.assertEqual(controls[0][1], GUEST)
        controls[0][0].close()
        stream = socket.create_connection(('127.0.0.1', self.port), timeout=2, source_address=(GUEST, 0))
        self.addCleanup(stream.close)
        stream.sendall(lobby.preface(lobby.SEAT, 3, seat) + b'payload')
        broker.settimeout(5)
        accepted = []
        until(lambda: accepted or None, gateway.pump,
              lambda: accepted.append(broker.accept()) if not accepted else None)
        upstream, address = accepted[0]
        self.addCleanup(upstream.close)
        self.assertEqual(address[0], '127.0.0.4')  # the broker sees seat 3's loopback address
        upstream.settimeout(.01)
        data = bytearray()

        def read():
            try:
                data.extend(upstream.recv(64))
            except socket.timeout:
                pass
        until(lambda: bytes(data) == b'payload', gateway.pump, read)
        self.assertEqual(gateway.seat_peers(), {3: GUEST})

    def test_wrong_tokens_unobserved_peers_and_duplicates_are_closed_alone(self):
        host = overlay(True)
        gateway = lobby.LobbyGateway(host, control_token=bytes(range(1, 33)), preface_seconds=2)
        self.addCleanup(gateway.close)
        broker = socket.socket()
        broker.bind(('127.0.0.1', 0))
        broker.listen(4)
        self.addCleanup(broker.close)
        gateway.route(2, b'\x07' * 32, broker.getsockname()[1])
        cases = ((GUEST, lobby.preface(lobby.SEAT, 2, b'\x08' * 32)),
                 (GUEST, lobby.preface(lobby.CONTROL, 0, b'\x08' * 32)),
                 (GUEST, lobby.preface(lobby.SEAT, 5, b'\x07' * 32)),
                 (GUEST, b'XXXX' + lobby.preface(lobby.SEAT, 2, b'\x07' * 32)[4:]),
                 ('127.0.0.10', lobby.preface(lobby.SEAT, 2, b'\x07' * 32)))
        for source, data in cases:
            sock = socket.create_connection(('127.0.0.1', self.port), timeout=2, source_address=(source, 0))
            self.addCleanup(sock.close)
            sock.sendall(data)
            sock.settimeout(.01)

            def closed():
                try:
                    return sock.recv(1) == b''
                except socket.timeout:
                    return False
                except OSError:
                    return True
            until(closed, gateway.pump, seconds=4)
        self.assertFalse(gateway.closed)
        self.assertEqual(gateway.bridges, {})
        self.assertEqual(gateway.take_controls(), [])

    def test_tunnel_loss_closes_everything(self):
        host = overlay(True)
        gateway = lobby.LobbyGateway(host, control_token=bytes(range(1, 33)))
        host.alive = lambda: False
        with self.assertRaises(lobby.GatewayError):
            gateway.pump()
        self.assertTrue(gateway.closed)

    def test_seat_gateway_accepts_only_its_game_address(self):
        guest = overlay(False)
        seat = lobby.SeatGateway(guest, slot=2, token=b'\x05' * 32)
        self.addCleanup(seat.close)
        wrong = socket.create_connection(('127.0.0.1', seat.port), timeout=2, source_address=('127.0.0.2', 0))
        self.addCleanup(wrong.close)
        with self.assertRaises(lobby.GatewayError):
            until(lambda: False, seat.pump, seconds=2)
        self.assertTrue(seat.closed)


class FakeCatalog:
    digest = CONTENT

    def verify(self, root, edition):
        return CONTENT

    def admitted_files(self, edition):
        return ()


class EndToEndTests(Fixture):
    """Host lobby + guest lobby + real room broker; two simulated native launches."""
    def hello_frame(self, binding, count):
        body = (bytes((binding.edition, count, binding.host_slot, 0)) + binding.generation.to_bytes(4, 'little')
                + PINS[binding.edition] + binding.content + binding.identity)
        frame = HEADER.pack(b'WPX2', 2, 1, binding.session, 1, binding.slot, 0, 0, len(body)) + body
        return frame + hmac.digest(binding.key, frame, 'sha256')

    def test_waiting_room_start_and_authenticated_room_over_the_gateway(self):
        services = []

        def local_services(resources, root, edition, name, launch, session):
            service = Mock()
            service.pump.return_value = None
            services.append((edition, name))
            ports = dict(gold_auth_port=40001, gold_config_port=40002) if edition == 1 else {}
            return service, ports
        self.stack.enter_context(patch.object(crossplay_content, 'Catalog', FakeCatalog))
        self.stack.enter_context(patch.object(lobby, '_local_services', local_services))
        self.stack.enter_context(patch('platform_standalone.load', return_value=None))
        host = lobby.LobbyHost(Path('host'), FakeCatalog(), edition=1, name='GoldHost',
                               map_path=r'Maps\Skirmish\s04_m06_Monhaim_Valley', overlay=overlay(True))
        self.addCleanup(host.close)
        events = []

        def host_pump():
            events.extend(host.pump())
        guest = lobby.LobbyGuest(Path('guest'), FakeCatalog(), edition=2, name='UbiGuest', overlay=overlay(False),
                                 control_token=host.control_token, content=CONTENT)
        self.addCleanup(guest.close)
        seen = []
        until(lambda: any(e['t'] == 'roster' and len(e['members']) == 2 for e in seen),
              host_pump, lambda: seen.extend(guest.pump()))
        roster = [e for e in seen if e['t'] == 'roster'][-1]
        self.assertEqual((roster['you'], roster['startable']), (2, True))
        binding = host.start()
        self.assertEqual((binding.edition, binding.slot, binding.map_slots), (1, 1, (1, 2)))
        start = until(lambda: next((e for e in seen if e['t'] == 'start'), None),
                      host_pump, lambda: seen.extend(guest.pump()))
        remote = guest.prepare(start['values'])
        guest.report(True)
        self.assertEqual((remote.edition, remote.slot, remote.generation, remote.session),
                         (2, 2, binding.generation, binding.session))
        self.assertEqual(sorted(services), [(1, 'GoldHost'), (2, 'UbiGuest')])
        # Simulated native launches: host game straight to the broker, guest game
        # to its loopback seat entrance. Both authenticate end to end.
        games = []
        for item, source in ((binding, '127.0.0.2'), (remote, '127.0.0.3')):
            sock = socket.create_connection(('127.0.0.1', item.port), timeout=3, source_address=(source, 0))
            self.addCleanup(sock.close)
            sock.sendall(self.hello_frame(item, 2))
            sock.settimeout(.01)
            games.append([sock, bytearray()])

        def read():
            for sock, data in games:
                try:
                    data.extend(sock.recv(4096))
                except socket.timeout:
                    pass
        until(lambda: all(len(data) >= HEADER.size for _, data in games), host_pump, read, seconds=10)
        for _, data in games:
            magic, version, kind = HEADER.unpack_from(data)[:3]
            self.assertEqual((magic, kind), (b'WPX2', 2))  # 'connected' from the broker
        self.assertEqual(len(host.room.broker.members), 2)
        until(lambda: any(e['t'] == 'launched' and e['slot'] == 2 for e in events), host_pump, guest.pump)
        host.end_room()
        self.assertIsNone(host.room)
        self.assertEqual(host.roster.state, 'open')

    def test_open_seats_start_the_host_at_once_and_each_guest_when_it_joins(self):
        def local_services(resources, root, edition, name, launch, session):
            service = Mock()
            service.pump.return_value = None
            ports = dict(gold_auth_port=40001, gold_config_port=40002) if edition == 1 else {}
            return service, ports
        self.stack.enter_context(patch.object(crossplay_content, 'Catalog', FakeCatalog))
        self.stack.enter_context(patch.object(lobby, '_local_services', local_services))
        self.stack.enter_context(patch('platform_standalone.load', return_value=None))
        host = lobby.LobbyHost(Path('host'), FakeCatalog(), edition=3, name='SteamHost',
                               map_path=r'Maps\Skirmish\s04_m06_Monhaim_Valley', overlay=overlay(True), seats=3)
        self.addCleanup(host.close)
        # The room and the host's launch exist before anybody joined.
        binding = host.open_binding
        self.assertEqual((binding.edition, binding.slot, binding.map_slots, binding.capacity), (3, 1, (1, 2, 3), 4))
        self.assertEqual(host.room.broker.free_seats(), [2, 3])
        with self.assertRaisesRegex(lobby.LobbyError, 'started'):
            host.start()
        events = []

        def host_pump():
            events.extend(host.pump())
        guests = []
        for edition, name in ((2, 'UbiGuest'), (1, 'GoldGuest')):
            guest = lobby.LobbyGuest(Path('guest'), FakeCatalog(), edition=edition, name=name, overlay=overlay(False),
                                     control_token=host.control_token, content=CONTENT)
            self.addCleanup(guest.close)
            seen = []
            start = until(lambda: next((e for e in seen if e['t'] == 'start'), None),
                          host_pump, lambda: seen.extend(guest.pump()))
            guests.append((guest, guest.prepare(start['values'])))
            guest.report(True)
        self.assertEqual([(b.edition, b.slot, b.session, b.generation) for _, b in guests],
                         [(2, 2, binding.session, 1), (1, 3, binding.session, 1)])
        self.assertEqual(host.room.broker.free_seats(), [])
        # Simulated native launches authenticate; the roster goes out when the last seat is in.
        games = []
        for item, source in ((binding, '127.0.0.2'), (guests[0][1], '127.0.0.3'), (guests[1][1], '127.0.0.4')):
            sock = socket.create_connection(('127.0.0.1', item.port), timeout=3, source_address=(source, 0))
            self.addCleanup(sock.close)
            sock.sendall(self.hello_frame(item, 3))
            sock.settimeout(.01)
            games.append([sock, bytearray()])

        def read():
            for sock, data in games:
                try:
                    data.extend(sock.recv(4096))
                except socket.timeout:
                    pass
        until(lambda: all(len(data) >= HEADER.size for _, data in games), host_pump, read, seconds=10)
        self.assertTrue(host.room.broker.roster_sent)
        # Roster growth: the lobby stays open for further guests until the host's START closes it.
        host_pump()
        self.assertEqual(host.roster.state, 'open')
        self.assertEqual(host.lock(), 3)
        self.assertEqual(host.roster.state, 'running')
        host.end_room()
        self.assertEqual(host.roster.state, 'closed')

    def test_the_roster_goes_out_with_the_first_guest_and_the_hosts_start_closes_the_room(self):
        def local_services(resources, root, edition, name, launch, session):
            service = Mock()
            service.pump.return_value = None
            return service, {}
        self.stack.enter_context(patch.object(crossplay_content, 'Catalog', FakeCatalog))
        self.stack.enter_context(patch.object(lobby, '_local_services', local_services))
        self.stack.enter_context(patch('platform_standalone.load', return_value=None))
        host = lobby.LobbyHost(Path('host'), FakeCatalog(), edition=3, name='SteamHost',
                               map_path=r'Maps\Skirmish\s04_m06_Monhaim_Valley', overlay=overlay(True), seats=4)
        self.addCleanup(host.close)
        binding = host.open_binding
        with self.assertRaisesRegex(lobby.LobbyError, 'lock_refused'):
            host.lock()  # alone
        events = []

        def host_pump():
            events.extend(host.pump())
        guest = lobby.LobbyGuest(Path('guest'), FakeCatalog(), edition=2, name='UbiGuest', overlay=overlay(False),
                                 control_token=host.control_token, content=CONTENT)
        self.addCleanup(guest.close)
        seen = []
        start = until(lambda: next((e for e in seen if e['t'] == 'start'), None), host_pump, lambda: seen.extend(guest.pump()))
        guest_binding = guest.prepare(start['values'])
        guest.report(True)
        games = []
        for item, source in ((binding, '127.0.0.2'), (guest_binding, '127.0.0.3')):
            sock = socket.create_connection(('127.0.0.1', item.port), timeout=3, source_address=(source, 0))
            self.addCleanup(sock.close)
            sock.sendall(self.hello_frame(item, 4))
            sock.settimeout(.01)
            games.append([sock, bytearray()])
        until(lambda: len(host.room.broker.members) == 2, host_pump)

        def read():
            for sock, data in games:
                try:
                    data.extend(sock.recv(4096))
                except socket.timeout:
                    pass
        # No lock needed: both games get the roster for the two humans as soon as both are connected.
        until(lambda: all(len(data) >= HEADER.size + 40 + 2 * 52 for _, data in games), host_pump, read, seconds=10)
        self.assertTrue(host.room.broker.roster_sent)
        self.assertEqual(host.roster.state, 'open')
        self.assertEqual(host.lock(), 2)
        self.assertEqual((host.roster.seats, host.roster.state), (2, 'running'))
        self.assertEqual(host.lock(), 2)  # asked again (its first answer was late): the same answer
        # The host takes its START back: the seats are free again, and the next START closes the room once more.
        self.assertTrue(host.unlock())
        self.assertEqual((host.roster.seats, host.roster.state), (4, 'open'))
        self.assertFalse(host.unlock())
        self.assertEqual(host.lock(), 2)
        # Once the host's game entered the world there is no way back.
        host.room.broker.started = True
        self.assertFalse(host.unlock())

    def test_a_room_without_a_map_starts_its_guests_at_once_with_the_hosts_map(self):
        def local_services(resources, root, edition, name, launch, session):
            service = Mock()
            service.pump.return_value = None
            return service, {}
        self.stack.enter_context(patch.object(crossplay_content, 'Catalog', FakeCatalog))
        self.stack.enter_context(patch.object(lobby, '_local_services', local_services))
        self.stack.enter_context(patch('platform_standalone.load', return_value=None))
        host = lobby.LobbyHost(Path('host'), FakeCatalog(), edition=3, name='SteamHost',
                               map_path=lobby.HOST_CHOICE_MAP, overlay=overlay(True), seats=4)
        self.addCleanup(host.close)
        binding = host.open_binding
        self.assertEqual((binding.map_path, binding.capacity, len(binding.map_slots)), (lobby.HOST_CHOICE_MAP, 4, 4))
        events = []

        def host_pump():
            events.extend(host.pump())
        # The host's game reports its map from its lobby: only then can anybody join (the lobby is listed then).
        self.assertFalse(host.map_chosen)
        with self.assertRaisesRegex(lobby.LobbyError, 'lock_refused'):
            host.choose_map(lobby.HOST_CHOICE_MAP, 3)
        self.assertTrue(host.choose_map(r'Maps\Skirmish\s00_m04_Amber_Coast', 3))
        self.assertFalse(host.choose_map(r'Maps\Skirmish\s00_m07_Boiling_Point', 2))  # a repeated report is ignored
        self.assertTrue(host.map_chosen)
        self.assertEqual((host.roster.seats, host.roster.capacity, host.roster.map_path),
                         (3, 3, r'Maps\Skirmish\s00_m04_Amber_Coast'))
        guest = lobby.LobbyGuest(Path('guest'), FakeCatalog(), edition=2, name='UbiGuest', overlay=overlay(False),
                                 control_token=host.control_token, content=CONTENT)
        self.addCleanup(guest.close)
        seen = []
        # The map is known: the guest gets its start message at once (roster growth, no lock needed).
        start = until(lambda: next((e for e in seen if e['t'] == 'start'), None), host_pump, lambda: seen.extend(guest.pump()))
        values = start['values']
        self.assertEqual((values['map_path'], values['map_slots'], values['capacity']),
                         (r'Maps\Skirmish\s00_m04_Amber_Coast', (1, 2, 3), 3))
        with self.assertRaisesRegex(lobby.LobbyError, 'lock_refused'):
            host.lock()  # no roster yet: the games have not connected
        guest_binding = guest.prepare(values)
        guest.report(True)
        # Each game says the seat count of its own binding, as the adapter does (len(MAP_SLOTS)): the host bound all
        # four seats it offered, the guest the three of the map (lab run join-full-2: the broker refused the guest).
        self.assertEqual((len(binding.map_slots), len(guest_binding.map_slots)), (4, 3))
        for item, source in ((binding, '127.0.0.2'), (guest_binding, '127.0.0.3')):
            sock = socket.create_connection(('127.0.0.1', item.port), timeout=3, source_address=(source, 0))
            self.addCleanup(sock.close)
            sock.sendall(self.hello_frame(item, len(item.map_slots)))
        until(lambda: host.room.broker.roster_sent, host_pump)
        self.assertEqual(host.lock(), 2)
        self.assertEqual((host.roster.seats, host.roster.state, host.roster.map_path), (2, 'running', r'Maps\Skirmish\s00_m04_Amber_Coast'))
        self.assertEqual(host.lock(), 2)  # asked again (its first answer was late): the same answer

    def test_the_hosts_map_decides_how_many_of_the_eight_seats_the_room_keeps(self):
        self.stack.enter_context(patch.object(crossplay_content, 'Catalog', FakeCatalog))
        self.stack.enter_context(patch.object(lobby, '_local_services', lambda *a, **k: (Mock(pump=Mock(return_value=None)), {})))
        self.stack.enter_context(patch('platform_standalone.load', return_value=None))
        for players in range(2, 9):
            host = lobby.LobbyHost(Path('host'), FakeCatalog(), edition=2, name='Host', map_path=lobby.HOST_CHOICE_MAP,
                                   overlay=overlay(True), capacity=lobby.MAX_HUMANS, seats=lobby.MAX_HUMANS)
            self.addCleanup(host.close)
            self.assertEqual((host.open_binding.capacity, host.open_binding.map_slots), (8, tuple(range(1, 9))))
            for wrong in (1, 9):
                with self.assertRaisesRegex(lobby.LobbyError, 'lock_refused'):
                    host.choose_map('WIPMaps\\Skirmish\\WP_Example (4vs4)', wrong)
            self.assertTrue(host.choose_map('WIPMaps\\Skirmish\\WP_Example (4vs4)', players))
            self.assertEqual((host.roster.seats, host.map_capacity, host.map_slots, host.room.broker.bound),
                             (players, players, tuple(range(1, players + 1)), players))
            host.close()

    def test_seats_given_to_computer_players_make_the_lobby_full(self):
        import crossplay_directory
        roster = lobby.Roster(edition=2, name='Host', content=CONTENT, map_path='Maps\\Skirmish\\a', capacity=4, seats=4)
        listing = crossplay_directory.LobbyListing('Round')
        guest = {'t': 'hello', 'v': lobby.PROTOCOL, 'edition': 1, 'name': 'Guest', 'content': CONTENT.hex()}

        def row():
            listing.update(roster.public())
            return tuple(listing.rows()[0][key] for key in ('state', 'players', 'capacity', 'free_slots'))
        self.assertEqual(row(), ('open', 1, 4, 3))
        for places, expected in ((2, ('open', 1, 2, 1)), (1, ('full', 1, 2, 0)), (0, ('full', 1, 2, 0))):
            roster.places = places
            self.assertEqual(row(), expected)
        with self.assertRaisesRegex(lobby.LobbyError, 'crossplay_lobby_full'):
            roster.join(None, dict(guest))
        roster.places = 2
        roster.join(None, dict(guest))
        self.assertEqual(row(), ('full', 2, 2, 0))
        roster.places = 4
        self.assertEqual(row(), ('open', 2, 4, 2))
        # Eight castles: five seats for people, the others are computer players or closed.
        roster = lobby.Roster(edition=2, name='Host', content=CONTENT, map_path='Maps\\Skirmish\\a', capacity=8, seats=8)
        self.assertEqual(row(), ('open', 1, 8, 7))
        roster.places = 5
        self.assertEqual(row(), ('open', 1, 5, 4))
        for index in range(4):
            roster.join(None, dict(guest, name='G%d' % index))
        self.assertEqual(row(), ('full', 5, 5, 0))

    def test_a_room_without_a_map_refuses_joins_until_the_host_reported_its_map(self):
        def local_services(resources, root, edition, name, launch, session):
            service = Mock()
            service.pump.return_value = None
            return service, {}
        self.stack.enter_context(patch.object(crossplay_content, 'Catalog', FakeCatalog))
        self.stack.enter_context(patch.object(lobby, '_local_services', local_services))
        self.stack.enter_context(patch('platform_standalone.load', return_value=None))
        host = lobby.LobbyHost(Path('host'), FakeCatalog(), edition=3, name='SteamHost',
                               map_path=lobby.HOST_CHOICE_MAP, overlay=overlay(True), seats=4)
        self.addCleanup(host.close)
        self.assertIsNone(host._invite(CONTENT))  # LAN: no invitation either
        guest = lobby.LobbyGuest(Path('guest'), FakeCatalog(), edition=2, name='UbiGuest', overlay=overlay(False),
                                 control_token=host.control_token, content=CONTENT)
        self.addCleanup(guest.close)
        seen = []

        def guest_pump():
            try:
                seen.extend(guest.pump())
            except lobby.LobbyError as error:
                seen.append({'t': 'error', 'code': str(error)})
        until(lambda: any(e['t'] in ('refused', 'error') for e in seen), host.pump, guest_pump)
        self.assertEqual(len(host.roster.members), 1)

    def test_a_guest_that_leaves_before_the_room_is_full_frees_its_seat_for_the_next_one(self):
        def local_services(resources, root, edition, name, launch, session):
            service = Mock()
            service.pump.return_value = None
            return service, {}
        self.stack.enter_context(patch.object(crossplay_content, 'Catalog', FakeCatalog))
        self.stack.enter_context(patch.object(lobby, '_local_services', local_services))
        self.stack.enter_context(patch('platform_standalone.load', return_value=None))
        host = lobby.LobbyHost(Path('host'), FakeCatalog(), edition=2, name='UbiHost',
                               map_path=r'Maps\Skirmish\s04_m06_Monhaim_Valley', overlay=overlay(True), seats=3)
        self.addCleanup(host.close)
        events = []

        def host_pump():
            events.extend(host.pump())
        first = lobby.LobbyGuest(Path('g'), FakeCatalog(), edition=3, name='One', overlay=overlay(False),
                                 control_token=host.control_token, content=CONTENT)
        seen = []
        until(lambda: any(e['t'] == 'start' for e in seen), host_pump, lambda: seen.extend(first.pump()))
        self.assertEqual(host.room.broker.free_seats(), [3])
        first.close()
        until(lambda: host.room.broker.free_seats() == [2, 3], host_pump)
        self.assertEqual(sorted(host.roster.members), [1])
        second = lobby.LobbyGuest(Path('g'), FakeCatalog(), edition=3, name='Two', overlay=overlay(False),
                                  control_token=host.control_token, content=CONTENT)
        self.addCleanup(second.close)
        seen = []
        start = until(lambda: next((e for e in seen if e['t'] == 'start'), None), host_pump,
                      lambda: seen.extend(second.pump()))
        self.assertEqual(start['values']['slot'], 2)



class GoldLateIdentityTests(unittest.TestCase):
    """A late-bound Gold room logs in with the plain identity of the running game; the room name stays the display name."""
    def service_name(self, late):
        gold = MagicMock()
        with patch('crossplay_host.gold_service_class', return_value=gold):
            lobby._local_services(ExitStack(), Path('root'), 1, 'Alice', types.SimpleNamespace(key=b'k' * 32, native_identity=b'i' * 16),
                                  b's' * 16, **({'late': True} if late else {}))
        return gold.call_args.kwargs['name']

    def test_gold_late_service_uses_the_plain_identity_only_when_late(self):
        self.assertEqual(self.service_name(True), 'WePlayGoldLocal')
        self.assertEqual(self.service_name(False), 'Alice')

    def test_owners_pass_the_late_flag_to_their_local_services(self):
        for owner_class in (lobby.LobbyHost, lobby.LobbyGuest):
            late = owner_class.__new__(owner_class)
            late.late = True
            late.gold_service = keeper = object()
            plain = owner_class.__new__(owner_class)
            plain.late = False
            # A late-bound seat also names the Gold service of its game process (kept across rooms).
            self.assertEqual(late._late(), {'late': True, 'gold': keeper})
            self.assertEqual(plain._late(), {})


class FakeGoldService:
    """The surface of gold_session.GoldSessionService the process service uses."""
    ports = iter(range(40000, 50000, 2))

    def __init__(self):
        self.auth_port, self.config_port = next(self.ports), next(self.ports)
        self.adapter = types.SimpleNamespace(registered=False, events={})
        self.gatherings = types.SimpleNamespace(records={'room': 1})
        self.probes = types.SimpleNamespace(jobs=['probe'])
        self.closed, self.pumps, self.fail = False, 0, False

    def pump(self, timeout=0):
        if self.fail:
            raise OSError('socket gone')
        self.pumps += 1

    def summary(self):
        return {'closed': self.closed}

    def close(self):
        self.closed = True

    def __enter__(self):
        return self

    def __exit__(self, *_args):
        self.close()


def wait_for(condition, seconds=5):
    deadline = time.monotonic() + seconds
    while not condition():
        if time.monotonic() > deadline:
            raise AssertionError('bounded test deadline exceeded')
        time.sleep(.005)


class GoldProcessServiceTests(unittest.TestCase):
    """Gold re-bind: the adapter takes the next room only on the ports the account logged in with."""
    def setUp(self):
        self.created = []
        self.keeper = lobby.GoldProcessService(interval=.001)
        self.addCleanup(self.keeper.close)

    def create(self):
        self.created.append(FakeGoldService())
        return self.created[-1]

    def test_the_service_of_a_logged_in_game_keeps_its_two_ports_for_every_room_and_is_pumped_between_rooms(self):
        first = self.keeper.room(self.create)
        service = self.created[0]
        self.assertEqual((first.auth_port, first.config_port), (service.auth_port, service.config_port))
        wait_for(lambda: service.pumps > 3)
        first.pump(0)  # the room pump only checks the view; it does not pump the kept service itself
        service.adapter.registered = True  # the game logged in through it
        # The room ends: its registrations go, the login service stays open and keeps answering the game.
        first.close()
        first.close()
        self.assertFalse(service.closed)
        self.assertEqual((service.gatherings.records, service.probes.jobs), ({}, []))
        between = service.pumps
        wait_for(lambda: service.pumps > between + 3)
        with self.assertRaises(ValueError):
            first.pump(0)
        # The next room of the same game process: the same service, the same two ports in its handoff.
        service.gatherings.records['old'] = 1
        second = self.keeper.room(self.create)
        self.assertEqual(len(self.created), 1)
        self.assertEqual((second.auth_port, second.config_port), (first.auth_port, first.config_port))
        self.assertEqual(service.gatherings.records, {})
        second.pump(0)
        third = self.keeper.room(self.create)
        self.assertEqual((third.auth_port, len(self.created)), (first.auth_port, 1))

    def test_a_service_nobody_logged_in_through_is_replaced_for_the_next_room(self):
        # The first attempt ended before the login: the adapter binds afresh and the game logs in with the new
        # room's secret, which only a new service knows.
        first = self.keeper.room(self.create)
        first.close()
        second = self.keeper.room(self.create)
        self.assertEqual(len(self.created), 2)
        self.assertTrue(self.created[0].closed)
        self.assertFalse(self.created[1].closed)
        self.assertNotEqual(second.auth_port, first.auth_port)
        with self.assertRaises(ValueError):
            first.pump(0)

    def test_one_failed_pump_does_not_cost_a_logged_in_game_its_login_service(self):
        # Dev.13 gave the service up at the first exception; the next Gold room then got new ports, which the
        # adapter refuses for a game that keeps its login: no later lobby of that game could bind.
        view = self.keeper.room(self.create)
        service = self.created[0]
        service.adapter.registered = True
        service.fail = True
        time.sleep(.05)
        service.fail = False
        before = service.pumps
        wait_for(lambda: service.pumps > before + 3)
        self.assertFalse(self.keeper.failed)
        view.pump(0)
        view.close()
        again = self.keeper.room(self.create)
        self.assertEqual((len(self.created), again.auth_port, again.config_port), (1, view.auth_port, view.config_port))

    def test_a_login_service_that_is_gone_asks_for_a_restart_instead_of_new_ports(self):
        view = self.keeper.room(self.create)
        service = self.created[0]
        service.adapter.events = {'login_answered': 1}  # logged in, not yet registered: the game still keeps it
        self.assertTrue(self.keeper.login_seen())
        self.keeper.FAILURES = 5
        service.fail = True
        wait_for(lambda: self.keeper.failed)
        with self.assertRaises(ValueError):
            view.pump(0)
        self.assertFalse(self.keeper.logged_in())
        # No new service with other ports: the adapter would refuse every room made with it.
        for _ in range(2):
            with self.assertRaisesRegex(lobby.LobbyError, '^gold_restart_needed$'):
                self.keeper.room(self.create)
        self.assertEqual(len(self.created), 1)
        import online_session
        self.assertEqual(online_session.reason_for('gold_restart_needed'), 'restart_needed')

    def test_a_failed_service_nobody_logged_in_through_is_replaced(self):
        view = self.keeper.room(self.create)
        service = self.created[0]
        self.keeper.FAILURES = 5
        service.fail = True
        wait_for(lambda: self.keeper.failed)
        with self.assertRaises(ValueError):
            view.pump(0)
        replacement = self.keeper.room(self.create)
        self.assertEqual(len(self.created), 2)
        self.assertTrue(service.closed)
        self.assertFalse(self.keeper.failed)
        replacement.pump(0)

    def test_closing_with_the_game_process_closes_the_service_and_stops_the_pump(self):
        view = self.keeper.room(self.create)
        self.created[0].adapter.registered = True
        self.keeper.close()
        self.assertTrue(self.created[0].closed)
        self.assertFalse(self.keeper.thread.is_alive())
        with self.assertRaises(ValueError):
            view.pump(0)
        with self.assertRaises(lobby.LobbyError):
            self.keeper.room(self.create)

    def test_only_a_late_bound_gold_seat_uses_the_process_service(self):
        launch = types.SimpleNamespace(key=b'k' * 32, native_identity=b'\x01' + bytes(15))
        made = []

        def service_class():
            def build(**values):
                made.append(values)
                return self.create()
            return build
        with patch('crossplay_host.gold_service_class', service_class):
            with ExitStack() as resources:
                auth, ports = lobby._local_services(resources, Path('root'), 1, 'Player', launch, b's' * 16,
                                                    late=True, gold=self.keeper)
                self.assertIsInstance(auth, lobby.GoldRoomService)
                self.assertEqual(ports, {'gold_auth_port': self.created[0].auth_port, 'gold_config_port': self.created[0].config_port})
                self.assertEqual(made[0]['name'], lobby.GOLD_PLAIN_IDENTITY)
                self.created[0].adapter.registered = True
            # The room's resources closed: the service of the game process did not.
            self.assertFalse(self.created[0].closed)
            with ExitStack() as resources:
                _, again = lobby._local_services(resources, Path('root'), 1, 'Player', launch, b't' * 16,
                                                 late=True, gold=self.keeper)
                self.assertEqual(again, ports)
                self.assertEqual(len(made), 1)
            # A launcher-started room (not late) keeps its own service per room, closed with the room.
            with ExitStack() as resources:
                auth, other = lobby._local_services(resources, Path('root'), 1, 'Player', launch, b'u' * 16)
                self.assertIs(auth, self.created[-1])
                self.assertNotEqual(other, ports)
            self.assertTrue(self.created[-1].closed)
            self.assertEqual(made[-1]['name'], 'Player')


if __name__ == '__main__':
    unittest.main()
