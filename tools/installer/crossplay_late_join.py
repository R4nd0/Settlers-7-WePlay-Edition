"""Join a crossplay lobby from inside a running plain History or Gold game (docs/OPEN-ROOMS-PLAN.md).

The in-game WePlay list records the chosen lobby in the directory bridge. This thread joins the
lobby over the overlay, takes the free seat the open-seat host assigns at once, and hands the
seat's room handoff to the running game. The game's menu scripts take it (bind-room) and return
to the main menu in room mode. The game is not restarted: when the player leaves a room and the adapter
could unbind it (the game's "left" request), the same game process takes the next room like the first.
A restart request is the fallback for a process that stays bound (an older adapter, or unbind refused).

Nothing here opens a window (docs/CROSSPLAY-USABILITY-PLAN.md, "Stage 2 design"): the thread owns
one session state, every step reports into it, the bridge writes it into the snapshot the panel
shows, and every failure, expected or not, returns to a state from which the next click works.
The Internet permission is the one the player gave in the launcher before the game started.
"""
import datetime
import json
import os
from pathlib import Path
import queue
import threading
import time

import re
import subprocess
import sys
import collections

import online_session
from crossplay_lobby import HOST_CHOICE_MAP, LobbyError, MAX_HUMANS
from online_session import (ASKING, BINDING, CANCELLING, CLOSING, CONNECTING, CONSENT, IDLE, IN_LOBBY, RESTARTING, VERIFYING,
                            WAITING)
# The request ids live with the session state: the directory bridge needs them without the lobby code behind this module.
from online_session import CANCEL_ID, CREATE_ID, INFO_ANNOUNCE, LEFT_ID, MAP_ANNOUNCE, OPEN_ANNOUNCE, PLACES_ANNOUNCE, RULES_ANNOUNCE, RESTART_ID, RESTART_LOCK, create_index  # noqa: F401

# The game has this long to take the room after the handoff was written (its menu polls once per second).
BIND_SECONDS = 45
# The game's room channel has to stay connected this long before the room counts as bound.
CONFIRM_SECONDS = 1.0
# After the game read the handoff its room channel must appear within this time, else the bind failed in the game.
GONE_SECONDS = 20
# A bound game whose room channel stayed away this long has left its room.
LOST_SECONDS = 5
# A join waits this long for the host's grant; a live host answers within its 10 s refresh.
GRANT_SECONDS = 20
# After the launcher agreed to a restart the game has this long to exit by itself.
RESTART_SECONDS = 30
# The copy's folders a lobby start reads: EasyTier, the launcher tools, the Python of the elevated worker and the
# Windows helper (Runtime/dotnet). Read cold from a hard disk that went to sleep they took 30 of the 37 s of
# "connecting" (rc4.18-dev.15 field test, 2026-12-20); read warm they take under 2 s.
WARM_FOLDERS = ('Runtime/easytier', 'Launcher', 'Runtime/python', 'Runtime/dotnet')
WARM_LIMIT = 512 * 1024 * 1024
# A full read again after this long (the file cache may have dropped them), and a keep-awake read of one block.
WARM_SECONDS = 300
AWAKE_SECONDS = 60


class DiskWarmer:
    """Keeps the copy's lobby-start files readable at once while the game runs; never changes a file.

    Reads every file of WARM_FOLDERS once at the start and again every WARM_SECONDS while no lobby attempt runs, and
    reads one block of the copy's disk past the file cache every AWAKE_SECONDS so a hard disk does not spin down in
    the menu. The thread runs at background I/O priority, so the game's own reads come first. Every error is ignored:
    this only saves time, the lobby start checks everything itself.
    """
    def __init__(self, root, *, busy=lambda: False, alive=lambda: True, clock=time.monotonic, folders=WARM_FOLDERS,
                 warm_seconds=WARM_SECONDS, awake_seconds=AWAKE_SECONDS):
        self.root, self.busy, self.alive, self.clock = Path(root), busy, alive, clock
        self.folders, self.warm_seconds, self.awake_seconds = folders, warm_seconds, awake_seconds
        self.stop = threading.Event()
        self.thread = None
        self.reads = 0

    def files(self):
        found = []
        for folder in self.folders:
            base = self.root / folder
            try:
                if base.is_symlink() or not base.is_dir():
                    continue
                for path in sorted(base.rglob('*')):
                    if len(found) >= 4096:
                        return found
                    if not path.is_symlink() and path.is_file():
                        found.append(path)
            except OSError:
                continue
        return found

    def warm(self):
        """Read the files once (contents discarded). Returns the bytes read."""
        total = 0
        for path in self.files():
            if self.stop.is_set() or total >= WARM_LIMIT:
                break
            try:
                with open(path, 'rb') as stream:
                    while total < WARM_LIMIT and not self.stop.is_set():
                        block = stream.read(1024 * 1024)
                        if not block:
                            break
                        total += len(block)
            except OSError:
                continue
        self.reads += 1
        return total

    def awake(self):
        """One 4 KiB read of the copy's disk that bypasses the file cache (a cached read leaves a sleeping disk asleep)."""
        if os.name != 'nt':
            return False
        import ctypes
        from ctypes import wintypes
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                                       wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
        kernel.CreateFileW.restype = wintypes.HANDLE
        kernel.ReadFile.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD),
                                    ctypes.c_void_p]
        kernel.VirtualAlloc.argtypes = [ctypes.c_void_p, ctypes.c_size_t, wintypes.DWORD, wintypes.DWORD]
        kernel.VirtualAlloc.restype = ctypes.c_void_p
        kernel.VirtualFree.argtypes = [ctypes.c_void_p, ctypes.c_size_t, wintypes.DWORD]
        kernel.CloseHandle.argtypes = [wintypes.HANDLE]
        for path in self.files():
            try:
                if path.stat().st_size < 4096:
                    continue
            except OSError:
                continue
            # GENERIC_READ, share read/write/delete, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING.
            handle = kernel.CreateFileW(str(path), 0x80000000, 7, None, 3, 0x20000000, None)
            if handle in (None, ctypes.c_void_p(-1).value):
                continue
            buffer = kernel.VirtualAlloc(None, 4096, 0x3000, 0x04)  # page-aligned, as unbuffered reads need
            try:
                if not buffer:
                    return False
                done = wintypes.DWORD()
                return bool(kernel.ReadFile(handle, buffer, 4096, ctypes.byref(done), None))
            finally:
                if buffer:
                    kernel.VirtualFree(buffer, 0, 0x8000)
                kernel.CloseHandle(handle)
        return False

    def start(self):
        self.thread = threading.Thread(target=self._run, name='WePlay-disk-warm', daemon=True)
        self.thread.start()
        return self

    def close(self):
        self.stop.set()
        if self.thread is not None and self.thread is not threading.current_thread():
            self.thread.join(timeout=5)

    def _run(self):
        if os.name == 'nt':
            try:
                import ctypes
                kernel = ctypes.WinDLL('kernel32')
                kernel.GetCurrentThread.restype = ctypes.c_void_p
                kernel.SetThreadPriority.argtypes = [ctypes.c_void_p, ctypes.c_int]
                kernel.SetThreadPriority(kernel.GetCurrentThread(), 0x00010000)  # THREAD_MODE_BACKGROUND_BEGIN
            except (OSError, AttributeError):
                pass
        warmed = awoken = None
        while not self.stop.is_set() and self.alive():
            now = self.clock()
            try:
                if not self.busy() and (warmed is None or now - warmed >= self.warm_seconds):
                    self.warm()
                    warmed = awoken = self.clock()
                elif awoken is None or now - awoken >= self.awake_seconds:
                    self.awake()
                    awoken = self.clock()
            except Exception:
                pass
            self.stop.wait(5)


