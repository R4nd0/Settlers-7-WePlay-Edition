"""Crossplay lobbies in the public directory and the launcher's lobby service."""
import json
from pathlib import Path
import sys
import threading
import time
import types
import unittest
from contextlib import nullcontext
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/installer'))
import crossplay_directory as cd  # noqa: E402
import crossplay_lobby as lobby  # noqa: E402
import crossplay_lobby_service as service_module  # noqa: E402
import desktop_backend  # noqa: E402
import discord_directory  # noqa: E402
import game_directory  # noqa: E402
import internet_room  # noqa: E402
import join_crypto  # noqa: E402
import public_directory  # noqa: E402

ORIGIN = 'https://weplay-multiplayer.testing.workers.dev'
CATALOG = bytes.fromhex('c' * 64)
OTHER = 'd' * 64
GAME = 'b' * 32


def lobby_invitation(content=CATALOG):
    room = internet_room.Room('a' * 32, 'e' * 64, '10.203.77.0/24')
    return lobby.invitation(room, bytes(range(32)), content)


def roster(members=1, state='open', capacity=4):
    return {'t': 'roster', 'state': state, 'host_slot': 1, 'map': lobby.ROOM_MAPS[0], 'capacity': capacity,
            'startable': members > 1, 'members': [{'slot': i, 'edition': 1 + (i > 1), 'name': 'P%d' % i}
                                                    for i in range(1, members + 1)]}


