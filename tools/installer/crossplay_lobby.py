"""Public crossplay lobby: one owned EasyTier room, many seats, any host edition.

The host keeps the verified loopback room broker (`CrossplayRoomBroker`). Remote
seats reach it through one overlay listener (TCP 9113, the only port the
crossplay ACL opens). Every overlay connection starts with a fixed preface:

    b'WPL1' | kind | slot | reserved(2) | token(32)

kind 1 is the launcher control channel (token = room control secret), kind 2 is
one game's room stream (token = that seat's fresh secret). Room streams are
connected to the broker from `127.0.0.<slot+1>`, so the broker's existing
address and per-launch HMAC checks are unchanged. Game sockets stay loopback;
no native socket is opened on the overlay.

Nothing listens on import. Account caches, raw frames and keys are never logged.
"""
import hmac
import importlib
import ipaddress
import json
from pathlib import Path
import re
import secrets
import socket
import struct
import sys
import time

from lobby_directory import MAX_MEMBERS

PORT = 9113
MAGIC = b'WPL1'
CONTROL, SEAT, INVITE = 1, 2, 3
PREFACE = struct.Struct('!4sBBH32s')
MAX_PENDING = 16
PEER_PENDING = 4  # of them from one address: one peer never uses them all up
KICK_SECONDS = 60  # a removed player is refused this long
MAX_MESSAGE = 16 * 1024
MAX_OUTPUT = 256 * 1024
MAX_HUMANS = MAX_MEMBERS
# Seats of a lobby opened from a running game, before its host chose a map: the map's players then decide (choose_map).
# The player gives no count; the host closes seats on the lobby screen of the game.
ROOM_SEATS = MAX_HUMANS
# 2: the host places the newcomers and offers free seats one change at a time (S7RSEAT, positions in its Hello).
PROTOCOL = 2
# Up to rc4.20 the adapters of a room with a Gold host and a Gold guest wait for ever in the lobby (every member's
# adapter has the check, also a History guest's). A launcher says in its hello, its roster and its start message that its
# adapter plays such rooms; without that word the join is refused with a text instead of a page without seats.
GOLD_ROOMS = 'gold_rooms'
RULES = 'rules'  # start message: the digest of the map's Map Forge variant, which was sent just before (map_rules.py)
EDITIONS = (1, 2, 3)


def gateway_module():
    """The audited stream/TUN helpers ship in the Gold payload; reuse them unchanged."""
    folder = Path(__file__).resolve().parent
    if not (folder / 'easytier_gateway.py').is_file():
        folder = folder.parent / 'gold'
    previous = sys.path[:]
    try:
        sys.path.insert(0, str(folder))
        return importlib.import_module('easytier_gateway')
    finally:
        sys.path[:] = previous


_gateway = gateway_module()
GatewayError = _gateway.GatewayError
StreamBridge = _gateway.StreamBridge
_pin_interface = _gateway.pin_interface
_tunnel_alive = _gateway.tunnel_alive
_tunnel_state = _gateway.tunnel_state


def is_lan(overlay):
    """A LAN lobby's network (crossplay_lan.LanOverlay) instead of the EasyTier overlay."""
    return getattr(overlay, 'lan', False) is True


def pin_interface(sock, interface):
    from lobby_directory import LanInterface
    # LAN sockets are bound to the LAN interface address and talk to peers of the same subnet.
    if not isinstance(interface, LanInterface):
        _pin_interface(sock, interface)


def tunnel_alive(overlay):
    return overlay.alive() is True if is_lan(overlay) else _tunnel_alive(overlay)


def tunnel_state(overlay, peer):
    """The verified interface for talking to `peer` (EasyTier: the tunnel checks; LAN: same interface and subnet)."""
    if not is_lan(overlay):
        return _tunnel_state(overlay, peer)
    if not tunnel_alive(overlay):
        raise GatewayError('owned-crossplay-tunnel-required')
    interface, _ = overlay.snapshot()
    address = ipaddress.IPv4Address(peer)
    if (interface.address != overlay.address or address not in overlay.room.network or peer == overlay.address
            or bool(overlay.host) != (overlay.address == overlay.room.coordinator)
            or (not overlay.host and peer != overlay.room.coordinator)):
        raise GatewayError('tunnel-peer-or-interface-mismatch')
    return interface


class LobbyError(ValueError):
    pass


def secret():
    while True:
        value = secrets.token_bytes(32)
        if any(value):
            return value


def preface(kind, slot, token):
    if (kind not in (CONTROL, SEAT, INVITE) or type(slot) is not int or not 0 <= slot <= 8
            or (kind == SEAT) == (slot == 0) or type(token) is not bytes or len(token) != 32):
        raise LobbyError('crossplay_lobby_invalid')
    return PREFACE.pack(MAGIC, kind, slot, 0, token)


def seat_address(slot):
    return f'127.0.0.{slot + 1}'


def _host_interface(overlay):
    if (getattr(overlay, 'crossplay', False) is not True or overlay.host is not True
            or not tunnel_alive(overlay)):
        raise GatewayError('owned-crossplay-tunnel-required')
    interface, peers = overlay.snapshot()
    if is_lan(overlay):
        if interface.address != overlay.address or overlay.address != overlay.room.coordinator:
            raise GatewayError('tunnel-peer-or-interface-mismatch')
        return interface, peers
    if (interface.address != overlay.address or interface.name != overlay.device_name
            or interface.prefix_length != 24 or overlay.address != overlay.room.coordinator):
        raise GatewayError('tunnel-peer-or-interface-mismatch')
    return interface, peers


class _Pending:
    def __init__(self, sock, peer, deadline):
        self.sock, self.peer, self.deadline = sock, peer, deadline
        self.buffer = bytearray()