# The lobby's tunnel checks read the overlay at most this often (the host checked 4 times a second, each check a new
# Windows helper process listing the network adapters), and a check the helper could not answer in time keeps the last
# verified state this long while the overlay itself stays alive.
SNAPSHOT_SECONDS = 2.0
SNAPSHOT_GRACE = 45.0
# A peer missing from the list this long is gone; a shorter gap (its relay reconnecting) keeps its connections, which
# survive it as TCP streams. The lobby's own silence limit (30 s) still ends a guest that never comes back.
PEER_GRACE = 20.0
# A new check may hold the thread that relays the guests' traffic only this long; a slower one ends in the background.
CHECK_WAIT = 0.25


class SteadyOverlay:
    """The EasyTier overlay of a lobby, as the lobby's tunnel checks read it.

    `snapshot()` lists the network adapters through WePlay.WindowsHelper.exe with a 15 s limit. The host's gateway called
    it every 0.25 s, so a helper process was starting all the time; while the game loaded a map (disk and memory busy)
    one call ran past its limit and the TimeoutExpired ended the room, leaving every player on the loading screen
    (rc4.18-dev.18 field test, 2026-12-20). Here a verified snapshot is reused for SNAPSHOT_SECONDS, and a check that
    only failed because the helper was slow (TimeoutExpired, OSError) keeps the last verified one for SNAPSHOT_GRACE.
    The same holds for a worker whose state file is late (error.delayed), and a slow check runs on in its own thread
    instead of stopping the guests' traffic. Every real change still counts as soon as a check reports it: the
    overlay's own process must be alive on each read, and a snapshot that answers with another adapter, address or an
    error state from the elevated worker is raised as before.
    """
    def __init__(self, overlay, *, clock=time.monotonic, seconds=SNAPSHOT_SECONDS, grace=SNAPSHOT_GRACE):
        self._overlay, self._clock, self._seconds, self._grace = overlay, clock, seconds, grace
        self._last = None
        self._at = None
        self._seen = {}  # peer -> (route, when it was last listed)
        self._check = None  # the running or finished check: {'thread', 'started', 'value' or 'error'}

    def __getattr__(self, name):
        return getattr(self._overlay, name)

    def _begin(self, now, args, kwargs):
        check = {'started': now}

        def run():
            try:
                check['value'] = self._overlay.snapshot(*args, **kwargs)
            except BaseException as error:  # raised again on the reading thread
                check['error'] = error
        check['thread'] = threading.Thread(target=run, name='WePlay-overlay-check', daemon=True)
        self._check = check
        check['thread'].start()
        check['thread'].join(CHECK_WAIT)

    def _keep_peers(self, value, now):
        """The verified state plus the peers that are missing only since a moment ago."""
        interface, peers = value
        if not isinstance(peers, dict):
            return value
        self._seen.update({peer: (route, now) for peer, route in peers.items()})
        self._seen = {peer: seen for peer, seen in self._seen.items() if now - seen[1] < PEER_GRACE}
        missing = {peer: route for peer, (route, _) in self._seen.items() if peer not in peers}
        return (interface, {**peers, **missing}) if missing else value

    def snapshot(self, *args, **kwargs):
        if self._overlay.alive() is not True:
            # The same answer the overlay gives for a process that ended.
            return self._overlay.snapshot(*args, **kwargs)
        now = self._clock()
        if self._last is not None and now - self._at < self._seconds:
            return self._last
        if self._last is None:
            value, started = self._overlay.snapshot(*args, **kwargs), now
        else:
            if self._check is None:
                self._begin(now, args, kwargs)
            check = self._check
            if check['thread'].is_alive():
                if now - self._at >= self._grace:
                    raise subprocess.TimeoutExpired('overlay check', self._grace)
                return self._last
            self._check, started = None, check['started']
            if 'error' in check:
                error = check['error']
                if (not (isinstance(error, (subprocess.TimeoutExpired, OSError)) or getattr(error, 'delayed', False) is True)
                        or now - self._at >= self._grace):
                    raise error
                return self._last
            value = check['value']
        self._last, self._at = self._keep_peers(value, started), started
        return self._last


def usable_name(name):
    """The lobby protocol carries plain ASCII names only."""
    return isinstance(name, str) and 0 < len(name) <= 24 and all(32 <= ord(c) <= 126 for c in name)


