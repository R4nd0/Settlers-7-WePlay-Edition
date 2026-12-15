"""Join a crossplay lobby from inside a running plain History or Gold game (docs/OPEN-ROOMS-PLAN.md).

The in-game WePlay list records the chosen lobby in the directory bridge. After the player's
consent in the launcher this thread joins the lobby over the overlay, takes the free seat the
open-seat host assigns at once, and hands the seat's room handoff to the running game. The
game's menu scripts take it (bind-room) and return to the main menu in room mode. The game is
never restarted. Failures leave the game as a plain game and report a warning.
"""
import threading
import time

import re

from crossplay_lobby import HOST_CHOICE_MAP, LobbyError, MAX_HUMANS

CONSENT_SECONDS = 120
JOIN_SECONDS = 90
# The in-game list asks for a new lobby with this id instead of a lobby's id. The lobby has no map yet: the host picks
# any map in the game's own browser and closes the room (the lock request, ingame_directory.Bridge.take_lock).
CREATE_ID = '0' * 32


def create_index(game_id):
    """0 for the create request id (a new lobby), None when the id names an existing lobby."""
    return 0 if game_id == CREATE_ID else None


class LateJoin:
    def __init__(self, backend, root, game, bridge, *, name, steps=None):
        self.backend, self.root, self.game, self.bridge, self.name = backend, root, game, bridge, name
        self.steps = steps or Steps(backend, root)
        self.stop = threading.Event()
        self.thread = None
        self.joining = False
        self.bound = False

    def start(self):
        self.thread = threading.Thread(target=self._run, name='WePlay-late-join', daemon=True)
        self.thread.start()
        return self

    def close(self):
        self.stop.set()
        if self.thread is not None and self.thread is not threading.current_thread():
            self.thread.join(timeout=15)

    def _alive(self):
        return not self.stop.is_set() and self.game.poll() is None

    def _run(self):
        while self._alive():
            pending = self.bridge.check_request()
            if pending and not self.joining:
                self.joining = True
                try:
                    self._join(pending)
                except (LobbyError, ValueError, OSError, RuntimeError) as error:
                    self.backend.emit('warning', code=getattr(error, 'code', None) or str(error)[:64] or 'crossplay_launch_failed')
                except Exception as error:  # any other failure must not end the thread: the player may click again
                    self.backend.emit('warning', code='late_join_' + type(error).__name__)
                finally:
                    self.bridge.pending = None
                    self.joining = False
                # A declined consent or a failed attempt leaves the game open and the player may click again:
                # keep answering requests. Once the game is bound to a room this thread has nothing left to do.
                if self.bound:
                    return
            self.stop.wait(.3)

    def _consent(self, game_id):
        """The launcher asks the player; the answer comes back through the operation's command file.

        Returns (seats, kind): the seats of a new lobby (the players of the map the host chose in the game;
        the player is not asked) and where the lobby lives, 'public' or 'lan'. A join keeps the kind of the row
        the player picked; a new lobby takes the kind the player chose ('public' when the answer has none).
        The answer is late-join:yes[:lan|public]. Seats is 0 when the player declined or did not answer.
        """
        create = create_index(game_id) is not None
        row_kind = getattr(self.bridge, 'pending_kind', None) or 'public'
        self.backend.emit('directory_switch', game_id=game_id, late=True, create=create,
                          lobby_kind=row_kind, lan_create=False)
        deadline = time.monotonic() + CONSENT_SECONDS
        while self._alive() and time.monotonic() < deadline:
            command = self.backend.lobby_command()
            if command == 'late-join:no':
                return 0, row_kind
            if command and command.startswith('late-join:yes'):
                parts = command.split(':')[2:]
                # An open-seat room sends its roster only when every seat it was created with is taken, so the seats
                # are the players of the map the host chose (docs/OPEN-ROOMS-PLAN.md, "Seats from the map").
                # The map the host chose decides the seats; no number comes from the launcher (a legacy ':N' is ignored).
                humans = MAX_HUMANS if create else 2
                # WePlay Online lobbies are always public; a 'lan' answer from an older launcher is ignored.
                return humans, row_kind
            self.stop.wait(.3)
        return 0, row_kind

    def _join(self, game_id):
        seats, kind = self._consent(game_id)
        if not seats:
            return
        steps = self.steps
        resources = []
        try:
            index = create_index(game_id)
            if index is not None:
                opener = steps.open_host_lan if kind == 'lan' else steps.open_host
                owner, service, overlay = opener(self.name, seats, resources, self._alive, map_path=HOST_CHOICE_MAP)
            else:
                opener = steps.open_lan if kind == 'lan' else steps.open
                owner, service, overlay = opener(game_id, self.name, resources, self._alive)
            binding, runtime = service.next_start(self._check)
            runtime.attach(self.game)
            steps.hand_over(binding)
            service.launched(True)
            self.bound = True
            self.backend.emit('late_join_bound', slot=binding.slot)
            while self._alive() and service.failure is None:
                lock = self.bridge.take_lock() if index is not None else None
                if lock:
                    try:
                        humans = service.lock(*lock)
                        self.backend.emit('room_locked', humans=humans)
                    except LobbyError as error:
                        self.backend.emit('warning', code=str(error))
                self.stop.wait(.5)
        finally:
            # A handoff the game did not take belongs to a room that is ending: remove it before the room closes, so
            # neither this game nor the next start binds a dead room (the "connection ended" message on a fresh start).
            try:
                steps.discard_handoff()
            except Exception:
                pass
            for close in reversed(resources):
                try:
                    close()
                except Exception:  # cleanup must not hide the first failure
                    pass

    def _check(self):
        if not self._alive():
            raise LobbyError('crossplay_lobby_closed')


