"""The Map Forge variant of a room: the host's rules file reaches every guest (docs/network/SAVED-GAMES.md).

The game keeps a variant ("template") as `<profile>/MapForge/<map path>/<name>.s7s` and never sends it. A room with a
variant therefore ran with the host's rules on one side and the standard rules on the other, and ended at START.
Here the host's launcher reads the file its game announced, the lobby sends it before the start message, and the
guest's launcher stores it where the guest's game looks. A player's own variant is never overwritten: a different
file of the same name gets a numbered name beside it.
"""
import base64
import hashlib
import os
import re
import secrets

import compatibility

MAGIC = b'BAF'
MAX_BYTES = 128 * 1024  # a full variant of a four player map has about 10 KB
PART = 8 * 1024  # of the file in one control message (crossplay_lobby.MAX_MESSAGE is 16 KB, base64 adds a third)
NAME = re.compile(r'[^\x00-\x1f<>:"/\\|?*{}]{1,64}')
DEVICES = re.compile(r'(?i)(con|prn|aux|nul|com[0-9]|lpt[0-9])(\..*)?')


class RulesError(ValueError):
    pass


def valid_name(name):
    """A name that is one plain file name on Windows, with nothing that leaves its folder."""
    return (isinstance(name, str) and NAME.fullmatch(name) is not None and name == name.strip()
            and name[0] != '.' and name[-1] != '.' and DEVICES.fullmatch(name) is None and len(name.encode('utf-8')) <= 96)


def decode_name(text):
    """The name as the game's script reported it: hex of its bytes."""
    try:
        raw = bytes.fromhex(text)
        try:
            name = raw.decode('utf-8')
        except UnicodeDecodeError:
            name = raw.decode('cp1252')
    except (TypeError, ValueError):
        raise RulesError('crossplay_rules_invalid') from None
    if not valid_name(name):
        raise RulesError('crossplay_rules_invalid')
    return name


def valid_data(data):
    return type(data) is bytes and len(MAGIC) < len(data) <= MAX_BYTES and data.startswith(MAGIC)


def folder(profile, map_path):
    from crossplay_lobby import valid_map
    if not valid_map(map_path):
        raise RulesError('crossplay_rules_invalid')
    result = compatibility.plain(profile) / 'MapForge'
    for part in re.split(r'[/\\]', map_path):
        result = compatibility.plain(result / part)
    return result


def _read(path):
    path = compatibility.plain(path)
    with path.open('rb') as stream:
        return stream.read(MAX_BYTES + 1)


def load(profile, map_path, name):
    """Host: the file behind the variant its game has loaded."""
    try:
        data = _read(folder(profile, map_path) / (name + '.s7s')) if valid_name(name) else b''
    except (OSError, ValueError):
        data = b''
    if not valid_data(data):
        raise RulesError('crossplay_rules_unreadable')
    return data


def store(profile, map_path, name, data, beside=False):
    """Put a file where the game finds it; returns the name it has here. beside: under a numbered name in any case."""
    if not valid_name(name) or not valid_data(data):
        raise RulesError('crossplay_rules_invalid')
    where = folder(profile, map_path)
    try:
        where.mkdir(parents=True, exist_ok=True)
        for number in range(2 if beside else 1, 100):
            own = name if number == 1 else f'{name[:56].rstrip(" .")} ({number})'
            target = compatibility.plain(where / (own + '.s7s'))
            if target.exists():
                if _read(target) == data:
                    return own
                continue
            temporary = where / f'weplay-{secrets.token_hex(8)}.tmp'
            try:
                with temporary.open('xb') as stream:
                    stream.write(data)
                os.replace(temporary, target)
            finally:
                temporary.unlink(missing_ok=True)
            return own
    except (OSError, ValueError):
        raise RulesError('crossplay_rules_unwritable') from None
    raise RulesError('crossplay_rules_unwritable')


def messages(name, data):
    """The control messages that carry the file; `digest` also stands in the start message that follows them."""
    digest = hashlib.sha256(data).hexdigest()
    parts = [data[at:at + PART] for at in range(0, len(data), PART)]
    return digest, [{'t': 'rules', 'name': name, 'digest': digest, 'part': number, 'parts': len(parts),
                     'data': base64.b64encode(part).decode('ascii')} for number, part in enumerate(parts)]


class Receiver:
    """Guest: collects the parts in order; anything unexpected drops the file, and the start is then refused."""
    def __init__(self):
        self.head, self.parts = None, []

    def add(self, message):
        try:
            head = (message['name'], message['digest'], message['parts'])
            name, digest, count = head
            if (not valid_name(name) or not isinstance(digest, str) or not re.fullmatch('[0-9a-f]{64}', digest)
                    or type(count) is not int or not 1 <= count <= MAX_BYTES // PART):
                raise ValueError()
            if message['part'] == 0:
                self.head, self.parts = head, []
            if head != self.head or message['part'] != len(self.parts) or len(self.parts) >= count:
                raise ValueError()
            part = base64.b64decode(message['data'], validate=True)
            if not 0 < len(part) <= PART:
                raise ValueError()
            self.parts.append(part)
        except (KeyError, TypeError, ValueError):
            self.head, self.parts = None, []

    def take(self, digest):
        """(name, data) of the file the start message names, else RulesError."""
        data = b''.join(self.parts)
        if (self.head is None or self.head[1] != digest or len(self.parts) != self.head[2]
                or not valid_data(data) or hashlib.sha256(data).hexdigest() != digest):
            raise RulesError('crossplay_rules_invalid')
        return self.head[0], data
