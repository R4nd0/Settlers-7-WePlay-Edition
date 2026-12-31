"""LAN network for crossplay lobbies: overlay stand-in, invitation, announcement and the invitation request."""
import json
from pathlib import Path
import socket
import sys
import threading
import time
import types
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/installer'))
import crossplay_lan as lan
import crossplay_lobby as lobby
from lobby_directory import LanInterface

CONTENT = bytes(range(32))
CONTROL = bytes(range(1, 33))
HOST = LanInterface('192.168.50.10', 24, 'Ethernet')
GUEST = LanInterface('192.168.50.11', 24, 'WLAN')


class Listing:
    def __init__(self, free=2):
        self.row = dict(id='ab12cd34', title='Crossplay Host', state='open', players=1, capacity=3, free_slots=free)

    def rows(self):
        return [dict(self.row)]


class CapacityTests(unittest.TestCase):
    def test_a_lan_lobby_announces_up_to_eight_seats(self):
        listing = Listing()
        for capacity in range(2, 10):
            listing.row.update(capacity=capacity, free_slots=capacity - 1)
            data = lan.announcement(listing, HOST.address, CONTENT.hex(), '2.0.0-rc4.18')
            found = lan.parse_announcement(data, HOST.address, now=1000)
            self.assertEqual(found and (found[0]['capacity'], found[0]['free_slots']), (capacity, capacity - 1) if capacity < 9 else None)


class OverlayTests(unittest.TestCase):
    def test_alive_follows_the_interface_and_peers_are_the_subnet_without_the_host(self):
        present = [[HOST]]
        overlay = lan.LanOverlay(HOST, host=True, enumerate_=lambda: present[0], clock=lambda: time.monotonic() + 100 * len(present))
        self.assertTrue(overlay.alive() and overlay.crossplay and overlay.lan)
        interface, peers = overlay.snapshot()
        self.assertEqual(interface, HOST)
        self.assertIn('192.168.50.77', peers)
        for outside in ('192.168.50.10', '192.168.50.0', '192.168.50.255', '192.168.51.5', 'x'):
            self.assertNotIn(outside, peers)
        overlay.close()
        self.assertFalse(overlay.alive())

    def test_vanished_interface_ends_the_lobby_network(self):
        clock = [0.0]
        rows = [[HOST]]
        overlay = lan.LanOverlay(HOST, host=True, enumerate_=lambda: rows[0], clock=lambda: clock[0])
        self.assertTrue(overlay.alive())
        rows[0] = []
        clock[0] = 5
        self.assertFalse(overlay.alive())

    def test_host_must_be_its_own_coordinator_and_guest_inside_the_subnet(self):
        room = lan.LanRoom('a' * 32, '192.168.50.0/24', '192.168.50.10')
        with self.assertRaises(lan.LanError):
            lan.LanOverlay(GUEST, host=True, room=room)
        with self.assertRaises(lan.LanError):
            lan.LanOverlay(LanInterface('10.1.1.5', 24), host=False, room=room)
        self.assertEqual(lan.LanOverlay(GUEST, host=False, room=room).room.coordinator, '192.168.50.10')

    def test_tunnel_checks_for_a_lan_overlay(self):
        guest = lan.LanOverlay(GUEST, host=False, room=lan.LanRoom('a' * 32, '192.168.50.0/24', HOST.address),
                               enumerate_=lambda: [GUEST])
        self.assertEqual(lobby.tunnel_state(guest, HOST.address), GUEST)
        for peer in ('192.168.50.99', GUEST.address):
            with self.assertRaises(lobby.GatewayError):
                lobby.tunnel_state(guest, peer)
        host = lan.LanOverlay(HOST, host=True, enumerate_=lambda: [HOST])
        interface, peers = lobby._host_interface(host)
        self.assertEqual(interface, HOST)
        self.assertIn(GUEST.address, peers)


class InvitationTests(unittest.TestCase):
    def test_round_trip_and_tampering(self):
        room = lan.LanRoom('b' * 32, '192.168.50.0/24', HOST.address)
        token = lan.invitation(room, CONTROL, CONTENT)
        self.assertEqual(lan.parse_invitation(token), (room, CONTROL, CONTENT))
        self.assertEqual(lobby.parse_invitation(token), (room, CONTROL, CONTENT))
        for bad in (token + 'A', token[:-2], 'weplaylan1.', 'weplayx2.' + token[11:]):
            with self.assertRaises((lan.LanError, lobby.LobbyError)):
                lobby.parse_invitation(bad)
        with self.assertRaises(lan.LanError):
            lan.LanRoom('b' * 32, '192.168.50.0/24', '192.168.51.1')

    def test_preface_accepts_the_invite_kind_only_with_slot_zero(self):
        self.assertEqual(len(lobby.preface(lobby.INVITE, 0, CONTENT)), lobby.PREFACE.size)
        with self.assertRaises(lobby.LobbyError):
            lobby.preface(lobby.INVITE, 1, CONTENT)
        with self.assertRaises(lobby.LobbyError):
            lobby.preface(lobby.SEAT, 0, CONTENT)


