"""Loopback transport for rooms with a mix of original editions.

Reuses the pair broker's bounded nonblocking I/O and drain-before-EOF lifecycle.
The separate WPX2 handshake cannot be mistaken for a connected v1 pair.
No account caches, raw traffic logging or native game results are involved.
"""
import hmac
import secrets
import selectors

from crossplay_broker import CrossplayBroker, HEADER, Launch, MAX_BUFFERED, MAX_PAYLOAD, PINS


class CrossplayRoomBroker(CrossplayBroker):
    def __init__(self, launches, *, host_slot, session=None, generation=1, open_seats=False):
        if (type(launches) is not tuple or not 2 <= len(launches) <= 8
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


class OpenRoomBroker(CrossplayRoomBroker):
    """A room whose seats are taken one by one (docs/OPEN-ROOMS-PLAN.md, roster growth).

    The room exists from the start with a fixed number of seats (the bound every hello carries). A seat is assigned
    to a player's launch when that player joins. As soon as seats 1..M (M >= 2, host among them) are assigned and
    authenticated, every member gets the roster for M: the guest sits in the host's native lobby at once. Each further
    guest grows the roster; the members already listed never change. `lock()` (the host's START) ends the growth.
    A seat that is not in a roster yet is freed when its holder leaves; a listed member that leaves retires the room.
    """
    def __init__(self, *, seats, host_slot, content, session=None, generation=1):
        if (type(seats) is not int or not 2 <= seats <= 8 or type(host_slot) is not int or not 1 <= host_slot <= seats
                or type(content) is not bytes or len(content) != 32 or not any(content)
                or type(generation) is not int or not 1 <= generation <= 0xffffffff):
            raise ValueError('Invalid open room seats, host slot or generation')
        session = secrets.token_bytes(16) if session is None else session
        if type(session) is not bytes or len(session) != 16 or not any(session):
            raise ValueError('Expected a fresh nonzero room identifier')
        self.launches, self.session, self.content = [None]*seats, session, content
        self.host_slot, self.generation, self.count, self.bound = host_slot, generation, seats, seats
        self.open_seats, self.roster_sent, self.projections, self.locked = True, False, None, False
        self.listed = 0  # members in the last roster sent (0: none yet)
        self.hello_counts = [seats]*seats  # the seat count each seat's binding was made with (its MAP_SLOTS)
        self.allowed_addresses = tuple(f'127.0.0.{slot+1}' for slot in range(1,seats+1))
        self.identities = tuple(secrets.token_bytes(16) for _ in range(seats))
        if not all(any(value) for value in self.identities) or len(set(self.identities)) != seats or session in self.identities:
            raise ValueError('Room identity collision')
        order = [host_slot]+[slot for slot in range(1,seats+1) if slot != host_slot]
        self.logical_slots = tuple(order.index(slot)+1 for slot in range(1,seats+1))
        self.gold_view, self.history_view = [], []
        self._open_listener()

    def _drop(self, connection):
        if (not self.retired and connection.authenticated and connection.sock in self.connections
                and connection.slot > self.listed):
            # Not in a roster yet: the seat is freed, the room stays.
            self.connections.pop(connection.sock)
            self.selector.unregister(connection.sock);connection.sock.close()
            self.members.pop(connection.slot, None)
            return
        CrossplayBroker._drop(self, connection)

    def assign(self, slot, launch):
        """Give a free seat to a player's launch (key, native identity, edition)."""
        from crossplay_broker import Launch
        if (self.locked or self.retired or type(slot) is not int or not self.listed < slot <= self.bound
                or self.launches[slot-1] is not None or not isinstance(launch, Launch) or not launch.valid()
                or launch.content != self.content
                or any(other is not None and (other.key == launch.key or other.native_identity == launch.native_identity)
                       for other in self.launches)
                or launch.native_identity in self.identities or launch.native_identity == self.session):
            raise ValueError('Invalid room seat assignment')
        self.launches[slot-1] = launch
        self.hello_counts[slot-1] = self.bound

    def free(self, slot):
        """Release a seat that is in no roster yet (its holder left)."""
        if self.retired or type(slot) is not int or not self.listed < slot <= self.bound:
            return False
        connection = self.members.get(slot)
        if connection is not None:
            self._drop(connection)
        self.launches[slot-1] = None
        return True

    def shrink(self, seats):
        """The host's map has fewer players than the seats it opened: before anybody else holds a seat, the room keeps
        only that many. A seat given from now on is bound with the smaller count (its MAP_SLOTS) and says it in its
        hello; the host's seat keeps the count it was bound with (its adapter leaves the positions beyond the map empty)."""
        if (self.retired or self.locked or self.listed or type(seats) is not int or not 2 <= seats <= self.bound
                or any(launch is not None for launch in self.launches[seats:])
                or any(slot > seats for slot in self.members)):
            raise ValueError('Invalid room seat count')
        self.bound = self.count = seats

    def free_seats(self):
        return [slot for slot, launch in enumerate(self.launches, 1) if launch is None]

    def _grow(self):
        """Send the roster for every contiguous authenticated seat 1..M once M grew (M >= 2, host among them)."""
        if self.locked or self.retired:
            return
        count = 0
        while count < self.bound and self.launches[count] is not None and count+1 in self.members:
            count += 1
        if count < 2 or count <= self.listed or self.host_slot > count:
            return
        for slot in range(len(self.gold_view)+1, count+1):
            # Appended per seat: the views of the members already listed never change.
            launch = self.launches[slot-1]
            gold = launch.native_identity if launch.edition == 1 else (secrets.randbelow(0x7fffffff)+1).to_bytes(4, 'little')+bytes(12)
            history = self.identities[slot-1] if launch.edition == 1 else launch.native_identity
            if gold in self.gold_view or history in self.history_view:
                raise ValueError('Native projection collision; use a fresh room')
            self.gold_view.append(gold);self.history_view.append(history)
        views = (tuple(self.gold_view), tuple(self.history_view))
        self.projections = tuple(views[0] if self.launches[slot].edition == 1 else views[1] for slot in range(count))
        self.listed, self.roster_sent = count, True
        for slot in range(1, count+1):
            self._queue(self.members[slot], 2, 0, self._connected(slot))

    def _connected(self, viewer):
        count = self.listed
        body = bytearray((count, self.host_slot, viewer, 0))
        body.extend(self.generation.to_bytes(4, 'little'))
        body.extend(self.content)
        order = [self.host_slot]+[slot for slot in range(1, count+1) if slot != self.host_slot]
        for slot in range(1, count+1):
            body.extend((self.launches[slot-1].edition, slot, order.index(slot)+1, 0))
            body.extend(self.identities[slot-1])
            body.extend(self.launches[slot-1].native_identity)
            body.extend(self.projections[viewer-1][slot-1])
        return bytes(body)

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
            if not connection.authenticated:
                launch = self.launches[source-1]
                expected = (bytes((launch.edition, self.hello_counts[source-1], self.host_slot, 0))+self.generation.to_bytes(4, 'little')
                            +PINS[launch.edition]+launch.content+launch.native_identity)
                if self.retired or kind != 1 or target or sequence != 1 or source in self.members or body != expected:
                    raise ValueError('Room launch binding mismatch')
                connection.slot = source;connection.authenticated = True;self.members[source] = connection
                self._grow()
            else:
                # Events only between members of the roster sent; a seat outside it sends none.
                if (self.retired or kind != 3 or source != connection.slot or not body or source > self.listed
                        or target > self.listed or target == source):
                    raise ValueError('No complete room owns this event')
                targets = [value for slot, value in self.members.items()
                           if slot != source and slot <= self.listed and (not target or slot == target)]
                for other in targets:
                    if other.sequence_out >= 2**64-1 or len(other.output)+total > MAX_BUFFERED:
                        raise ValueError('Room fanout would exceed a bound')
                for other in targets:
                    self._queue(other, 3, source, body)
                    self.relayed += 1
            connection.sequence_in = sequence
            del connection.input[:total]

    def lockable(self):
        """Members of the roster sent if the room can still be closed (a roster with the host went out)."""
        if self.retired or self.locked or self.listed < 2:
            return None
        return self.listed

    def lock(self):
        """The host's START (docs/OPEN-ROOMS-PLAN.md, roster growth): no further guest joins this room.

        Seats beyond the roster sent are given up. Returns the member count, or None before the first roster.
        """
        count = self.lockable()
        if count is None:
            return None
        self.locked = True
        for slot in range(count+1, self.bound+1):
            connection = self.members.get(slot)
            if connection is not None:
                self._drop(connection)
            self.launches[slot-1] = None
        self.count = count
        return count