class LobbyGateway:
    """Host side: accept many overlay peers, route each by its preface.

    A failing connection is closed alone; only tunnel loss or an interface change
    closes the gateway. Room routes are installed per generation by the owner.
    """
    STATUS_INTERVAL = .25

    def __init__(self, overlay, *, control_token, preface_seconds=10, invite=None):
        if (type(control_token) is not bytes or len(control_token) != 32 or not any(control_token)
                or type(preface_seconds) is not int or not 2 <= preface_seconds <= 60):
            raise ValueError('Invalid lobby gateway bounds')
        self.overlay, self.control_token = overlay, control_token
        self.preface_seconds = preface_seconds
        # LAN lobbies only: invite(content_digest) -> invitation text, or None when no seat is free.
        self.invite = invite if is_lan(overlay) else None
        self.listener = None
        self.pending, self.controls = [], []
        self.routes, self.bridges = {}, {}
        self.closed = False
        self.interface, peers = _host_interface(overlay)
        self.peers = peers if is_lan(overlay) else frozenset(peers)
        self.checked_at = time.monotonic()
        try:
            self.listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            pin_interface(self.listener, self.interface)
            self.listener.bind((overlay.address, PORT))
            self.listener.listen(MAX_PENDING)
            self.listener.setblocking(False)
        except BaseException:
            self.close()
            raise

    # Room routes -------------------------------------------------------------
    def route(self, slot, token, broker_port):
        if (self.closed or type(slot) is not int or not 1 <= slot <= 8 or slot in self.routes
                or type(token) is not bytes or len(token) != 32 or not any(token)
                or type(broker_port) is not int or not 1024 <= broker_port <= 65535):
            raise LobbyError('crossplay_lobby_invalid')
        self.routes[slot] = (token, broker_port)

    def release_route(self, slot):
        """Open seats: forget one seat's route (its player left before the room was complete)."""
        self.routes.pop(slot, None)
        entry = self.bridges.pop(slot, None)
        if entry is not None:
            entry[0].close()

    def clear_routes(self):
        self.routes.clear()
        for bridge, _ in self.bridges.values():
            bridge.close()
        self.bridges.clear()

    def take_controls(self):
        result, self.controls = self.controls, []
        return result

    def seat_peers(self):
        return {slot: peer for slot, (bridge, peer) in self.bridges.items() if not bridge.closed}

    # Service tick ------------------------------------------------------------
    def _refresh(self, now, force=False):
        if not force and now - self.checked_at < self.STATUS_INTERVAL:
            return
        interface, peers = _host_interface(self.overlay)
        if interface != self.interface:
            raise GatewayError('tunnel-interface-changed')
        self.peers, self.checked_at = (peers if is_lan(self.overlay) else frozenset(peers)), now

    def _admissible(self, address):
        peer = ipaddress.IPv4Address(address)
        network = self.overlay.room.network
        return (peer in network and address != self.overlay.address
                and peer not in (network.network_address, network.broadcast_address))

    def _accept(self, now):
        for _ in range(MAX_PENDING):
            try:
                sock, address = self.listener.accept()
            except BlockingIOError:
                return
            if (not self._admissible(address[0]) or len(self.pending) >= MAX_PENDING
                    or sum(item.peer == address[0] for item in self.pending) >= PEER_PENDING):
                sock.close()
                continue
            try:
                pin_interface(sock, self.interface)
                sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                sock.setblocking(False)
            except (OSError, GatewayError):
                sock.close()
                continue
            self.pending.append(_Pending(sock, address[0], now + self.preface_seconds))
            hurry = getattr(self.overlay, 'hurry', None)
            if address[0] not in self.peers and callable(hurry):
                hurry()  # a new guest: its tunnel must be listed before its connection is served

    def _settle(self, item):
        magic, kind, slot, reserved, token = PREFACE.unpack(bytes(item.buffer))
        if magic != MAGIC or reserved:
            return False
        if kind == INVITE and slot == 0 and self.invite is not None:
            # A LAN peer of the same catalog gets the invitation while a seat is free; the connection ends here.
            text = self.invite(token)
            if text is not None:
                data = text.encode('ascii')
                item.sock.settimeout(1)
                item.sock.sendall(struct.pack('!H', len(data)) + data)
            return False
        if kind == CONTROL and slot == 0 and hmac.compare_digest(token, self.control_token):
            self.controls.append((item.sock, item.peer))
            return True
        if kind != SEAT or slot not in self.routes or slot in self.bridges:
            return False
        expected, broker_port = self.routes[slot]
        if not hmac.compare_digest(token, expected):
            return False
        target = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        try:
            target.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            target.settimeout(3)
            target.bind((seat_address(slot), 0))
            target.connect(('127.0.0.1', broker_port))
            self.bridges[slot] = (StreamBridge(item.sock, target), item.peer)
        except BaseException:
            target.close()
            raise
        return True

    def _prefaces(self, now):
        keep = []
        for item in self.pending:
            settled = False
            try:
                if item.peer in self.peers:
                    try:
                        data = item.sock.recv(PREFACE.size - len(item.buffer))
                    except BlockingIOError:
                        data = None
                    if data == b'':
                        raise OSError('preface-eof')
                    if data:
                        item.buffer.extend(data)
                    if len(item.buffer) == PREFACE.size:
                        if not self._settle(item):
                            raise OSError('preface-rejected')
                        settled = True
                if not settled and now >= item.deadline:
                    raise OSError('preface-timeout')
            except (OSError, GatewayError):
                item.sock.close()
                continue
            if not settled:
                keep.append(item)
        self.pending = keep

    def pump(self):
        if self.closed:
            return
        try:
            now = time.monotonic()
            if not tunnel_alive(self.overlay):
                raise GatewayError('tunnel-ended')
            self._refresh(now)
            self._accept(now)
            if self.pending:
                self._prefaces(now)
            for slot, (bridge, peer) in tuple(self.bridges.items()):
                if peer not in self.peers:
                    bridge.close()
                else:
                    try:
                        bridge.pump()
                    except GatewayError:
                        pass
                if bridge.closed:
                    del self.bridges[slot]
        except BaseException:
            self.close()
            raise

    def close(self):
        if self.closed:
            return
        self.closed = True
        if self.listener is not None:
            self.listener.close()
            self.listener = None
        for item in self.pending:
            item.sock.close()
        self.pending = []
        for sock, _ in self.controls:
            sock.close()
        self.controls = []
        self.clear_routes()


class SeatGateway:
    """Guest side: one loopback entrance for this seat's game, tunnelled to the host."""
    def __init__(self, overlay, *, slot, token):
        if (type(slot) is not int or not 1 <= slot <= 8 or type(token) is not bytes
                or len(token) != 32 or not any(token) or overlay.host):
            raise ValueError('Invalid seat gateway')
        self.overlay, self.slot, self.token = overlay, slot, token
        self.peer = overlay.room.coordinator
        self.interface = tunnel_state(overlay, self.peer)
        self.checked_at = time.monotonic()
        self.listener = self.bridge = None
        self.closed = False
        try:
            self.listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            self.listener.bind(('127.0.0.1', 0))
            self.listener.listen(1)
            self.listener.setblocking(False)
            self.port = self.listener.getsockname()[1]
        except BaseException:
            self.close()
            raise

    def pump(self):
        if self.closed:
            return
        try:
            now = time.monotonic()
            if not tunnel_alive(self.overlay):
                raise GatewayError('tunnel-ended')
            if now - self.checked_at >= 2:
                if tunnel_state(self.overlay, self.peer) != self.interface:
                    raise GatewayError('tunnel-interface-changed')
                self.checked_at = now
            if self.bridge is None:
                try:
                    accepted, address = self.listener.accept()
                except BlockingIOError:
                    return
                if address[0] != seat_address(self.slot):
                    accepted.close()
                    raise GatewayError('tunnel-source-mismatch')
                target = None
                try:
                    accepted.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                    target = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                    target.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                    target.settimeout(5)
                    pin_interface(target, self.interface)
                    target.bind((self.overlay.address, 0))
                    target.connect((self.peer, PORT))
                    target.sendall(preface(SEAT, self.slot, self.token))
                    self.bridge = StreamBridge(accepted, target)
                except BaseException:
                    accepted.close()
                    if target is not None:
                        target.close()
                    raise
                self.listener.close()
                self.listener = None
            self.bridge.pump()
            if self.bridge.closed:
                self.close()
        except BaseException:
            self.close()
            raise

    def close(self):
        if self.closed:
            return
        self.closed = True
        if self.listener is not None:
            self.listener.close()
            self.listener = None
        if self.bridge is not None:
            self.bridge.close()