class ListingTests(unittest.TestCase):
    def test_row_follows_the_waiting_room(self):
        listing = cd.LobbyListing('Friday round')
        self.assertRegex(listing.id, '^[0-9a-f]{8}$')
        self.assertNotEqual(listing.id, '00000000')
        listing.update(roster(1))
        self.assertEqual(listing.rows(), [dict(id=listing.id, title='Friday round', state='open',
                                               players=1, capacity=4, free_slots=3)])
        listing.update(roster(4))
        self.assertEqual((listing.rows()[0]['state'], listing.rows()[0]['free_slots']), ('full', 0))
        listing.update(roster(2, state='running'))
        self.assertEqual((listing.rows()[0]['state'], listing.rows()[0]['free_slots']), ('started', 0))
        # Maps with five to eight castles list all their seats.
        for capacity in (5, 6, 7, 8):
            listing.update(roster(2, state='open', capacity=capacity))
            self.assertEqual([listing.rows()[0][key] for key in ('state', 'capacity', 'free_slots')], ['open', capacity, capacity - 2])
            listing.update(roster(capacity, capacity=capacity))
            self.assertEqual([listing.rows()[0][key] for key in ('state', 'players', 'free_slots')], ['full', capacity, 0])
        # Every row passes the directory's native game validation.
        for state, members, capacity in (('open', 1, 4), ('open', 4, 4), ('running', 3, 4), ('open', 5, 8), ('open', 8, 8), ('running', 7, 7)):
            listing.update(roster(members, state=state, capacity=capacity))
            discord_directory.native_games({'format': 's7-lobby-games-v1', 'content_id': OTHER,
                                            'games': listing.rows()}, OTHER)

    def test_titles_never_carry_contact_markers(self):
        self.assertEqual(cd.title_for('a@b'), 'WePlay Lobby')
        self.assertEqual(cd.title_for('see discord.gg/x', 'ab12cd34'), 'WePlay Lobby AB12')
        self.assertEqual(len(cd.title_for('x' * 64)), 48)

    def test_without_host_and_map_the_default_title_is_the_game_id(self):
        for typed in (None, '', '   '):
            listing = cd.LobbyListing(typed)
            self.assertEqual(listing.title, 'WePlay Lobby ' + listing.id[:4].upper())
            listing.update(roster(2))
            discord_directory.native_games({'format': 's7-lobby-games-v1', 'content_id': OTHER,
                                            'games': listing.rows()}, OTHER)
        self.assertEqual(cd.LobbyListing('Friday round').title, 'Friday round')

    def test_the_default_title_names_game_id_host_and_map(self):
        # Owner decision 2026-12-20: "Spiel-ID, Host, Karte".
        self.assertEqual(cd.title_for(None, 'ab12cd34', host='WePlay Test', map_path=r'Maps\Skirmish\s04_m06_Monhaim_Valley'),
                         'AB12 - WePlay Test - Monhaim Valley')
        self.assertEqual(cd.map_title('Maps/Skirmish/s01_m02_Battle_of_Tanholm'), 'Battle of Tanholm')
        # New maps lie in a folder of their own and say in their name how they are meant to be played.
        self.assertEqual(cd.map_title('WIPMaps\\Skirmish\\WP_Example (4vs4)'), 'WP Example (4vs4)')
        # The host's placeholder is no map: the title has only id and host until the map is chosen.
        self.assertEqual(cd.title_for('', 'ab12cd34', host='Host', map_path=cd.crossplay_lobby.HOST_CHOICE_MAP),
                         'AB12 - Host')
        # A typed title still wins; a host name with contact markers is left out.
        self.assertEqual(cd.title_for('Friday round', 'ab12cd34', host='Host', map_path=r'Maps\Skirmish\s02_m05_Twin_Peaks'),
                         'Friday round')
        self.assertEqual(cd.title_for(None, 'ab12cd34', host='me@mail', map_path=r'Maps\Skirmish\s02_m05_Twin_Peaks'),
                         'AB12 - Twin Peaks')
        # A long host name is shortened; id and map stay whole and the title fits the directory.
        long = cd.title_for(None, 'ab12cd34', host='H' * 60, map_path=r'Maps\Skirmish\s00_m07_Boiling_Point')
        self.assertLessEqual(len(long), 48)
        self.assertTrue(long.startswith('AB12 - HHH') and long.endswith(' - Boiling Point'), long)
        for title in (long, 'AB12 - WePlay Test - Monhaim Valley'):
            discord_directory.native_games({'format': 's7-lobby-games-v1', 'content_id': OTHER, 'games': [dict(
                id='00000001', title=title, state='open', players=1, capacity=3, free_slots=2)]}, OTHER)

    def test_the_title_names_the_map_once_the_host_chose_it(self):
        listing = cd.LobbyListing(None, published=False, host='WePlay Test')
        tag = listing.id[:4].upper()
        listing.update(roster(1))
        self.assertEqual(listing.title, tag + ' - WePlay Test')
        listing.set_map(r'Maps\Skirmish\s00_m03_Glacier_Vale')
        listing.publish()
        self.assertEqual([row['title'] for row in listing.rows()], [tag + ' - WePlay Test - Glacier Vale'])
        listing.update(roster(2))
        self.assertEqual(listing.rows()[0]['title'], tag + ' - WePlay Test - Glacier Vale')
        typed = cd.LobbyListing('Friday round', host='WePlay Test')
        typed.set_map(r'Maps\Skirmish\s00_m03_Glacier_Vale')
        self.assertEqual(typed.title, 'Friday round')

    def test_the_title_says_what_kind_of_game_it_is_within_its_limit(self):
        listing = cd.LobbyListing(None, host='WePlay Test')
        changes = []
        listing.changed = lambda: changes.append(listing.title)
        listing.update(roster(1))
        listing.set_map(r'Maps\Skirmish\s00_m03_Glacier_Vale_and_a_very_long_name')
        listing.describe('sn', 2)
        self.assertTrue(listing.title.endswith(' (save, NEO, 2 AI)'))
        self.assertLessEqual(len(listing.title), cd.TITLE_LIMIT)
        self.assertEqual(listing.rows()[0]['title'], listing.title)
        count = len(changes)
        listing.describe('sn', 2)
        self.assertEqual(len(changes), count, 'nothing changed, nothing is reported')
        listing.describe('', 0)
        self.assertNotIn('(', listing.title)
        typed = cd.LobbyListing('x' * 48)
        typed.describe('', 1)
        self.assertEqual(typed.title, 'x' * 41 + ' (1 AI)')

    def test_a_lobby_is_reported_only_once_it_is_published(self):
        listing = cd.LobbyListing(published=False)
        listing.update(roster(1))
        # The host's game has not taken the room: the report carries no game, so nobody can try to join.
        self.assertEqual(listing.rows(), [])
        listing.update(roster(2))
        self.assertEqual(listing.rows(), [])
        listing.publish()
        self.assertEqual((listing.rows()[0]['state'], listing.rows()[0]['players']), ('open', 2))

    def test_compatibility_is_the_catalog_digest(self):
        self.assertTrue(cd.compatible({'content_id': CATALOG.hex()}, CATALOG.hex()))
        self.assertFalse(cd.compatible({'content_id': OTHER}, CATALOG.hex()))
        self.assertFalse(cd.compatible({'content_id': CATALOG.hex()}, None))