class Cancelled(Exception):
    """The player cancelled the attempt in the panel."""


LOG_NAME = 'weplay-online.jsonl'
LOG_LIMIT = 512 * 1024
LOG_FIELDS = ('state', 'reason', 'detail', 't', 'slot', 'code', 'players', 'humans')
LOG_TEXT = re.compile(r'[A-Za-z0-9_.:-]{1,64}')


class OnlineLog:
    """States and codes of WePlay Online attempts on disk (the copy's LocalData/weplay-online.jsonl).

    The launcher's own events reach only its window; this file lets a failed join or a room that ended be read
    afterwards. It holds states, codes, slots and counts only: no names, titles, tokens or addresses. At
    LOG_LIMIT the file moves to weplay-online.1.jsonl and a new one starts. Writing never fails an attempt."""
    def __init__(self, root, clock=None):
        self.path = Path(root) / 'LocalData' / LOG_NAME
        self.lock = threading.Lock()
        self.clock = clock or (lambda: datetime.datetime.now(datetime.timezone.utc))

    def write(self, kind, **fields):
        row = {'time': self.clock().isoformat(timespec='milliseconds'), 'kind': kind}
        for key in LOG_FIELDS:
            value = fields.get(key)
            if type(value) is int or (isinstance(value, str) and LOG_TEXT.fullmatch(value)):
                row[key] = value
        line = json.dumps(row, separators=(',', ':')) + '\n'
        with self.lock:
            try:
                if not self.path.parent.is_dir():
                    return
                if self.path.is_file() and self.path.stat().st_size > LOG_LIMIT:
                    self.path.replace(self.path.with_name('weplay-online.1.jsonl'))
                with self.path.open('a', encoding='utf-8') as stream:
                    stream.write(line)
            except OSError:
                pass


# Room broker diagnostics (rc4.18-dev.20): why the broker dropped a connection, and how many frames went each way.
BROKER_REASONS = (
    ('Outgoing channel budget', 'broker_out_budget'), ('Room fanout would exceed a bound', 'broker_fanout_budget'),
    ('Incoming channel budget', 'broker_in_budget'), ('Outgoing channel bound', 'broker_out_bound'),
    ('Invalid room frame', 'broker_bad_frame'), ('Invalid room authenticator', 'broker_bad_tag'),
    ('No complete room owns this event', 'broker_event_refused'), ('Room launch binding mismatch', 'broker_bind_mismatch'),
    ('Outgoing room budget', 'broker_out_budget'), ('Outgoing room bound', 'broker_out_bound'),
    ('Invalid channel frame', 'broker_bad_frame'), ('Invalid channel authenticator', 'broker_bad_tag'),
    ('No connected peer owns this event', 'broker_event_refused'), ('Launch or session binding mismatch', 'broker_bind_mismatch'),
    ('Native projection collision', 'broker_projection_collision'))
BROKER_SAMPLE_SECONDS = 5.0


def broker_reason(error):
    """A short code for the error the broker is handling while it rejects a connection (no text, no address)."""
    if error is None:
        return 'broker_auth_timeout'
    if isinstance(error, OSError):
        number = getattr(error, 'winerror', None) or getattr(error, 'errno', None)
        return 'broker_os_%d' % number if type(number) is int and 0 < number < 100000 else 'broker_os_error'
    text = str(error)
    for start, code in BROKER_REASONS:
        if text.startswith(start):
            return code
    return 'broker_' + type(error).__name__.lower()[:40]


class BrokerWatch:
    """Watches the room broker of a hosted room from outside; the broker itself is not changed (its file is part of
    the game copy's identity).

    Two lab-to-field gaps (2026-12-20) are invisible without it: between two PCs in one home network both games
    loaded the map and then waited for each other; over a phone hotspot the broker dropped the host's own game 11 s
    after the guest started (room_channel_lost). The broker records neither why it dropped a connection nor how much
    went each way. `_reject` and `_drop` are wrapped on this one broker object: while the broker is handling an error
    in pump(), its exception names the reason. Records are taken from the broker's thread and written from the room
    loop: codes, slots and frame counts only."""
    def __init__(self, broker, log, clock=time.monotonic, seconds=BROKER_SAMPLE_SECONDS):
        self.broker, self.log, self.clock, self.seconds = broker, log, clock, seconds
        self.records = collections.deque(maxlen=64)
        self.last, self.sampled = None, None
        self.rejecting = None
        reject, drop = broker._reject, broker._drop

        def watched_reject(connection):
            try:
                self.records.append(('reject', broker_reason(sys.exc_info()[1]), connection.slot,
                                     connection.authenticated))
            except Exception:
                pass
            self.rejecting = connection
            try:
                return reject(connection)
            finally:
                self.rejecting = None

        def watched_drop(connection):
            try:
                if (connection is not self.rejecting and connection.authenticated
                        and connection.sock in getattr(broker, 'connections', {})):
                    self.records.append(('drop', 'broker_eof' if connection.eof else 'broker_closed',
                                         connection.slot, True))
            except Exception:
                pass
            return drop(connection)
        broker._reject, broker._drop = watched_reject, watched_drop

    def stats(self):
        rows = []
        try:
            for slot, connection in sorted(dict(self.broker.members).items()):
                backlog = len(connection.output) // 1024
                rows.append((slot, 'i%d-o%d-q%d' % (connection.sequence_in, connection.sequence_out, backlog)))
        except Exception:
            return None
        return tuple(rows)

    def flush(self, final=False):
        while self.records:
            kind, code, slot, authenticated = self.records.popleft()
            self.log.write('broker', t=kind, code=code, slot=slot, players=int(bool(authenticated)))
        now = self.clock()
        if not final and self.sampled is not None and now - self.sampled < self.seconds:
            return
        self.sampled = now
        rows = self.stats()
        if rows is None or (rows == self.last and not final):
            return
        self.last = rows
        for slot, code in rows:
            self.log.write('broker', t='stat', slot=slot, code=code)
        if final:
            relayed = getattr(self.broker, 'relayed', None)
            self.log.write('broker', t='end', code='retired' if getattr(self.broker, 'retired', False) else 'live',
                           players=relayed if type(relayed) is int else None)


