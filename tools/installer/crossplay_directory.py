"""Public directory rows for crossplay lobbies (all editions, any host).

A crossplay lobby is published with the crossplay catalog digest as its
content ID. The digest is the same for Gold, Ubisoft History and Steam
History, so every edition sees the lobby as joinable, and older launchers see
it as incompatible (it is none of their network IDs). The worker treats the
content ID as an opaque 64-hex value; nothing in its schema changes.

The join grant carries the lobby invitation (overlay room, control secret,
catalog digest). The seat is assigned later in the waiting room, so the join
request names no edition.
"""
import re
import secrets
import threading
import unicodedata

import crossplay_lobby
from game_directory import DirectoryError, HostBroker, join
from public_directory import PublicReporter

HEX64 = re.compile('[0-9a-f]{64}')


def lobby_room(invitation):
    """Overlay room of a lobby invitation, for the directory's grant checks."""
    try:
        return crossplay_lobby.parse_invitation(invitation)[0]
    except crossplay_lobby.LobbyError:
        raise DirectoryError('directory_invalid') from None


DEFAULT_TITLE = 'WePlay Lobby'


TITLE_LIMIT = 48
TITLE_SEPARATOR = ' - '


def _allowed(text):
    """native_games accepts it in a title: printable, no contact markers."""
    return not (any(unicodedata.category(c) in ('Cc', 'Cf') for c in text)
                or any(x in text.lower() for x in ('@', '://', 'weplay1.', 'discord.gg')))


def _listable(text):
    """A name for a title part, spaces collapsed, or '' when it may not stand in a directory title."""
    text = ' '.join(text.split()) if isinstance(text, str) else ''
    return text if _allowed(text) else ''


def map_title(map_path):
    """The map's name for a title: r'Maps\\Skirmish\\s04_m06_Monhaim_Valley' -> 'Monhaim Valley'.

    The host's placeholder map (crossplay_lobby.HOST_CHOICE_MAP, no map chosen yet) has no name."""
    if not isinstance(map_path, str) or map_path == crossplay_lobby.HOST_CHOICE_MAP:
        return ''
    name = re.split(r'[\\/]', map_path.strip())[-1]
    return _listable(re.sub(r'^s\d+_m\d+_', '', name, flags=re.IGNORECASE).replace('_', ' '))


def info_text(marks, computers):
    """What the list says about a lobby beyond its title: ' (save, NEO, 2 AI)', or ''. The in-game list translates it."""
    parts = ['save'] * ('s' in marks) + ['NEO'] * ('n' in marks) + ['%d AI' % computers] * (computers > 0)
    return ' (' + ', '.join(parts) + ')' if parts else ''


def title_for(title, identifier='', *, host=None, map_path=None, info=''):
    """The public title of a lobby: what the player typed for it, else its game id, host and map.

    Owner decision 2026-12-20 (supersedes the earlier rule without the player's name): a lobby without a typed
    title is listed as "4E4E - Host - Monhaim Valley", four characters of its listing id first, so two lobbies of
    one host stay apart. Without host and map it stays "WePlay Lobby 4E4E". Directory titles follow native_games:
    1..48 printable, no contact markers; a long host name is shortened, the id and the map are kept.
    """
    limit = TITLE_LIMIT - len(info)
    typed = title[:TITLE_LIMIT].strip() if isinstance(title, str) else ''
    if typed and _allowed(typed):
        return typed[:limit].strip() + info
    tag = identifier[:4].upper()
    name, place = _listable(host), map_title(map_path)
    if not name and not place:
        return (DEFAULT_TITLE + ' ' + tag).strip() + info
    fixed = TITLE_SEPARATOR.join(part for part in (tag, place) if part)
    room = limit - len(fixed) - len(TITLE_SEPARATOR)
    name = name[:room].strip() if room > 0 else ''
    parts = [part for part in (tag, name, place) if part]
    return TITLE_SEPARATOR.join(parts)[:limit].strip() + info


