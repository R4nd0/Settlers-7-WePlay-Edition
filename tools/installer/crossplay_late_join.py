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
import threading
import time

import re

import online_session
from crossplay_lobby import HOST_CHOICE_MAP, LobbyError, MAX_HUMANS
from online_session import BINDING, CONNECTING, CONSENT, IDLE, IN_LOBBY, RESTARTING, VERIFYING, WAITING

# The game has this long to take the room after the handoff was written (its menu polls once per second).
BIND_SECONDS = 45
# A join waits this long for the host's grant; a live host answers within its 10 s refresh.
GRANT_SECONDS = 20
# After the launcher agreed to a restart the game has this long to exit by itself.
RESTART_SECONDS = 30
# The in-game list asks for a new lobby with this id instead of a lobby's id. The lobby has no map yet: the host picks
# any map in the game's own browser and closes the room (the lock request, ingame_directory.Bridge.take_lock).
CREATE_ID = '0' * 32
# Further reserved ids of the same request file: restart the game for a new lobby (the fallback for a process
# that stays bound), cancel the attempt in progress, and "left": the game unbound its room (console command
# unbind-room answered 1) and is a plain game again, so the room is freed and the next click works like the first.
RESTART_ID = '0' * 31 + '1'
CANCEL_ID = '0' * 31 + '2'
LEFT_ID = '0' * 31 + '3'
# The Gold host of a bound room asks for the restart through the room-lock file (ingame_directory.RESTART_LOCK).
RESTART_LOCK = 'weplay:restart'


def create_index(game_id):
    """0 for the create request id (a new lobby), None when the id names an existing lobby."""
    return 0 if game_id == CREATE_ID else None


def usable_name(name):
    """The lobby protocol carries plain ASCII names only."""
    return isinstance(name, str) and 0 < len(name) <= 24 and all(32 <= ord(c) <= 126 for c in name)


class Cancelled(Exception):
    """The player cancelled the attempt in the panel."""


