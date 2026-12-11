"""LAN network for crossplay lobbies (docs/OPEN-ROOMS-PLAN.md, shared lobby list).

A LAN lobby is a crossplay lobby whose network is the player's LAN instead of the EasyTier overlay.
`LanOverlay` carries the few attributes the lobby gateway and seat gateway read from an overlay; the
checks that guard the tunnel (interface name, /24, peer set) become checks on the LAN interface
(still present with the same address) and the LAN subnet. The control secret, the preface and the
per-seat tokens are unchanged.

Announcement: the host launcher broadcasts a small datagram (id, title, seats, catalog digest, own
address; never a secret) on UDP 9114 of its LAN. A guest launcher listens and lists those rows with
the kind "lan". The invitation itself is handed out by the host gateway on request (preface kind 3),
only for the same catalog digest and only while a seat is free.
"""
import base64
from dataclasses import dataclass
import hashlib
import ipaddress
import json
import re
import secrets
import socket
import threading
import time

from lobby_directory import LanInterface, private_address

ANNOUNCE_PORT = 9114
ANNOUNCE_FORMAT = 'weplay-lan-lobby-v1'
ANNOUNCE_SECONDS = 3
ROW_SECONDS = 10
MAX_ROWS = 32
INVITATION_PREFIX = 'weplaylan1.'
NETWORK_REVISION = 7
HEX64 = re.compile('[0-9a-f]{64}')


class LanError(ValueError):
    pass


@dataclass(frozen=True)
class LanRoom:
    """The LAN counterpart of internet_room.Room: a subnet and the host that coordinates it."""
    room_id: str
    subnet: str
    coordinator: str

    def __post_init__(self):
        try:
            net = ipaddress.IPv4Network(self.subnet)
            private_address(self.coordinator)
            if (not re.fullmatch('[0-9a-f]{32}', self.room_id) or str(net) != self.subnet
                    or not 8 <= net.prefixlen <= 30 or ipaddress.IPv4Address(self.coordinator) not in net):
                raise ValueError()
        except (ValueError, TypeError):
            raise LanError('crossplay_lan_invalid') from None

    @property
    def network(self):
        return ipaddress.IPv4Network(self.subnet)


class AnyPeer:
    """Container for the peers a LAN host accepts: any address of the subnet except its own."""
    def __init__(self, network, own):
        self.network, self.own = network, own

    def __contains__(self, address):
        try:
            peer = ipaddress.IPv4Address(address)
        except ValueError:
            return False
        return (peer in self.network and str(peer) != self.own
                and peer not in (self.network.network_address, self.network.broadcast_address))


class LanOverlay:
    """Duck-typed overlay: `lan` is true, `alive()` checks the interface, nothing is tunnelled."""
    crossplay = True
    lan = True

    def __init__(self, interface, *, host, room=None, enumerate_=None, clock=time.monotonic):
        if type(interface) is not LanInterface:
            raise LanError('crossplay_lan_invalid')
        self.interface, self.host, self.clock = interface, host is True, clock
        self.address, self.device_name = interface.address, interface.name
        self.room = room or LanRoom(secrets.token_hex(16), str(interface.network), interface.address)
        if host is True and self.room.coordinator != self.address:
            raise LanError('crossplay_lan_invalid')
        if ipaddress.IPv4Address(self.address) not in self.room.network:
            raise LanError('crossplay_lan_invalid')
        self._enumerate = enumerate_ or _enumerate
        self._checked = None, 0.0
        self.closed = False

    def start(self):
        return self

    def close(self):
        self.closed = True

    def alive(self):
        if self.closed:
            return False
        value, at = self._checked
        now = self.clock()
        if value is not None and now - at < 1:
            return value
        try:
            present = any(row.address == self.address and row.name == self.device_name
                          for row in self._enumerate())
        except (OSError, ValueError):
            present = False
        self._checked = present, now
        return present

    def snapshot(self):
        return self.interface, AnyPeer(self.room.network, self.address)


def _enumerate():
    from lan_interfaces import enumerate_interfaces
    return enumerate_interfaces(allow_empty=True, include_all=True)


def default_interface(interfaces=None):
    """The LAN interface a lobby uses: the first private interface, default route first."""
    rows = list(interfaces if interfaces is not None else _enumerate())
    if not rows:
        raise LanError('crossplay_lan_unavailable')
    return rows[0]


# Invitation -------------------------------------------------------------------
def invitation(room, control_token, content):
    if (type(room) is not LanRoom or type(control_token) is not bytes or len(control_token) != 32
            or type(content) is not bytes or len(content) != 32):
        raise LanError('crossplay_invitation_invalid')
    raw = json.dumps(dict(v=1, room=room.room_id, subnet=room.subnet, host=room.coordinator,
                          control=control_token.hex(), content=content.hex()),
                     sort_keys=True, separators=(',', ':')).encode('ascii')
    return INVITATION_PREFIX + base64.urlsafe_b64encode(raw).decode('ascii').rstrip('=')


def parse_invitation(token):
    try:
        if not isinstance(token, str) or not token.startswith(INVITATION_PREFIX) or len(token) > 2048:
            raise ValueError()
        body = token[len(INVITATION_PREFIX):]
        if not re.fullmatch('[A-Za-z0-9_-]+', body):
            raise ValueError()
        data = json.loads(base64.b64decode(body + '=' * (-len(body) % 4), altchars=b'-_', validate=True))
        if (not isinstance(data, dict) or set(data) != {'v', 'room', 'subnet', 'host', 'control', 'content'}
                or data['v'] != 1):
            raise ValueError()
        values = []
        for name in ('control', 'content'):
            if not isinstance(data[name], str) or not HEX64.fullmatch(data[name]):
                raise ValueError()
            values.append(bytes.fromhex(data[name]))
        room = LanRoom(data['room'], data['subnet'], data['host'])
        if invitation(room, *values) != token:
            raise ValueError()
        return room, values[0], values[1]
    except (ValueError, TypeError, KeyError, UnicodeError, LanError):
        raise LanError('crossplay_invitation_invalid') from None