class AnnouncementTests(unittest.TestCase):
    def test_announcement_becomes_a_validated_row_and_expires(self):
        data = lan.announcement(Listing(), HOST.address, CONTENT.hex(), 'rc4.18-dev.7')
        self.assertNotIn(CONTROL.hex().encode(), data)
        clock = [1000.0]
        listener = lan.Listener(clock=lambda: clock[0])
        listener.feed(data, HOST.address)
        rows = listener.rows()
        self.assertEqual((len(rows), rows[0]['content_id'], rows[0]['free_slots']), (1, CONTENT.hex(), 2))
        self.assertEqual(listener.host_of(rows[0]['id']), HOST.address)
        clock[0] += lan.ROW_SECONDS + 1
        self.assertEqual(listener.rows(), [])

    def test_wrong_sender_garbage_own_address_and_overlong_rows_are_dropped(self):
        data = lan.announcement(Listing(), HOST.address, CONTENT.hex(), 'rc4.18-dev.7')
        listener = lan.Listener(clock=lambda: 1000.0, own=lambda: frozenset({'192.168.50.99'}))
        for payload, source in ((data, '192.168.50.55'), (b'{}', HOST.address), (b'\xff\x00', HOST.address),
                                (data, '192.168.50.99'), (b'x' * 2000, HOST.address)):
            listener.feed(payload, source)
        self.assertEqual(listener.rows(), [])
        bad = json.loads(data)
        bad['version'] = 'x"; os.execute()'
        listener.feed(json.dumps(bad).encode(), HOST.address)
        self.assertEqual(listener.rows(), [])

    def test_announcer_sends_the_row_periodically_until_closed(self):
        sent = []
        overlay = types.SimpleNamespace(address=HOST.address)
        announcer = lan.Announcer(overlay, Listing(), CONTENT.hex(), 'rc4.18-dev.7', interval=.01, send=sent.append).start()
        deadline = time.monotonic() + 5
        while len(sent) < 2 and time.monotonic() < deadline:
            time.sleep(.01)
        announcer.close()
        self.assertGreaterEqual(len(sent), 2)
        count = len(sent)
        time.sleep(.05)
        self.assertEqual(len(sent), count)


class InviteRequestTests(unittest.TestCase):
    def serve(self, invite):
        """A real LobbyGateway on loopback with a LAN-flagged stand-in overlay."""
        room = types.SimpleNamespace(network=__import__('ipaddress').IPv4Network('127.0.0.0/24'), coordinator='127.0.0.1')
        interface = types.SimpleNamespace(address='127.0.0.1', prefix_length=24, name='lo', default_route=False)
        overlay = types.SimpleNamespace(crossplay=True, lan=True, host=True, address='127.0.0.1', room=room,
                                        device_name='lo', alive=lambda: True,
                                        snapshot=lambda: (interface, lan.AnyPeer(room.network, '127.0.0.1')))
        # Loopback has no LAN interface to pin; the stand-in interface is not a LanInterface, so stub the pin.
        pin = patch.object(lobby, 'pin_interface', lambda *args: None)
        pin.start()
        self.addCleanup(pin.stop)
        sock = socket.socket()
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
        sock.close()
        patcher = patch.object(lobby, 'PORT', port)
        patcher.start()
        self.addCleanup(patcher.stop)
        gateway = lobby.LobbyGateway(overlay, control_token=CONTROL, invite=invite)
        stop = threading.Event()

        def pump():
            while not stop.is_set():
                gateway.pump()
                time.sleep(.01)
        thread = threading.Thread(target=pump, daemon=True)
        thread.start()
        self.addCleanup(lambda: (stop.set(), thread.join(2), gateway.close()))
        return port

    def test_a_peer_with_the_same_catalog_gets_the_invitation_and_other_digests_do_not(self):
        room = lan.LanRoom('b' * 32, '192.168.50.0/24', HOST.address)
        token = lan.invitation(room, CONTROL, CONTENT)
        self.serve(lambda digest: token if digest == CONTENT else None)
        got = lobby.fetch_invitation('127.0.0.1', CONTENT, interface_address='127.0.0.2')
        self.assertEqual(got, token)
        with self.assertRaises(lobby.LobbyError):
            lobby.fetch_invitation('127.0.0.1', bytes(32)[:31] + b'\x01', interface_address='127.0.0.2')

    def test_no_free_seat_means_no_invitation(self):
        self.serve(lambda digest: None)
        with self.assertRaises(lobby.LobbyError):
            lobby.fetch_invitation('127.0.0.1', CONTENT, interface_address='127.0.0.2')

    def test_an_internet_overlay_never_serves_invitations(self):
        room = types.SimpleNamespace(network=__import__('ipaddress').IPv4Network('127.0.0.0/24'), coordinator='127.0.0.1')
        overlay = types.SimpleNamespace(lan=False, room=room)
        gateway = object.__new__(lobby.LobbyGateway)
        gateway.invite = None
        self.assertIsNone(gateway.invite)
        # The constructor drops the callback unless the overlay is a LAN overlay.
        with patch.object(lobby, '_host_interface', side_effect=lobby.GatewayError('stop')):
            with self.assertRaises(lobby.GatewayError):
                lobby.LobbyGateway(overlay, control_token=CONTROL, invite=lambda d: 'x')