class LateJoin:
    """Two threads: the reader takes every request of the game within a third of a second, whatever an attempt is
    doing; the worker runs one attempt (join or create, the room, its end). So a Cancel is read while the worker
    sits in a connection step, and no request file stays behind to refuse the next click."""
    def __init__(self, backend, root, game, bridge, *, name, steps=None, settings=None, remember_restart=None,
                 clock=time.monotonic, warm=True):
        self.backend, self.root, self.game, self.bridge, self.name = backend, root, game, bridge, name
        self.steps = steps or Steps(backend, root)
        self.clock = clock
        # (consent given, lobby title): read again at every click, so the launcher's Settings take effect at once.
        self.settings = settings or (lambda: online_session.settings(backend.state))
        self.remember_restart = remember_restart or (lambda: online_session.request_restart(backend.state))
        self.log = OnlineLog(root)
        self.session = online_session.Session(self._changed)
        # The steps report their progress and ask whether the player cancelled, also inside their waits.
        self.steps.report = self._step
        self.steps.check = self._check
        self.steps.log = self.log.write
        self.steps.listed = self._listed
        self.stop = threading.Event()
        self.thread = None
        self.worker = None
        # The panel's Cancel for the attempt in progress, and the requests a live room acts on (restart, left, lock).
        self.cancel = threading.Event()
        self.events = queue.Queue()
        # bound: the game holds a room right now. hosting: it holds it as the host (lock button).
        self.bound = False
        self.hosting = False
        # A game that was a host may stay bound after its room (no unbind): its restart request comes through the lock file.
        self.hosted = False
        self.restart_asked = False
        self.restart_deadline = 0
        # Ends with close() (the backend closes this object when the game ends); it never polls the game process.
        self.warmer = DiskWarmer(root, busy=lambda: self.joining, alive=lambda: not self.stop.is_set()) if warm else None

    @property
    def joining(self):
        worker = self.worker
        return worker is not None and worker.is_alive()

    @property
    def restart(self):
        """The player asked for a restart and the launcher agreed: the launcher starts the game again when it exits.

        This is the session state itself, not a flag beside it: nothing can leave it set after the state moved on."""
        return self.session.state == RESTARTING

    def _changed(self, state, reason, detail):
        """Every change goes to the panel (snapshot, at once) and to the launcher history. No window, no warning."""
        try:
            self.bridge.set_status(state, reason)
        finally:
            self.backend.emit('online_session', state=state, reason=reason, detail=detail)
            # After the panel and the launcher: the log never delays what the player sees.
            self.log.write('session', state=state, reason=reason, detail=detail)

    def start(self):
        try:
            # A handoff an earlier run left behind must never bind this new game to a room that is gone.
            self.steps.withdraw()
        except Exception:
            pass
        self.thread = threading.Thread(target=self._run, name='WePlay-late-join', daemon=True)
        self.thread.start()
        if self.warmer is not None:
            self.warmer.start()
        return self

    def close(self):
        self.stop.set()
        if self.warmer is not None:
            self.warmer.close()
        for thread in (self.worker, self.thread):
            if thread is not None and thread is not threading.current_thread():
                thread.join(timeout=15)
        close = getattr(self.steps, 'close', None)
        if callable(close):
            try:
                close()  # what outlives a room: the Gold login service of this game process
            except Exception:
                pass

    def _alive(self):
        return not self.stop.is_set() and self.game.poll() is None

    # Reader thread ---------------------------------------------------------------
    def _run(self):
        while self._alive():
            try:
                self._serve()
            except Exception as error:  # nothing may end this thread: the player may click again
                if not self.joining:
                    self._failed(error)
            self.stop.wait(.3)

    def _poll(self):
        """One request of the game, consumed: ('restart'|'cancel'|'left', None), ('lock', (map, players)), ('request', id)."""
        identifier = self.bridge.take_request()
        if identifier == RESTART_ID:
            return 'restart', None
        if identifier == CANCEL_ID:
            return 'cancel', None
        if identifier == LEFT_ID:
            return 'left', None
        if identifier is not None:
            return 'request', identifier
        if self.hosted:
            lock = self.bridge.take_lock()
            if lock:
                if lock[0] == RESTART_LOCK:
                    return 'restart', None
                if lock[0].startswith(MAP_ANNOUNCE):
                    return 'map', (lock[0][len(MAP_ANNOUNCE):], lock[1])
                if lock[0].startswith(PLACES_ANNOUNCE):
                    places = lock[0][len(PLACES_ANNOUNCE):].partition(':')[0]
                    return ('places', int(places)) if re.fullmatch('[0-%d]' % MAX_HUMANS, places) else None
                if lock[0].startswith(OPEN_ANNOUNCE):
                    return 'open', None
                if lock[0].startswith(INFO_ANNOUNCE):
                    info = re.fullmatch('(s?n?):([0-%d])' % (MAX_HUMANS - 1), ':'.join(lock[0][len(INFO_ANNOUNCE):].split(':')[:2]))
                    return ('info', (info[1], int(info[2]))) if info else None
                if lock[0].startswith(RULES_ANNOUNCE):
                    rules = re.fullmatch('((?:[0-9a-f]{2}){1,96}):(.+)', lock[0][len(RULES_ANNOUNCE):])
                    return ('rules', rules.groups()) if rules else None
                return 'lock', lock
        return None

    def _serve(self):
        if self.session.state == RESTARTING and self.clock() >= self.restart_deadline and not self.joining:
            # The game did not exit: no restart follows a later, unrelated exit.
            self.session.set(IDLE)
        event = self._poll()
        if event is None:
            return
        kind, value = event
        if self.joining:
            if self.bound:
                # A live room acts on these itself; a create or join while it runs is consumed, the status answers.
                if kind in ('restart', 'left', 'lock', 'map', 'places', 'open', 'info', 'rules'):
                    self.events.put(event)
            elif kind == 'cancel' and not self.cancel.is_set():
                # Read at once, also while the worker sits in a connection step; the step ends at its next check.
                self.cancel.set()
                if self.session.busy:
                    self.session.set(CANCELLING)
            return
        if kind == 'restart':
            self._restart()
        elif kind == 'request' and self.session.state != RESTARTING:
            # Also after an earlier room of this game: a create or join runs like the first one.
            self.cancel.clear()
            while not self.events.empty():
                self.events.get_nowait()
            self.worker = threading.Thread(target=self._attempt, args=(value,), name='WePlay-late-join-room', daemon=True)
            self.worker.start()
        # 'left' and 'cancel' with nothing in progress, and a lock without a room, are consumed and need no answer.

    def _restart(self):
        """Agree to the restart the player asked for. If the request for the next start cannot be remembered,
        there is no restart and the next click works."""
        self.restart_asked = False
        try:
            self.remember_restart()
        except Exception as error:
            self.session.fail(error)
            return
        self.restart_deadline = self.clock() + RESTART_SECONDS
        self.session.set(RESTARTING)

    # Worker thread ---------------------------------------------------------------
    def _failed(self, error):
        """An attempt ended with a failure: the reason goes to the panel, the next click works."""
        if self.bound:
            # The room was live and ended with an error: it is freed like any ended room; the code goes to the history.
            code = online_session.error_code(error)
            self._freed(code, online_session.end_reason(code))
            return None
        return self.session.fail(error)

    def _note(self, code):
        """Something for the launcher history and the log while a room runs; never a window."""
        self.backend.emit('online_note', code=code)
        self.log.write('note', code=code)

    def _freed(self, detail='', reason=''):
        """The room of this game is closed: the launcher is idle again and answers the next request like the first.

        Whether the game process can take another room is the game's side: after `unbind-room` it is a plain game
        and its panel asks for a lobby; a process that stays bound shows the restart offer and asks for the restart.
        reason: the room ended without the player's doing; the panel says so, and the next click works all the same.
        """
        self.bound = self.hosting = False
        self._members([])
        self._closed(False)
        self._listed('')
        if self.restart_asked:
            self._restart()
        elif reason:
            self.session.set(online_session.FAILED, reason, detail)
        else:
            self.session.set(IDLE, detail=detail)

    def _closed(self, closed):
        """The host's room is closed by its START (ingame_directory.Bridge.set_closed); never fails the room."""
        setter = getattr(self.bridge, 'set_closed', None)
        if callable(setter):
            try:
                setter(closed)
            except (OSError, ValueError):
                pass

    def _listed(self, listed):
        """The host's lobby in the public list (ingame_directory.Bridge.set_listed); never fails the room."""
        setter = getattr(self.bridge, 'set_listed', None)
        if callable(setter):
            try:
                setter(listed)
            except (OSError, ValueError):
                pass

    def _rules(self, name):
        """The Map Forge variant a guest's game loads with the room's map (ingame_directory.Bridge.set_rules)."""
        setter = getattr(self.bridge, 'set_rules', None)
        if callable(setter):
            setter(name)

    def _members(self, names):
        """The names in the host's lobby for its game (ingame_directory.Bridge.set_members); never fails the room."""
        setter = getattr(self.bridge, 'set_members', None)
        if callable(setter):
            try:
                setter(names)
            except (OSError, ValueError):
                pass

    def _check(self):
        """Called from every wait of an attempt: the game ended, or the player cancelled in the panel."""
        if not self._alive():
            raise LobbyError('crossplay_lobby_closed')
        if self.cancel.is_set():
            raise Cancelled()

    def _step(self, state):
        """Progress of the attempt. A cancel ends it here instead of showing one more step."""
        self._check()
        self.session.set(state)

    def _attempt(self, game_id):
        create = create_index(game_id) is not None
        try:
            self._step(CONSENT)
            kind = 'public' if create else self.bridge.kind_of(game_id)
            # The player can only have picked a lobby the list showed as open; one that left the list meanwhile
            # fails at once instead of after a connection attempt.
            if not create and not self.bridge.joinable(game_id):
                raise ValueError('lobby_gone')
            consent, title = self.settings()
            # The Internet connection needs the permission the player gave in the launcher before the game started.
            if kind != 'lan' and not consent:
                raise ValueError('consent_missing')
            if not usable_name(self.name):
                raise ValueError('name_invalid')
            ended, code = self._join(game_id, kind, title)
            # The room ended (the player left, the room connection closed, or a restart was asked for).
            # A closed channel of the own game is the player's leave whose request is still on its way, or a room end
            # that game already explained: neither is a failure here.
            own = ended != 'room_service_failed'
            self._freed(ended, '' if own else online_session.end_reason(code or ended))
        except Cancelled:
            self.bound = self.hosting = False
            self.session.set(IDLE)
        except Exception as error:
            try:
                code = self._failed(error)
                if code == 'directory_join_unavailable' and not create:
                    # Listed, but its host does not answer: not joinable for a while, so the next click is not the same wait.
                    self.bridge.block(game_id)
                elif code == 'crossplay_lobby_version' and not create:
                    self.bridge.block(game_id, version=True)
            except Exception as second:  # the report itself failed: still end in a state the next click works from
                self.bound = self.hosting = False
                self.session.fail(second)
        finally:
            self.bridge.pending = None
            self.cancel.clear()

    def _join(self, game_id, kind, title):
        steps = self.steps
        resources = []
        handle, bound, service = None, False, None
        try:
            index = create_index(game_id)
            if index is not None:
                owner, service, overlay = steps.open_host(self.name, MAX_HUMANS, resources, self._alive,
                                                          map_path=HOST_CHOICE_MAP, title=title)
            else:
                opener = steps.open_lan if kind == 'lan' else steps.open
                owner, service, overlay = opener(game_id, self.name, resources, self._alive)
                # The seat is taken; the room starts when the host closes it in the game.
                self._step(WAITING)
            binding, runtime = service.next_start(self._check)
            runtime.attach(self.game)
            self._rules(getattr(service, 'rules_name', ''))
            self._step(BINDING)
            handle = steps.hand_over(binding)
            self._confirm(steps, handle, runtime, binding)
            bound = True
            self.bound, self.hosting = True, index is not None
            self.hosted = self.hosted or self.hosting
            service.launched(True)
            # Only now the lobby is reported to the directory: a lobby in the list can be joined. A new lobby has
            # no map yet: it is listed once the host sits in its game lobby with the map it chose (event 'map').
            if getattr(service, 'listable', True):
                steps.publish(service)
            self.backend.emit('late_join_bound', slot=binding.slot)
            self.session.set(IN_LOBBY)
            broker = getattr(runtime, 'broker', None)
            watch = None
            if broker is not None:
                try:
                    watch = BrokerWatch(broker, self.log)
                except Exception:  # diagnostics never stop a room
                    watch = None
            self.watch = watch
            try:
                ended = self._room(steps, service, runtime, binding)
            finally:
                self.watch = None
                if watch is not None:
                    try:
                        watch.flush(final=True)
                    except Exception:
                        pass
            self.log.write('room_end', reason=ended[0], code=ended[1])
            return ended
        finally:
            self._rules('')
            if bound:
                # Closing the room takes a moment (lobby service, overlay): the panel must not show a live room meanwhile.
                self.session.set(CLOSING)
            elif handle is not None:
                # The game never took the room: the other side learns it and the next attempt finds no leftover.
                try:
                    service.launched(False, 'crossplay_launch_failed')
                except Exception:
                    pass
            if handle is not None:
                try:
                    steps.withdraw(handle)
                except Exception:
                    pass
            for close in reversed(resources):
                try:
                    close()
                except Exception:  # cleanup must not hide the first failure
                    pass

    def _confirm(self, steps, handle, runtime, binding):
        """Wait until the game really holds the room, or fail with game_not_bound.

        The handoff file disappearing proves nothing: the adapter deletes it when it reads it, valid or not, and its
        bind can still fail afterwards (a refused Gold login port, a hook that cannot be installed). What proves the
        bind is the game's own room channel: authenticated at the room broker of this launcher (host), or its stream
        open at the seat gateway (guest), and still there a moment later."""
        deadline = self.clock() + BIND_SECONDS
        gone = seen = None
        while True:
            self._check()
            now = self.clock()
            if steps.confirmed(runtime, binding):
                seen = now if seen is None else seen
                if now - seen >= CONFIRM_SECONDS:
                    return
            else:
                seen = None
                if steps.taken(handle):
                    # Read by the game, and no room channel followed: the bind failed inside the game.
                    gone = now if gone is None else gone
                    if now - gone >= GONE_SECONDS:
                        raise ValueError('game_not_bound')
            if now >= deadline:
                raise ValueError('game_not_bound')
            self.stop.wait(.2)

    def _room(self, steps, service, runtime, binding):
        """The live room. It ends when the game left it (the left request, or its room channel stayed away), the
        lobby service ended, the room pump stopped, a restart was asked for, or the game exited."""
        lost, locked, unread = None, False, False
        while self._alive() and service.failure is None and getattr(runtime, 'closed', False) is not True:
            try:
                event = self.events.get_nowait()
            except queue.Empty:
                event = None
            if event and event[0] == 'restart':
                self.restart_asked = True
                return 'room_restart', None
            if event and event[0] == 'left':
                # The game unbound the room and is a plain game again: free the room now (the directory entry
                # goes, the lobby service and the overlay stop), not only when the game exits.
                return 'room_left', None
            if event and event[0] == 'rules':
                try:
                    unread = not service.set_rules(*event[1]) and unread
                except LobbyError as error:
                    unread = True  # a lobby with other rules than it says is never listed
                    self._note(online_session.error_code(error))
            if event and event[0] == 'map' and not unread:
                try:
                    if service.choose_map(*event[1]):
                        steps.publish(service)
                        self.backend.emit('lobby_listed', players=event[1][1])
                except LobbyError as error:
                    self._note(online_session.error_code(error))
            if event and event[0] == 'places':
                try:
                    service.offer(event[1])
                except LobbyError as error:  # the lobby list shows the old number of seats; the room goes on
                    self._note(online_session.error_code(error))
            if event and event[0] == 'info':
                service.describe(*event[1])
            if event and event[0] == 'open' and locked:
                # The host does not want to wait for a player who is not ready.
                try:
                    if service.unlock():
                        locked = False
                        self._closed(False)
                        steps.log('room_reopened')
                except LobbyError as error:
                    self._note(online_session.error_code(error))
            if event and event[0] == 'lock':
                try:
                    humans = service.lock(*event[1])
                    self._closed(True)
                    locked = True
                    self.backend.emit('room_locked', humans=humans)
                except LobbyError as error:
                    self._note(online_session.error_code(error))
            if self.hosting:
                # The host's game shows who joined its lobby (the native room binds each one as it joins).
                roster = getattr(service, 'roster', None)
                members = [m.get('name') for m in roster.get('members', ())] if isinstance(roster, dict) else []
                self._members(members)
                if locked and getattr(service, 'takes_players', False) is True:
                    # A guest left between START and the match: the room takes players again.
                    locked = False
                    self._closed(False)
                    steps.log('room_reopened')
            watch = getattr(self, 'watch', None)
            if watch is not None:
                try:
                    watch.flush()
                except Exception:
                    pass
            now = self.clock()
            if steps.confirmed(runtime, binding):
                lost = None
            else:
                lost = now if lost is None else lost
                if now - lost >= LOST_SECONDS:
                    return 'room_channel_lost', None
            self.stop.wait(.3)
        if service.failure is not None:
            return 'room_service_failed', online_session.error_code(service.failure)
        if getattr(runtime, 'closed', False) is True:
            return 'room_pump_closed', None
        return ('game_exited' if self.game.poll() is not None else 'launcher_stopped'), None


