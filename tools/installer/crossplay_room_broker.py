"""Loopback transport for rooms with a mix of original editions.

Reuses the pair broker's bounded nonblocking I/O and drain-before-EOF lifecycle.
The separate WPX2 handshake cannot be mistaken for a connected v1 pair.
No account caches, raw traffic logging or native game results are involved.
"""
import functools
import hmac
import secrets
import selectors
import threading
import time

from crossplay_broker import CrossplayBroker, HEADER, Launch, MAX_BUFFERED, MAX_PAYLOAD, PINS
from lobby_directory import MAX_MEMBERS


class CrossplayRoomBroker(CrossplayBroker):
    def __init__(self, launches, *, host_slot, session=None, generation=1, open_seats=False):
        if (type(launches) is not tuple or not 2 <= len(launches) <= MAX_MEMBERS
                or not all(isinstance(value, Launch) and value.valid() for value in launches)
                or len({value.key for value in launches}) != len(launches)
                or len({value.native_identity for value in launches}) != len(launches)
                or len({value.content for value in launches}) != 1
                or type(host_slot) is not int or not 1 <= host_slot <= len(launches)
                or type(generation) is not int or not 1 <= generation <= 0xffffffff):
            raise ValueError('Invalid room roster, host slot or generation')
        session = secrets.token_bytes(16) if session is None else session
        if type(session) is not bytes or len(session) != 16 or not any(session):
            raise ValueError('Expected a fresh nonzero room identifier')
        self.launches, self.session = launches, session
        # Open seats (docs/OPEN-ROOMS-PLAN.md): until the complete roster went out, a seat holder
        # that leaves frees its seat instead of retiring the room, so another player can take it.
        self.open_seats, self.roster_sent, self.locked = open_seats is True, False, False
        self.host_slot, self.generation = host_slot, generation
        self.count = len(launches)
        self.allowed_addresses = tuple(f'127.0.0.{slot+1}' for slot in range(1,self.count+1))
        self.identities = tuple(secrets.token_bytes(16) for _ in launches)
        if (not all(any(value) for value in self.identities)
                or len(set(self.identities)) != self.count or session in self.identities
                or any(value == launch.native_identity for value in self.identities for launch in launches)):
            raise ValueError('Room identity collision')
        self._project()
        slots = range(1,self.count+1)
        order = [host_slot]+[slot for slot in slots if slot != host_slot]
        self.logical_slots = tuple(order.index(slot)+1 for slot in slots)
        self._open_listener()

    def _drop(self, connection):
        if (self.open_seats and not self.roster_sent and not self.locked and not self.retired and connection.authenticated
                and connection.sock in self.connections):
            self.connections.pop(connection.sock)
            self.selector.unregister(connection.sock);connection.sock.close()
            self.members.pop(connection.slot, None)
            return
        super()._drop(connection)

    def _project(self):
        launches = self.launches
        gold_view = tuple(launch.native_identity if launch.edition == 1 else
                          (secrets.randbelow(0x7fffffff) + 1).to_bytes(4, 'little')+bytes(12)
                          for launch in launches)
        history_view = tuple(peer if launch.edition == 1 else launch.native_identity
                             for launch, peer in zip(launches, self.identities))
        if len(set(gold_view)) != self.count or len(set(history_view)) != self.count:
            raise ValueError('Native projection collision; use a fresh room')
        self.projections = tuple(gold_view if launch.edition == 1 else history_view for launch in launches)

    def _queue(self, connection, kind, source, body):
        if len(body) > MAX_PAYLOAD or connection.sequence_out >= 2**64-1:
            raise ValueError('Outgoing room bound')
        header = HEADER.pack(b'WPX2', 2, kind, self.session, connection.sequence_out+1,
                             source, connection.slot, 0, len(body))
        frame = header+body
        frame += hmac.digest(self.launches[connection.slot-1].key, frame, 'sha256')
        if len(connection.output)+len(frame) > MAX_BUFFERED:
            raise ValueError('Outgoing room budget')
        connection.sequence_out += 1
        connection.output.extend(frame)
        self.selector.modify(connection.sock, selectors.EVENT_READ | selectors.EVENT_WRITE, connection)

    def _connected(self, viewer):
        body = bytearray((self.count, self.host_slot, viewer, 0))
        body.extend(self.generation.to_bytes(4, 'little'))
        body.extend(self.launches[0].content)
        for slot, launch in enumerate(self.launches, 1):
            body.extend((launch.edition, slot, self.logical_slots[slot-1], 0))
            body.extend(self.identities[slot-1])
            body.extend(launch.native_identity)
            body.extend(self.projections[viewer-1][slot-1])
        return bytes(body)

    def _frames(self, connection):
        for _ in range(64):
            if len(connection.input) < HEADER.size:
                return
            magic, version, kind, session, sequence, source, target, reserved, length = HEADER.unpack_from(connection.input)
            if (magic != b'WPX2' or version != 2 or session != self.session or reserved or length > MAX_PAYLOAD
                    or not 1 <= source <= self.count or self.launches[source-1] is None
                    or connection.address != self.allowed_addresses[source-1]
                    or sequence != connection.sequence_in+1 or sequence >= 2**64):
                raise ValueError('Invalid room frame')
            total = HEADER.size+length+32
            if len(connection.input) < total:
                return
            frame = bytes(connection.input[:HEADER.size+length]);tag = bytes(connection.input[HEADER.size+length:total])
            if not hmac.compare_digest(hmac.digest(self.launches[source-1].key, frame, 'sha256'), tag):
                raise ValueError('Invalid room authenticator')
            body = frame[HEADER.size:]
            if not connection.authenticated:
                launch = self.launches[source-1]
                expected = (bytes((launch.edition, self.count, self.host_slot, 0))+self.generation.to_bytes(4, 'little')
                            +PINS[launch.edition]+launch.content+launch.native_identity)
                if self.retired or kind != 1 or target or sequence != 1 or source in self.members or body != expected:
                    raise ValueError('Room launch binding mismatch')
                connection.slot = source;connection.authenticated = True;self.members[source] = connection
                if len(self.members) == self.count:
                    if self.projections is None:
                        self._project()
                    self.roster_sent = True
                    for slot, member in self.members.items():
                        self._queue(member, 2, 0, self._connected(slot))
            else:
                if (self.retired or kind != 3 or source != connection.slot or not body or len(self.members) != self.count
                        or target > self.count or target == source):
                    raise ValueError('No complete room owns this event')
                targets = [value for slot, value in self.members.items() if slot != source and (not target or slot == target)]
                for other in targets:
                    if other.sequence_out >= 2**64-1 or len(other.output)+total > MAX_BUFFERED:
                        raise ValueError('Room fanout would exceed a bound')
                for other in targets:
                    self._queue(other, 3, source, body)
                    self.relayed += 1
            connection.sequence_in = sequence
            del connection.input[:total]


