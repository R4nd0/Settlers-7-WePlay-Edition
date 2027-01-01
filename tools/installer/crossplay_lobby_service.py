"""Run a crossplay lobby for one launcher request.

One service thread owns the LobbyHost or LobbyGuest: it pumps the waiting
room, the gateway and the control channel, reads the launcher's commands and
starts rooms. The request thread only launches games and waits for them, so
the lobby keeps relaying seat traffic while a game runs.
"""
import queue
import re
import threading
import time

from crossplay_lobby import LobbyError

COMMAND = re.compile(r'start|kick:[2-8]')
TERMINAL = ('kicked', 'closed', 'refused', 'lost')


# How often the launcher's commands (a file) are looked for; the loop itself runs far more often for the game traffic.
COMMAND_SECONDS = .05


class Call:
    """One call for the service thread. A caller that gave up before it began takes it back: a call reported as
    failed never runs later."""
    def __init__(self, run):
        self.run, self.done = run, threading.Event()
        self.lock, self.state = threading.Lock(), 'waiting'

    def begin(self):
        with self.lock:
            if self.state != 'waiting':
                return False
            self.state = 'running'
            return True

    def give_up(self):
        with self.lock:
            if self.state != 'waiting':
                return False
            self.state = 'given up'
            return True


class LobbyService:
    def __init__(self, owner, *, host, emit, commands=None, listing=None, interval=.003, clock=time.monotonic,
                 start_failures=False):
        self.owner, self.host, self.emit = owner, host, emit
        # In-game join: a start this seat could not prepare ends next_start with its reason. The launcher-driven
        # waiting room keeps its old behaviour (it shows start_failed and waits for the next start).
        self.start_failures = start_failures is True
        self.commands, self.listing = commands, listing
        self.interval, self.clock = interval, clock
        self.asked = clock() - COMMAND_SECONDS
        self.starts = queue.Queue()
        self.calls = queue.Queue()
        self.stop = threading.Event()
        self.thread = None
        self.failure = None
        self.in_room = False
        self.roster = None

    # Service thread -------------------------------------------------------------
    def _roster(self, roster):
        # The latest roster for other threads (the host's game shows who joined): replaced whole, never changed.
        self.roster = dict(roster)
        self.emit(dict(roster, t='roster'))
        if self.listing is not None:
            self.listing.update(roster)

    def _host_step(self):
        for event in self.owner.pump():
            if event['t'] == 'roster':
                self._roster(event)
            else:
                self.emit({k: event.get(k) for k in ('t', 'slot', 'name', 'code')})
        now = self.clock()
        if self.commands is None or now - self.asked < COMMAND_SECONDS:
            return
        self.asked = now
        command = self.commands()
        if command is None or not COMMAND.fullmatch(command):
            return
        if command == 'start':
            if self.in_room:
                return
            try:
                binding = self.owner.start()
            except (LobbyError, ValueError, OSError) as error:
                self.emit({'t': 'start_failed', 'code': getattr(error, 'code', None) or str(error)[:64]})
                return
            self.in_room = True
            self.starts.put((binding, self.owner.room.runtime))
        else:
            try:
                self.owner.kick(int(command[5:]))
            except LobbyError as error:
                self.emit({'t': 'kick_failed', 'code': str(error)})

    def _guest_step(self):
        for event in self.owner.pump():
            kind = event['t']
            if kind == 'roster':
                self.emit(dict(event))
            elif kind == 'start':
                if self.in_room:
                    continue
                try:
                    binding = self.owner.prepare(event['values'])
                except (LobbyError, ValueError, OSError) as error:
                    self.owner.report(False, 'crossplay_launch_failed')
                    self.emit({'t': 'start_failed', 'code': str(error)[:64]})
                    if self.start_failures:
                        code = getattr(error, 'code', None) or str(error)[:64] or 'crossplay_launch_failed'
                        self.starts.put(LobbyError(code))
                    continue
                self.in_room = True
                self.starts.put((binding, self.owner.seat.runtime))
            elif kind == 'abort':
                self.emit({'t': 'abort', 'code': event.get('code')})
            elif kind in TERMINAL:
                self.emit({'t': kind, 'code': event.get('code')})
                # Why the host refused (full, name taken, other files) decides what the player reads.
                code = event.get('code') if kind == 'refused' else None
                raise LobbyError(code or 'crossplay_lobby_' + kind)

    def _loop(self):
        try:
            if self.host and self.listing is not None:
                self._roster(self.owner.roster.public())
            while not self.stop.is_set():
                while True:
                    try:
                        call = self.calls.get_nowait()
                    except queue.Empty:
                        break
                    if call.begin():
                        try:
                            call.run()
                        finally:
                            call.done.set()
                (self._host_step if self.host else self._guest_step)()
                # This thread also carries the guests' game traffic: every round it waits is delay in the match. (time.sleep
                # is exact; Event.wait would round it up to Windows' 15.6 ms clock.)
                time.sleep(self.interval)
        except BaseException as error:
            self.failure = error
            self.starts.put(None)

    def start(self):
        if self.host and getattr(self.owner, 'open_seats', False):
            # Open seats: the host's game starts with the lobby, guests start when they join.
            self.in_room = True
            self.starts.put((self.owner.open_binding, self.owner.room.runtime))
        self.thread = threading.Thread(target=self._loop, name='WePlay-crossplay-lobby', daemon=True)
        self.thread.start()
        return self

    # Request thread -------------------------------------------------------------
    def _run(self, call, seconds=15):
        """Run `call` on the service thread (the only thread that touches the owner)."""
        call = Call(call)
        self.calls.put(call)
        deadline = self.clock() + seconds
        while not call.done.wait(.05):
            if self.failure is not None:
                raise LobbyError('crossplay_lobby_failed')
            # A call that already runs is waited for: its result is the truth (a room it closes stays closed).
            if self.clock() >= deadline and (call.give_up() or self.clock() >= deadline + 60):
                raise LobbyError('crossplay_lobby_busy')

    def next_start(self, check):
        """Block until a room starts. `check` raises to leave (launcher cancel)."""
        while True:
            check()
            if self.failure is not None:
                raise self.failure if isinstance(self.failure, LobbyError) else LobbyError('crossplay_lobby_failed')
            try:
                item = self.starts.get(timeout=.1)
            except queue.Empty:
                continue
            if item is None:
                continue
            if isinstance(item, Exception):
                raise item
            return item

    def launched(self, ok, code=None):
        if not self.host:
            self._run(lambda: self.owner.report(ok, code))

    def lock(self, map_path=None, players=None):
        """Host: close the open seats now (room lock). Raises LobbyError if the held seats cannot be locked."""
        if not self.host:
            raise LobbyError('crossplay_lobby_invalid')
        result = []

        def call():
            try:
                result.append(self.owner.lock(map_path, players))
            except LobbyError as error:  # a refused lock must not stop the service thread
                result.append(error)
        self._run(call)
        if isinstance(result[0], LobbyError):
            raise result[0]
        return result[0]

    @property
    def rules_name(self):
        """Guest: the Map Forge variant its game has to load with the map of this room ('' for the standard rules)."""
        return getattr(self.owner, 'rules_name', '')

    def set_rules(self, name_hex, map_path):
        """Host: its game loaded this Map Forge variant (LobbyHost.set_rules); reported before the map."""
        if not self.host:
            raise LobbyError('crossplay_lobby_invalid')
        result = []

        def call():
            try:
                result.append(self.owner.set_rules(name_hex, map_path))
            except LobbyError as error:
                result.append(error)
        self._run(call)
        if isinstance(result[0], LobbyError):
            raise result[0]
        return result[0]

    def choose_map(self, map_path, players):
        """Host: its game reported the map it sits with in its lobby (LobbyHost.choose_map). True when taken now."""
        if not self.host:
            raise LobbyError('crossplay_lobby_invalid')
        result = []

        def call():
            try:
                result.append(self.owner.choose_map(map_path, players))
            except LobbyError as error:
                result.append(error)
        self._run(call)
        if isinstance(result[0], LobbyError):
            raise result[0]
        if result[0] is True and self.listing is not None:
            # The lobby is listed from now on: its title names the map the host chose.
            self.listing.set_map(map_path)
        return result[0]

    def offer(self, places):
        """Host: the seats for people its game's lobby has now (LobbyHost.offer)."""
        if self.host:
            self._run(lambda: self.owner.offer(places))

    def unlock(self):
        """Host: open the room again after START closed it, before the match began (LobbyHost.unlock)."""
        result = []
        if self.host:
            self._run(lambda: result.append(self.owner.unlock()))
        return bool(result and result[0])

    def describe(self, marks, computers):
        """Host: a loaded save, NEO-Logistics and computer players, for the lobby list."""
        if self.listing is not None:
            self.listing.describe(marks, computers)

    @property
    def listable(self):
        """Host: the lobby may be listed (a room without a map up front only after the host chose one)."""
        return getattr(self.owner, 'map_chosen', True) is True

    @property
    def takes_players(self):
        """Host: the room is open (not closed by START, or open again because a guest left before the match)."""
        return self.host and getattr(getattr(self.owner, 'roster', None), 'state', None) == 'open'

    def finished(self):
        """The local game ended: drop the room, keep the waiting room."""
        def end():
            self.owner.end_room()
            self.in_room = False
        self._run(end)

    def close(self):
        self.stop.set()
        if self.thread is not None:
            self.thread.join(timeout=10)
        self.owner.close()
