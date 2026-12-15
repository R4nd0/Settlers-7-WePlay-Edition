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


def title_for(title, identifier=''):
    """The public title of a lobby: what the player typed for it, else a neutral one.

    The player's name is never published (owner decision, docs/CROSSPLAY-USABILITY-PLAN.md): a lobby without a
    typed title is listed as "WePlay Lobby" and four characters of its listing id, so two lobbies stay apart.
    Directory titles follow native_games: 1..48 printable, no contact markers.
    """
    title = title[:48].strip() if isinstance(title, str) else ''
    if (not title or any(unicodedata.category(c) in ('Cc', 'Cf') for c in title)
            or any(x in title.lower() for x in ('@', '://', 'weplay1.', 'discord.gg'))):
        return (DEFAULT_TITLE + ' ' + identifier[:4].upper()).strip()
    return title


def compatible(row, catalog_digest):
    """A listed crossplay lobby is joinable by every edition with the same catalog."""
    return (isinstance(catalog_digest, str) and HEX64.fullmatch(catalog_digest) is not None
            and row.get('content_id') == catalog_digest)


class LobbyListing:
    """The one directory row of a hosted lobby, updated from the lobby's service thread."""
    def __init__(self, title=None, *, published=True):
        self.id = secrets.token_hex(4)
        while self.id == '00000000':
            self.id = secrets.token_hex(4)
        self.title = title_for(title, self.id)
        self.lock = threading.Lock()
        self.current = []
        # A lobby whose host game has not taken the room yet is not reported: only joinable lobbies are listed.
        self.published = bool(published)

    def publish(self):
        with self.lock:
            self.published = True

    def update(self, roster):
        """roster: Roster.public() of the host. A running room is listed as started."""
        players = len(roster['members'])
        # Open seats list the seat count as the capacity; a full room is listed as full, a running match as started.
        capacity = roster.get('seats') or min(roster['capacity'], crossplay_lobby.MAX_HUMANS)
        capacity = max(capacity, players)
        if roster['state'] != 'open':
            state, free = 'started', 0
        elif players >= capacity:
            state, free = 'full', 0
        else:
            state, free = 'open', capacity - players
        row = dict(id=self.id, title=self.title, state=state, players=players, capacity=capacity, free_slots=free)
        with self.lock:
            self.current = [row]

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