# Control channel ---------------------------------------------------------------
class Channel:
    """Length-prefixed JSON messages on one nonblocking stream, bounded both ways."""
    HEADER = struct.Struct('!I')
    PING_SECONDS = 5
    SILENCE_SECONDS = 30

    def __init__(self, sock, peer=None):
        self.sock, self.peer = sock, peer
        self.input, self.output = bytearray(), bytearray()
        self.closed = False
        self.heard = self.spoke = time.monotonic()
        sock.setblocking(False)

    def send(self, message):
        if self.closed:
            raise LobbyError('crossplay_lobby_closed')
        raw = json.dumps(message, ensure_ascii=True, sort_keys=True, separators=(',', ':')).encode('ascii')
        if not raw or len(raw) > MAX_MESSAGE or len(self.output) + len(raw) + 4 > MAX_OUTPUT:
            raise LobbyError('crossplay_lobby_invalid')
        self.output += self.HEADER.pack(len(raw)) + raw
        self.spoke = time.monotonic()

    def pump(self):
        """Flush and read; returns complete messages. EOF or a bad frame closes."""
        if self.closed:
            return []
        messages = []
        try:
            while self.output:
                try:
                    written = self.sock.send(self.output)
                except BlockingIOError:
                    break
                if not written:
                    raise OSError('control-write-closed')
                del self.output[:written]
            for _ in range(64):
                try:
                    data = self.sock.recv(MAX_MESSAGE + 4 - len(self.input))
                except BlockingIOError:
                    break
                if not data:
                    raise OSError('control-eof')
                self.input += data
                self.heard = time.monotonic()
                while len(self.input) >= 4:
                    size = self.HEADER.unpack_from(self.input)[0]
                    if not 1 <= size <= MAX_MESSAGE:
                        raise OSError('control-frame')
                    if len(self.input) < 4 + size:
                        break
                    raw = bytes(self.input[4:4 + size])
                    del self.input[:4 + size]
                    value = json.loads(raw.decode('ascii'))
                    if not isinstance(value, dict) or not isinstance(value.get('t'), str):
                        raise OSError('control-message')
                    if value['t'] != 'ping':
                        messages.append(value)
                if len(messages) >= 64:
                    break
            # Both launchers ping; a half-open overlay stream (peer gone without
            # FIN, e.g. a tunnel restart) is closed after a bounded silence.
            now = time.monotonic()
            if now - self.heard > self.SILENCE_SECONDS:
                raise OSError('control-silent')
            if now - self.spoke >= self.PING_SECONDS and not self.output:
                self.send({'t': 'ping'})
        except (OSError, ValueError, UnicodeError, RecursionError):
            self.close()
        return messages

    def tell(self, message, flush=0):
        """Host: send to one peer without ever failing for the others.

        A peer that is gone, or that stopped reading until its output is full, loses only its own connection."""
        try:
            self.send(message)
        except LobbyError:
            self.close()
            return False
        if flush:
            self.flush(flush)
        return not self.closed

    def flush(self, seconds=2):
        deadline = time.monotonic() + seconds
        while self.output and not self.closed and time.monotonic() < deadline:
            self.pump()
            time.sleep(.01)

    def close(self):
        if not self.closed:
            self.closed = True
            try:
                self.sock.close()
            except OSError:
                pass


