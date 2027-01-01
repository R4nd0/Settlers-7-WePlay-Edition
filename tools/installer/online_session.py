"""State of one WePlay Online attempt of a running game (docs/CROSSPLAY-USABILITY-PLAN.md, "Stage 2 design").

The late-join thread owns one Session. Every step of hosting and joining reports into it; the
directory bridge writes it into the snapshot the in-game panel reads, and the launcher history
records it. Nothing here opens a window. Reasons are fixed codes: no free text, no personal data.
"""
import json
import os
from pathlib import Path
import threading
import time
import unicodedata

import compatibility

IDLE, CONSENT, VERIFYING, CONNECTING, WAITING, BINDING = 'idle', 'consent', 'verifying', 'connecting', 'waiting', 'binding'
IN_LOBBY, RESTARTING, FAILED = 'in_lobby', 'restarting', 'failed'
# Two short states between others: the player's Cancel was read and the step in progress is ending; a room that
# ended is being closed (lobby service, overlay). A panel that does not know them shows its neutral busy line.
CANCELLING, CLOSING = 'cancelling', 'closing'
# The chosen lobby's host is asked for its invitation (up to 20 s); CONNECTING is the way to it afterwards.
ASKING = 'asking'
# The game was started with the launcher's LAN button: WePlay Online is off for this start and the game's own
# Multiplayer (LAN) page is on. In every other start it is the other way round (mixed_lobby_choice.lua).
LAN_START = 'lan_start'
# When a room ends the state returns to idle: the launcher answers the next request like the first. Whether the
# game process can take another room (unbind-room) or needs the restart is known to the game's panel, not here.
STATES = (IDLE, CONSENT, VERIFYING, CONNECTING, WAITING, BINDING, IN_LOBBY, RESTARTING, FAILED, CANCELLING, CLOSING, LAN_START, ASKING)
# An attempt is in progress: a further click is answered by the status line, not by a second attempt.
BUSY = frozenset((CONSENT, VERIFYING, ASKING, CONNECTING, WAITING, BINDING))

REASONS = ('consent_missing', 'name_invalid', 'name_taken', 'files_changed', 'directory_down', 'directory_full',
           'lobby_gone', 'lobby_full', 'started', 'no_answer', 'host_left', 'kicked', 'connection_lost',
           'overlay_failed', 'game_not_bound', 'restart_needed', 'internal')
# Request ids of the game's request file (global-join-v1.txt). They are here, not in crossplay_late_join.py, because
# the directory bridge of every launcher (ingame_directory.py, also in the Linux launcher folder) reads them, and
# this module loads nothing but the file helpers.
# The in-game list asks for a new lobby with this id instead of a lobby's id. The lobby has no map yet: the host picks
# any map in the game's own browser and closes the room (the lock request, ingame_directory.Bridge.take_lock).
CREATE_ID = '0' * 32
# Further reserved ids of the same request file: restart the game for a new lobby (the fallback for a process
# that stays bound), cancel the attempt in progress, and "left": the game unbound its room (console command
# unbind-room answered 1) and is a plain game again, so the room is freed and the next click works like the first.
RESTART_ID = '0' * 31 + '1'
CANCEL_ID = '0' * 31 + '2'
LEFT_ID = '0' * 31 + '3'
# The panel is open and somebody looks at the list: the launcher asks the public directory often (no click, no answer).
LOOK_ID = '0' * 31 + '4'
# The Gold host of a bound room asks for the restart through the room-lock file (ingame_directory.RESTART_LOCK).
RESTART_LOCK = 'weplay:restart'
# The host's game reports its map through the same file as soon as the host sits in its game lobby (before START):
# the map path follows this prefix. Only then is a new lobby listed, so nobody joins a lobby without a map.
MAP_ANNOUNCE = 'weplay:map:'
# The same way, `weplay:places:<n>:<map>`: seats for people in the host's lobby now (taken or open). The host may fill the
# others with computer players or close them, then the lobby is listed as full.
PLACES_ANNOUNCE = 'weplay:places:'
# `weplay:open:<map>`: START closed the room, but the host opens it again (somebody is not ready).
OPEN_ANNOUNCE = 'weplay:open:'
# `weplay:info:<s, n or neither>:<computer players>:<map>`: a loaded save, NEO-Logistics, for the lobby list.
INFO_ANNOUNCE = 'weplay:info:'
# `weplay:rules:<name as hex>:<map>`: the host's map has this Map Forge variant; reported before the map (map_rules.py).
RULES_ANNOUNCE = 'weplay:rules:'