class DirectoryFlowTests(unittest.TestCase):
    def test_host_publishes_catalog_digest_and_seals_the_lobby_invitation_for_a_guest(self):
        invitation = lobby_invitation()
        listing = cd.LobbyListing('UbiHost')
        listing.update(roster(1))
        hosted, sealed, reports = [], [], []
        session_id = listing.id

        def transport(url, path, method='GET', value=None, authorization=None):
            if path == '/v1/directory/host' and method == 'PUT':
                hosted.append(value)
                return {'ok': True, 'requests': [dict(id='f' * 32, session_id=session_id, game_id=GAME,
                        public_key='k' * 600, challenge='9' * 32, expires_at=int(time.time()) + 30)]}
            if '/requests/' in path:
                sealed.append(value['envelope'])
                return {'ok': True}
            return {'ok': True}

        def crypto(action, value, **kwargs):
            self.assertEqual(action, 'seal')
            return {'plaintext': value['plaintext']}

        connection = Mock()
        connection.getresponse.return_value = Mock(status=200, read=Mock(return_value=b'{"ok":true}'))
        connection.request.side_effect = lambda method, path, body=None, headers=None: reports.append(
            (method, path, json.loads(body)))
        with patch.object(public_directory, 'configured', return_value=ORIGIN), \
                patch.object(public_directory, 'request', return_value={'ok': True}):
            reporter = cd.LobbyReporter(ROOT / 'work/crossplay-directory-fixture', listing, CATALOG.hex(), invitation,
                                        'rc4.18-dev.5', connection_factory=Mock(return_value=connection))
            reporter.broker.transport, reporter.broker.crypto = transport, crypto
            reporter.poll()
            listing.update(roster(2, state='running'))
            reporter.broker.last = -1000
            reporter.poll()
        self.assertEqual(hosted[0]['content_id'], CATALOG.hex())
        self.assertEqual(hosted[0]['room_id'], 'a' * 32)
        clear = json.loads(join_crypto.decoded(sealed[0]['plaintext']))
        self.assertEqual(clear['invitation'], invitation)
        self.assertIsNone(sealed[1])  # A started room seals nothing.
        games = [r[2]['games'] for r in reports if r[1] == '/v1/directory/report' and r[0] == 'PUT']
        self.assertEqual(games[0][0]['title'], 'UbiHost')
        self.assertEqual(games[-1][0]['state'], 'started')

    def run_join(self, granted, listed=CATALOG.hex()):
        now = int(time.time())
        row = dict(id=GAME, title='Crossplay UbiHost', state='open', players=1, capacity=4, free_slots=3,
                   content_id=listed, network_revision=7, version='rc4.18-dev.5', expires_at=now + 60)
        ticket = {}

        def transport(url, path, method='GET', value=None, authorization=None):
            if path.endswith('/lobbies'):
                return dict(format='weplay-games-directory-v2', games=[row])
            if method == 'POST':
                ticket.update(id='1' * 32, game_id=GAME, challenge=value['challenge'], expires_at=now + 60)
                return dict(ticket, format='weplay-join-ticket-v1')
            if method == 'DELETE':
                return {'ok': True}
            clear = dict(format='weplay-room-grant-v1', invitation=granted, **ticket)
            return dict(ticket, format='weplay-join-delivery-v1',
                        envelope={'plaintext': join_crypto.encoded(json.dumps(clear).encode('ascii'))})

        def crypto(action, value, **kwargs):
            if action == 'keygen':
                return dict(format=join_crypto.FORMAT, public_key='public', private_key='private')
            return {'plaintext': value['envelope']['plaintext']}

        return cd.join_lobby(ORIGIN, GAME, CATALOG.hex(), transport=transport, crypto=crypto, sleep=lambda _: None)

    def test_guest_joins_by_catalog_digest_without_an_edition(self):
        invitation = lobby_invitation()
        self.assertEqual(self.run_join(invitation), invitation)

    def test_join_refuses_other_content_and_non_lobby_grants(self):
        with self.assertRaisesRegex(ValueError, 'version_mismatch'):
            self.run_join(lobby_invitation(), listed=OTHER)
        with self.assertRaisesRegex(ValueError, 'directory_invalid'):
            self.run_join(internet_room.Room('a' * 32, 'e' * 64, '10.203.77.0/24').token())
        with self.assertRaisesRegex(ValueError, 'version_mismatch'):
            self.run_join(lobby_invitation(bytes.fromhex(OTHER)))