def fetch_invitation(host, content, *, interface_address, seconds=5, connect=None):
    """LAN guest: ask the host launcher for the lobby invitation (same catalog digest, a seat must be free)."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    try:
        sock.settimeout(seconds)
        sock.bind((interface_address, 0))
        (connect or sock.connect)((host, PORT))
        sock.sendall(preface(INVITE, 0, content))
        head = b''
        while len(head) < 2:
            chunk = sock.recv(2 - len(head))
            if not chunk:
                raise LobbyError('crossplay_lobby_full')
            head += chunk
        size = struct.unpack('!H', head)[0]
        if not 0 < size <= 2048:
            raise LobbyError('crossplay_invitation_invalid')
        body = b''
        while len(body) < size:
            chunk = sock.recv(size - len(body))
            if not chunk:
                raise LobbyError('crossplay_invitation_invalid')
            body += chunk
        return body.decode('ascii')
    except (OSError, UnicodeError):
        raise LobbyError('crossplay_lobby_full') from None
    finally:
        sock.close()


def connect_control(overlay, control_token, seconds=10):
    """Guest launcher: authenticated control connection to the host launcher."""
    interface = tunnel_state(overlay, overlay.room.coordinator)
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    try:
        sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        sock.settimeout(seconds)
        pin_interface(sock, interface)
        sock.bind((overlay.address, 0))
        sock.connect((overlay.room.coordinator, PORT))
        sock.sendall(preface(CONTROL, 0, control_token))
        return Channel(sock, overlay.room.coordinator)
    except BaseException:
        sock.close()
        raise


# Waiting room ------------------------------------------------------------------
NAME = re.compile(r'[ -~]{1,64}')
MAP = re.compile(r'[ -~]{1,255}')
# Four-player skirmish maps the launcher offers for crossplay rooms. Monhaim
# Valley is the T5/T9 reference map; the others are standard skirmish maps of
# every edition. The native room selects the map by this path.
ROOM_MAPS = (
    r'Maps\Skirmish\s04_m06_Monhaim_Valley',
    r'Maps\Skirmish\s02_m06_Grassland_Mesa',
    r'Maps\Skirmish\s02_m05_Twin_Peaks',
    r'Maps\Skirmish\s00_m03_Glacier_Vale',
    r'Maps\Skirmish\s05_m02_Tower_Island',
    # Two and three player skirmish maps of every edition (player count read from each map's Info.xml).
    r'Maps\Skirmish\s00_m07_Boiling_Point',
    r'Maps\Skirmish\s01_m02_Battle_of_Tanholm',
    r'Maps\Skirmish\s00_m04_Amber_Coast',
    r'Maps\Skirmish\s01_m03_Fiery_Chasm',
)
# Players (castles) of each room map. The lobby's human seats are the map's players (at most MAX_HUMANS): the map
# decides the seats, the launcher asks for no number.
MAP_PLAYERS = dict(zip(ROOM_MAPS, (4, 4, 4, 4, 4, 2, 2, 3, 3)))


# A lobby created from a running game has no map yet: the host picks any map in the game's own browser and the room
# learns it when the host closes the room (LobbyHost.lock). The game's launch handoff carries this placeholder path.
HOST_CHOICE_MAP = r'Maps\Skirmish\weplay_host_choice'


def map_seats(map_path):
    return min(MAP_PLAYERS[map_path], MAX_HUMANS)


def valid_name(value):
    return isinstance(value, str) and NAME.fullmatch(value) is not None


REFUSALS = frozenset(('crossplay_lobby_full', 'crossplay_lobby_started', 'crossplay_lobby_name_taken',
                      'crossplay_lobby_kicked', 'crossplay_content_changed', 'crossplay_lobby_invalid',
                      'crossplay_lobby_version'))


def refusal_code(value):
    """Why the host refused this player, if it is a reason this launcher knows."""
    return value if isinstance(value, str) and value in REFUSALS else 'crossplay_lobby_refused'


def numbered_name(name, taken, limit=24):
    """'LocalPlayer' -> 'LocalPlayer 2' while the name is taken; at most as long as a player name may be."""
    number = 2
    result = name
    while result in taken:
        tail = ' %d' % number
        result = name[:limit - len(tail)].rstrip() + tail
        number += 1
    return result


def valid_roster(message):
    """A roster as the host sends it: the launcher window and the lobby state get nothing else."""
    def number(value, low, high):
        return type(value) is int and low <= value <= high
    try:
        members = message['members']
        return (message['state'] in ('open', 'starting', 'running', 'closed') and number(message['host_slot'], 1, MAX_MEMBERS)
                and valid_map(message['map']) and number(message['capacity'], 2, MAX_MEMBERS)
                and type(message['startable']) is bool and isinstance(members, list) and 1 <= len(members) <= MAX_MEMBERS
                and all(isinstance(m, dict) and number(m['slot'], 1, MAX_MEMBERS)
                        and type(m['edition']) is int and m['edition'] in EDITIONS and valid_name(m['name'])
                        for m in members)
                and ('seats' not in message or number(message['seats'], 1, MAX_MEMBERS))
                and ('full' not in message or type(message['full']) is bool)
                and ('you' not in message or number(message['you'], 1, MAX_MEMBERS)))
    except (KeyError, TypeError):
        return False


ROSTER_FIELDS = ('t', 'state', 'host_slot', 'map', 'capacity', 'startable', 'members', 'seats', 'full', 'you')


def member_code(value):
    """The failure code a guest reports, as the host shows and logs it (never free text)."""
    return value if isinstance(value, str) and re.fullmatch(r'[a-z0-9_]{1,64}', value) else 'crossplay_launch_failed'


def valid_map(value):
    return (isinstance(value, str) and MAP.fullmatch(value) is not None and ':' not in value
            and all(part not in ('', '.', '..') for part in re.split(r'[/\\]', value)))


def startable(editions):
    """Any mix of editions plays together (crossplay_room.LocalRoom): two to MAX_HUMANS members."""
    return 2 <= len(editions) <= MAX_HUMANS


class Member:
    def __init__(self, slot, edition, name, channel=None):
        self.slot, self.edition, self.name, self.channel = slot, edition, name, channel
        self.asked = name  # as its launcher sent it; `name` may carry a number (Roster.join)
        self.state = 'waiting'  # waiting -> starting -> launched | failed
        self.gold_rooms = True  # its adapter plays with a Gold guest at a Gold host (GOLD_ROOMS)

    def public(self):
        return {'slot': self.slot, 'edition': self.edition, 'name': self.name}


def map_slots(host_slot, count):
    """The host takes map position 1, everyone else keeps join order (as in T5)."""
    order = [host_slot] + [slot for slot in range(1, count + 1) if slot != host_slot]
    positions = [0] * count
    for position, slot in enumerate(order, 1):
        positions[slot - 1] = position
    return tuple(positions)


class Roster:
    """Pure waiting-room state of the host launcher (slot 1 is always the host)."""
    def __init__(self, *, edition, name, content, map_path, capacity=4, seats=None):
        if (edition not in EDITIONS or not valid_name(name) or type(content) is not bytes
                or len(content) != 32 or not valid_map(map_path) or type(capacity) is not int
                or not 2 <= capacity <= MAX_MEMBERS or (seats is not None and (type(seats) is not int
                    or not 2 <= seats <= min(MAX_HUMANS, capacity)))):
            raise LobbyError('crossplay_lobby_invalid')
        # Open seats: the number of human seats is fixed up front, players take free seats as
        # they join and a leaving player does not move the others (docs/OPEN-ROOMS-PLAN.md).
        self.seats = seats
        self.places = None  # seats for people in the host's game now (None: not reported, all of them)
        self.content, self.map_path, self.capacity = content, map_path, capacity
        self.members = {1: Member(1, edition, name)}
        self.state = 'open'  # open -> starting -> running | closed
        self.generation = 0

    def join(self, channel, message):
        if self.state != 'open':
            raise LobbyError('crossplay_lobby_started')
        if (message.get('t') != 'hello' or message.get('v') != PROTOCOL
                or message.get('edition') not in EDITIONS or type(message.get('edition')) is not int
                or not valid_name(message.get('name'))
                or not isinstance(message.get('content'), str)):
            raise LobbyError('crossplay_lobby_invalid')
        if message['content'] != self.content.hex():
            raise LobbyError('crossplay_content_changed')
        humans = self.seats or min(MAX_HUMANS, self.capacity)
        if len(self.members) >= (humans if self.places is None else min(humans, self.places)):
            raise LobbyError('crossplay_lobby_full')
        gold_rooms = message.get(GOLD_ROOMS) is True
        guests = [(m.edition, m.gold_rooms) for m in self.members.values() if m.slot != 1] + [(message['edition'], gold_rooms)]
        if (self.members[1].edition == 1 and any(edition == 1 for edition, _ in guests)
                and not all(able for _, able in guests)):
            # rc4.20 knows only its own codes; any other one reads there as "this lobby is no longer available".
            raise LobbyError('crossplay_lobby_version' if gold_rooms else 'crossplay_content_changed')
        name, taken = message['name'], {m.name for m in self.members.values()}
        if name in taken:
            # Every launcher starts with the same default name. A launcher that takes its name from the start
            # message gets a numbered one; an older one would still play under the taken name.
            if message.get('renames') is not True:
                raise LobbyError('crossplay_lobby_name_taken')
            name = numbered_name(name, taken)
        slot = (min(s for s in range(2, humans + 1) if s not in self.members) if self.seats
                else len(self.members) + 1)
        member = Member(slot, message['edition'], name, channel)
        member.asked = message['name']
        member.gold_rooms = gold_rooms
        self.members[slot] = member
        return member

    def leave(self, slot):
        if slot == 1 or slot not in self.members:
            return None
        member = self.members.pop(slot)
        if self.seats:
            return member
        # Keep slots dense so the room binding stays 1..n in join order.
        for index, other in enumerate(sorted(self.members.values(), key=lambda m: m.slot), 1):
            other.slot = index
        self.members = {m.slot: m for m in self.members.values()}
        return member

    def public(self):
        editions = [m.edition for m in self.members.values()]
        value = {'t': 'roster', 'state': self.state, 'host_slot': 1, 'map': self.map_path,
                 'capacity': self.capacity, 'startable': startable(editions) and not self.seats,
                 'members': [m.public() for m in sorted(self.members.values(), key=lambda m: m.slot)]}
        if self.seats:
            # Never fewer than two: the lobby list knows no smaller room, it is then listed as full.
            value['seats'] = self.seats if self.places is None else max(2, len(self.members), min(self.seats, self.places))
            value['full'] = len(self.members) >= (self.seats if self.places is None else min(self.seats, self.places))
        return value

    def freeze(self):
        editions = [m.edition for m in sorted(self.members.values(), key=lambda m: m.slot)]
        if self.state != 'open':
            raise LobbyError('crossplay_lobby_started')
        if not startable(editions):
            raise LobbyError('crossplay_lobby_editions')
        self.state = 'starting'
        self.generation += 1
        return tuple(sorted(self.members.values(), key=lambda m: m.slot))

    def reopen(self, *, map_path=None):
        """After a match (save/rejoin/reload): same lobby, fresh generation on next Start."""
        if map_path is not None:
            if not valid_map(map_path):
                raise LobbyError('crossplay_lobby_invalid')
            self.map_path = map_path
        for member in self.members.values():
            member.state = 'waiting'
        self.state = 'open'


def start_message(member, *, launch, session, generation, host_slot, map_path, map_slots_, capacity, seat, gold_host=False,
                  rules=None):
    value = {'t': 'start', 'v': PROTOCOL, 'slot': member.slot, 'edition': launch.edition,
            'session': session.hex(), 'key': launch.key.hex(), 'identity': launch.native_identity.hex(),
            'content': launch.content.hex(), 'generation': generation, 'host_slot': host_slot,
            'map_path': map_path, 'map_slots': list(map_slots_), 'capacity': capacity, 'seat': seat.hex(),
            'name': member.name}
    if gold_host and launch.edition == 1:  # every other start message stays as it was
        value[GOLD_ROOMS] = True
    if rules is not None:
        value[RULES] = rules
    return value


def parse_start(message, *, edition, content):
    """Validate the host's start message on the guest; returns plain values."""
    try:
        if message.get('t') != 'start' or message.get('v') != PROTOCOL or message.get('edition') != edition:
            raise ValueError()
        values = {}
        for name, size in (('session', 16), ('key', 32), ('identity', 16), ('content', 32), ('seat', 32)):
            text = message[name]
            if not isinstance(text, str) or not re.fullmatch('[0-9a-f]{%d}' % (2 * size), text):
                raise ValueError()
            values[name] = bytes.fromhex(text)
            if not any(values[name]):
                raise ValueError()
        if values['content'] != content:
            raise ValueError()
        rules = message.get(RULES)
        if rules is not None and (not isinstance(rules, str) or not re.fullmatch('[0-9a-f]{64}', rules)):
            raise ValueError()
        slots = message['map_slots']
        if (type(message['slot']) is not int or type(message['host_slot']) is not int
                or type(message['generation']) is not int or type(message['capacity']) is not int
                or not isinstance(slots, list) or any(type(s) is not int for s in slots)
                or not valid_map(message['map_path'])):
            raise ValueError()
        values.update(slot=message['slot'], host_slot=message['host_slot'], generation=message['generation'],
                      map_path=message['map_path'], map_slots=tuple(slots), capacity=message['capacity'],
                      name=message['name'] if valid_name(message.get('name')) else None,  # an older host sends none
                      rules=rules)
        return values
    except (KeyError, TypeError, ValueError):
        raise LobbyError('crossplay_lobby_invalid') from None


# Invitation --------------------------------------------------------------------
PREFIX = 'weplayx2.'