def create_index(game_id):
    """0 for the create request id (a new lobby), None when the id names an existing lobby."""
    return 0 if game_id == CREATE_ID else None

_REASON_OF = {
    'consent_missing': 'consent_missing',
    'name_invalid': 'name_invalid', 'crossplay_name_invalid': 'name_invalid',
    'crossplay_content_changed': 'files_changed', 'crossplay_edition_mismatch': 'files_changed',
    'crossplay_unavailable': 'files_changed', 'crossplay_adapter_unavailable': 'files_changed',
    'crossplay_package_invalid': 'files_changed', 'version_mismatch': 'files_changed',
    'directory_full': 'directory_full', 'directory_unavailable': 'directory_down', 'directory_not_connected': 'directory_down',
    'directory_invalid': 'directory_down', 'directory_join_failed': 'directory_down',
    'directory_join_unavailable': 'no_answer', 'lobby_gone': 'lobby_gone', 'crossplay_lobby_gone': 'lobby_gone',
    'crossplay_lobby_closed': 'host_left', 'crossplay_lobby_lost': 'connection_lost', 'crossplay_lobby_kicked': 'kicked',
    'crossplay_lobby_refused': 'lobby_gone', 'crossplay_lobby_started': 'started', 'lan_lobby_unavailable': 'lobby_gone',
    # The menu archive has no text of its own for this; the launcher window says who needs what.
    'crossplay_lobby_version': 'files_changed',
    'crossplay_rules_invalid': 'overlay_failed', 'crossplay_rules_unwritable': 'overlay_failed',
    'crossplay_lobby_full': 'lobby_full', 'crossplay_lobby_name_taken': 'name_taken',
    # The lobby or its room could not be set up on one of the two sides: trying again is the answer.
    'crossplay_lobby_busy': 'overlay_failed', 'crossplay_lobby_failed': 'overlay_failed', 'crossplay_lobby_abort': 'overlay_failed',
    'crossplay_launch_failed': 'overlay_failed', 'crossplay_invitation_invalid': 'overlay_failed',
    'crossplay_lan_not_reachable': 'overlay_failed',
    'game_not_bound': 'game_not_bound',
    # This game process cannot take another room (its Gold login service is gone): only a restart helps.
    'gold_restart_needed': 'restart_needed',
}

# Version of the EasyTier consent text. A changed text raises it (and InternetConsentVersion in the launcher UI),
# so the launcher asks again. 0 means no consent.
CONSENT_VERSION = 1
SETTINGS_FILE = 'weplay-online-v1.json'
SETTINGS_FORMAT = 'weplay-online-settings-v1'
RESTART_FILE = 'weplay-online-restart.json'
RESTART_FORMAT = 'weplay-online-restart-v1'
RESTART_VALID_SECONDS = 120


def error_code(error):
    """The stable code of a failure, for the launcher history (never shown in the game)."""
    code = getattr(error, 'code', None)
    if not isinstance(code, str) or not code:
        code = str(error)
    if isinstance(code, str) and code and len(code) <= 64 and all(c.islower() or c.isdigit() or c == '_' for c in code):
        return code
    return 'late_join_' + type(error).__name__[:48]


def reason_for(code):
    """The reason the panel shows for a failure code."""
    if code in _REASON_OF:
        return _REASON_OF[code]
    if code.startswith('crossplay_catalog_'):
        return 'files_changed'
    if code.startswith('internet_') or code.startswith('easytier_'):
        return 'overlay_failed'
    return 'internal'


def end_reason(code):
    """The reason for a room that ended by itself: the panel says why the player is back in the menu."""
    reason = reason_for(code)
    return reason if reason in ('host_left', 'kicked', 'connection_lost') else 'connection_lost'