def _owned(method):
    """The lobby service assigns and frees seats on its thread while the session thread pumps the room."""
    @functools.wraps(method)
    def call(self, *args, **options):
        with self.guard:
            return method(self, *args, **options)
    return call


class OpenRoomBroker(CrossplayRoomBroker):
    """A room whose seats are taken and left one by one (docs/OPEN-ROOMS-PLAN.md, a room that survives its guests).

    The room exists from the start with a fixed number of seats (the bound every hello carries). A seat is assigned
    to a player's launch when that player joins. Every authenticated member is in the roster, in whatever order they
    arrive; the first roster goes out with the host and one guest. Each change (a member joined, left or was removed,
    or a member asked for a repair) sends a new roster with the next serial number, and every game synchronizes its
    lobby from the start again. A seat nobody holds is an entry without an edition; a member that stays keeps its
    entry. Only the host ends the room: a guest that leaves, stalls or breaks the protocol loses its own seat.
    `lock()` (the host's START) ends the joins, `started` (the host's game enters the world) the changes. A guest that
    leaves the running match only ends its own connection: the others get a frame (kind 7, its slot) after everything it
    sent, their games agree on its last turn and give its seat to an AI.
    """
    REPAIRS, REPAIR_SECONDS = 6, 60  # room-wide restarts a single member may ask for in this time

    def __init__(self, *, seats, host_slot, content, session=None, generation=1):
        if (type(seats) is not int or not 2 <= seats <= MAX_MEMBERS or type(host_slot) is not int or not 1 <= host_slot <= seats
                or type(content) is not bytes or len(content) != 32 or not any(content)
                or type(generation) is not int or not 1 <= generation <= 0xffffffff):
            raise ValueError('Invalid open room seats, host slot or generation')
        session = secrets.token_bytes(16) if session is None else session
        if type(session) is not bytes or len(session) != 16 or not any(session):
            raise ValueError('Expected a fresh nonzero room identifier')
        self.launches, self.session, self.content = [None]*seats, session, content
        self.host_slot, self.generation, self.count, self.bound = host_slot, generation, seats, seats
        self.open_seats, self.roster_sent, self.projections, self.locked = True, False, None, False
        self.started = self.reopened = False
        self.listed = 0  # entries in the last roster sent (0: none yet)
        self.serial = 0  # of the last roster sent, 1..255 and around
        # (slot, reason, launch) of guests the room lost by itself, for the lobby service: 'left', 'kicked', 'refused'.
        self.removed = []
        self.repairs, self.stalled = {}, []
        self.guard = threading.RLock()
        self.hello_counts = [seats]*seats  # the seat count each seat's binding was made with (its MAP_SLOTS)
        self.allowed_addresses = tuple(f'127.0.0.{slot+1}' for slot in range(1,seats+1))
        self.identities = [secrets.token_bytes(16) for _ in range(seats)]
        if not all(any(value) for value in self.identities) or len(set(self.identities)) != seats or session in self.identities:
            raise ValueError('Room identity collision')
        self.gold_view, self.history_view = [None]*seats, [None]*seats
        self._open_listener()

    def _drop(self, connection):
        slot = connection.slot
        if (self.retired or not connection.authenticated or connection.sock not in self.connections
                or self.members.get(slot) is not connection or slot == self.host_slot):
            CrossplayBroker._drop(self, connection)
            return
        # A guest: its seat is freed, the room stays.
        self.connections.pop(connection.sock)
        self.selector.unregister(connection.sock);connection.sock.close()
        self.members.pop(slot)
        if self.started:
            for member in tuple(self.members.values()):
                self._deliver(member, 7, 0, bytes((slot,)))
            return
        self._vacate(slot, 'left')

    def _vacate(self, slot, reason):
        self.removed.append((slot, reason, self.launches[slot-1]))
        self.launches[slot-1] = None
        while True:  # The next player of this seat is somebody else.
            identity = secrets.token_bytes(16)
            if any(identity) and identity != self.session and identity not in self.identities:
                break
        self.identities[slot-1] = identity
        self.gold_view[slot-1] = self.history_view[slot-1] = None
        self.repairs.pop(slot, None)
        if self.locked:
            # The host pressed START, but its game did not enter the world: back to the open lobby.
            self.locked, self.reopened = False, True
        if self.listed:
            self._roster()

    def _reject(self, connection):
        before = len(self.removed)
        CrossplayRoomBroker._reject(self, connection)
        self._blame(before, 'refused')

    def _blame(self, before, reason):
        """The first guest removed since `before` left for this reason."""
        if len(self.removed) > before:
            slot, _, launch = self.removed[before]
            self.removed[before] = (slot, reason, launch)

    @_owned
    def assign(self, slot, launch):
        """Give a free seat to a player's launch (key, native identity, edition)."""
        from crossplay_broker import Launch
        if (self.locked or self.retired or type(slot) is not int or not 1 <= slot <= self.bound
                or self.launches[slot-1] is not None or not isinstance(launch, Launch) or not launch.valid()
                or launch.content != self.content
                or any(other is not None and (other.key == launch.key or other.native_identity == launch.native_identity)
                       for other in self.launches)
                or launch.native_identity in self.identities or launch.native_identity == self.session):
            raise ValueError('Invalid room seat assignment')
        self.launches[slot-1] = launch
        self.hello_counts[slot-1] = self.bound

    @_owned
    def free(self, slot):
        """Release a guest's seat for the lobby service (the player left or was removed). False once the match runs."""
        if self.retired or self.started or type(slot) is not int or not 1 <= slot <= self.bound or slot == self.host_slot:
            return False
        connection = self.members.get(slot)
        if connection is not None:
            before = len(self.removed)
            self._drop(connection)
            del self.removed[before:before+1]  # the caller knows
        self.launches[slot-1] = None
        return True

    @_owned
    def shrink(self, seats):
        """The host's map has fewer players than the seats it opened: before anybody else holds a seat, the room keeps
        only that many. A seat given from now on is bound with the smaller count (its MAP_SLOTS) and says it in its
        hello; the host's seat keeps the count it was bound with (its adapter leaves the positions beyond the map empty)."""
        if (self.retired or self.locked or self.listed or type(seats) is not int or not 2 <= seats <= self.bound
                or any(launch is not None for launch in self.launches[seats:])
                or any(slot > seats for slot in self.members)):
            raise ValueError('Invalid room seat count')
        self.bound = self.count = seats

    @_owned
    def unlock(self):
        """The host opens the room again after its START closed it; False once its game entered the world."""
        if self.retired or self.started or not self.locked:
            return False
        self.locked = False
        self._grow()
        return True

    def free_seats(self):
        return [slot for slot, launch in enumerate(self.launches[:self.bound], 1) if launch is None]

    def _grow(self):
        """A member connected: send the roster once the host and one guest are here."""
        if self.locked or self.retired or self.host_slot not in self.members or (not self.listed and len(self.members) < 2):
            return
        for slot in sorted(self.members):
            if self.gold_view[slot-1] is not None:
                continue
            # Set once per member: the views of the members already listed never change.
            launch = self.launches[slot-1]
            gold = launch.native_identity if launch.edition == 1 else (secrets.randbelow(0x7fffffff)+1).to_bytes(4, 'little')+bytes(12)
            history = self.identities[slot-1] if launch.edition == 1 else launch.native_identity
            if gold in self.gold_view or history in self.history_view:
                raise ValueError('Native projection collision; use a fresh room')
            self.gold_view[slot-1], self.history_view[slot-1] = gold, history
        self._roster()

    def _roster(self):
        # The entries never get fewer: a guest binds its seat numbers once.
        self.listed, self.roster_sent = max(self.listed, max(self.members, default=0)), True
        self.serial = self.serial % 255+1
        for slot in sorted(self.members):
            member = self.members.get(slot)
            if member is not None and self.gold_view[slot-1] is not None:
                self._deliver(member, 2, 0, self._connected(slot))

    def _deliver(self, member, kind, source, body):
        """Queue a frame; a member that does not take its data any more is dropped, never the one that sent it."""
        if member.sequence_out >= 2**64-2 or len(member.output)+HEADER.size+len(body)+32 > MAX_BUFFERED:
            self.stalled.append(member)
            return False
        self._queue(member, kind, source, body)
        return True

    def _connected(self, viewer):
        count = self.listed
        body = bytearray((count, self.host_slot, viewer, self.serial))
        body.extend(self.generation.to_bytes(4, 'little'))
        body.extend(self.content)
        order = [self.host_slot]+[slot for slot in range(1, count+1) if slot != self.host_slot]
        for slot in range(1, count+1):
            present = self.gold_view[slot-1] is not None
            body.extend((self.launches[slot-1].edition if present else 0, slot, order.index(slot)+1, 0))
            if not present:
                body.extend(bytes(48))
                continue
            body.extend(self.identities[slot-1])
            body.extend(self.launches[slot-1].native_identity)
            view = self.gold_view if self.launches[viewer-1].edition == 1 else self.history_view
            body.extend(view[slot-1])
        return bytes(body)

    def _repair(self, slot, now=None):
        """A member lost the thread before the match: everybody synchronizes the lobby from the start again. A member
        that asks again and again is the problem itself and loses its seat."""
        now = time.monotonic() if now is None else now
        recent = [at for at in self.repairs.get(slot, ()) if now-at < self.REPAIR_SECONDS]+[now]
        self.repairs[slot] = recent
        if len(recent) > self.REPAIRS:
            raise ValueError('Too many room repairs')
        self._roster()

    def _control(self, source, kind, body):
        if len(body) != 2:
            raise ValueError('Invalid room control')
        if self.started or body[1] != self.serial:
            return  # sent before the sender knew; it has the next roster on its way
        if kind == 4:  # the host removes a guest
            if source != self.host_slot or not 1 <= body[0] <= self.bound or body[0] == source:
                raise ValueError('Invalid room removal')
            if body[0] in self.members:
                before = len(self.removed)
                self._drop(self.members[body[0]])
                self._blame(before, 'kicked')
        elif kind == 5:
            self._repair(source)
        else:  # 6: the host's game enters the world
            if source != self.host_slot or not self.listed:
                raise ValueError('Invalid room start')
            self.started = True

    def _frames(self, connection):
        for _ in range(64):
            if len(connection.input) < HEADER.size:
                return
            magic, version, kind, session, sequence, source, target, reserved, length = HEADER.unpack_from(connection.input)
            if (magic != b'WPX2' or version != 2 or session != self.session or reserved or length > MAX_PAYLOAD
                    or not 1 <= source <= self.bound or self.launches[source-1] is None
                    or connection.address != self.allowed_addresses[source-1]
                    or sequence != connection.sequence_in+1 or sequence >= 2**64):
                raise ValueError('Invalid room frame')
            total = HEADER.size+length+32
            if len(connection.input) < total:
                return
            frame = bytes(connection.input[:HEADER.size+length]);tag = bytes(connection.input[HEADER.size+length:total])
            if not hmac.compare_digest(hmac.digest(self.launches[source-1].key, frame, 'sha256'), tag):
                raise ValueError('Invalid room authenticator')
            body = frame[HEADER.size:]
            connection.sequence_in = sequence
            del connection.input[:total]
            if not connection.authenticated:
                launch = self.launches[source-1]
                expected = (bytes((launch.edition, self.hello_counts[source-1], self.host_slot, 0))+self.generation.to_bytes(4, 'little')
                            +PINS[launch.edition]+launch.content+launch.native_identity)
                if self.retired or self.locked or kind != 1 or target or sequence != 1 or source in self.members or body != expected:
                    raise ValueError('Room launch binding mismatch')
                connection.slot = source;connection.authenticated = True;self.members[source] = connection
                self._grow()
            elif self.retired or source != connection.slot or not body:
                raise ValueError('No complete room owns this event')
            elif kind in (4, 5, 6):
                if target or self.gold_view[source-1] is None:
                    raise ValueError('Invalid room control')
                self._control(source, kind, body)
            else:
                # Events only between members of the roster sent; a seat outside it sends none.
                if (kind != 3 or self.gold_view[source-1] is None or target > self.bound or target == source):
                    raise ValueError('No complete room owns this event')
                # A target that left meanwhile gets nothing; the sender has a new roster on its way.
                for slot, other in tuple(self.members.items()):
                    if slot != source and self.gold_view[slot-1] is not None and (not target or slot == target):
                        self.relayed += self._deliver(other, 3, source, body)
            if connection.sock not in self.connections:
                return

    @_owned
    def pump(self, timeout=.01):
        super().pump(timeout)
        while self.stalled and not self.retired:
            self._reject(self.stalled.pop())

    @_owned
    def take_removed(self):
        """The guests the room lost since the last call, and whether that reopened a room the host's START had closed."""
        removed, reopened = self.removed, self.reopened
        self.removed, self.reopened = [], False
        return removed, reopened

    @_owned
    def close(self):
        self.retired = True  # everybody goes: nobody hears of the others any more
        super().close()

    def lockable(self):
        """Members of the roster sent if the room can still be closed (the host and a guest are in it)."""
        if self.retired or self.locked or not self.listed or len(self.members) < 2:
            return None
        return len(self.members)

    @_owned
    def lock(self):
        """The host's START (docs/OPEN-ROOMS-PLAN.md, roster growth): no further guest joins this room.

        Seats beyond the roster sent are given up. Returns the member count, or None before the first roster.
        """
        count = self.lockable()
        if count is None:
            return None
        self.locked, self.reopened = True, False
        for slot in range(1, self.bound+1):
            if slot not in self.members:
                self.launches[slot-1] = None
        self.count = count
        return count