def invitation(room, control_token, content):
    """Edition-free lobby invitation: overlay room, control secret and catalog digest."""
    import base64
    from internet_room import Room
    if (type(room) is not Room or type(control_token) is not bytes or len(control_token) != 32
            or type(content) is not bytes or len(content) != 32):
        raise LobbyError('crossplay_invitation_invalid')
    raw = json.dumps(dict(v=1, room=room.token(), control=control_token.hex(), content=content.hex()),
                     ensure_ascii=True, sort_keys=True, separators=(',', ':')).encode('ascii')
    token = PREFIX + base64.urlsafe_b64encode(raw).decode('ascii').rstrip('=')
    if len(token) > 2048:
        raise LobbyError('crossplay_invitation_invalid')
    return token


def parse_invitation(token):
    import base64
    from internet_room import parse as parse_room
    if isinstance(token, str) and token.startswith('weplaylan1.'):
        import crossplay_lan
        try:
            return crossplay_lan.parse_invitation(token)
        except crossplay_lan.LanError:
            raise LobbyError('crossplay_invitation_invalid') from None
    try:
        if not isinstance(token, str) or not token.startswith(PREFIX) or len(token) > 2048:
            raise ValueError()
        body = token[len(PREFIX):]
        if not re.fullmatch('[A-Za-z0-9_-]+', body):
            raise ValueError()
        data = json.loads(base64.b64decode(body + '=' * (-len(body) % 4), altchars=b'-_', validate=True))
        if not isinstance(data, dict) or set(data) != {'v', 'room', 'control', 'content'} or data['v'] != 1:
            raise ValueError()
        values = []
        for name in ('control', 'content'):
            if not isinstance(data[name], str) or not re.fullmatch('[0-9a-f]{64}', data[name]):
                raise ValueError()
            values.append(bytes.fromhex(data[name]))
        room = parse_room(data['room'])
        if invitation(room, *values) != token:
            raise ValueError()
        return room, values[0], values[1]
    except (ValueError, TypeError, KeyError, UnicodeError):
        raise LobbyError('crossplay_invitation_invalid') from None


# Owners ------------------------------------------------------------------------
# A plain Gold start already runs with this account identity; a late-bound room login must use it
# (docs/OPEN-ROOMS-PLAN.md, Gold late bind). The room display name travels in the handoff only.
GOLD_PLAIN_IDENTITY = 'WePlayGoldLocal'


class GoldProcessService:
    """The local Gold login and configuration service of one late-bound Gold game process.

    A Gold game logs in once per process. When it leaves a room the adapter keeps that login ("parked",
    docs/CROSSPLAY-USABILITY-PLAN.md, "Gold: re-bind variant") and takes the next room only when the handoff names
    the login and configuration ports of the first one. So the service the game logged in through stays alive for
    the whole game process, on its two ports, and is pumped here also between rooms; every room of that process
    gets a view of it. A service nobody logged in through (the first attempt ended before the login) is replaced:
    the adapter then binds afresh and the game logs in with the new room's secret.
    """
    # One failed pump is a lost datagram (the protocol repeats it). Only a service that fails for this many pumps
    # in a row, about a second, is given up.
    FAILURES = 200

    def __init__(self, *, interval=.005):
        import threading
        self.lock = threading.RLock()
        self.stop = threading.Event()
        self.thread = None
        self.service = None
        self.failed = False
        self.failures = 0
        self.interval = interval

    def login_seen(self):
        """The game logged in through the kept service (its credentials were accepted, or it is registered).

        From then on the adapter keeps that login when a room ends and names the next room's ports after it."""
        service = self.service
        if service is None:
            return False
        adapter = service.adapter
        return (getattr(adapter, 'registered', False) is True
                or getattr(adapter, 'events', {}).get('login_answered', 0) > 0)

    def logged_in(self):
        """The game holds a login on the kept service and the service is alive."""
        service = self.service
        return service is not None and not self.failed and not service.closed and self.login_seen()

    def room(self, create):
        """The service view for a new room: the kept service after a login, else a new one from `create()`.

        A service the game logged in through that is gone cannot be replaced: the game keeps the login and would
        refuse a handoff with other ports, so every later room of this process would fail. That is reported as it
        is (gold_restart_needed) instead of opening a lobby nobody can enter."""
        import threading
        with self.lock:
            if self.stop.is_set():
                raise LobbyError('crossplay_lobby_closed')
            if self.login_seen():
                if self.failed or self.service.closed:
                    raise LobbyError('gold_restart_needed')
                self._forget_room()
            else:
                self._drop()
                self.service, self.failed, self.failures = create(), False, 0
            if self.thread is None:
                self.thread = threading.Thread(target=self._run, name='WePlay Gold service', daemon=True)
                self.thread.start()
            return GoldRoomService(self, self.service)

    def _run(self):
        while not self.stop.is_set():
            with self.lock:
                service = self.service
                if service is not None and not self.failed and not service.closed:
                    try:
                        service.pump(0)
                        self.failures = 0
                    except Exception:
                        # No payload is logged. A single failure loses one datagram; a service that keeps failing
                        # is given up, and the room's own pump sees that through its view.
                        self.failures += 1
                        if self.failures >= self.FAILURES:
                            self.failed = True
            time.sleep(self.interval)  # exact; Event.wait would round it up to 15.6 ms

    def _forget_room(self):
        """What one room left in the service: its session registrations and probe jobs. The login stays."""
        service = self.service
        if service is None:
            return
        service.gatherings.records.clear()
        if service.probes is not None:
            service.probes.jobs.clear()

    def _drop(self):
        service, self.service = self.service, None
        if service is not None:
            try:
                service.close()
            except Exception:
                pass

    def end_room(self, service):
        with self.lock:
            if service is self.service and not service.closed:
                self._forget_room()

    def close(self):
        """The game process ended: the service goes with it."""
        self.stop.set()
        thread = self.thread
        if thread is not None:
            thread.join(timeout=5)
        with self.lock:
            self._drop()


class GoldRoomService:
    """One room's view of the process service: the room pump neither pumps nor closes the kept service."""
    def __init__(self, owner, service):
        self.owner, self.service, self.closed = owner, service, False
        self.auth_port, self.config_port = service.auth_port, service.config_port

    def __enter__(self): return self

    def __exit__(self, *_args): self.close()

    def pump(self, timeout=0):
        if self.closed or self.owner.failed or self.owner.service is not self.service or self.service.closed:
            raise ValueError('crossplay_service_closed')

    def summary(self):
        return self.service.summary()

    def close(self):
        if not self.closed:
            self.closed = True
            self.owner.end_room(self.service)


def _local_services(resources, root, edition, name, launch, session, late=False, gold=None):
    """Platform services stay local to each member, as in crossplay_room.LocalRoom.

    gold: the GoldProcessService of a late-bound Gold game process (its login service outlives the room)."""
    import uuid
    from crossplay_host import gold_service_class
    from history_session import HistorySessionService
    if edition == 1:
        def create():
            return gold_service_class()(name=GOLD_PLAIN_IDENTITY if late else name, client_key=launch.key,
                                        session=session, identity=launch.native_identity)
        auth = resources.enter_context(gold.room(create) if late and gold is not None else create())
        return auth, dict(gold_auth_port=auth.auth_port, gold_config_port=auth.config_port)
    # A late join runs next to the plain game the launcher started, which already holds the copy's session lock.
    service = resources.enter_context(HistorySessionService(root, profile_id=str(uuid.uuid4()), name=name, hold_lock=not late))
    return service, {}