class Steps:
    """The network and lobby steps, kept apart so the thread logic can be tested without them."""
    def __init__(self, backend, root, lan=None):
        self.backend, self.root = backend, root
        self.lan = lan  # crossplay_lan.Listener: the LAN rows of the shared lobby list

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
        _, edition, catalog, digest = self._edition_catalog()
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
                                           control_token=control, content=digest, late=True)
        resources.append(owner.close)
        service = LobbyService(owner, host=False, emit=lambda event: backend.emit('lobby', **event))
        resources.append(service.close)
        service.start()
        return owner, service, overlay

    def open_host_lan(self, name, humans, resources, alive, map_path=HOST_CHOICE_MAP):
        """A new LAN lobby with open seats for this running game; announced on the LAN, not in the directory."""
        import crossplay_lan
        import crossplay_lobby
        from crossplay_directory import LobbyListing
        from crossplay_lobby_service import LobbyService
        backend = self.backend
        _, edition, catalog, digest = self._edition_catalog()
        overlay = crossplay_lan.LanOverlay(crossplay_lan.default_interface(), host=True)
        resources.append(overlay.close)
        owner = crossplay_lobby.LobbyHost(self.root, catalog, edition=edition, name=name,
                                          map_path=map_path, overlay=overlay, capacity=humans, seats=humans, late=True)
        resources.append(owner.close)
        listing = LobbyListing(name)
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
        invitation = join_lobby(url, game_id, digest.hex(), root=backend.package,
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
                                           control_token=control, content=digest, late=True)
        resources.append(owner.close)
        service = LobbyService(owner, host=False, emit=lambda event: backend.emit('lobby', **event))
        resources.append(service.close)
        service.start()
        return owner, service, overlay

    def hand_over(self, binding):
        import platform_standalone
        _, executable, _ = platform_standalone.load(self.root)
        # One join runs at a time, so a file that is already there was left by an earlier room and is stale;
        # write_handoff never replaces a file and would refuse this room.
        self.discard_handoff()
        binding.write_handoff(self.root, executable)

    def discard_handoff(self):
        import crossplay_session
        return crossplay_session.discard_handoff(self.root)

    def open_host(self, name, humans, resources, alive, map_path=HOST_CHOICE_MAP):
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
        manifest = backend.package_manifest()
        if manifest.get('crossplay_mixed', False) is not True or not manifest.get('game_directory', False):
            raise ValueError('crossplay_unavailable')
        _, executable, _ = platform_standalone.load(root)
        edition = crossplay_session.EXECUTABLE_EDITIONS.get(compatibility.digest(executable))
        if edition not in (1, 2, 3):
            raise ValueError('crossplay_edition_mismatch')
        catalog = crossplay_content.package_catalog(backend.package, manifest)
        digest = catalog.verify(root, edition)
        room = create(enumerate_interfaces(allow_empty=True, include_all=True), mode='assisted', direct_endpoint=None)
        overlay = open_overlay(root, room, host=True, crossplay=True,
                               cancel_check=lambda: backend.progress('internet_connect'), progress=backend.progress)
        resources.append(overlay.close)
        overlay.start()
        owner = crossplay_lobby.LobbyHost(root, catalog, edition=edition, name=name,
                                          map_path=map_path, overlay=overlay, capacity=humans, seats=humans, late=True)
        resources.append(owner.close)
        listing = LobbyListing(name)
        listing.update(owner.roster.public())
        reporter = LobbyReporter(backend.state, listing, digest.hex(), owner.invitation(),
                                 backend.read(backend.app / 'desktop-release.json', {}).get('version'),
                                 helper_root=backend.package,
                                 warn=lambda code: backend.emit('warning', code=code))
        reporter.poll()
        resources.append(reporter.close)
        reporter.start()
        service = LobbyService(owner, host=True, emit=lambda event: backend.emit('lobby', **event), listing=listing)
        resources.append(service.close)
        service.start()
        return owner, service, overlay