class LateJoin:
    def __init__(self, backend, root, game, bridge, *, name, steps=None, settings=None, remember_restart=None,
                 clock=time.monotonic):
        self.backend, self.root, self.game, self.bridge, self.name = backend, root, game, bridge, name
        self.steps = steps or Steps(backend, root)
        self.clock = clock
        # (consent given, lobby title): read again at every click, so the launcher's Settings take effect at once.
        self.settings = settings or (lambda: online_session.settings(backend.state))
        self.remember_restart = remember_restart or (lambda: online_session.request_restart(backend.state))
        self.session = online_session.Session(self._changed)
        self.steps.report = self.session.set
        self.stop = threading.Event()
        self.thread = None
        self.joining = False
        # bound: the game holds a room right now. hosting: it holds it as the host (lock button).
        self.bound = False
        self.hosting = False
        # A game that was a host may stay bound after its room (no unbind): its restart request comes through the lock file.
        self.hosted = False
        # The player asked for a restart and the launcher agreed: the launcher starts the game again when it exits.
        self.restart = False
        self.restart_deadline = None
        self.last_poll = 0

    def _changed(self, state, reason, detail):
        """Every change goes to the panel (snapshot, at once) and to the launcher history. No window, no warning."""
        try:
            self.bridge.set_status(state, reason)
        finally:
            self.backend.emit('online_session', state=state, reason=reason, detail=detail)

    def start(self):
        try:
            # A handoff an earlier run left behind must never bind this new game to a room that is gone.
            self.steps.withdraw()
        except Exception:
            pass
        self.thread = threading.Thread(target=self._run, name='WePlay-late-join', daemon=True)
        self.thread.start()
        return self

    def close(self):
        self.stop.set()
        if self.thread is not None and self.thread is not threading.current_thread():
            self.thread.join(timeout=15)
        close = getattr(self.steps, 'close', None)
        if callable(close):
            try:
                close()  # what outlives a room: the Gold login service of this game process
            except Exception:
                pass

    def _alive(self):
        return not self.stop.is_set() and self.game.poll() is None

    def _run(self):
        while self._alive():
            try:
                self._serve()
            except Exception as error:  # nothing may end this thread: the player may click again
                self._failed(error)
            self.stop.wait(.3)

    def _failed(self, error):
        """An attempt ended with a failure: the reason goes to the panel, the next click works."""
        if self.bound:
            # The room was live and ended with an error: it is freed like any ended room; the code goes to the history.
            self._freed(online_session.error_code(error))
            return None
        return self.session.fail(error)

    def _freed(self, detail=''):
        """The room of this game is closed: the launcher is idle again and answers the next request like the first.

        Whether the game process can take another room is the game's side: after `unbind-room` it is a plain game
        and its panel asks for a lobby; a process that stays bound shows the restart offer and asks for the restart.
        """
        self.bound = self.hosting = False
        if self.restart:
            self._restart()
        else:
            self.session.set(IDLE, detail=detail)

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
                return ('restart', None) if lock[0] == RESTART_LOCK else ('lock', lock)
        return None

    def _serve(self):
        if self.session.state == RESTARTING and self.clock() >= self.restart_deadline:
            # The game did not exit: no restart follows a later, unrelated exit.
            self.restart = False
            self.session.set(IDLE)
        event = self._poll()
        if event is None:
            return
        kind, value = event
        if kind == 'restart':
            self._restart()
        elif kind == 'request' and not self.restart:
            # Also after an earlier room of this game: a create or join runs like the first one.
            self._attempt(value)
        # 'left' and 'cancel' with nothing in progress, and a lock without a room, are consumed and need no answer.

    def _restart(self):
        self.remember_restart()
        self.restart = True
        self.restart_deadline = self.clock() + RESTART_SECONDS
        self.session.set(RESTARTING)

    def _attempt(self, game_id):
        self.joining = True
        create = create_index(game_id) is not None
        try:
            self.session.set(CONSENT)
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
            self._join(game_id, kind, title)
            # The room ended (the player left, the room connection closed, or a restart was asked for).
            self._freed()
        except Cancelled:
            self.bound = self.hosting = False
            self.session.set(IDLE)
        except Exception as error:
            code = self._failed(error)
            if code == 'directory_join_unavailable' and not create:
                # Listed, but its host does not answer: not joinable for a while, so the next click is not the same wait.
                self.bridge.block(game_id)
        finally:
            self.bridge.pending = None
            self.joining = False

    def _join(self, game_id, kind, title):
        steps = self.steps
        resources = []
        handle, taken, service = None, False, None
        try:
            index = create_index(game_id)
            if index is not None:
                owner, service, overlay = steps.open_host(self.name, MAX_HUMANS, resources, self._alive,
                                                          map_path=HOST_CHOICE_MAP, title=title)
            else:
                opener = steps.open_lan if kind == 'lan' else steps.open
                owner, service, overlay = opener(game_id, self.name, resources, self._alive)
                # The seat is taken; the room starts when the host closes it in the game.
                self.session.set(WAITING)
            binding, runtime = service.next_start(self._check)
            runtime.attach(self.game)
            self.session.set(BINDING)
            handle = steps.hand_over(binding)
            deadline = self.clock() + BIND_SECONDS
            while not steps.taken(handle):
                self._check()
                if self.clock() >= deadline:
                    raise ValueError('game_not_bound')
                self.stop.wait(.2)
            taken = True
            self.bound, self.hosting = True, index is not None
            self.hosted = self.hosted or self.hosting
            service.launched(True)
            # Only now the lobby is reported to the directory: a lobby in the list can be joined.
            steps.publish(service)
            self.backend.emit('late_join_bound', slot=binding.slot)
            self.session.set(IN_LOBBY)
            # The room ends when the lobby service ends or the room pump of this game stopped (its room channel
            # closed while the game keeps running): the room is then freed at once, not when the game exits.
            while self._alive() and service.failure is None and getattr(runtime, 'closed', False) is not True:
                event = self._poll()
                if event and event[0] == 'restart':
                    self.restart = True
                    break
                if event and event[0] == 'left':
                    # The game unbound the room and is a plain game again: free the room now (the directory entry
                    # goes, the lobby service and the overlay stop), not only when the game exits.
                    break
                if event and event[0] == 'lock':
                    try:
                        humans = service.lock(*event[1])
                        self.backend.emit('room_locked', humans=humans)
                    except LobbyError as error:
                        self.backend.emit('online_note', code=online_session.error_code(error))
                self.stop.wait(.5)
        finally:
            if handle is not None and not taken:
                # The game never took the room: the other side learns it and the next attempt finds no leftover.
                try:
                    service.launched(False, 'crossplay_launch_failed')
                except Exception:
                    pass
                try:
                    steps.withdraw(handle)
                except Exception:
                    pass
            for close in reversed(resources):
                try:
                    close()
                except Exception:  # cleanup must not hide the first failure
                    pass

    def _check(self):
        """Called while an attempt waits: the game ended, or the player cancelled in the panel."""
        if not self._alive():
            raise LobbyError('crossplay_lobby_closed')
        now = self.clock()
        if now - self.last_poll >= .3:
            self.last_poll = now
            # A request while busy is consumed (the file never stays); the status line is the answer.
            event = self._poll()
            if event and event[0] == 'cancel':
                raise Cancelled()