class Session:
    """The one state of the running game's WePlay Online attempt. Thread-safe; listeners run on the caller's thread."""
    def __init__(self, *listeners):
        self.lock = threading.RLock()
        self.listeners = list(listeners)
        self.state, self.reason, self.detail = IDLE, '', ''

    def set(self, state, reason='', detail=''):
        if state not in STATES or (reason and reason not in REASONS):
            raise ValueError('online_session_invalid')
        with self.lock:
            if (state, reason) == (self.state, self.reason):
                return False
            self.state, self.reason, self.detail = state, reason, detail
            listeners = list(self.listeners)
        for listener in listeners:
            try:
                listener(state, reason, detail)
            except Exception:  # a listener (snapshot write, history) must never break the attempt itself
                pass
        return True

    def fail(self, error):
        """A failed attempt: back to a state from which the next click works, with the reason."""
        code = error if isinstance(error, str) else error_code(error)
        self.set(FAILED, reason_for(code), code)
        return code

    @property
    def busy(self):
        return self.state in BUSY


def _record(path, limit=4096):
    path = compatibility.plain(path)
    if not path.is_file() or path.is_symlink() or path.stat().st_size > limit:
        return None
    try:
        value = json.loads(path.read_bytes().decode('utf-8-sig'))
    except (ValueError, UnicodeError):
        return None
    return value if isinstance(value, dict) else None


def lobby_title(value):
    """A title the player typed for the public list, or '' (same rules as the directory: 1..48 printable, no contact)."""
    if not isinstance(value, str):
        return ''
    title = value.strip()
    if (not 1 <= len(title) <= 48 or any(unicodedata.category(c) in ('Cc', 'Cf') for c in title)
            or any(marker in title.lower() for marker in ('@', '://', 'weplay1.', 'discord.gg'))):
        return ''
    return title


def settings(state):
    """The player's WePlay Online choices of this installation: (consent given for the current text, lobby title).

    Written by the launcher UI. Anything unreadable counts as no consent and no title.
    """
    try:
        value = _record(Path(state) / SETTINGS_FILE)
    except OSError:
        value = None
    if not value or value.get('format') != SETTINGS_FORMAT:
        return False, ''
    consent = value.get('easytier_consent')
    return type(consent) is int and consent == CONSENT_VERSION, lobby_title(value.get('lobby_title'))


def system_language():
    """The launcher's default language when the player never picked one (Lang.Current in Program.cs): German for a
    German Windows display language, else English."""
    try:
        import ctypes
        return 'de' if ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3FF == 0x07 else 'en'
    except (AttributeError, OSError):
        return 'en'


def language(state, *, system=None):
    """'d' (German) or 'e' (English): the launcher language, as the flag of the snapshot's status line.

    Like the launcher: the player's saved choice (State/language.json), else the Windows display language. Without
    the flag the in-game panel writes both languages into its one status line, which is too long for it."""
    try:
        value = _record(Path(state) / 'language.json')
    except OSError:
        value = None
    chosen = value.get('language') if value else None
    if chosen not in ('de', 'en'):
        chosen = (system or system_language)()
    return {'de': 'd', 'en': 'e'}.get(chosen, '')


def request_restart(state, *, clock=time.time):
    """Remember that the next game start continues in the WePlay Online panel (the player asked for a new lobby)."""
    state = compatibility.plain(Path(state))
    target = compatibility.plain(state / RESTART_FILE)
    temporary = compatibility.plain(state / (RESTART_FILE + '.tmp'))
    try:
        temporary.write_bytes(json.dumps({'format': RESTART_FORMAT, 'at': int(clock())}).encode('ascii'))
        os.replace(temporary, target)
    finally:
        temporary.unlink(missing_ok=True)


def take_restart(state, *, clock=time.time):
    """True once for a start that follows a restart request of the last two minutes. The marker is always removed."""
    path = compatibility.plain(Path(state) / RESTART_FILE)
    try:
        value = _record(path)
    except OSError:
        value = None
    try:
        path.unlink(missing_ok=True)
    except OSError:
        return False
    if not value or value.get('format') != RESTART_FORMAT or type(value.get('at')) is not int:
        return False
    return 0 <= clock() - value['at'] <= RESTART_VALID_SECONDS