class BackendListingTests(unittest.TestCase):
    def setUp(self):
        self.backend = object.__new__(desktop_backend.Desktop)
        self.backend.package = ROOT / 'work/directory-package-fixture'
        self.backend.state = ROOT / 'work/directory-state-fixture'
        self.backend.game = Mock(return_value=ROOT / 'work/directory-game-fixture')
        self.backend.installed = Mock(return_value={'package_id': 'current'})
        self.addCleanup(patch.stopall)
        patch.object(game_directory, 'configured', return_value=ORIGIN).start()
        patch.object(desktop_backend.Desktop, 'network_id', return_value='a' * 64).start()
        self.rows = [dict(id=GAME, content_id=CATALOG.hex()), dict(id='2' * 32, content_id='a' * 64),
                     dict(id='3' * 32, content_id=OTHER)]

    def listed(self, gold, crossplay):
        self.backend.is_gold = Mock(return_value=gold)
        self.backend.lobby_catalog = Mock(return_value=CATALOG.hex() if crossplay else None)
        with patch.object(desktop_backend.install, 'package_metadata', return_value={'game_directory': True}), \
                patch.object(game_directory, 'listing', return_value=[dict(r) for r in self.rows]):
            return self.backend.directory_list()['games']

    def test_gold_lists_crossplay_lobbies_only(self):
        games = self.listed(True, True)
        self.assertEqual([g['compatible'] for g in games], [True, False, False])
        self.assertEqual([g['crossplay'] for g in games], [True, False, False])
        with self.assertRaisesRegex(ValueError, 'gold_single_player_only'):
            self.listed(True, False)

    def test_history_joins_crossplay_lobbies_only(self):
        # A History-only game from an older release is listed but not joinable.
        self.assertEqual([g['compatible'] for g in self.listed(False, True)], [True, False, False])
        self.assertEqual([g['compatible'] for g in self.listed(False, False)], [False, False, False])

    def test_lobby_requests_are_exact(self):
        self.backend.package_manifest = Mock(return_value={'crossplay_mixed': True, 'game_directory': True})
        self.backend.verification = lambda: nullcontext()
        base = dict(player_name='Host', channel='weplay-internet-' + '0' * 32, map=lobby.ROOM_MAPS[0],
                    mode='assisted', direct_endpoint=None, public_lobby=True, internet_consent=1, humans=2)
        for change in ({'map': r'Maps\Other'}, {'public_lobby': 1}, {'internet_consent': 0},
                       {'mode': 'direct'}, {'extra': 1}, {'player_name': 'Hé'}):
            with self.assertRaises(ValueError):
                desktop_backend.Desktop.lobby_play.__wrapped__(self.backend, dict(base, **change), host=True)
        guest = dict(player_name='Guest', channel=base['channel'], game_id=3, internet_consent=1)
        with self.assertRaisesRegex(ValueError, 'request_invalid'):
            desktop_backend.Desktop.lobby_play.__wrapped__(self.backend, guest, host=False)
        self.backend.package_manifest = Mock(return_value={})
        with self.assertRaisesRegex(ValueError, 'crossplay_unavailable'):
            desktop_backend.Desktop.lobby_play.__wrapped__(self.backend, base, host=True)


class FakeHost:
    def __init__(self):
        self.roster = types.SimpleNamespace(public=lambda: roster(1))
        self.room = None
        self.events = [[roster(2)]]
        self.kicked, self.ended, self.closed = [], 0, False

    def pump(self):
        return self.events.pop(0) if self.events else []

    def start(self):
        self.room = types.SimpleNamespace(runtime='runtime-host')
        return 'binding-host'

    def kick(self, slot):
        self.kicked.append(slot)

    def end_room(self):
        self.ended += 1
        self.room = None

    def close(self):
        self.closed = True