def compatible(row, catalog_digest):
    """A listed crossplay lobby is joinable by every edition with the same catalog."""
    return (isinstance(catalog_digest, str) and HEX64.fullmatch(catalog_digest) is not None
            and row.get('content_id') == catalog_digest)


class LobbyListing:
    """The one directory row of a hosted lobby, updated from the lobby's service thread."""
    def __init__(self, title=None, *, published=True, host=None, map_path=None):
        self.id = secrets.token_hex(4)
        while self.id == '00000000':
            self.id = secrets.token_hex(4)
        self.typed, self.host = title, host
        self.title = title_for(title, self.id, host=host, map_path=map_path)
        self.lock = threading.Lock()
        self.current = []
        # A lobby whose host game has not taken the room yet is not reported: only joinable lobbies are listed.
        self.published = bool(published)
        self.map_path, self.info = map_path, ''
        self.changed = lambda: None  # a listed row changed (LobbyReporter.nudge)

    def publish(self):
        with self.lock:
            self.published = True
        self.changed()

    def describe(self, marks, computers):
        """A loaded save, NEO-Logistics and the number of computer players, as the host's game shows them."""
        self.info = info_text(marks, computers)
        self._retitle()

    def set_map(self, map_path):
        """The host chose its map in the game: the title names it from now on (a typed title stays as typed)."""
        self.map_path = map_path
        self._retitle()

    def _retitle(self):
        title = title_for(self.typed, self.id, host=self.host, map_path=self.map_path, info=self.info)
        with self.lock:
            if title == self.title:
                return
            self.title = title
            self.current = [dict(row, title=title) for row in self.current]
        if self.published:
            self.changed()

    def update(self, roster):
        """roster: Roster.public() of the host. A running room is listed as started."""
        players = len(roster['members'])
        # Open seats list the seat count as the capacity; a full room is listed as full, a running match as started.
        capacity = roster.get('seats') or min(roster['capacity'], crossplay_lobby.MAX_HUMANS)
        capacity = max(capacity, players)
        if roster['state'] != 'open':
            state, free = 'started', 0
        elif players >= capacity or roster.get('full') is True:
            state, free = 'full', 0
        else:
            state, free = 'open', capacity - players
        with self.lock:
            row = dict(id=self.id, title=self.title, state=state, players=players, capacity=capacity, free_slots=free)
            changed = self.published and self.current != [row]
            self.current = [row]
        if changed:
            self.changed()

    def rows(self):
        with self.lock:
            return [dict(row) for row in self.current] if self.published else []


class LobbyReporter(PublicReporter):
    """Publishes a lobby row instead of LAN hub games; joins get the lobby invitation."""
    def __init__(self, state, listing, catalog_digest, invitation, version, *, helper_root=None, warn=None, **kwargs):
        if not isinstance(catalog_digest, str) or not HEX64.fullmatch(catalog_digest):
            raise DirectoryError('directory_invalid')
        lobby_room(invitation)
        super().__init__(state, None, None, catalog_digest, warn=warn, version=version, **kwargs)
        self.listing = listing
        self.broker = HostBroker(self.url, self.key, self.run_id, invitation, catalog_digest, version,
                                 root=helper_root, room_of=lobby_room)

    def games(self):
        from discord_directory import native_games
        return native_games({'format': 's7-lobby-games-v1', 'content_id': self.expected,
                             'games': self.listing.rows()}, self.expected)


def join_lobby(url, game_id, catalog_digest, **options):
    """Directory join for a crossplay lobby; returns the lobby invitation."""
    if not isinstance(catalog_digest, str) or not HEX64.fullmatch(catalog_digest):
        raise DirectoryError('directory_invalid')
    invitation = join(url, game_id, {catalog_digest}, room_of=lobby_room, **options)
    if crossplay_lobby.parse_invitation(invitation)[2].hex() != catalog_digest:
        raise DirectoryError('version_mismatch')
    return invitation