def interface_for(room, interfaces=None):
    """The local interface inside the invitation's subnet (a guest must share the host's LAN)."""
    rows = [row for row in (interfaces if interfaces is not None else _enumerate())
            if ipaddress.IPv4Address(row.address) in room.network and row.address != room.coordinator]
    if not rows:
        raise LanError('crossplay_lan_not_reachable')
    return rows[0]


# Announcement -----------------------------------------------------------------
def row_id(host, lobby):
    """The 32-hex row id the in-game list and the request file use."""
    return hashlib.sha256(('weplay-lan-row:' + host + ':' + lobby).encode('ascii')).hexdigest()[:32]


def announcement(listing, host, content, version):
    row = listing.rows()[0]
    value = dict(f=ANNOUNCE_FORMAT, id=row['id'], title=row['title'], state=row['state'],
                 players=row['players'], capacity=row['capacity'], free=row['free_slots'],
                 content=content, host=host, version=version)
    return json.dumps(value, sort_keys=True, separators=(',', ':')).encode('ascii', 'strict')


def parse_announcement(data, source, *, now):
    """One announcement datagram -> (row, host) or None. The sender address must match the host field."""
    try:
        value = json.loads(data.decode('ascii'))
        keys = {'f', 'id', 'title', 'state', 'players', 'capacity', 'free', 'content', 'host', 'version'}
        if (len(data) > 1024 or not isinstance(value, dict) or set(value) != keys or value['f'] != ANNOUNCE_FORMAT
                or value['host'] != source or not isinstance(value['id'], str)
                or not re.fullmatch('[0-9a-f]{8}', value['id']) or not HEX64.fullmatch(str(value['content']))):
            return None
        private_address(value['host'])
        row = dict(id=row_id(value['host'], value['id']), title=value['title'], state=value['state'],
                   players=value['players'], capacity=value['capacity'], free_slots=value['free'],
                   content_id=value['content'], network_revision=NETWORK_REVISION, version=value['version'],
                   expires_at=int(now + ROW_SECONDS))
        import game_directory
        return game_directory.validate_game(row), value['host']  # DirectoryError is a ValueError
    except (ValueError, TypeError, KeyError, UnicodeError, AttributeError):
        return None


class Announcer:
    """Host side: broadcasts the lobby's row on the LAN until closed. Carries no secret."""
    def __init__(self, overlay, listing, content, version, *, port=ANNOUNCE_PORT, interval=ANNOUNCE_SECONDS,
                 send=None):
        self.overlay, self.listing, self.content, self.version = overlay, listing, content, version
        self.port, self.interval, self.send = port, interval, send
        self.stop = threading.Event()
        self.thread = None

    def _send(self, data):
        if self.send is not None:
            return self.send(data)
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
            sock.bind((self.overlay.address, 0))
            sock.sendto(data, (str(self.overlay.room.network.broadcast_address), self.port))
        finally:
            sock.close()

    def start(self):
        def run():
            while not self.stop.is_set():
                if self.listing.rows():
                    try:
                        self._send(announcement(self.listing, self.overlay.address, self.content, self.version))
                    except (OSError, ValueError):
                        pass
                self.stop.wait(self.interval)
        self.thread = threading.Thread(target=run, name='WePlay-lan-announce', daemon=True)
        self.thread.start()
        return self

    def close(self):
        self.stop.set()
        if self.thread is not None and self.thread is not threading.current_thread():
            self.thread.join(timeout=5)


class Listener:
    """Guest side: collects LAN announcements; `rows()` feeds the shared lobby list (Bridge lan_rows)."""
    def __init__(self, *, port=ANNOUNCE_PORT, own=lambda: frozenset(), clock=time.time, sock=None):
        self.port, self.own, self.clock = port, own, clock
        self.sock = sock
        self.found = {}
        self.hosts = {}
        self.lock = threading.Lock()
        self.stop = threading.Event()
        self.thread = None

    def feed(self, data, source):
        if source in self.own():
            return
        parsed = parse_announcement(data, source, now=self.clock())
        if parsed is None:
            return
        row, host = parsed
        with self.lock:
            if row['id'] not in self.found and len(self.found) >= MAX_ROWS:
                return
            self.found[row['id']] = row
            self.hosts[row['id']] = host

    def rows(self):
        now = self.clock()
        with self.lock:
            self.found = {key: row for key, row in self.found.items() if row['expires_at'] > now}
            self.hosts = {key: host for key, host in self.hosts.items() if key in self.found}
            return [dict(row) for row in self.found.values()]

    def host_of(self, identifier):
        with self.lock:
            return self.hosts.get(identifier)

    def start(self):
        if self.sock is None:
            sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            try:
                sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                sock.bind(('', self.port))
            except OSError:
                sock.close()
                return self  # port taken: no LAN rows, public rows are unaffected
            self.sock = sock
        self.sock.settimeout(1)
        def run():
            while not self.stop.is_set():
                try:
                    data, address = self.sock.recvfrom(2048)
                except socket.timeout:
                    continue
                except OSError:
                    return
                self.feed(data, address[0])
        self.thread = threading.Thread(target=run, name='WePlay-lan-listen', daemon=True)
        self.thread.start()
        return self

    def close(self):
        self.stop.set()
        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass
        if self.thread is not None and self.thread is not threading.current_thread():
            self.thread.join(timeout=5)


def local_addresses():
    try:
        return frozenset(row.address for row in _enumerate())
    except (OSError, ValueError):
        return frozenset()