class FakeGuest:
    def __init__(self, events):
        self.events, self.reports, self.ended, self.closed = events, [], 0, False
        self.seat = None

    def pump(self):
        return self.events.pop(0) if self.events else []

    def prepare(self, values):
        self.seat = types.SimpleNamespace(runtime='runtime-guest')
        return ('binding', values)

    def report(self, ok, code=None):
        self.reports.append((ok, code))

    def end_room(self):
        self.ended += 1

    def close(self):
        self.closed = True


class FailingGuest(FakeGuest):
    def prepare(self, values):
        raise lobby.LobbyError('crossplay_content_changed')


class ServiceTests(unittest.TestCase):
    def test_a_guest_seat_that_cannot_be_prepared_ends_the_in_game_join_with_its_reason(self):
        start = {'t': 'start', 'values': {}}
        owner = FailingGuest([[start]])
        events = []
        service = service_module.LobbyService(owner, host=False, emit=events.append, interval=.005,
                                              start_failures=True).start()
        try:
            with self.assertRaisesRegex(lobby.LobbyError, '^crossplay_content_changed$'):
                service.next_start(lambda: None)
        finally:
            service.close()
        self.assertEqual(owner.reports, [(False, 'crossplay_launch_failed')])
        self.assertIn({'t': 'start_failed', 'code': 'crossplay_content_changed'}, events)
        # The launcher-driven waiting room keeps waiting for the next start, as before.
        owner = FailingGuest([[start]])
        service = service_module.LobbyService(owner, host=False, emit=events.append, interval=.005).start()
        try:
            deadline = time.monotonic() + .3

            def check():
                if time.monotonic() > deadline:
                    raise TimeoutError()
            with self.assertRaises(TimeoutError):
                service.next_start(check)
        finally:
            service.close()

    def test_host_starts_kicks_and_reopens_on_the_service_thread(self):
        owner = FakeHost()
        commands = ['kick:3', 'bogus', 'start', 'start']
        events, listing = [], cd.LobbyListing('Host')
        service = service_module.LobbyService(owner, host=True, emit=events.append,
                                              commands=lambda: commands.pop(0) if commands else None,
                                              listing=listing, interval=.005).start()
        try:
            self.assertEqual(service.next_start(lambda: None), ('binding-host', 'runtime-host'))
            service.finished()
            self.assertEqual(owner.ended, 1)
        finally:
            service.close()
        self.assertEqual(owner.kicked, [3])
        self.assertTrue(owner.closed)
        self.assertEqual(listing.rows()[0]['players'], 2)
        self.assertEqual(sum(e['t'] == 'roster' for e in events), 2)

    def test_guest_prepares_reports_and_leaves_on_a_terminal_event(self):
        owner = FakeGuest([[roster(2)], [{'t': 'start', 'values': 'v'}]])
        events = []
        service = service_module.LobbyService(owner, host=False, emit=events.append, interval=.005).start()
        try:
            self.assertEqual(service.next_start(lambda: None), (('binding', 'v'), 'runtime-guest'))
            service.launched(True)
            service.finished()
            owner.events.append([{'t': 'kicked', 'code': None}])
            with self.assertRaisesRegex(lobby.LobbyError, 'crossplay_lobby_kicked'):
                service.next_start(lambda: None)
        finally:
            service.close()
        self.assertEqual(owner.reports, [(True, None)])
        self.assertEqual(owner.ended, 1)
        self.assertEqual(events[-1]['t'], 'kicked')

    def test_a_refusal_keeps_its_reason(self):
        for code, shown in (('crossplay_lobby_full', 'lobby_full'), ('crossplay_lobby_name_taken', 'name_taken'),
                            ('crossplay_content_changed', 'files_changed'), ('crossplay_lobby_refused', 'lobby_gone')):
            import online_session
            service = service_module.LobbyService(FakeGuest([[{'t': 'refused', 'code': code}]]), host=False,
                                                  emit=lambda e: None, interval=.005).start()
            try:
                with self.assertRaisesRegex(lobby.LobbyError, '^' + code + '$') as error:
                    service.next_start(lambda: None)
            finally:
                service.close()
            self.assertEqual(online_session.reason_for(online_session.error_code(error.exception)), shown)

    def test_a_call_reported_as_failed_never_runs_later_and_a_running_one_is_waited_for(self):
        import threading
        now = [0.0]
        service = service_module.LobbyService(FakeHost(), host=True, emit=lambda e: None, interval=.005,
                                              clock=lambda: now[0])
        ran, entered, gate = [], threading.Event(), threading.Event()
        timer = threading.Timer(.1, lambda: now.__setitem__(0, 16.0))
        timer.start()
        with self.assertRaisesRegex(lobby.LobbyError, 'crossplay_lobby_busy'):
            service._run(lambda: ran.append('late'))
        service.start()
        try:
            def slow():
                entered.set()
                gate.wait(5)
                ran.append('slow')

            def release():
                entered.wait(5)
                now[0] = 40.0  # past the 15 seconds, while the call runs
                time.sleep(.15)
                gate.set()
            threading.Thread(target=release, daemon=True).start()
            service._run(slow)
            self.assertEqual(ran, ['slow'])
        finally:
            gate.set()
            service.close()

    def test_leave_is_the_callers_cancel(self):
        owner = FakeGuest([])
        service = service_module.LobbyService(owner, host=False, emit=lambda e: None, interval=.005).start()
        calls = []

        def check():
            calls.append(1)
            if len(calls) > 3:
                raise RuntimeError('cancelled')
        try:
            with self.assertRaisesRegex(RuntimeError, 'cancelled'):
                service.next_start(check)
        finally:
            service.close()
        self.assertTrue(owner.closed)