class Steps:
    """The network and lobby steps, kept apart so the thread logic can be tested without them."""
    def __init__(self, backend, root, lan=None):
        self.backend, self.root = backend, root
        self.lan = lan  # crossplay_lan.Listener: the LAN rows of the shared lobby list
        self.report = lambda state: None  # the session state of the attempt (LateJoin sets it)
        self.log = lambda kind, **fields: None  # OnlineLog.write of the attempt (LateJoin sets it)
        self.listed = lambda state: None  # the hosted lobby in the public list (LateJoin sets it)
        self.check = lambda: None  # raises when the player cancelled or the game ended (LateJoin sets it)
        self._gold = None

    @property
    def gold(self):
        """One Gold login service per game process, on the same two ports for every room (Gold re-bind)."""
        if self._gold is None:
            import crossplay_lobby
            self._gold = crossplay_lobby.GoldProcessService()
        return self._gold

    def close(self):
        """The game process ended."""
        if self._gold is not None:
            self._gold.close()

    def note(self, code):
        """Something for the launcher history while a lobby runs; never a window or a warning line."""
        self.backend.emit('online_note', code=code)
        self.log('note', code=code)

    def lobby_event(self, event):
        """A lobby service event for the launcher window; all but the frequent roster updates also go to the log."""
        self.backend.emit('lobby', **event)
        if event.get('t') != 'roster':
            self.log('lobby', t=event.get('t'), slot=event.get('slot'), code=event.get('code'))

    @property
    def lan_supported(self):
        """A new LAN lobby needs a private LAN interface and a running announcement listener."""
        if self.lan is None:
            return False
        import crossplay_lan
        try:
            crossplay_lan.default_interface()
        except (crossplay_lan.LanError, OSError, ValueError):
            return False
        return True

    def _edition_catalog(self):
        import crossplay_content
        import crossplay_session
        import platform_standalone
        import compatibility
        backend, root = self.backend, self.root
        manifest = backend.package_manifest()
        if manifest.get('crossplay_mixed', False) is not True:
            raise ValueError('crossplay_unavailable')
        _, executable, _ = platform_standalone.load(root)
        edition = crossplay_session.EXECUTABLE_EDITIONS.get(compatibility.digest(executable))
        if edition not in (1, 2, 3):
            raise ValueError('crossplay_edition_mismatch')
        catalog = crossplay_content.package_catalog(backend.package, manifest)
        return manifest, edition, catalog, catalog.verify(root, edition)

    def open_lan(self, game_id, name, resources, alive):
        """Join a LAN lobby of the shared list: invitation from the host launcher over the LAN, then the normal lobby."""
        import crossplay_lan
        import crossplay_lobby
        from lobby_directory import LanInterface
        from crossplay_lobby_service import LobbyService
        if self.lan is None:
            raise ValueError('lan_lobby_unavailable')
        host = self.lan.host_of(game_id)
        if host is None:
            raise ValueError('crossplay_lobby_gone')
        backend = self.backend
        self.report(VERIFYING)
        _, edition, catalog, digest = self._edition_catalog()
        self.report(CONNECTING)
        import ipaddress
        interfaces = crossplay_lan._enumerate()
        local = next((row for row in interfaces if ipaddress.IPv4Address(host) in row.network and row.address != host), None)
        if local is None:
            raise ValueError('crossplay_lan_not_reachable')
        text = crossplay_lobby.fetch_invitation(host, digest, interface_address=local.address)
        room, control, lobby_content = crossplay_lobby.parse_invitation(text)
        if lobby_content != digest or room.coordinator != host:
            raise ValueError('crossplay_content_changed')
        overlay = crossplay_lan.LanOverlay(crossplay_lan.interface_for(room, interfaces), host=False, room=room)
        resources.append(overlay.close)
        owner = crossplay_lobby.LobbyGuest(self.root, catalog, edition=edition, name=name, overlay=overlay,
                                           control_token=control, content=digest, late=True, gold_service=self.gold)
        resources.append(owner.close)
        service = LobbyService(owner, host=False, emit=self.lobby_event,
                               start_failures=True)
        resources.append(service.close)
        service.start()
        return owner, service, overlay

    def open_host_lan(self, name, humans, resources, alive, map_path=HOST_CHOICE_MAP, title=None):
        """A new LAN lobby with open seats for this running game; announced on the LAN, not in the directory."""
        import crossplay_lan
        import crossplay_lobby
        from crossplay_directory import LobbyListing
        from crossplay_lobby_service import LobbyService
        backend = self.backend
        self.report(VERIFYING)
        _, edition, catalog, digest = self._edition_catalog()
        self.report(CONNECTING)
        overlay = crossplay_lan.LanOverlay(crossplay_lan.default_interface(), host=True)
        resources.append(overlay.close)
        owner = crossplay_lobby.LobbyHost(self.root, catalog, edition=edition, name=name,
                                          map_path=map_path, overlay=overlay, capacity=humans, seats=humans, late=True, gold_service=self.gold)
        resources.append(owner.close)
        listing = LobbyListing(title, published=False, host=name)
        listing.update(owner.roster.public())
        version = backend.read(backend.app / 'desktop-release.json', {}).get('version') or 'rc0'
        announcer = crossplay_lan.Announcer(overlay, listing, digest.hex(), version)
        resources.append(announcer.close)
        announcer.start()
        service = LobbyService(owner, host=True, emit=self.lobby_event, listing=listing)
        resources.append(service.close)
        service.start()
        return owner, service, overlay

    def open(self, game_id, name, resources, alive):
        import crossplay_content
        import crossplay_lobby
        import crossplay_session
        import platform_standalone
        from crossplay_directory import join_lobby
        from crossplay_lobby_service import LobbyService
        from easytier_elevation import open_overlay
        from game_directory import configured
        from internet_room import check_overlap
        import compatibility
        backend, root = self.backend, self.root
        self.report(VERIFYING)
        manifest = backend.package_manifest()
        if manifest.get('crossplay_mixed', False) is not True:
            raise ValueError('crossplay_unavailable')
        _, executable, _ = platform_standalone.load(root)
        edition = crossplay_session.EXECUTABLE_EDITIONS.get(compatibility.digest(executable))
        if edition not in (1, 2, 3):
            raise ValueError('crossplay_edition_mismatch')
        catalog = crossplay_content.package_catalog(backend.package, manifest)
        digest = catalog.verify(root, edition)
        url = configured(backend.state)
        if url is None:
            raise ValueError('directory_not_connected')
        self.report(ASKING)
        # The directory's own list is read first (a lobby that is gone fails here, before any connection), and the
        # host's grant is awaited for GRANT_SECONDS only.
        invitation = join_lobby(url, game_id, digest.hex(), root=backend.package, grant_seconds=GRANT_SECONDS,
                                cancel=self.cancellable('directory_join'), progress=backend.progress)
        self.report(CONNECTING)
        room, control, lobby_content = crossplay_lobby.parse_invitation(invitation)
        if lobby_content != digest:
            raise ValueError('crossplay_content_changed')
        from lan_interfaces import enumerate_interfaces
        check_overlap(room, enumerate_interfaces(allow_empty=True, include_all=True))
        overlay = open_overlay(root, room, host=False, crossplay=True, manifest=manifest,
                               cancel_check=self.cancellable('internet_connect'), progress=backend.progress)
        resources.append(overlay.close)
        overlay.start()
        overlay = SteadyOverlay(overlay)
        owner = crossplay_lobby.LobbyGuest(root, catalog, edition=edition, name=name, overlay=overlay,
                                           control_token=control, content=digest, late=True, gold_service=self.gold)
        resources.append(owner.close)
        service = LobbyService(owner, host=False, emit=self.lobby_event,
                               start_failures=True)
        resources.append(service.close)
        service.start()
        return owner, service, overlay

    def hand_over(self, binding):
        """Write the room handoff for the running game; returns its path (the game deletes it when it takes the room)."""
        import platform_standalone
        _, executable, _ = platform_standalone.load(self.root)
        # One join runs at a time, so a file that is already there was left by an earlier room and is stale;
        # write_handoff never replaces a file and would refuse this room.
        self.withdraw()
        return binding.write_handoff(self.root, executable)

    def taken(self, handle):
        """The game read and deleted the handoff. That alone is no proof of a bind (see confirmed)."""
        return not handle.exists()

    def confirmed(self, runtime, binding):
        """The game's own room channel is connected to this room (crossplay_runtime.SessionPump.game_connected)."""
        connected = getattr(runtime, 'game_connected', None)
        return callable(connected) and connected(binding.slot) is True

    def cancellable(self, phase):
        """The cancel hook of a blocking step: the panel's Cancel first, then the launcher's own cancel file."""
        def hook():
            self.check()
            self.backend.progress(phase)
        return hook

    def withdraw(self, handle=None):
        """Remove a handoff no game took (crossplay_session.discard_handoff): the game never binds a dead room."""
        import crossplay_session
        if handle is not None:
            handle.unlink(missing_ok=True)
        return crossplay_session.discard_handoff(self.root)

    def publish(self, service):
        """The host's game took the room: from now on the lobby is reported to the directory (or the LAN)."""
        listing = getattr(service, 'listing', None)
        if listing is not None:
            listing.publish()

    def open_host(self, name, humans, resources, alive, map_path=HOST_CHOICE_MAP, title=None):
        """A new public lobby with open seats for this running game (it binds as the host)."""
        import crossplay_content
        import crossplay_lobby
        import crossplay_session
        import platform_standalone
        import compatibility
        from crossplay_directory import LobbyListing, LobbyReporter
        from crossplay_lobby_service import LobbyService
        from easytier_elevation import open_overlay
        from internet_room import create
        from lan_interfaces import enumerate_interfaces
        backend, root = self.backend, self.root
        self.report(VERIFYING)
        manifest = backend.package_manifest()
        if manifest.get('crossplay_mixed', False) is not True or not manifest.get('game_directory', False):
            raise ValueError('crossplay_unavailable')
        _, executable, _ = platform_standalone.load(root)
        edition = crossplay_session.EXECUTABLE_EDITIONS.get(compatibility.digest(executable))
        if edition not in (1, 2, 3):
            raise ValueError('crossplay_edition_mismatch')
        catalog = crossplay_content.package_catalog(backend.package, manifest)
        digest = catalog.verify(root, edition)
        self.report(CONNECTING)
        room = create(enumerate_interfaces(allow_empty=True, include_all=True), mode='assisted', direct_endpoint=None)
        overlay = open_overlay(root, room, host=True, crossplay=True, manifest=manifest,
                               cancel_check=self.cancellable('internet_connect'), progress=backend.progress)
        resources.append(overlay.close)
        overlay.start()
        overlay = SteadyOverlay(overlay)
        owner = crossplay_lobby.LobbyHost(root, catalog, edition=edition, name=name,
                                          map_path=map_path, overlay=overlay, capacity=humans, seats=humans, late=True, gold_service=self.gold)
        resources.append(owner.close)
        # Not reported until the host's game took the room (publish); the player's name is not in the title.
        listing = LobbyListing(title, published=False, host=name)
        listing.update(owner.roster.public())
        reporter = LobbyReporter(backend.state, listing, digest.hex(), owner.invitation(),
                                 backend.read(backend.app / 'desktop-release.json', {}).get('version'),
                                 helper_root=backend.package,
                                 warn=self.note)
        reporter.outcome = lambda ok, games: self.listed('q' if not ok else 'p' if games else '')
        listing.changed = reporter.nudge
        reporter.poll()
        resources.append(reporter.close)
        reporter.start()
        service = LobbyService(owner, host=True, emit=self.lobby_event, listing=listing)
        resources.append(service.close)
        service.start()
        return owner, service, overlay
