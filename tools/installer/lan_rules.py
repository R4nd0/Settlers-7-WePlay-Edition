"""Map Forge variants for "Play on LAN": every PC of the group has the same files before anybody joins.

In this start the games talk to each other directly. The game passes on the name of the variant, never its file, and a
guest without the file played other rules or hung (docs/network/SAVED-GAMES.md). So each launcher offers its variants to
the admitted members of the LAN group and fetches theirs while the game runs. Two different files of the same name: the
newer one gets the name on every PC, the other one stays beside it with a number. Nothing is deleted.
"""
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import secrets
import socket
import threading

import compatibility
import map_rules

PORT = 9115
POLL_SECONDS = 4
TIMEOUT = 3
MAX_FILES = 200
MAX_LIST = 128 * 1024
SUFFIX = '.s7s'


def _map(path):
    from crossplay_lobby import valid_map
    return valid_map(path)


def scan(profile, known=None):
    """{(map, name): (seconds, digest, path)}; known: {path: (size, mtime_ns, digest)} saves reading unchanged files."""
    known = {} if known is None else known
    root, result = Path(profile) / 'MapForge', {}
    for path in sorted(root.rglob('*' + SUFFIX)) if root.is_dir() else ():
        if len(result) >= MAX_FILES:
            break
        name, where = path.stem, '\\'.join(path.parent.relative_to(root).parts)
        try:
            info = compatibility.plain(path).lstat()
            if not map_rules.valid_name(name) or not _map(where) or info.st_size > map_rules.MAX_BYTES:
                continue
            entry = known.get(path)
            if entry is None or entry[:2] != (info.st_size, info.st_mtime_ns):
                data = path.read_bytes()
                if not map_rules.valid_data(data):
                    continue
                entry = known[path] = (info.st_size, info.st_mtime_ns, hashlib.sha256(data).hexdigest())
            result[where, name] = (int(info.st_mtime), entry[2], path)
        except (OSError, ValueError):
            continue  # a file the game is writing right now: the next round has it
    return result


def _place(data, target, seconds):
    temporary = target.parent / f'weplay-{secrets.token_hex(8)}.tmp'
    try:
        with temporary.open('xb') as stream:
            stream.write(data)
        os.utime(temporary, (seconds, seconds))  # the age decides on every PC in the same way
        os.replace(temporary, target)
    finally:
        temporary.unlink(missing_ok=True)


def merge(profile, where, name, seconds, data):
    """Take one file of another PC. Returns True when this profile changed."""
    if not map_rules.valid_name(name) or not _map(where) or not map_rules.valid_data(data):
        raise map_rules.RulesError('crossplay_rules_invalid')
    folder = map_rules.folder(profile, where)
    folder.mkdir(parents=True, exist_ok=True)
    target = compatibility.plain(folder / (name + SUFFIX))
    if target.exists():
        own, digest = target.read_bytes(), hashlib.sha256(data).hexdigest()
        age = int(target.lstat().st_mtime)
        if own == data or (age, hashlib.sha256(own).hexdigest()) >= (seconds, digest):
            return False
        map_rules.store(profile, where, name, own, beside=True)
    _place(data, target, seconds)
    return True


def _receive(sock, limit):
    data = bytearray()
    while len(data) <= limit:
        part = sock.recv(65536)
        if not part:
            return bytes(data)
        data += part
    raise OSError('lan-rules-size')


class LanRules:
    """One serving and one fetching thread; `peers()` names the other admitted members of the LAN group."""
    def __init__(self, profile, address, peers, *, port=PORT, poll=POLL_SECONDS):
        self.profile, self.address, self.peers, self.port, self.poll = Path(profile), address, peers, port, poll
        self.stop = threading.Event()
        self.known, self.lock, self.members = {}, threading.Lock(), ()
        self.listener, self.threads = None, []

    def start(self):
        try:
            self.listener = socket.socket()
            if hasattr(socket, 'SO_EXCLUSIVEADDRUSE'):
                self.listener.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
            self.listener.bind((self.address, self.port))
            self.listener.listen(8)
            self.listener.settimeout(.5)
        except OSError:  # the port is taken: this PC still fetches
            self.listener.close()
            self.listener = None
        for work in (self._serve, self._fetch):
            thread = threading.Thread(target=work, name='WePlay-LAN-rules', daemon=True)
            thread.start()
            self.threads.append(thread)
        return self

    def close(self):
        self.stop.set()
        for thread in self.threads:
            thread.join(timeout=TIMEOUT + 2)
        if self.listener is not None:
            self.listener.close()

    def files(self):
        with self.lock:
            return scan(self.profile, self.known)

    def _serve(self):
        while self.listener is not None and not self.stop.is_set():
            try:
                sock, source = self.listener.accept()
            except OSError:
                continue
            with sock:
                try:
                    if source[0] in self.members:
                        sock.settimeout(TIMEOUT)
                        sock.sendall(self._answer(sock.recv(128)))
                except (OSError, ValueError):
                    pass

    def _answer(self, request):
        files = self.files()
        if request == b'list\n':
            return json.dumps([[where, name, seconds, digest] for (where, name), (seconds, digest, _) in files.items()]).encode('ascii')
        for _, digest, path in files.values():
            if request == b'get ' + digest.encode('ascii') + b'\n':
                data = path.read_bytes()
                return data if hashlib.sha256(data).hexdigest() == digest else b''
        return b''

    def ask(self, peer, request, limit):
        with socket.create_connection((peer, self.port), timeout=TIMEOUT, source_address=(self.address, 0)) as sock:
            sock.sendall(request)
            return _receive(sock, limit)

    def _fetch(self):
        while not self.stop.is_set():
            try:
                self.members = tuple(self.peers())
            except (OSError, ValueError, http.client.HTTPException):
                pass  # the members of the last answer stay until the next one
            for peer in self.members:
                if self.stop.is_set():
                    return
                try:
                    self.fetch(peer)
                except (OSError, ValueError, TypeError, RecursionError):
                    continue
            self.stop.wait(self.poll)

    def fetch(self, peer):
        offered = json.loads(self.ask(peer, b'list\n', MAX_LIST).decode('ascii'))
        if not isinstance(offered, list) or len(offered) > MAX_FILES:
            raise ValueError('lan-rules-list')
        own = self.files()
        for where, name, seconds, digest in offered:
            if (type(seconds) is not int or not 0 <= seconds < 2 ** 33 or not isinstance(digest, str)
                    or not re.fullmatch('[0-9a-f]{64}', digest) or not map_rules.valid_name(name) or not _map(where)):
                continue
            mine = own.get((where, name))
            if mine is not None and mine[:2] >= (seconds, digest) or mine is not None and mine[1] == digest:
                continue
            data = self.ask(peer, b'get ' + digest.encode('ascii') + b'\n', map_rules.MAX_BYTES)
            if hashlib.sha256(data).hexdigest() == digest:
                merge(self.profile, where, name, seconds, data)