class LobbyHost:
    """Host launcher: waiting room, then the room broker for every Start.

    The caller owns the overlay. `pump()` runs on one service thread; it returns
    events for the launcher UI (roster changes, member results).
    """
    def _late(self):
        return {'late': True, 'gold': self.gold_service} if self.late else {}

    def __init__(self, root, catalog, *, edition, name, map_path, overlay, capacity=4, seats=None, late=False,
                 gold_service=None):
        from crossplay_content import Catalog
        if type(catalog) is not Catalog:
            raise LobbyError('crossplay_catalog_invalid')
        self.root, self.catalog, self.edition, self.name = root, catalog, edition, name
        self.late = late is True
        self.gold_service = gold_service  # GoldProcessService of a late-bound Gold game process
        self.content = catalog.verify(root, edition)
        self.overlay = overlay
        self.control_token = secret()
        self.roster = Roster(edition=edition, name=name, content=self.content, map_path=map_path,
                             capacity=capacity, seats=seats)
        self.open_seats = seats is not None
        self.gateway = LobbyGateway(overlay, control_token=self.control_token, invite=self._invite)
        self.unidentified, self.events = [], []
        self.room = None
        self.launches = {}  # open seats: the launch each guest's seat was given with
        self.removed = []  # (address, name, until): players the host removed
        self.closed = False
        self.open_binding = None
        self.deferred = False
        self.chosen = None  # (map path, players) the host's game reported from its lobby (choose_map)
        self.rules = None  # (digest, messages) of the map's Map Forge variant (set_rules)
        if self.open_seats:
            try:
                self._open_room()
            except BaseException:
                self.gateway.close()
                raise

    def _open_room(self):
        """Open seats: the room exists from the start; the host's game can launch at once."""
        from contextlib import ExitStack
        from crossplay_broker import Launch
        from crossplay_room_broker import OpenRoomBroker
        from crossplay_runtime import SessionPump
        from crossplay_session import RoomBinding, native_identity
        import platform_standalone
        self.catalog.admitted_files(self.edition)
        platform_standalone.load(self.root)
        self.session = secrets.token_bytes(16)
        self.held_starts = {}
        self.map_slots = map_slots(1, self.roster.seats)
        self.map_capacity = max(self.roster.capacity, self.roster.seats)
        self.roster.generation = 1
        self.deferred = self.roster.map_path == HOST_CHOICE_MAP
        with ExitStack() as resources:
            broker = resources.enter_context(OpenRoomBroker(seats=self.roster.seats, host_slot=1,
                content=self.content, session=self.session, generation=1))
            host_launch = Launch(self.edition, secret(), native_identity(self.edition), self.content)
            broker.assign(1, host_launch)
            service, ports = _local_services(resources, self.root, self.edition, self.name, host_launch, self.session, **self._late())
            binding = RoomBinding(edition=self.edition, port=broker.port, session=self.session, key=host_launch.key,
                identity=host_launch.native_identity, content=self.content, name=self.name, slot=1, host_slot=1,
                generation=broker.generation, map_path=self.roster.map_path, map_slots=self.map_slots,
                capacity=self.map_capacity, **ports)
            runtime = SessionPump(broker=broker, services=(service,), game_limit=1).start()
            self.room = Room(broker, runtime, binding, resources.pop_all())
        self.open_binding = binding
        self.roster.members[1].state = 'launched'

    def _seat(self, member):
        """Open seats: give a joining player its seat and its start message at once."""
        from crossplay_broker import Launch
        from crossplay_session import native_identity
        broker = self.room.broker
        launch = Launch(member.edition, secret(), native_identity(member.edition), self.content)
        broker.assign(member.slot, launch)
        self.launches[member.slot] = launch
        seat = secret()
        self.gateway.route(member.slot, seat, broker.port)
        member.state = 'starting'
        if not self.map_chosen:
            # The host's map is not known yet (joins are refused then; kept for safety): start message at choose_map.
            self.held_starts[member.slot] = (launch, seat)
            return
        # Roster growth (docs/OPEN-ROOMS-PLAN.md): the guest starts at once and enters the host's native lobby as
        # soon as its game connected; no room lock is needed for that.
        self._send_rules(member)
        member.channel.send(start_message(member, launch=launch, session=self.session,
            generation=broker.generation, host_slot=1, map_path=self.roster.map_path,
            map_slots_=self.map_slots, capacity=self.map_capacity, seat=seat,
            gold_host=self.roster.members[1].edition == 1, rules=self.rules and self.rules[0]))

    def invitation(self):
        if is_lan(self.overlay):
            import crossplay_lan
            return crossplay_lan.invitation(self.overlay.room, self.control_token, self.content)
        return invitation(self.overlay.room, self.control_token, self.content)

    def _invite(self, digest):
        """LAN only: the invitation for a peer with the same catalog while a seat is free."""
        if not hmac.compare_digest(digest, self.content):
            return None
        roster = self.roster.public()
        seats = roster.get('seats') or min(roster['capacity'], MAX_HUMANS)
        if roster['state'] != 'open' or roster.get('full') or len(roster['members']) >= seats or not self.map_chosen:
            return None
        return self.invitation()

    def _broadcast(self):
        roster = self.roster.public()
        self.events.append(dict(roster, t='roster'))
        for member in self.roster.members.values():
            if member.channel is not None and not member.channel.closed:
                member.channel.tell(dict(roster, you=member.slot))

    def pump(self):
        if self.closed:
            return []
        self.gateway.pump()
        changed = self._room_losses()
        for sock, peer in self.gateway.take_controls():
            self.unidentified.append((Channel(sock, peer), time.monotonic() + 15))
        keep = []
        for channel, deadline in self.unidentified:
            messages = channel.pump()
            if messages and not channel.closed:  # a peer that said hello and left at once takes no seat
                try:
                    if not self.map_chosen:
                        # Not listed yet (the host has not chosen its map): an old directory row or LAN answer.
                        raise LobbyError('crossplay_lobby_full')
                    if self._was_removed(channel, messages[0]):
                        raise LobbyError('crossplay_lobby_kicked')
                    if self.open_seats:
                        self._replace(channel, messages[0])
                    member = self.roster.join(channel, messages[0])
                    if self.open_seats:
                        try:
                            self._seat(member)
                        except (LobbyError, ValueError, OSError):
                            self.room.broker.free(member.slot)
                            self._forget(member.slot)
                            raise LobbyError('crossplay_lobby_invalid')
                    changed = True
                except LobbyError as error:
                    channel.tell({'t': 'refused', 'code': str(error)}, flush=1)
                    channel.close()
                continue
            if channel.closed or time.monotonic() >= deadline:
                channel.close()
                continue
            keep.append((channel, deadline))
        self.unidentified = keep
        for member in tuple(self.roster.members.values()):
            if member.channel is None:
                continue
            for message in member.channel.pump():
                kind = message.get('t')
                if kind == 'leave':
                    member.channel.close()
                elif kind in ('launched', 'failed') and member.state == 'starting':
                    member.state = 'launched' if kind == 'launched' else 'failed'
                    self.events.append({'t': kind, 'slot': member.slot, 'name': member.name,
                                        'code': member_code(message.get('code')) if kind == 'failed' else None})
            if member.channel.closed:
                # After the host's START the seat is only freed while no game entered the world yet.
                if self.open_seats and self.room is not None:
                    if self.room.broker.free(member.slot) or self.roster.state == 'open':
                        self._forget(member.slot)
                        changed = True
                        continue
                if self.roster.state == 'open':
                    self.roster.leave(member.slot)
                    changed = True
                elif member.state in ('starting', 'launched'):
                    member.state = 'failed'
                    self.events.append({'t': 'failed', 'slot': member.slot, 'name': member.name,
                                        'code': 'crossplay_member_left'})
        if changed:
            self._broadcast()
        events, self.events = self.events, []
        return events

    def _room_losses(self):
        """Open seats: the guests the room itself lost (their game left, the host removed them, they broke the
        protocol). The room goes on; a room the host's START had closed is open again when that happens."""
        if not self.open_seats or self.room is None:
            return False
        removed, reopened = self.room.broker.take_removed()
        changed = False
        for slot, reason, launch in removed:
            member = self.roster.members.get(slot)
            if member is None or member.channel is None or launch is None or self.launches.get(slot) is not launch:
                continue  # the seat is somebody else's by now
            if reason == 'kicked':
                self._remember_removed(member)
            if reason != 'left' and not member.channel.closed:
                member.channel.tell({'t': 'kicked'}, flush=1)
            member.channel.close()
            self._forget(slot)
            self.events.append({'t': 'failed', 'slot': slot, 'name': member.name, 'code': 'crossplay_member_left'})
            changed = True
        if reopened and self.roster.state == 'running':
            self.roster.state = 'open'
            self.roster.seats = self.room.broker.bound
            changed = True
        return changed

    def _replace(self, channel, message):
        """The same player from the same computer again (its launcher or game ended without a goodbye): the new
        connection takes the place of the old one instead of a "name taken" until the old one times out."""
        for slot, member in tuple(self.roster.members.items()):
            if (member.channel is not None and member.asked == message.get('name') and self.roster.state == 'open'
                    and member.channel.peer == channel.peer):
                member.channel.close()
                self.room.broker.free(slot)
                self._forget(slot)

    def _remember_removed(self, member):
        self.removed.append((member.channel.peer, member.asked, time.monotonic() + KICK_SECONDS))

    def _was_removed(self, channel, message):
        """A player the host removed does not come back at once: the same address, or the same name with a new
        address (each Internet join takes a new one). The default name says nothing about who it is."""
        from player_settings import DEFAULT_NAME
        now = time.monotonic()
        self.removed = [entry for entry in self.removed if entry[2] > now]
        return any(peer == channel.peer or (name != DEFAULT_NAME and name == message.get('name'))
                   for peer, name, _ in self.removed)

    def _forget(self, slot):
        self.roster.members.pop(slot, None)
        self.launches.pop(slot, None)
        self.held_starts.pop(slot, None)
        self.gateway.release_route(slot)

    @property
    def map_chosen(self):
        """A room without a map up front lists itself only once the host's game reported its map (choose_map)."""
        return not self.deferred or self.chosen is not None

    def set_rules(self, name_hex, map_path):
        """The host's game loaded this Map Forge variant for its map (reported before the map itself, choose_map)."""
        import map_rules
        from crossplay_session import profile_directory
        if not self.deferred or self.room is None or self.roster.state != 'open' or self.chosen is not None:
            return False
        try:
            name = map_rules.decode_name(name_hex)
            self.rules = map_rules.messages(name, map_rules.load(profile_directory(self.root, self.edition), map_path, name))
        except ValueError as error:
            raise LobbyError(str(error)) from None
        return True

    def _send_rules(self, member):
        for message in self.rules[1] if self.rules else ():
            member.channel.tell(message)

    def choose_map(self, map_path, players):
        """The host sits in its game lobby with this map (before START): its seats shrink to the map's player count.

        Until then the lobby is not listed and refuses joins, so no guest waits in a room without a map. The start
        messages still go out at the lock (the native room takes its roster there). Repeated reports are ignored.
        Returns True when the map was taken now."""
        if not self.deferred or self.room is None or self.roster.state != 'open' or self.chosen is not None:
            return False
        if (not valid_map(map_path or '') or map_path == HOST_CHOICE_MAP or type(players) is not int
                or not 2 <= players <= MAX_HUMANS or len(self.roster.members) > players):
            raise LobbyError('crossplay_lobby_lock_refused')
        broker = self.room.broker
        seats = min(self.roster.seats, players)
        if seats < broker.bound:
            broker.shrink(seats)  # a guest's game says the map's seat count in its hello (lab run join-full-2)
        self.chosen = (map_path, players)
        self.roster.map_path, self.roster.capacity = map_path, players
        self.roster.seats = seats
        self.map_slots, self.map_capacity = map_slots(1, seats), players
        for slot, (launch, seat) in sorted(self.held_starts.items()):
            member = self.roster.members[slot]
            self._send_rules(member)
            member.channel.tell(start_message(member, launch=launch, session=self.session,
                generation=broker.generation, host_slot=1, map_path=map_path,
                map_slots_=self.map_slots, capacity=players, seat=seat,
                gold_host=self.roster.members[1].edition == 1, rules=self.rules and self.rules[0]))
        self.held_starts = {}
        self._broadcast()
        return True

    def offer(self, places):
        """The host gave seats to computer players or closed them (or opened them again): its game says how many are left
        for people. The lobby is listed as full and refuses joins while none is free. Nobody loses a seat by this."""
        if (not self.open_seats or self.room is None or self.roster.state != 'open' or type(places) is not int
                or not 0 <= places <= MAX_HUMANS or places == self.roster.places):
            return
        self.roster.places = places
        self._broadcast()

    def lock(self, map_path=None, players=None):
        """The host's START (docs/OPEN-ROOMS-PLAN.md, roster growth): no further guest joins.

        The guests are already in the host's native lobby (the roster grew with each of them); seats that are not in
        the roster yet are given up, and their holders are told the lobby is full. The map arguments are accepted
        for older callers and ignored. Returns the number of humans; raises LobbyError before the first guest is in.
        """
        if self.open_seats and self.room is not None and self.roster.state == 'running':
            return self.roster.seats  # closed already (the answer to the first request was late)
        if not self.open_seats or self.room is None or self.roster.state != 'open':
            raise LobbyError('crossplay_lobby_invalid')
        count = self.room.broker.lock()
        if count is None:
            raise LobbyError('crossplay_lobby_lock_refused')
        for slot in sorted(self.roster.members):
            member = self.roster.members[slot]
            if slot not in self.room.broker.members and member.channel is not None:
                member.channel.tell({'t': 'refused', 'code': 'crossplay_lobby_full'}, flush=1)
                member.channel.close()
                self._forget(slot)
        self.held_starts = {}
        self.roster.seats = count
        self.roster.state = 'running'
        self._broadcast()
        return count

    def unlock(self):
        """The host takes its START back while the match has not begun (somebody is not ready): the room takes players
        again. False when the match runs or the room was not closed."""
        if not self.open_seats or self.room is None or self.roster.state != 'running' or not self.room.broker.unlock():
            return False
        self.roster.state = 'open'
        self.roster.seats = self.room.broker.bound
        self._broadcast()
        return True

    def kick(self, slot):
        member = self.roster.members.get(slot)
        if member is None or member.channel is None or self.roster.state != 'open':
            raise LobbyError('crossplay_lobby_invalid')
        self._remember_removed(member)
        member.channel.tell({'t': 'kicked'}, flush=1)
        member.channel.close()

    def start(self):
        """Freeze the roster, open the broker and hand every remote member its seat.

        Returns the host's own RoomBinding. The caller launches the host game and
        attaches it to `self.room.runtime`.
        """
        from contextlib import ExitStack
        from crossplay_broker import Launch
        from crossplay_room_broker import CrossplayRoomBroker
        from crossplay_runtime import SessionPump
        from crossplay_session import RoomBinding, native_identity
        import platform_standalone
        if self.room is not None or self.open_seats:
            raise LobbyError('crossplay_lobby_started')
        members = self.roster.freeze()
        try:
            self.catalog.admitted_files(self.edition)
            platform_standalone.load(self.root)
            session = secrets.token_bytes(16)
            launches = tuple(Launch(m.edition, secret(), native_identity(m.edition), self.content) for m in members)
            slots = map_slots(1, len(members))
            capacity = max(self.roster.capacity, len(members))
            with ExitStack() as resources:
                broker = resources.enter_context(CrossplayRoomBroker(launches, host_slot=1, session=session,
                                                                     generation=self.roster.generation))
                service, ports = _local_services(resources, self.root, self.edition, self.name, launches[0], session, **self._late())
                binding = RoomBinding(edition=self.edition, port=broker.port, session=session, key=launches[0].key,
                    identity=launches[0].native_identity, content=self.content, name=self.name, slot=1, host_slot=1,
                    generation=broker.generation, map_path=self.roster.map_path, map_slots=slots,
                    capacity=capacity, **ports)
                self.gateway.clear_routes()
                for member, launch in zip(members[1:], launches[1:]):
                    seat = secret()
                    self.gateway.route(member.slot, seat, broker.port)
                    member.state = 'starting'
                    member.channel.send(start_message(member, launch=launch, session=session,
                        generation=broker.generation, host_slot=1, map_path=self.roster.map_path,
                        map_slots_=slots, capacity=capacity, seat=seat,
                        gold_host=self.roster.members[1].edition == 1))
                members[0].state = 'launched'
                runtime = SessionPump(broker=broker, services=(service,), game_limit=1).start()
                self.room = Room(broker, runtime, binding, resources.pop_all())
            self.roster.state = 'running'
            self._broadcast()
            return binding
        except BaseException:
            self.roster.reopen()
            self.abort('crossplay_start_failed')
            raise

    def abort(self, code):
        for member in self.roster.members.values():
            if member.channel is not None and not member.channel.closed:
                try:
                    member.channel.send({'t': 'abort', 'code': code})
                except LobbyError:
                    pass
        self.end_room()

    def end_room(self):
        """After the match (or an abort): drop routes and the broker, keep the lobby."""
        self.gateway.clear_routes()
        if self.room is not None:
            room, self.room = self.room, None
            room.close()
        if self.open_seats:
            # Open seats serve one match; a new match is a new lobby.
            self.roster.state = 'closed'
            self._broadcast()
        elif self.roster.state != 'open':
            self.roster.reopen()
            self._broadcast()

    def close(self):
        if self.closed:
            return
        self.closed = True
        try:
            for member in self.roster.members.values():
                if member.channel is not None and not member.channel.closed:
                    try:
                        member.channel.send({'t': 'closed'})
                        member.channel.flush(1)
                    except LobbyError:
                        pass
                    member.channel.close()
            for channel, _ in self.unidentified:
                channel.close()
        finally:
            if self.room is not None:
                room, self.room = self.room, None
                room.close()
            self.gateway.close()


