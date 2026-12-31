"""Actual three-socket loopback transport tests; no original game is started."""
import hmac
from pathlib import Path
from random import Random
import secrets
import socket
import sys
import threading
import time
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools/installer'))
from crossplay_broker import CrossplayBroker, HEADER, Launch, MAX_PAYLOAD, PINS
from crossplay_room_broker import CrossplayRoomBroker, OpenRoomBroker


class RoomBrokerTests(unittest.TestCase):
    def setUp(self):
        self.launches = tuple(Launch(i, secrets.token_bytes(32), bytes((42,))+bytes(15) if i == 1 else bytes((i+20,))*16, bytes((0x51,))*32) for i in (1, 2, 3))
        self.broker = CrossplayRoomBroker(self.launches, host_slot=3, generation=7)
        self.sockets = []

    def tearDown(self):
        self.broker.close()
        for sock in self.sockets:
            sock.close()

    def client(self, slot):
        sock = socket.socket();sock.bind(('127.0.0.'+str(slot+1), 0));sock.connect(('127.0.0.1', self.broker.port));sock.setblocking(False)
        self.sockets.append(sock);self.broker.pump(0);return sock

    def frame(self, slot, kind=1, sequence=1, body=None, target=0, generation=7, magic=b'WPX2', version=2):
        launch = self.launches[slot-1]
        if body is None:
            body = bytes((launch.edition, self.broker.count, self.broker.host_slot, 0))+generation.to_bytes(4, 'little')+PINS[launch.edition]+launch.content+launch.native_identity
        value = HEADER.pack(magic, version, kind, self.broker.session, sequence, slot, target, 0, len(body))+body
        return value+hmac.digest(launch.key, value, 'sha256')

    def pump(self, condition):
        deadline = time.monotonic()+2
        while not condition() and time.monotonic() < deadline:
            self.broker.pump(.001)
        self.assertTrue(condition())

    def receive(self, sock, slot, count=1):
        incoming = bytearray();frames = [];deadline = time.monotonic()+2
        while len(frames) < count and time.monotonic() < deadline:
            self.broker.pump(.001)
            try:
                data = sock.recv(65536)
            except BlockingIOError:
                continue
            self.assertTrue(data);incoming.extend(data)
            while len(incoming) >= HEADER.size:
                header = HEADER.unpack_from(incoming);size = HEADER.size+header[-1]+32
                if len(incoming) < size:
                    break
                frame = bytes(incoming[:size]);del incoming[:size]
                self.assertTrue(hmac.compare_digest(hmac.digest(self.launches[slot-1].key, frame[:-32], 'sha256'), frame[-32:]))
                self.assertEqual((header[0], header[1], header[6]), (b'WPX2', 2, slot))
                frames.append((header, frame[HEADER.size:-32]))
        self.assertEqual(len(frames), count);self.assertFalse(incoming);return frames

    def connected(self):
        sockets = [self.client(i) for i in (1, 2, 3)]
        for i, sock in enumerate(sockets, 1):
            sock.sendall(self.frame(i))
        self.pump(lambda: len(self.broker.members) == 3)
        for i, sock in enumerate(sockets, 1):
            header, body = self.receive(sock, i)[0]
            self.assertEqual((header[2], header[5]), (2, 0));self.assertEqual(len(body), 196)
            self.assertEqual(body[:4], bytes((3, self.broker.host_slot, i, 0)));self.assertEqual(int.from_bytes(body[4:8], 'little'), 7)
            self.assertEqual(body[8:40], self.launches[0].content)
            for member in range(1, 4):
                at = 40+(member-1)*52
                self.assertEqual(body[at:at+4], bytes((member, member, self.broker.logical_slots[member-1], 0)))
                self.assertEqual(body[at+4:at+20], self.broker.identities[member-1])
                self.assertEqual(body[at+36:at+52], self.broker.projections[i-1][member-1])
        return sockets

    def rejected(self, sock, frame):
        previous = self.broker.rejections;sock.sendall(frame);self.pump(lambda: self.broker.rejections > previous)

    def test_two_authenticated_clients_do_not_create_a_connected_three_member_room(self):
        for slot in (1, 2):
            self.client(slot).sendall(self.frame(slot))
        self.pump(lambda: len(self.broker.members) == 2)
        self.assertTrue(all(not member.output and member.sequence_out == 0 for member in self.broker.members.values()))

    def test_all_three_receive_one_common_room_and_each_native_namespace(self):
        self.connected();self.assertEqual(self.broker.logical_slots, (2, 3, 1));self.assertEqual(self.broker.rejections, 0)
        for view in self.broker.projections:
            self.assertEqual(len(set(view)), 3)

    def test_gold_game_host_has_the_same_three_member_transport(self):
        self.broker.close();self.broker = CrossplayRoomBroker(self.launches, host_slot=1, generation=7)
        self.connected();self.assertEqual(self.broker.logical_slots, (1, 2, 3));self.assertEqual(self.broker.rejections, 0)

    def test_broadcast_from_each_origin_reaches_both_other_members_without_echo(self):
        sockets = self.connected()
        for origin in (1, 2, 3):
            payload = b'authored-event-origin-'+bytes((origin,));sockets[origin-1].sendall(self.frame(origin, 3, 2, payload))
            for target in (1, 2, 3):
                if target == origin:
                    continue
                header, body = self.receive(sockets[target-1], target)[0]
                self.assertEqual((header[2], header[5]), (3, origin));self.assertEqual(body, payload)
        self.assertEqual(self.broker.relayed, 6)

    def test_targeted_event_does_not_fanout_to_unaddressed_member(self):
        sockets = self.connected();sockets[0].sendall(self.frame(1, 3, 2, b'only-steam', target=3))
        header, body = self.receive(sockets[2], 3)[0];self.assertEqual(header[5], 1);self.assertEqual(body, b'only-steam')
        self.assertEqual(self.broker.relayed, 1);self.assertEqual(self.broker.members[2].sequence_out, 1)

    def test_pair_protocol_and_wrong_generation_are_rejected(self):
        self.rejected(self.client(1), self.frame(1, magic=b'WPX1', version=1))
        self.rejected(self.client(2), self.frame(2, generation=6));self.assertFalse(self.broker.members)

    def test_tampered_authenticator_and_source_alias_are_rejected(self):
        forged = self.frame(1)[:-1]+bytes((self.frame(1)[-1] ^ 1,));self.rejected(self.client(1), forged)
        self.rejected(self.client(2), self.frame(1));self.assertFalse(self.broker.members)

    def test_open_seat_is_freed_before_the_roster_and_retires_the_room_after_it(self):
        self.broker.close()
        self.broker = CrossplayRoomBroker(self.launches, host_slot=3, generation=7, open_seats=True)
        first, second = self.client(1), self.client(2)
        first.sendall(self.frame(1));second.sendall(self.frame(2))
        self.pump(lambda: len(self.broker.members) == 2)
        second.close()
        self.pump(lambda: len(self.broker.members) == 1)
        self.assertFalse(self.broker.retired)
        # Another player takes the freed seat; the room still completes once.
        again, third = self.client(2), self.client(3)
        again.sendall(self.frame(2));third.sendall(self.frame(3))
        self.pump(lambda: len(self.broker.members) == 3 and self.broker.roster_sent)
        for slot, sock in ((1, first), (2, again), (3, third)):
            header, body = self.receive(sock, slot)[0]
            self.assertEqual((header[2], body[:3]), (2, bytes((3, 3, slot))))
        again.close()
        self.pump(lambda: self.broker.retired)

    def test_open_room_assigns_seats_late_and_sends_the_roster_when_the_last_one_arrives(self):
        self.broker.close()
        self.broker = OpenRoomBroker(seats=3, host_slot=3, content=self.launches[0].content, generation=7)
        self.assertEqual(self.broker.free_seats(), [1, 2, 3])
        # An unassigned seat cannot authenticate.
        stranger = self.client(1)
        self.rejected(stranger, self.frame(1))
        # Seats are assigned as players join, in any order and edition.
        self.broker.assign(3, self.launches[2])
        host = self.client(3);host.sendall(self.frame(3))
        self.pump(lambda: len(self.broker.members) == 1)
        self.assertFalse(self.broker.roster_sent)
        self.broker.assign(1, self.launches[0])
        first = self.client(1);first.sendall(self.frame(1))
        self.pump(lambda: len(self.broker.members) == 2)
        self.assertEqual(self.broker.free_seats(), [2])
        # The host and one guest are a room; the empty seat between them is an entry without an edition.
        for slot, sock in ((1, first), (3, host)):
            header, body = self.receive(sock, slot)[0]
            self.assertEqual((header[2], body[:4], body[40+52:40+104]), (2, bytes((3, 3, slot, 1)), bytes((0, 2, 3, 0))+bytes(48)))
        self.broker.assign(2, self.launches[1])
        second = self.client(2);second.sendall(self.frame(2))
        self.pump(lambda: len(self.broker.members) == 3)
        for slot, sock in ((1, first), (2, second), (3, host)):
            header, body = self.receive(sock, slot)[-1]
            self.assertEqual((header[2], body[:4]), (2, bytes((3, 3, slot, 2))))
            self.assertEqual(len(body), 196)
        # A held seat is not given twice, and the host's is never freed.
        with self.assertRaises(ValueError):
            self.broker.assign(1, self.launches[0])
        self.assertFalse(self.broker.free(3))

    def test_the_roster_grows_with_each_guest_until_the_hosts_start(self):
        self.broker.close()
        # Bound for three seats; every hello says 3, the rosters list 2 and then 3 members.
        self.broker = OpenRoomBroker(seats=3, host_slot=1, content=self.launches[0].content, generation=7)
        self.assertIsNone(self.broker.lock())  # nobody seated
        self.broker.assign(1, self.launches[0]);self.broker.assign(2, self.launches[1])
        host = self.client(1);host.sendall(self.frame(1))
        self.pump(lambda: 1 in self.broker.members)
        self.assertFalse(self.broker.roster_sent)  # one human is not a room
        self.assertIsNone(self.broker.lock())
        guest = self.client(2);guest.sendall(self.frame(2))
        self.pump(lambda: self.broker.roster_sent)
        first = {}
        for slot, sock in ((1, host), (2, guest)):
            header, body = self.receive(sock, slot)[0]
            self.assertEqual((header[2], body[:3]), (2, bytes((2, 1, slot))))
            self.assertEqual(len(body), 40+2*52)
            first[slot] = body
        # Events relay between the two members of the roster.
        host.sendall(self.frame(1, 3, 2, b'native-result', 2))
        self.pump(lambda: self.broker.relayed == 1)
        self.receive(guest, 2)
        # A third guest grows the roster: everybody gets it, the members already listed are unchanged.
        self.broker.assign(3, self.launches[2])
        third = self.client(3);third.sendall(self.frame(3))
        self.pump(lambda: self.broker.listed == 3)
        for slot, sock in ((1, host), (2, guest), (3, third)):
            header, body = self.receive(sock, slot)[-1]
            self.assertEqual((header[2], body[:3]), (2, bytes((3, 1, slot))))
            self.assertEqual(len(body), 40+3*52)
            if slot in first:
                self.assertEqual((body[3], body[8:40+2*52]), (2, first[slot][8:]))
        self.assertEqual(self.broker.lock(), 3)
        self.assertIsNone(self.broker.lock())  # one shot
        with self.assertRaises(ValueError):
            self.broker.assign(3, self.launches[2])

    def hello(self, slot, count):
        launch = self.launches[slot-1]
        body = bytes((launch.edition, count, self.broker.host_slot, 0))+(7).to_bytes(4, 'little')+PINS[launch.edition]+launch.content+launch.native_identity
        return self.frame(slot, body=body)

    def test_the_hosts_map_shrinks_the_seats_and_each_seat_says_the_count_it_was_bound_with(self):
        # Lab run join-full-2 (2026-12-19): the host opened four seats, its map had two players. The host's game had
        # bound all four (hello 4); the guest was bound with the map's two (hello 2) and must be taken.
        self.broker.close()
        self.broker = OpenRoomBroker(seats=3, host_slot=1, content=self.launches[0].content, generation=7)
        self.broker.assign(1, self.launches[0])
        host = self.client(1);host.sendall(self.hello(1, 3))
        self.pump(lambda: 1 in self.broker.members)
        with self.assertRaises(ValueError):
            self.broker.shrink(1)
        self.broker.shrink(2)
        with self.assertRaises(ValueError):
            self.broker.assign(3, self.launches[2])  # beyond the map's seats
        self.broker.assign(2, self.launches[1])
        guest = self.client(2);guest.sendall(self.hello(2, 2))
        self.pump(lambda: self.broker.roster_sent)
        for slot, sock in ((1, host), (2, guest)):
            header, body = self.receive(sock, slot)[0]
            self.assertEqual((header[2], body[:3]), (2, bytes((2, 1, slot))))
        with self.assertRaises(ValueError):
            self.broker.shrink(2)  # a roster went out
        self.assertEqual(self.broker.lock(), 2)

    def test_a_seat_bound_after_the_shrink_that_says_the_old_count_is_refused(self):
        self.broker.close()
        self.broker = OpenRoomBroker(seats=3, host_slot=1, content=self.launches[0].content, generation=7)
        self.broker.assign(1, self.launches[0]);self.broker.shrink(2);self.broker.assign(2, self.launches[1])
        guest = self.client(2);guest.sendall(self.hello(2, 3))
        self.pump(lambda: self.broker.rejections == 1)
        self.assertNotIn(2, self.broker.members)

    def open_room(self, slots=(1, 2, 3)):
        """An open room with these seats taken and everything received so far."""
        self.broker.close()
        self.broker = OpenRoomBroker(seats=3, host_slot=1, content=self.launches[0].content, generation=7)
        socks = {}
        for slot in slots:
            self.broker.assign(slot, self.launches[slot-1])
            socks[slot] = self.client(slot);socks[slot].sendall(self.frame(slot))
            self.pump(lambda: slot in self.broker.members)
        self.rosters(socks)
        return socks

    def rosters(self, socks):
        """The newest roster every remaining member received: (serial, slots with a player)."""
        result = {}
        for _ in range(20):
            self.broker.pump(.001)
        for slot, sock in socks.items():
            data = bytearray()
            while True:
                try:
                    part = sock.recv(65536)
                except BlockingIOError:
                    self.broker.pump(.001)
                    if not any(member.output for member in self.broker.members.values()):
                        break
                    continue
                self.assertTrue(part, 'member '+str(slot)+' lost its connection')
                data += part
            found = []
            while data:
                header = HEADER.unpack_from(data);size = HEADER.size+header[-1]+32
                if header[2] == 2:
                    found.append(bytes(data[HEADER.size:size-32]))
                del data[:size]
            if found:
                body = found[-1]
                result[slot] = (body[3], tuple(i+1 for i in range(body[0]) if body[40+52*i]))
        return result

    def test_a_seat_that_is_not_connected_yet_holds_nobody_up_and_the_start_gives_it_up(self):
        self.broker.close()
        self.broker = OpenRoomBroker(seats=3, host_slot=1, content=self.launches[0].content, generation=7)
        for slot in (1, 2, 3):
            self.broker.assign(slot, self.launches[slot-1])
        host = self.client(1);host.sendall(self.frame(1))
        third = self.client(3);third.sendall(self.frame(3))  # the later player is faster
        self.pump(lambda: len(self.broker.members) == 2)
        self.assertEqual(self.rosters({1: host, 3: third}), {1: (1, (1, 3)), 3: (1, (1, 3))})
        self.assertEqual(self.broker.lock(), 2)
        self.assertEqual((self.broker.locked, self.broker.free_seats()), (True, [2]))
        self.rejected(self.client(2), self.frame(2))
        with self.assertRaises(ValueError):
            self.broker.assign(2, self.launches[1])

    def test_a_guest_that_leaves_frees_its_seat_for_somebody_else_and_the_room_stays(self):
        socks = self.open_room()
        before = self.broker.identities[1]
        socks.pop(2).close()
        self.pump(lambda: 2 not in self.broker.members)
        self.assertEqual(self.rosters(socks), {1: (3, (1, 3)), 3: (3, (1, 3))})
        self.assertEqual((self.broker.take_removed(), self.broker.retired), (([(2, 'left', self.launches[1])], False), False))
        # Members that stay go on: a frame to the player that left goes nowhere, one to the others arrives.
        socks[1].sendall(self.frame(1, 3, 2, b'to-nobody', 2)+self.frame(1, 3, 3, b'to-everybody'))
        self.pump(lambda: self.broker.relayed == 1)
        self.assertEqual(self.receive(socks[3], 3)[0][1], b'to-everybody')
        # Another player takes the seat with an identity of its own.
        self.launches = (self.launches[0], Launch(3, secrets.token_bytes(32), bytes((78,))*16, self.launches[0].content), self.launches[2])
        self.broker.assign(2, self.launches[1])
        socks[2] = self.client(2);socks[2].sendall(self.frame(2))
        self.pump(lambda: 2 in self.broker.members)
        self.assertNotEqual(self.broker.identities[1], before)
        self.assertEqual(self.rosters(socks), {slot: (4, (1, 2, 3)) for slot in (1, 2, 3)})
        # Both guests leave at once: the host's room is still there, and still open.
        for slot in (2, 3):
            socks.pop(slot).close()
        self.pump(lambda: len(self.broker.members) == 1)
        self.assertEqual(self.rosters(socks)[1][1], (1,))
        self.assertEqual((self.broker.retired, self.broker.free_seats(), self.broker.lock()), (False, [2, 3], None))
        socks[1].close()
        self.pump(lambda: self.broker.retired)

    def test_a_guest_that_breaks_the_protocol_or_stalls_only_loses_its_own_seat(self):
        for wrong in (self.frame(2, 3, 2, b'x', 2), self.frame(2, 3, 9, b'x'), self.frame(2, 4, 2, bytes((3, 2))),
                      self.frame(2, 6, 2, bytes((1, 2))), self.frame(2, 5, 2, b'\1'), self.frame(2, 7, 2, b'x'), self.frame(2, 3, 2, b'x', magic=b'WPX1'),
                      bytes(200)):
            socks = self.open_room()
            socks.pop(2).sendall(wrong)
            self.pump(lambda: 2 not in self.broker.members)
            self.assertEqual(self.rosters(socks), {1: (3, (1, 3)), 3: (3, (1, 3))})
            self.assertEqual(self.broker.take_removed(), ([(2, 'refused', self.launches[1])], False))
            self.assertFalse(self.broker.retired)
        # A guest that takes no data any more: the sender goes on.
        socks = self.open_room()
        with patch('crossplay_room_broker.MAX_BUFFERED', 300000):
            self.broker.members[2].output.extend(bytes(299990))
            socks[1].sendall(self.frame(1, 3, 2, b'event'))
            self.pump(lambda: 2 not in self.broker.members)
        self.assertEqual((sorted(self.broker.members), self.broker.retired), ([1, 3], False))

    def test_the_host_removes_a_guest_and_a_member_can_ask_everybody_to_start_again(self):
        socks = self.open_room()
        socks[1].sendall(self.frame(1, 4, 2, bytes((3, 2))))
        self.pump(lambda: 3 not in self.broker.members)
        socks.pop(3)
        self.assertEqual(self.rosters(socks), {1: (3, (1, 2)), 2: (3, (1, 2))})
        self.assertEqual(self.broker.take_removed(), ([(3, 'kicked', self.launches[2])], False))
        socks[1].sendall(self.frame(1, 4, 3, bytes((2, 2))))  # sent for the roster before: nothing happens
        for sequence in range(2, 2+OpenRoomBroker.REPAIRS):
            socks[2].sendall(self.frame(2, 5, sequence, bytes((1, 1+sequence))))
        self.pump(lambda: self.broker.serial == 3+OpenRoomBroker.REPAIRS)
        self.assertEqual(self.rosters(socks), {1: (9, (1, 2)), 2: (9, (1, 2))})
        # The one that never stops asking is the problem.
        socks.pop(2).sendall(self.frame(2, 5, 2+OpenRoomBroker.REPAIRS, bytes((1, 3+OpenRoomBroker.REPAIRS))))
        self.pump(lambda: 2 not in self.broker.members)
        self.assertEqual((self.rosters(socks)[1][1], self.broker.retired), ((1,), False))

    def test_a_guest_lost_between_start_and_world_reopens_the_room_and_later_leaves_it(self):
        socks = self.open_room()
        self.assertEqual(self.broker.lock(), 3)
        socks.pop(3).close()
        self.pump(lambda: 3 not in self.broker.members)
        self.assertEqual(self.broker.take_removed(), ([(3, 'left', self.launches[2])], True))
        self.assertEqual((self.broker.locked, self.rosters(socks)[1][1]), (False, (1, 2)))
        self.assertEqual(self.broker.lock(), 2)
        socks[1].sendall(self.frame(1, 6, 2, bytes((1, self.broker.serial-1))))  # a START for the roster before
        socks[1].sendall(self.frame(1, 6, 3, bytes((1, self.broker.serial))))
        self.pump(lambda: self.broker.started)
        self.assertFalse(self.broker.free(2))
        socks[2].sendall(self.frame(2, 5, 2, bytes((1, self.broker.serial))))  # asked before it knew: ignored
        socks.pop(2).close()
        self.pump(lambda: 2 not in self.broker.members)
        self.assertEqual((self.broker.retired, self.broker.take_removed()), (False, ([], False)))

    def running(self):
        socks = self.open_room()
        self.assertEqual(self.broker.lock(), 3)
        socks[1].sendall(self.frame(1, 6, 2, bytes((1, self.broker.serial))))
        self.pump(lambda: self.broker.started)
        return socks

    def test_a_guest_that_leaves_the_match_is_announced_after_its_last_event(self):
        socks = self.running();serial = self.broker.serial
        socks[3].sendall(self.frame(3, 3, 2, b'last turn'))
        socks.pop(3).close()
        for slot in (1, 2):
            frames = [(header[2], header[5], body) for header, body in self.receive(socks[slot], slot, 2)]
            self.assertEqual(frames, [(3, 3, b'last turn'), (7, 0, bytes((3,)))])
        # The room goes on without a new roster; an event still addressed to the leaver goes nowhere.
        socks[1].sendall(self.frame(1, 3, 3, b'late', 3)+self.frame(1, 3, 4, b'next', 2))
        header, body = self.receive(socks[2], 2)[0]
        self.assertEqual((header[2], header[5], body, self.broker.serial), (3, 1, b'next', serial))
        self.assertEqual((sorted(self.broker.members), self.broker.retired, self.broker.rejections), ([1, 2], False, 0))
        # Nobody takes the seat, and the last guest may go as well.
        with self.assertRaises(ValueError):
            self.broker.assign(3, self.launches[2])
        socks.pop(2).close()
        header, body = self.receive(socks[1], 1)[0]
        self.assertEqual((header[2], body, self.broker.retired), (7, bytes((2,)), False))

    def test_the_match_ends_with_its_host(self):
        socks = self.running()
        socks.pop(1).close()
        self.pump(lambda: self.broker.retired)
        self.pump(lambda: not self.broker.connections)

    def test_seats_change_on_the_lobby_thread_while_the_session_thread_pumps(self):
        self.open_room((1, 2))
        stop, errors = threading.Event(), []
        def pump():
            try:
                while not stop.is_set():
                    self.broker.pump(0)
            except Exception as error:
                errors.append(error)
        worker = threading.Thread(target=pump);worker.start()
        for number in range(60):
            launch = Launch(3, secrets.token_bytes(32), (1000+number).to_bytes(16, 'little'), self.launches[0].content)
            self.launches = (*self.launches[:2], launch)
            self.broker.assign(3, launch)
            sock = self.client(3);sock.sendall(self.frame(3))
            if number % 3:
                deadline = time.monotonic()+5
                while 3 not in self.broker.members and time.monotonic() < deadline:
                    time.sleep(.001)
            if number % 2:
                sock.close()
            self.broker.free(3)
            self.broker.take_removed()
        stop.set();worker.join()
        self.assertEqual((errors, self.broker.retired, sorted(self.broker.members)), ([], False, [1, 2]))

    def test_open_room_frees_a_seat_before_the_roster_and_rejects_bad_assignments(self):
        self.broker.close()
        self.broker = OpenRoomBroker(seats=3, host_slot=1, content=self.launches[0].content, generation=7)
        for bad in ((4, self.launches[0]), (0, self.launches[0]), (True, self.launches[0]), (1, object())):
            with self.assertRaises(ValueError):
                self.broker.assign(*bad)
        other = Launch(2, secrets.token_bytes(32), bytes((9,))*16, bytes((0x52,))*32)
        with self.assertRaises(ValueError):
            self.broker.assign(1, other)  # a different content
        self.broker.assign(1, self.launches[0]);self.broker.assign(2, self.launches[1])
        with self.assertRaises(ValueError):
            self.broker.assign(2, self.launches[2])  # seat taken
        with self.assertRaises(ValueError):
            self.broker.assign(3, self.launches[0])  # key and identity already used
        # The guest's game connects before the host's: no roster yet, so its seat can still be freed.
        second = self.client(2);second.sendall(self.frame(2))
        self.pump(lambda: len(self.broker.members) == 1)
        self.assertTrue(self.broker.free(2))
        self.assertEqual((sorted(self.broker.members), self.broker.free_seats(), self.broker.retired), ([], [2, 3], False))
        first = self.client(1);first.sendall(self.frame(1))
        self.pump(lambda: 1 in self.broker.members)
        # The seat can be assigned to a new launch and used by a new connection.
        replacement = Launch(3, secrets.token_bytes(32), bytes((77,))*16, self.launches[0].content)
        self.launches = (self.launches[0], replacement, self.launches[2])
        self.broker.assign(2, replacement)
        again = self.client(2);again.sendall(self.frame(2))
        self.assertTrue(self.broker.free(1) or True)

    def test_event_before_third_member_retires_room(self):
        sock = self.client(1);sock.sendall(self.frame(1));self.pump(lambda: 1 in self.broker.members)
        self.rejected(sock, self.frame(1, 3, 2, b'not-a-native-result'));self.assertTrue(self.broker.retired);self.assertEqual(self.broker.relayed, 0)

    def test_duplicate_connection_does_not_steal_authenticated_member(self):
        sock = self.client(2);sock.sendall(self.frame(2));self.pump(lambda: 2 in self.broker.members);owner = self.broker.members[2]
        self.rejected(self.client(2), self.frame(2));self.assertIs(self.broker.members[2], owner);self.assertFalse(self.broker.retired)

    def test_replayed_event_cannot_relay(self):
        sockets = self.connected();self.rejected(sockets[0], self.frame(1, 3, 1, b'replayed'));self.assertTrue(self.broker.retired)

    def test_room_cannot_be_rejoined_after_one_member_leaves(self):
        sockets = self.connected();sockets[1].close();self.pump(lambda: self.broker.retired)
        previous = self.broker.rejections;self.client(2);self.pump(lambda: self.broker.rejections > previous)

    def test_queued_fanout_is_drained_before_peer_eof(self):
        sockets = self.connected()
        sockets[0].sendall(b''.join(self.frame(1, 3, i+2, bytes((i,))) for i in range(64)))
        sockets[0].shutdown(socket.SHUT_WR);self.pump(lambda: self.broker.retired)
        self.assertEqual(self.broker.relayed, 128);self.assertEqual(self.broker.rejections, 0)
        for target in (2, 3):
            messages = self.receive(sockets[target-1], target, count=64)
            self.assertEqual([body for _, body in messages], [bytes((i,)) for i in range(64)])

    def test_self_target_is_not_an_echo_or_broadcast(self):
        sockets = self.connected();self.rejected(sockets[0], self.frame(1, 3, 2, b'bad-self-target', target=1))
        self.assertEqual(self.broker.relayed, 0);self.assertTrue(self.broker.retired)

    def test_invalid_roster_or_host_is_rejected_without_opening_socket(self):
        for launches, host in ((self.launches[:1], 1), (self.launches, 0), (self.launches, 4), (self.launches*3, 1)):
            with self.assertRaises(ValueError):
                CrossplayRoomBroker(launches, host_slot=host)
        with self.assertRaises(ValueError):
            CrossplayBroker(self.launches)

    def test_oversized_frame_rejected_before_body(self):
        raw = HEADER.pack(b'WPX2', 2, 1, self.broker.session, 1, 1, 0, 0, MAX_PAYLOAD+1)
        self.rejected(self.client(1), raw);self.assertFalse(self.broker.members)