class Steps:
    """The network and lobby steps, kept apart so the thread logic can be tested without them."""
    def __init__(self, backend, root, lan=None):
        self.backend, self.root = backend, root
        self.lan = lan  # crossplay_lan.Listener: the LAN rows of the shared lobby list
        self.report = lambda state: None  # the session state of the attempt (LateJoin sets it)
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
        service = LobbyService(owner, host=False, emit=lambda event: backend.emit('lobby', **event))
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
        listing = LobbyListing(title, published=False)
        listing.update(owner.roster.public())
        version = backend.read(backend.app / 'desktop-release.json', {}).get('version') or 'rc0'
        announcer = crossplay_lan.Announcer(overlay, listing, digest.hex(), version)
        resources.append(announcer.close)
        announcer.start()
        service = LobbyService(owner, host=True, emit=lambda event: backend.emit('lobby', **event), listing=listing)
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
        self.report(CONNECTING)
        # The directory's own list is read first (a lobby that is gone fails here, before any connection), and the
        # host's grant is awaited for GRANT_SECONDS only.
        invitation = join_lobby(url, game_id, digest.hex(), root=backend.package, grant_seconds=GRANT_SECONDS,
                                cancel=lambda: backend.progress('directory_join'), progress=backend.progress)
        room, control, lobby_content = crossplay_lobby.parse_invitation(invitation)
        if lobby_content != digest:
            raise ValueError('crossplay_content_changed')
        from lan_interfaces import enumerate_interfaces
        check_overlap(room, enumerate_interfaces(allow_empty=True, include_all=True))
        overlay = open_overlay(root, room, host=False, crossplay=True,
                               cancel_check=lambda: backend.progress('internet_connect'), progress=backend.progress)
        resources.append(overlay.close)
        overlay.start()
        owner = crossplay_lobby.LobbyGuest(root, catalog, edition=edition, name=name, overlay=overlay,
                                           control_token=control, content=digest, late=True, gold_service=self.gold)
        resources.append(owner.close)
        service = LobbyService(owner, host=False, emit=lambda event: backend.emit('lobby', **event))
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
        """The game read and deleted the handoff: it is bound to the room."""
        return not handle.exists()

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
        overlay = open_overlay(root, room, host=True, crossplay=True,
                               cancel_check=lambda: backend.progress('internet_connect'), progress=backend.progress)
        resources.append(overlay.close)
        overlay.start()
        owner = crossplay_lobby.LobbyHost(root, catalog, edition=edition, name=name,
                                          map_path=map_path, overlay=overlay, capacity=humans, seats=humans, late=True, gold_service=self.gold)
        resources.append(owner.close)
        # Not reported until the host's game took the room (publish); the player's name is not in the title.
        listing = LobbyListing(title, published=False)
        listing.update(owner.roster.public())
        reporter = LobbyReporter(backend.state, listing, digest.hex(), owner.invitation(),
                                 backend.read(backend.app / 'desktop-release.json', {}).get('version'),
                                 helper_root=backend.package,
                                 warn=self.note)
        reporter.poll()
        resources.append(reporter.close)
        reporter.start()
        service = LobbyService(owner, host=True, emit=lambda event: backend.emit('lobby', **event), listing=listing)
        resources.append(service.close)
        service.start()
        return owner, service, overlay