class Room:
    def __init__(self, broker, runtime, binding, resources):
        self.broker, self.runtime, self.binding, self.resources = broker, runtime, binding, resources

    def close(self):
        try:
            self.runtime.close()
        finally:
            self.resources.close()


class LobbyGuest:
    """Guest launcher: joins over the overlay, waits, then owns its seat."""
    held_start = None  # Gold guest: a start message that does not say GOLD_ROOMS, until the host's edition is known

    def _late(self):
        return {'late': True, 'gold': self.gold_service} if self.late else {}

    def __init__(self, root, catalog, *, edition, name, overlay, control_token, content, late=False,
                 gold_service=None):
        from crossplay_content import Catalog
        import map_rules
        if type(catalog) is not Catalog or not valid_name(name):
            raise LobbyError('crossplay_configuration_invalid')
        own = catalog.verify(root, edition)
        if own != content:
            raise LobbyError('crossplay_content_changed')
        self.root, self.catalog, self.edition, self.name = root, catalog, edition, name
        self.late = late is True
        self.gold_service = gold_service  # GoldProcessService of a late-bound Gold game process
        self.content, self.overlay = own, overlay
        self.channel = connect_control(overlay, control_token)
        self.channel.send({'t': 'hello', 'v': PROTOCOL, 'edition': edition, 'name': name, 'content': own.hex(),
                           'renames': True, GOLD_ROOMS: True})
        self.roster = None
        self.received = map_rules.Receiver()
        self.rules_name = ''  # the Map Forge variant of the room, as it is called in this profile
        self.seat = None
        self.closed = False

    def pump(self):
        """Returns events: roster, start (values), abort, kicked, closed, refused, lost."""
        if self.closed:
            return []
        events = []
        for message in self.channel.pump():
            kind = message.get('t')
            if kind == 'roster':
                if valid_roster(message):
                    self.roster = {key: message[key] for key in ROSTER_FIELDS if key in message}
                    self.roster['members'] = [{key: m[key] for key in ('slot', 'edition', 'name')} for m in message['members']]
                    events.append(dict(self.roster))
                    if self.held_start is not None:
                        start, self.held_start = self.held_start, None
                        if any(m['slot'] == message['host_slot'] and m['edition'] == 1 for m in message['members']):
                            events.append({'t': 'refused', 'code': 'crossplay_lobby_version'})
                            self.channel.close()
                            break
                        events.append(start)
            elif kind == 'rules':
                self.received.add(message)
            elif kind == 'start':
                start = {'t': 'start', 'values': parse_start(message, edition=self.edition, content=self.content)}
                if self.edition == 1 and message.get(GOLD_ROOMS) is not True and self.roster is None:
                    self.held_start = start
                elif self.edition == 1 and message.get(GOLD_ROOMS) is not True and any(
                        m['slot'] == self.roster['host_slot'] and m['edition'] == 1 for m in self.roster['members']):
                    events.append({'t': 'refused', 'code': 'crossplay_lobby_version'})
                    self.channel.close()
                    break
                else:
                    events.append(start)
            elif kind == 'refused':
                events.append({'t': kind, 'code': refusal_code(message.get('code'))})
            elif kind in ('abort', 'kicked', 'closed'):
                events.append({'t': kind, 'code': None if message.get('code') is None else member_code(message['code'])})
        if self.channel.closed and not any(e['t'] in ('kicked', 'closed', 'refused') for e in events):
            events.append({'t': 'lost'})
        return events

    def prepare(self, values):
        """Open the seat gateway and local platform services; returns the RoomBinding."""
        from contextlib import ExitStack
        from crossplay_broker import Launch
        from crossplay_runtime import SessionPump
        from crossplay_session import RoomBinding
        import platform_standalone
        if self.seat is not None:
            raise LobbyError('crossplay_lobby_started')
        self.catalog.admitted_files(self.edition)
        platform_standalone.load(self.root)
        self.rules_name = self._store_rules(values)
        name = values.get('name') or self.name  # the host numbers a name that is taken
        launch = Launch(self.edition, values['key'], values['identity'], values['content'])
        if not launch.valid():
            raise LobbyError('crossplay_lobby_invalid')
        with ExitStack() as resources:
            gateway = SeatGateway(self.overlay, slot=values['slot'], token=values['seat'])
            resources.callback(gateway.close)
            service, ports = _local_services(resources, self.root, self.edition, name, launch, values['session'], **self._late())
            binding = RoomBinding(edition=self.edition, port=gateway.port, session=values['session'],
                key=values['key'], identity=values['identity'], content=values['content'], name=name,
                slot=values['slot'], host_slot=values['host_slot'], generation=values['generation'],
                map_path=values['map_path'], map_slots=values['map_slots'], capacity=values['capacity'], **ports)
            runtime = SessionPump(gateway=gateway, services=(service,), game_limit=1).start()
            self.seat = Room(None, runtime, binding, resources.pop_all())
        return binding

    def _store_rules(self, values):
        if values.get('rules') is None:
            return ''
        import map_rules
        from crossplay_session import profile_directory
        try:
            name, data = self.received.take(values['rules'])
            return map_rules.store(profile_directory(self.root, self.edition), values['map_path'], name, data)
        except ValueError as error:
            raise LobbyError(str(error)) from None

    def report(self, ok, code=None):
        self.channel.send({'t': 'launched'} if ok else {'t': 'failed', 'code': code})

    def end_room(self):
        if self.seat is not None:
            seat, self.seat = self.seat, None
            seat.close()

    def close(self):
        if self.closed:
            return
        self.closed = True
        try:
            if not self.channel.closed:
                try:
                    self.channel.send({'t': 'leave'})
                    self.channel.flush(1)
                except LobbyError:
                    pass
            self.channel.close()
        finally:
            self.end_room()