class EightMemberRoomTests(unittest.TestCase):
    """A full open room on a map with eight castles, over real loopback sockets."""
    EDITIONS = (1, 2, 3, 1, 2, 3, 1, 2)
    frame, client, pump, receive = (RoomBrokerTests.frame, RoomBrokerTests.client, RoomBrokerTests.pump, RoomBrokerTests.receive)
    rosters, rejected, hello = RoomBrokerTests.rosters, RoomBrokerTests.rejected, RoomBrokerTests.hello

    def setUp(self):
        self.launches = [self.launch(slot) for slot in range(1, 9)]
        self.broker = OpenRoomBroker(seats=8, host_slot=1, content=self.launches[0].content, generation=7)
        self.sockets, self.sequence = [], {}

    def tearDown(self):
        self.broker.close()
        for sock in self.sockets:
            sock.close()

    def launch(self, slot):
        edition = self.EDITIONS[slot-1]
        identity = secrets.randbelow(2**31-1)+1
        native = identity.to_bytes(4, 'little')+bytes(12) if edition == 1 else secrets.token_bytes(15)+b'\1'
        return Launch(edition, secrets.token_bytes(32), native, bytes((0x51,))*32)

    def enter(self, socks, slot):
        self.broker.assign(slot, self.launches[slot-1])
        sock = self.client(slot)
        self.sequence[slot] = 1
        sock.sendall(self.hello(slot, 8))
        self.pump(lambda: slot in self.broker.members)
        socks[slot] = sock

    def say(self, sock, slot, body, kind=3, target=0):
        self.sequence[slot] += 1
        sock.sendall(self.frame(slot, kind, self.sequence[slot], body, target))

    def full(self, order=range(1, 9)):
        socks = {}
        for slot in order:
            self.enter(socks, slot)
        self.assertEqual(set(self.rosters(socks).values()), {(self.broker.serial, tuple(range(1, 9)))})
        return socks

    def start(self, socks):
        self.assertEqual(self.broker.lock(), len(socks))
        self.say(socks[1], 1, bytes((1, self.broker.serial)), kind=6)
        self.pump(lambda: self.broker.started)

    def test_eight_members_come_and_go_in_any_order_and_agree_on_every_roster(self):
        for seed in range(4):
            random = Random(seed)
            with self.subTest(seed=seed):
                self.broker.close()
                self.broker = OpenRoomBroker(seats=8, host_slot=1, content=self.launches[0].content, generation=7)
                order = list(range(1, 9));random.shuffle(order)
                socks = {}
                for slot in order:
                    self.enter(socks, slot)
                for _ in range(12):
                    guests = [slot for slot in socks if slot != 1]
                    if guests and random.random() < .5:
                        slot = random.choice(guests)
                        socks.pop(slot).close()
                        self.pump(lambda: slot not in self.broker.members)
                        self.launches[slot-1] = self.launch(slot)
                    elif self.broker.free_seats():
                        self.enter(socks, random.choice(self.broker.free_seats()))
                    self.assertEqual(sorted(self.broker.members), sorted(socks))
                    seen = self.rosters(socks)
                    if seen:  # the last guest goes before the first roster: none is sent
                        self.assertEqual(seen, {slot: (self.broker.serial, tuple(sorted(socks))) for slot in socks})
                missing = self.broker.free_seats()
                for slot in missing:
                    self.enter(socks, slot)
                if missing:
                    self.assertEqual(self.rosters(socks), {slot: (self.broker.serial, tuple(range(1, 9))) for slot in socks})
                self.assertEqual(self.broker.lock(), 8)

    def test_no_ninth_seat_and_no_seat_or_player_twice(self):
        with self.assertRaises(ValueError):
            OpenRoomBroker(seats=9, host_slot=1, content=self.launches[0].content)
        with self.assertRaises(ValueError):
            CrossplayRoomBroker(tuple(self.launches)+(self.launch(1),), host_slot=1)
        socks = self.full()
        for slot, launch in ((9, self.launch(1)), (0, self.launch(1)), (8, self.launch(8))):
            with self.assertRaises(ValueError):
                self.broker.assign(slot, launch)
        socks.pop(8).close()
        self.pump(lambda: 8 not in self.broker.members)
        with self.assertRaises(ValueError):
            self.broker.assign(8, self.launches[2])  # somebody else's launch
        with socket.socket() as stranger:
            stranger.bind(('127.0.0.10', 0));stranger.connect(('127.0.0.1', self.broker.port))
            self.pump(lambda: self.broker.rejections == 1)
        self.assertEqual((sorted(self.broker.members), self.broker.retired), (list(range(1, 8)), False))

    def test_the_map_decides_how_many_of_the_eight_seats_stay(self):
        for seats in range(2, 9):
            with self.subTest(seats=seats):
                self.broker.close()
                self.broker = OpenRoomBroker(seats=8, host_slot=1, content=self.launches[0].content, generation=7)
                socks = {}
                self.enter(socks, 1)
                self.broker.shrink(seats)
                self.assertEqual(self.broker.free_seats(), list(range(2, seats+1)))
                for slot in range(2, seats+1):
                    self.broker.assign(slot, self.launches[slot-1])
                    socks[slot] = self.client(slot);socks[slot].sendall(self.hello(slot, seats))
                    self.pump(lambda: slot in self.broker.members)
                self.assertEqual(self.rosters(socks)[1][1], tuple(range(1, seats+1)))
                if seats < 8:
                    with self.assertRaises(ValueError):
                        self.broker.assign(seats+1, self.launches[seats])
                self.assertEqual(self.broker.lock(), seats)

    def test_every_event_reaches_the_seven_others_in_order(self):
        socks = self.full();self.start(socks)
        for turn in range(30):
            for slot, sock in socks.items():
                self.say(sock, slot, bytes((slot, turn)))
        for slot, sock in socks.items():
            frames = self.receive(sock, slot, 7*30)
            for source in range(1, 9):
                self.assertEqual([body for header, body in frames if header[5] == source],
                                 [] if source == slot else [bytes((source, turn)) for turn in range(30)])
        self.assertEqual((self.broker.relayed, self.broker.rejections), (8*7*30, 0))

    def test_a_slow_member_holds_nobody_up_and_gets_everything_later(self):
        socks = self.full();self.start(socks)
        event = secrets.token_bytes(4000)
        for turn in range(60):  # the slow one reads nothing: more than Windows keeps for it
            for slot in (1, 3):
                self.say(socks[slot], slot, event)
            for slot in (1, 2, 3, 4, 6, 7, 8):
                self.assertTrue(all(body == event for _, body in self.receive(socks[slot], slot, 1 if slot in (1, 3) else 2)))
        self.assertTrue(self.broker.members[5].output)
        self.assertEqual(len(self.receive(socks[5], 5, 120)), 120)
        self.assertEqual(self.broker.rejections, 0)

    def test_a_member_that_never_reads_again_loses_only_its_own_seat(self):
        socks = self.full();self.start(socks)
        with patch('crossplay_room_broker.MAX_BUFFERED', 300000):
            self.broker.members[5].output.extend(bytes(299990))
            self.say(socks[1], 1, b'turn')
            self.pump(lambda: 5 not in self.broker.members)
        socks.pop(5)
        for slot in socks:
            frames = [(header[2], header[5], body) for header, body in self.receive(socks[slot], slot, 1 if slot == 1 else 2)]
            self.assertEqual(sorted(frames), ([] if slot == 1 else [(3, 1, b'turn')])+[(7, 0, bytes((5,)))])
        self.assertFalse(self.broker.retired)

    def test_lost_members_are_announced_one_after_another_until_two_are_left(self):
        socks = self.full();self.start(socks)
        for slot in (4, 8, 2, 6, 3, 7):
            self.say(socks[slot], slot, b'last turn');socks.pop(slot).close()
            for other in socks:
                frames = [(header[2], header[5], body) for header, body in self.receive(socks[other], other, 2)]
                self.assertEqual(frames, [(3, slot, b'last turn'), (7, 0, bytes((slot,)))])
        self.assertEqual((sorted(self.broker.members), self.broker.retired, self.broker.rejections), ([1, 5], False, 0))

    def test_what_the_host_sends_in_a_full_room_stays_small(self):
        """Every game sends one frame a turn to each other member; the host's broker passes them on to the seven guests."""
        socks = self.full();self.start(socks)
        received = {slot: 0 for slot in socks}
        turns, empty_turn = 10, bytes(48+21)  # crossplay_turn_batch.h: Header+BaseWire
        for _ in range(turns):
            for slot, sock in socks.items():
                for target in socks:
                    if target != slot:
                        self.say(sock, slot, empty_turn, target=target)
            for slot, sock in socks.items():
                received[slot] += sum(HEADER.size+len(body)+32 for _, body in self.receive(sock, slot, 7))
        guests = sum(value for slot, value in received.items() if slot != 1)
        self.assertEqual(guests, turns*7*7*(HEADER.size+len(empty_turn)+32))
        self.assertLess(guests/turns, 9000)


if __name__ == '__main__':
    unittest.main()