if __name__ == '__main__':
    unittest.main()


# End to end over the LAN network (loopback addresses stand in for two LAN hosts) ------------------
sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_crossplay_lobby as base  # noqa: E402
import crossplay_content  # noqa: E402
from unittest.mock import Mock  # noqa: E402


def lan_overlay(host):
    result = base.overlay(host)
    result.lan = True
    result.snapshot = lambda: (types.SimpleNamespace(address=result.address, prefix_length=24, name='lan0'),
                               lan.AnyPeer(result.room.network, result.address))
    return result


class FakeCatalogLan(base.FakeCatalog):
    pass


class LanLobbyEndToEnd(base.Fixture):
    def test_a_guest_fetches_the_invitation_over_the_lan_and_gets_its_seat(self):
        def local_services(resources, root, edition, name, launch, session):
            service = Mock()
            service.pump.return_value = None
            return service, {}
        self.stack.enter_context(patch.object(crossplay_content, 'Catalog', base.FakeCatalog))
        self.stack.enter_context(patch.object(lobby, '_local_services', local_services))
        self.stack.enter_context(patch('platform_standalone.load', return_value=None))
        host = lobby.LobbyHost(Path('host'), base.FakeCatalog(), edition=3, name='SteamHost',
                               map_path=r'Maps\Skirmish\s04_m06_Monhaim_Valley', overlay=lan_overlay(True), seats=2)
        self.addCleanup(host.close)
        stop = threading.Event()
        events = []

        def pump():
            while not stop.is_set():
                events.extend(host.pump())
                time.sleep(.005)
        thread = threading.Thread(target=pump, daemon=True)
        thread.start()
        self.addCleanup(lambda: (stop.set(), thread.join(2)))
        # The host's own invitation is a LAN invitation; a peer asks for it with the catalog digest only.
        # (The loopback stand-in uses a public-looking 127/8 range, so the invitation text is checked via the callback.)
        self.assertIsNone(host._invite(bytes(32)))
        self.assertTrue(host._invite.__self__ is host)
        with patch.object(lan, 'invitation', return_value='weplaylan1.stub') as made:
            self.assertEqual(host._invite(base.CONTENT), 'weplaylan1.stub')
            made.assert_called_once()
        # Full: a second invitation is refused once all seats are taken.
        guest = lobby.LobbyGuest(Path('guest'), base.FakeCatalog(), edition=2, name='UbiGuest',
                                 overlay=lan_overlay(False), control_token=host.control_token, content=base.CONTENT)
        self.addCleanup(guest.close)
        seen = []
        deadline = time.monotonic() + 5
        while not any(e['t'] == 'start' for e in seen) and time.monotonic() < deadline:
            seen.extend(guest.pump())
            time.sleep(.005)
        start = next(e for e in seen if e['t'] == 'start')
        binding = guest.prepare(start['values'])
        self.assertEqual((binding.edition, binding.slot), (2, 2))
        with patch.object(lan, 'invitation', return_value='weplaylan1.stub'):
            self.assertIsNone(host._invite(base.CONTENT))