class BackendLobbyTests(unittest.TestCase):
    """lobby_play glue: overlay, service thread, one game per Start, leave by cancel."""
    def setUp(self):
        import tempfile
        self.folder = tempfile.TemporaryDirectory(dir=ROOT / 'work')
        self.addCleanup(self.folder.cleanup)
        state = Path(self.folder.name)
        backend = object.__new__(desktop_backend.Desktop)
        backend.state, backend.operation, backend.package, backend.app = state, 'op1', state / 'package', state / 'app'
        backend.cancel = state / 'cancel-op1'
        backend.finalizing = False
        backend.verification = lambda: nullcontext()
        backend.package_manifest = Mock(return_value={'crossplay_mixed': True, 'game_directory': True})
        backend.installed = Mock(return_value={'package_id': 'p'})
        backend.package_id = Mock(return_value='p')
        backend.game = Mock(return_value=state / 'game')
        backend.verify_instance = Mock()
        backend.check_start_memory = Mock()
        backend.graphics_startup = lambda root: nullcontext(None)
        backend.events = []
        backend.emit = lambda kind, **fields: backend.events.append(dict(fields, kind=kind))
        backend.last_progress = 0
        self.backend = backend
        self.channel = Mock()
        self.channel.__enter__ = Mock(return_value=self.channel)
        self.channel.__exit__ = Mock(return_value=False)
        self.overlay = Mock()
        catalog = Mock()
        catalog.verify.return_value = CATALOG
        import crossplay_content, crossplay_session, platform_standalone, internet_private_channel
        import internet_room as room_module, easytier_elevation
        self.addCleanup(patch.stopall)
        patch.object(platform_standalone, 'load', return_value=(None, 'exe', None)).start()
        patch.object(desktop_backend.content, 'digest', return_value='edition-digest').start()
        patch.dict(crossplay_session.EXECUTABLE_EDITIONS, {'edition-digest': 1}).start()
        patch.object(crossplay_content, 'package_catalog', return_value=catalog).start()
        patch.object(desktop_backend.graphics, 'ensure_closed').start()
        patch.object(desktop_backend.graphics, 'session_lock', return_value=nullcontext()).start()
        patch.object(desktop_backend, 'enumerate_interfaces', return_value=()).start()
        patch.object(internet_private_channel, 'PrivateChannel', return_value=self.channel).start()
        patch.object(room_module, 'create', return_value='room').start()
        patch.object(easytier_elevation, 'open_overlay', return_value=self.overlay).start()

    def test_host_with_open_seats_launches_at_once_and_closes_after_its_match(self):
        self.channel.read.return_value = None
        owner = FakeHost()
        runtime = Mock(closed=False)
        # Open seats: the room and the host's launch exist when the lobby is created.
        owner.open_seats = True
        owner.open_binding = 'binding-host'
        owner.room = types.SimpleNamespace(runtime=runtime)
        owner.invitation = Mock(return_value='weplayx2.fixture')
        owner.roster = types.SimpleNamespace(public=lambda: roster(2))
        games = []

        def game(root, catalog, seat, startup=None):
            seat.attach('game')
            games.append(seat.binding)
            return {'exit_code': 0}
        self.backend.crossplay_game = game
        with patch.object(lobby, 'LobbyHost', return_value=owner) as host_class:
            self.backend.lobby_play(dict(player_name='Host', channel='weplay-internet-' + '0' * 32,
                map=lobby.ROOM_MAPS[0], mode='assisted', direct_endpoint=None, public_lobby=False,
                internet_consent=1, humans=3), host=True)
        self.assertEqual(host_class.call_args.kwargs['map_path'], lobby.ROOM_MAPS[0])
        self.assertEqual(host_class.call_args.kwargs['seats'], 3)
        self.channel.invitation_ready.assert_called_once_with('weplayx2.fixture')
        self.assertEqual(games, ['binding-host'])
        self.assertEqual(owner.ended, 1)
        self.assertEqual(runtime.attach.call_count, 1)
        self.assertTrue(owner.closed)
        self.overlay.close.assert_called_once()

    def test_history_member_launches_under_the_room_session_lock(self):
        # The room's HistorySessionService already holds LocalData/session.lock;
        # taking it again failed the real History host with "game_running".
        import crossplay_session
        patch.dict(crossplay_session.EXECUTABLE_EDITIONS, {'edition-digest': 2}).start()
        lock = patch.object(desktop_backend.graphics, 'session_lock',
                            side_effect=ValueError('Der Spielstarter laeuft noch.')).start()
        self.channel.read.return_value = None
        owner = FakeHost()
        runtime = Mock(closed=False)

        owner.open_seats = True
        owner.open_binding = 'binding-host'
        owner.room = types.SimpleNamespace(runtime=runtime)
        owner.invitation = Mock(return_value='weplayx2.fixture')
        owner.roster = types.SimpleNamespace(public=lambda: roster(2))
        games = []

        def game(root, catalog, seat, startup=None):
            seat.attach('game')
            games.append(seat.binding)
            return {'exit_code': 0}
        self.backend.crossplay_game = game
        with patch.object(lobby, 'LobbyHost', return_value=owner):
            self.backend.lobby_play(dict(player_name='Host', channel='weplay-internet-' + '0' * 32,
                map=lobby.ROOM_MAPS[0], mode='assisted', direct_endpoint=None, public_lobby=False,
                internet_consent=1, humans=2), host=True)
        self.assertEqual(games, ['binding-host'])
        lock.assert_not_called()
        self.assertNotIn('game_running', [e.get('code') for e in self.backend.events])

    def test_guest_reports_a_failed_launch_and_stays_in_the_waiting_room(self):
        self.channel.read.return_value = lobby_invitation()
        owner = FakeGuest([[{'t': 'start', 'values': 'v'}]])

        def game(root, catalog, seat, startup=None):
            self.backend.cancel.write_text('cancel')
            raise RuntimeError('game_failed')
        self.backend.crossplay_game = game
        with patch.object(lobby, 'LobbyGuest', return_value=owner) as guest_class,                 patch.object(internet_room, 'check_overlap'):
            with self.assertRaises(desktop_backend.Cancelled):
                self.backend.lobby_play(dict(player_name='Guest', channel='weplay-internet-' + '0' * 32,
                    game_id=None, internet_consent=1), host=False)
        self.assertEqual(guest_class.call_args.kwargs['content'], CATALOG)
        self.assertEqual(owner.reports, [(False, 'crossplay_launch_failed')])
        self.assertEqual(owner.ended, 1)
        self.assertTrue(owner.closed)
        self.assertIn('game_failed', [e.get('code') for e in self.backend.events if e['kind'] == 'warning'])

    def test_guest_refuses_another_catalog(self):
        self.channel.read.return_value = lobby_invitation(bytes.fromhex(OTHER))
        with self.assertRaisesRegex(ValueError, 'crossplay_content_changed'):
            self.backend.lobby_play(dict(player_name='Guest', channel='weplay-internet-' + '0' * 32,
                game_id=None, internet_consent=1), host=False)


if __name__ == '__main__':
    unittest.main()
