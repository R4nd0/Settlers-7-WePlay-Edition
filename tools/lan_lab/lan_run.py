"""Lab only: stage the game copies and run the shared-lobby cases (LAN, public, launcher start).

    python -B lan_run.py --repo <worktree> --lab <lab folder> --prepare [--dry]   # install the copies (no input needed)
    python -B lan_run.py --repo <worktree> --lab <lab folder> --policy            # per-copy network policy (UAC)
    python -B lan_run.py --repo <worktree> --lab <lab folder> --case L1           # one run (owner keeps mouse/keyboard still)

Copies (all under <lab>/copies): gold, ubisoft, steam, steam2 (the second Steam copy only for the 4-player run L4).
The package is the stage built from the tree under test (`work/digest-measure/App/Package`), never the published one.
Menu steps go through the Lua bridge by console commands and widget text (no OCR, no mouse clicks); everything the
bridge cannot see is recorded in <lab>/runs/<case>-<time>.jsonl and stops the run instead of guessing.

STATUS: `--prepare` and the participant plumbing are the finished part. The in-game menu driving (`drive_*`) is a first
version written without a game running; the first supervised run is expected to need small corrections of widget texts.
Only processes this script started are ended, after their path and hash were checked against the case record.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time

CASES = {
    # case: (host edition, guest editions, map index (crossplay_lobby.ROOM_MAPS), kind)
    'L1': ('steam', ('gold',), 5, 'lan'),                  # Boiling Point, 2 players (two plain History games cannot run at once)
    # A '*' guest is a launcher-started seat (joins the lobby, then starts its game with the room binding): the only way
    # to run a second History game on this PC (a plain second History game stops at "Settlers7 is already running").
    'H2': ('steam', ('ubisoft*',), 5, 'lan'),              # no Gold: History host (plain) + History seat, Boiling Point
    # A '*' host is a launcher-started host seat (the participant creates the lobby and starts the host game with the room binding).
    'S1': ('steam*', ('ubisoft*',), 5, 'lan'),             # separating run: launcher-started host + launcher seat, Boiling Point
    'S1M': ('steam*', ('ubisoft*',), 0, 'lan'),            # the same on Monhaim Valley
    # One-process room (as the dev.7 acceptance): the lab process holds all seats with one LocalRoom and starts every game room-bound.
    'B1': ('steam', ('ubisoft',), 5, 'local'),             # Boiling Point, one process, no gateway relay
    'B2': ('steam', ('ubisoft',), 7, 'local'),             # Amber Coast (3 players): two humans + one computer seat
    'B1M': ('steam', ('ubisoft',), 0, 'local'),            # the same one-process room on Monhaim Valley (control for the map)
    'H2M': ('steam', ('ubisoft*',), 0, 'lan'),             # control run: the same on Monhaim Valley (the map all earlier labs used)
    'H3': ('steam', ('ubisoft*', 'steam2*'), 7, 'lan'),    # no Gold: three History games, Amber Coast (3 players)
    'L2': ('ubisoft', ('gold', 'steam*'), 7, 'lan'),       # Amber Coast, 3 players
    'L3': ('gold', ('ubisoft',), 6, 'lan'),                # Battle of Tanholm, 2 players
    'L4': ('steam', ('ubisoft*', 'gold', 'steam2*'), 3, 'lan'),  # Glacier Vale, 4 players
    'H1': ('steam', (), 5, 'lan'),                         # supervised probe: one host game only, no guest
    'P1': ('gold', ('steam',), 5, 'public'),               # Boiling Point over the public path (directory stand-in)
}
# Open rooms (the product path): the host creates a lobby without a map, picks a map (the lab forces the map the host's browser
# would show), guests join and wait, the host closes the room with fewer humans than the map has seats (the lock request the
# lobby button sends), the remaining seats are CPU. case: (host, guests, ROOM_MAPS index of the map the lab picks, kind).
OPEN_CASES = {
    'O1': ('steam', ('ubisoft*',), 7, 'lan'),      # Amber Coast, 3 seats, 2 humans
    'O2': ('ubisoft', ('steam*',), 3, 'lan'),      # Glacier Vale, 4 seats, 2 humans
    'O3': ('gold', ('ubisoft',), 3, 'lan'),        # Glacier Vale, 4 seats, 2 humans, Gold host
    'O4': ('steam', ('ubisoft*', 'gold'), 3, 'lan'),  # Glacier Vale, 4 seats, 3 humans
    'O5': ('steam', ('ubisoft*', 'steam2*'), 3, 'lan'),  # Glacier Vale, 4 seats, 3 History humans (one closed seat)
    'G1': ('gold', ('ubisoft*',), 3, 'lan'),       # Gold host driven by hand/clicks (its Lua bridge is silent); the seat starts at the lock
    # The player path of 2026-12-18: both games started plain, the host creates its lobby in the WePlay list, chooses
    # its map, the guest joins from the list, the host's START closes the room. No launcher-started seat.
    'O6': ('steam', ('ubisoft',), 7, 'lan'),       # Amber Coast, 3 seats, 2 humans
}
CASES.update(OPEN_CASES)
for _index in range(9):  # every room map, one-process room, both host/guest orders (the AI fills the seats of the map)
    CASES[f'M{_index}'] = ('steam', ('ubisoft',), _index, 'local')
    CASES[f'U{_index}'] = ('ubisoft', ('steam',), _index, 'local')
EDITION_OF = {'gold': 1, 'ubisoft': 2, 'steam': 3, 'steam2': 3}
SOURCES = {  # managed lab copies whose RepairSource holds the originals
    'gold': Path('G:/Claude/Projects/Weplay/rc4.16-dev.2/g/1'),
    'ubisoft': Path('G:/Claude/Projects/Weplay/xp-only/lab/i/2/c2'),
    'steam': Path('G:/Claude/Projects/Weplay/xp-only/lab/i/3/c3'),
    'steam2': Path('G:/Claude/Projects/Weplay/xp-only/lab/i/3/c3'),
}
TEMPLATES = {  # complete Options.ini files of the same edition kind (Gold keeps its own format)
    'gold': Path('G:/Claude/Projects/Weplay/xp-only/lab/i/1/c1/LocalData/ProfileRoot/Profiles/Options.ini'),
    'ubisoft': Path('G:/Claude/Projects/Weplay/xp-only/lab/i/2/c2/LocalData/ProfileRoot/THE SETTLERS 7 - History Edition/Options.ini'),
    'steam': Path('G:/Claude/Projects/Weplay/xp-only/lab/i/3/c3/LocalData/ProfileRoot/THE SETTLERS 7 - History Edition/Options.ini'),
    'steam2': Path('G:/Claude/Projects/Weplay/xp-only/lab/i/3/c3/LocalData/ProfileRoot/THE SETTLERS 7 - History Edition/Options.ini'),
}
BRIDGE_BUILD = Path('Z:/Users/Elfredo/Documents/Claude/Projects/7S_Patcher/work/lua-bridge-build-20261201-claude-05')
BASE_ARGS = ('-noMapInMainMenu', '-width', '1024', '-height', '768')
POSITIONS = {0: ('20', '40'), 1: ('460', '100'), 2: ('900', '40'), 3: ('20', '420')}


def sha_bytes(data):
    return hashlib.sha256(data).hexdigest()


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


class CopyMap:
    """Installed instances of a release stage (<root>/1, 2, 3 = Gold, Ubisoft, Steam; each holds one instance folder)."""
    NUMBER = {'gold': '1', 'ubisoft': '2', 'steam': '3'}

    def __init__(self, root):
        self.root = Path(root).resolve()

    def __truediv__(self, name):
        if name not in self.NUMBER:
            raise SystemExit(f'no instance for {name} in {self.root}')
        # A T5 lab keeps older instances next to the current one: its prepared record names the current instance.
        prepared = self.root / 'prepared.private.json'
        if prepared.is_file():
            for edition in json.loads(prepared.read_text(encoding='utf-8')).get('editions', []):
                if str(edition.get('edition')) == self.NUMBER[name]:
                    return Path(edition['root'])
        folders = [p for p in (self.root / self.NUMBER[name]).iterdir() if p.is_dir()]
        if len(folders) != 1:
            raise SystemExit(f'expected exactly one instance in {self.root / self.NUMBER[name]}')
        return folders[0]

    def resolve(self):
        return self.root


class Lab:
    def __init__(self, args):
        self.repo, self.folder = Path(args.repo).resolve(), Path(args.lab).resolve()
        self.package = Path(args.package).resolve() if getattr(args, 'package', None) else self.repo / 'work/digest-measure/App/Package'
        self.copies = CopyMap(args.copies_from) if getattr(args, 'copies_from', None) else self.folder / 'copies'
        self.services = []
        sys.dont_write_bytecode = True
        sys.path[:0] = [str(self.repo / 'tools/installer'), str(self.repo)]
        # Lab process only: an adapter build that is not part of the staged copy's manifests is reported under the digest the
        # copy recorded. S7LAB_DIAG_ADAPTER is "<built sha>=<recorded sha>[,<built sha>=<recorded sha>...]" (a single sha means
        # the dev.8 release adapter f2becfcf).
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        import lab_disguise
        lab_disguise.apply()
        # Lab only: the staged candidate package has a catalog digest that nobody approved (and nothing here approves one).
        import crossplay_content

        class Everything(set):
            def __contains__(self, item):
                return True
        crossplay_content.APPROVED_DIGESTS = Everything()

    # ---- stage ---------------------------------------------------------------------------------------------
    def running_games(self):
        out = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq Settlers7R.exe', '/FO', 'CSV', '/NH'],
                             capture_output=True, text=True, encoding='mbcs', errors='replace').stdout or ''
        return [line for line in out.splitlines() if 'Settlers7R' in line]

    def prepare(self, dry):
        import gold_support
        import install
        if self.running_games():
            raise SystemExit('A Settlers7R.exe is running: not staging while a game runs.')
        manifest = install.package_manifest(self.package)
        self.copies.mkdir(parents=True, exist_ok=True)
        plan = []
        for name, source in SOURCES.items():
            target = self.copies / name
            if not source.is_dir():
                raise SystemExit(f'source missing: {source}')
            if target.exists():
                print(f'{name}: exists, kept')
                continue
            plan.append((name, source, target))
        catalog = __import__('crossplay_content').package_catalog(self.package, manifest)
        print('catalog', catalog.digest.hex())
        for name, source, target in plan:
            print(f'{name}: {source} -> {target}')
            if dry:
                continue
            if name == 'gold':
                gold_support.prepare(self.package, source, target, network_runtime=manifest.get('internet_easytier', False), managed=True)
            else:
                install.prepare(self.package, source, target, emit=lambda text: None, publish_starters=False, managed=True)
                # The launcher's play step installs the DXVK renderer files into a History copy before it starts the game.
                import graphics_profile
                graphics_profile.install(target, self.package / 'Payload/Graphics/d3d9.dll')
            print(f'{name}: prepared')
        if not dry:
            for name in SOURCES:
                print(name, 'catalog verify', catalog.verify(self.copies / name, EDITION_OF[name]) == catalog.digest)
        (self.folder / 'lab.json').write_text(json.dumps({'package': str(self.package), 'copies': {k: str(self.copies / k) for k in SOURCES}}, indent=1))

    def policy(self):
        import platform_standalone
        for name in SOURCES:
            platform_standalone.configure(self.copies / name, 'install')
            print(name, 'network scope installed')

    # ---- run -----------------------------------------------------------------------------------------------
    def run_local_room(self, case):
        """One lab process holds every seat (crossplay_room.LocalRoom, like the dev.7 acceptance); the games start room-bound."""
        import platform_standalone
        import crossplay_content
        import crossplay_lobby
        import crossplay_room
        import graphics_choice as choice
        import install
        host, guests, map_index, _ = CASES[case]
        runs = self.folder / 'runs'
        runs.mkdir(exist_ok=True)
        log = (runs / f'{case}-{time.strftime("%H%M%S")}.jsonl').open('x', encoding='utf-8', buffering=1)
        began = time.monotonic()

        def note(**record):
            record['t'] = round(time.monotonic() - began, 1)
            log.write(json.dumps(record, default=str) + '\n')
            print(json.dumps(record, default=str), flush=True)
        if self.running_games():
            raise SystemExit('Another Settlers7R.exe is running: refusing to start.')
        from tools.graphics_lab.s7_lua_bridge import Bridge
        manifest = install.package_manifest(self.package)
        catalog = crossplay_content.package_catalog(self.package, manifest)
        members = [host, *guests]
        path = crossplay_lobby.ROOM_MAPS[map_index]
        players = tuple(crossplay_room.Player(self.copies / n, EDITION_OF[n], 'Lab' + n.capitalize()) for n in members)
        slots = tuple(range(1, len(members) + 1))
        for n in members:
            self.force_windowed(n)
        owned, bridges = {}, {}
        with crossplay_room.LocalRoom(players, catalog, host_slot=1, map_path=path, map_slots=slots, capacity=max(len(members), crossplay_lobby.MAP_PLAYERS[path])) as room:
            options = []
            for index, n in enumerate(members):
                root = self.copies / n
                env = {k: v for k, v in os.environ.items() if not k.upper().startswith(('S7_', 'WEPLAY_', 'DXVK_'))}
                env = choice.saved_launch_environment(root, env)
                arguments = ('-noMapInMainMenu', '-width', '1024', '-height', '768', '-x', POSITIONS[index][0], '-y', POSITIONS[index][1])
                graphics = None
                if n == 'gold':
                    import gold_graphics
                    graphics = gold_graphics.launch_options(root)
                options.append(dict(environment=env, arguments=arguments, graphics_options=graphics))
            futures = room.launch_all(tuple(options))
            children = [future.result() for future in futures]
            for n, child in zip(members, children):
                exe = platform_standalone.layout(self.copies / n, gold=(n == 'gold'))[0]
                owned[n] = dict(pid=child.pid, path=str(exe), sha256=sha(exe), game=child)
                case_dir = self.folder / 'bridge' / f'{case}-{n}'
                case_dir.mkdir(parents=True, exist_ok=True)
                (case_dir / 'owned.private.json').write_text(json.dumps({k: v for k, v in owned[n].items() if k != 'game'}))
                bridges[n] = Bridge(case_dir)
                note(event='started', member=n, pid=child.pid)
            broker = room.runtime.broker
            queue = broker._queue

            def traced(connection, kind, source, body, _queue=queue):
                note(event='frame', to=connection.slot, kind=kind, source=source, length=len(body), head=bytes(body[:12]).hex())
                return _queue(connection, kind, source, body)
            broker._queue = traced
            try:
                time.sleep(25)
                for n, bridge in bridges.items():
                    note(event='bridge', member=n, result=str(bridge.inject(BRIDGE_BUILD))[:80])
                self.host_creates_session(bridges[host], note)
                self.start_match(bridges, host, members, note, seats=crossplay_lobby.MAP_PLAYERS[path])
                self.wait_world(bridges, members, note, broker)
            finally:
                for n, record in owned.items():
                    try:
                        if record['game'].poll() is None and sha(record['path']) == record['sha256']:
                            bridges[n].quit()
                    except Exception as error:
                        note(event='quit-error', member=n, error=str(error)[:80])
                deadline = time.monotonic() + 40
                while time.monotonic() < deadline and any(r['game'].poll() is None for r in owned.values()):
                    time.sleep(1)
                note(event='exited', exits={n: r['game'].poll() for n, r in owned.items()})
                log.close()

    def run(self, case):
        if CASES[case][3] == 'local':
            return self.run_local_room(case)
        import platform_standalone
        host, guests, map_index, kind = CASES[case]
        open_room = case in OPEN_CASES
        runs = self.folder / 'runs'
        runs.mkdir(exist_ok=True)
        log = (runs / f'{case}-{time.strftime("%H%M%S")}.jsonl').open('x', encoding='utf-8', buffering=1)
        began = time.monotonic()

        def note(**record):
            record['t'] = round(time.monotonic() - began, 1)
            log.write(json.dumps(record, default=str) + '\n')
            print(json.dumps(record, default=str), flush=True)
        if self.running_games():
            raise SystemExit('Another Settlers7R.exe is running: refusing to start.')
        from tools.graphics_lab.s7_lua_bridge import Bridge
        # LAN cases run over loopback addresses: nothing on the owner's adapters is changed (tools/lan_lab/lan_loopback.py).
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        import lan_loopback
        extra = {'prefix': 24} if kind == 'lan' else None
        host_seat = host.endswith('*')
        host = host.rstrip('*')
        seats = [g.rstrip('*') for g in guests if g.endswith('*')]
        guests = [g.rstrip('*') for g in guests]
        members = [host, *guests]
        plain = [m for m in members if m not in seats and not (host_seat and m == host)]
        owned, procs, bridges = {}, [], {}
        try:
            starts = {name: self.prepare_game(name, index) for index, name in enumerate(members)
                      if name not in seats and not (host_seat and name == host)}
            for index, name in enumerate(members):
                if name not in starts:
                    continue
                root = self.copies / name
                game = starts[name]()
                exe = platform_standalone.layout(root, gold=(name == 'gold'))[0]
                owned[name] = dict(pid=game.pid, path=str(exe), sha256=sha(exe), game=game)
                case_dir = self.folder / 'bridge' / f'{case}-{name}'
                case_dir.mkdir(parents=True, exist_ok=True)
                (case_dir / 'owned.private.json').write_text(json.dumps({k: v for k, v in owned[name].items() if k != 'game'}))
                bridges[name] = Bridge(case_dir)
                note(event='started', member=name, pid=game.pid)
            import threading
            stop_shots = threading.Event()

            def shoot():
                from PIL import ImageGrab
                folder = Path(__file__).resolve().parents[2] / 'work/lan-lab-shots'
                folder.mkdir(parents=True, exist_ok=True)
                while not stop_shots.wait(6):
                    try:
                        ImageGrab.grab(all_screens=True).resize((2560, 720)).save(folder / f'{case}-{int(time.time())}.png')
                    except Exception:
                        pass
            threading.Thread(target=shoot, daemon=True, name='lab-shots').start()
            time.sleep(25)
            manual = case == 'G1'  # Gold host: no bridge queries, the operator clicks (stop file ends the run)
            for name, bridge in bridges.items():
                if manual and name == 'gold':
                    continue
                note(event='bridge', member=name, result=str(bridge.inject(BRIDGE_BUILD))[:80])
            for name, bridge in bridges.items():
                if manual and name == 'gold':
                    continue
                self.wait(lambda b=bridge: self.menu_ready(b), 240, note, 'main-menu-' + name, bridge)
            # Launcher side of every member next to its plain game.
            addresses = {name: lan_loopback.address(index) for index, name in enumerate(members)}
            listen = {name: lan_loopback.listen_port(index) for index, name in enumerate(members)}
            announce = ','.join(str(listen[name]) for name in members[1:])
            for name in plain:
                consent = (f'late-join:yes:{kind}' if name == host else 'late-join:yes')
                cmd = [sys.executable, '-I', '-B', str(self.repo / 'tools/lan_lab/lan_participant.py'), '--repo', str(self.repo),
                       '--root', str(self.copies / name), '--package', str(self.package), '--pid', str(owned[name]['pid']),
                       '--address', addresses[name], '--prefix', str(extra['prefix'] if extra else 24), '--name',
                       'Lab' + name.capitalize(), '--consent', consent, '--log', str(runs / f'{case}-participants')]
                if kind == 'lan':
                    cmd += ['--loopback', '--listen-port', str(listen[name]), '--announce-ports', announce]
                procs.append(subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT))
            time.sleep(8)
            if host_seat:
                # Launcher-started host: the participant creates the lobby and starts the host game with the room binding.
                self.start_seat(case, host, 0, addresses, extra, runs, owned, bridges, procs, note, kind, listen, announce,
                                host_map=map_index)
                self.host_creates_session(bridges[host], note)
            elif manual:
                note(event='gold-manual', pid=owned[host]['pid'])
            else:
                nonce = self.nonce(bridges[host])
                create = '0' * 32 if open_room else '0' * 30 + '%02x' % map_index
                note(event='host-create', map_index=map_index, answer=self.request(bridges[host], nonce, create))
                self.wait(lambda: self.phase(bridges[host]) not in (None, 'solo'), 100, note, 'host-bound', bridges[host])
                self.host_creates_session(bridges[host], note, force_map=self.map_of(map_index) if open_room else None)
                if open_room:
                    time.sleep(3)
                    self.announce_map(bridges[host], host, note)
            # --- guests: the shared list must show the row with its kind; join by the row id ---
            import threading
            seat_threads, waiting = [], []
            if manual:
                for name in guests:
                    args = (case, name, members.index(name), addresses, extra, runs, owned, bridges, procs, note, kind, listen, announce)
                    thread = threading.Thread(target=self.start_seat, args=args, daemon=True)
                    thread.start()
                    seat_threads.append(thread)
                stop = self.folder / (case + '.stop')
                stop.unlink(missing_ok=True)
                while not stop.exists() and time.monotonic() - began < 1500:
                    time.sleep(2)
                note(event='manual-end')
                return
            for name in guests:
                if name in seats:
                    args = (case, name, members.index(name), addresses, extra, runs, owned, bridges, procs, note, kind, listen, announce)
                    if open_room:  # the seat's game starts only after the lock: do not wait for it here
                        thread = threading.Thread(target=self.start_seat, args=args, daemon=True)
                        thread.start()
                        seat_threads.append(thread)
                    else:
                        self.start_seat(*args)
                    continue
                row = self.wait(lambda n=name: self.lobby_row(bridges[n], kind), 120, note, 'row-visible-' + name, bridges[name])
                note(event='row', member=name, row=row)
                nonce = self.nonce(bridges[name])
                note(event='guest-join', member=name, answer=self.request(bridges[name], nonce, row['id']))
                if open_room:
                    waiting.append(name)
                    continue
                self.wait(lambda n=name: self.phase(bridges[n]) not in (None, 'solo'), 240, note, 'bound-' + name, bridges[name])
            if open_room:
                self.wait(lambda: self.humans_seated(runs / f'{case}-participants' / ('Lab' + host.capitalize() + '.jsonl')) >= len(members),
                          180, note, 'all-humans-seated', None)
                self.lock_room(bridges[host], host, note)
                for thread in seat_threads:
                    thread.join(300)
                for name in waiting:
                    self.wait(lambda n=name: self.phase(bridges[n]) not in (None, 'solo'), 240, note, 'bound-' + name, bridges[name])
            seats = int(bridges[host].eval('Network.GetNbPlayerSlots()')) if open_room else None
            self.start_match(bridges, host, members, note, seats=seats)
            self.wait_world(bridges, members, note)
        finally:
            for name, record in owned.items():
                game = record['game']
                try:
                    if game.poll() is None and sha(record['path']) == record['sha256']:
                        bridges[name].quit()
                except Exception as error:
                    note(event='quit-error', member=name, error=str(error)[:80])
            deadline = time.monotonic() + 40
            while time.monotonic() < deadline and any(r['game'].poll() is None for r in owned.values()):
                time.sleep(1)
            for process in procs:
                process.terminate()
            for service in self.services:
                try:
                    service.close()
                except Exception as error:
                    note(event='service-close-error', error=str(error)[:80])
            self.services = []
            note(event='exited', exits={n: r['game'].poll() for n, r in owned.items()})
            log.close()

    def start_seat(self, case, name, index, addresses, extra, runs, owned, bridges, procs, note, kind, listen, announce, host_map=None):
        """A launcher-started seat: the participant joins the LAN lobby and starts the game with the room binding."""
        import platform_standalone
        from tools.graphics_lab.s7_lua_bridge import Bridge
        self.force_windowed(name)
        folder = runs / f'{case}-participants'
        folder.mkdir(parents=True, exist_ok=True)
        pidfile = folder / ('Lab' + name.capitalize() + '.pid')
        pidfile.unlink(missing_ok=True)
        x, y = POSITIONS[index]
        cmd = [sys.executable, '-I', '-B', str(self.repo / 'tools/lan_lab/lan_participant.py'), '--repo', str(self.repo),
               '--root', str(self.copies / name), '--package', str(self.package), '--seat', '--address', addresses[name],
               '--prefix', str(extra['prefix'] if extra else 24), '--name', 'Lab' + name.capitalize(), '--consent', 'late-join:yes',
               '--log', str(folder), '--x', x, '--y', y]
        if host_map is not None:
            cmd += ['--host-seat', '--map-index', str(host_map)]
        if kind == 'lan':
            cmd += ['--loopback', '--listen-port', str(listen[name]), '--announce-ports', announce]
        procs.append(subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT))
        pid = self.wait(lambda: int(pidfile.read_text()) if pidfile.is_file() and pidfile.read_text().strip() else None,
                        240, note, 'seat-game-started-' + name, None)
        exe = platform_standalone.layout(self.copies / name, gold=(name == 'gold'))[0]

        class Handle:
            def __init__(self, pid):
                import ctypes
                self.pid = pid
                self.process = ctypes.windll.kernel32.OpenProcess(0x100000 | 0x1000, False, pid)

            def poll(self):
                import ctypes
                return None if ctypes.windll.kernel32.WaitForSingleObject(ctypes.c_void_p(self.process), 0) == 0x102 else 0
        owned[name] = dict(pid=pid, path=str(exe), sha256=sha(exe), game=Handle(pid))
        case_dir = self.folder / 'bridge' / f'{case}-{name}'
        case_dir.mkdir(parents=True, exist_ok=True)
        (case_dir / 'owned.private.json').write_text(json.dumps({k: v for k, v in owned[name].items() if k != 'game'}))
        bridges[name] = Bridge(case_dir)
        time.sleep(20)
        note(event='bridge', member=name, result=str(bridges[name].inject(BRIDGE_BUILD))[:80])

    def force_windowed(self, name):
        """Owner rule: never full screen. Rewrites only this lab copy's Options.ini to a 1024x768 window before every start."""
        import re
        import platform_standalone
        root = (self.copies / name).resolve()
        if not root.is_relative_to(self.copies.resolve()):
            raise SystemExit('refusing to touch settings outside the lab copies')
        path = platform_standalone.options_path(root)
        if not path.is_file():
            # A fresh copy has no options yet: seed them from a complete options file of the same edition kind
            # (a minimal file makes the game exit at start), then the window values below are applied.
            template = TEMPLATES[name]
            if not template.is_file():
                raise SystemExit(f'no Options.ini template for {name}: {template}')
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(template.read_bytes())
        if name == 'gold':
            raw = path.read_bytes()
            text = __import__('re').sub(rb'(?im)^(FullScreen[ \t]*=[ \t]*)[01]([ \t]*\r?)$', rb'\g<1>0\g<2>', raw)
            if text != raw:
                path.write_bytes(text)
            return
        raw = path.read_bytes()
        self.backup_options(name, path, raw)
        text = raw
        for key, value in ((b'FullScreen', b'0'), (b'ScreenWidth', b'1024'), (b'ScreenHeight', b'768')):
            pattern = re.compile(rb'(?im)^(' + key + rb'[ \t]*=[ \t]*)[0-9]+([ \t]*\r?)$')
            if pattern.search(text):
                text = pattern.sub(rb'\g<1>' + value + rb'\g<2>', text)
            elif b'[Display]' in text:
                text = text.replace(b'[Display]', b'[Display]\r\n' + key + b' = ' + value, 1)
            else:
                text += b'\r\n[Display]\r\n' + key + b' = ' + value + b'\r\n'
        if text != raw:
            path.write_bytes(text)
            self.record_options_change(name, path, raw, text)

    def backup_options(self, name, path, raw):
        """Keep the first version of every touched Options.ini (once per instance) under <lab>/options-backup."""
        folder = self.folder / 'options-backup'
        folder.mkdir(exist_ok=True)
        target = folder / f'{name}-{hashlib.sha256(str(path).encode()).hexdigest()[:8]}.ini'
        if not target.exists():
            target.write_bytes(raw)

    def record_options_change(self, name, path, before, after):
        """Append what changed (display keys only) to <lab>/options-changes.jsonl: path, sha before/after, key lines before/after."""
        def keys(data):
            return [line.strip() for line in data.decode('utf-8', 'replace').splitlines()
                    if line.strip().lower().startswith(('fullscreen', 'screenwidth', 'screenheight'))]
        record = dict(t=time.strftime('%Y-%m-%d %H:%M:%S'), member=name, path=str(path), sha_before=sha_bytes(before),
                      sha_after=sha_bytes(after), before=keys(before), after=keys(after))
        with (self.folder / 'options-changes.jsonl').open('a', encoding='utf-8') as stream:
            stream.write(json.dumps(record) + '\n')

    def start_game(self, name, index):
        return self.prepare_game(name, index)()

    def prepare_game(self, name, index):
        """Prepare one copy's plain start the way the launcher does and return the start itself.

        The launcher's graphics preparation refuses while any S7 runs (one game per PC in the product); the lab runs
        several, so every copy is prepared before the first one starts."""
        import platform_standalone
        root = self.copies / name
        self.force_windowed(name)
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith(('S7_', 'WEPLAY_', 'DXVK_'))}
        if name == 'gold':
            import gold_graphics
            env.update(DXVK_LOG_PATH=str(root / 'LocalData'))  # the renderer log must not become an extra asset of the copy
            options = gold_graphics.launch_options(root)
            return lambda: platform_standalone.launch(root, environment=env, graphics_options=options,
                                                      arguments=BASE_ARGS + ('-x', POSITIONS[index][0], '-y', POSITIONS[index][1]))
        # Two History copies must run at the same time here, which the product's single `play` never does and
        # launch_local does not allow ("Settlers7 is already running"). So the lab holds the copy's session lock
        # and local service itself (as the launcher's play does) and starts the game isolated through
        # platform_standalone.launch like the earlier lab runs.
        import uuid
        import graphics_choice as choice
        from history_session import HistorySessionService
        preferred = choice._load_choice(root)
        choice.save_choice(root, preferred, renderer='dxvk')
        service = HistorySessionService(root, profile_id=str(uuid.uuid4()), name='Lab' + name.capitalize())
        service.__enter__()
        self.services.append(service)
        env = choice.saved_launch_environment(root, env, renderer='dxvk')
        arguments = tuple(choice.game_arguments(root, renderer='dxvk')) + BASE_ARGS + ('-x', POSITIONS[index][0], '-y', POSITIONS[index][1])
        return lambda: platform_standalone.launch(root, environment=env, arguments=arguments)

    # ---- helpers (first version: the supervised run adjusts widget texts) -----------------------------------
    @staticmethod
    def cmd(bridge, command):
        return bridge.query('return UI.WriteToConsole("weplay-crossplay-v1:%s")' % command, timeout=10.0)

    @staticmethod
    def menu_ready(bridge):
        """The bridge answers and the main menu is up (several visible widgets, not in a session)."""
        try:
            if bridge.query('return Network.SessionIsInSession()', timeout=6.0):
                return False
            # Gold shows its profile manager at every start: Continue, as the player would.
            for widget in (bridge.find(text='Continue') or bridge.find(text='Continue', visible_only=False)):
                if widget.get('enabled', True):
                    bridge.activate(widget['id'])
                    return False
            return len(bridge.ui_tree()) >= 6
        except Exception:
            return False

    def nonce(self, bridge):
        raw = self.cmd(bridge, 'directory-read')
        if not isinstance(raw, str):
            raw = bridge.query('return UI.WriteToConsole("weplay-directory-read-v1")', timeout=10.0)
        return raw.split('|')[1]

    def request(self, bridge, nonce, identifier):
        answer = self.cmd(bridge, f'directory-join:{nonce}:{identifier}')
        if answer in (None, False):  # History answers on its own console command
            answer = bridge.query('return UI.WriteToConsole("weplay-directory-join-v1:%s:%s")' % (nonce, identifier), timeout=10.0)
        return answer

    @staticmethod
    def phase(bridge):
        try:
            return bridge.query('return UI.WriteToConsole("weplay-crossplay-v1:mode")', timeout=6.0)
        except Exception:
            return None

    def lobby_row(self, bridge, kind):
        raw = self.cmd(bridge, 'directory-read')
        if not isinstance(raw, str):
            raw = bridge.query('return UI.WriteToConsole("weplay-directory-read-v1")', timeout=10.0)
        for line in raw.splitlines()[1:]:
            parts = line.split('|')
            if len(parts) == 6 and parts[5] == ('l' if kind == 'lan' else 'p') and parts[1] == 'o':
                return dict(id=parts[0], state=parts[1], players=parts[2], capacity=parts[3], kind=parts[5])
        return None

    @staticmethod
    def wait(predicate, seconds, note, label, bridge):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            value = predicate()
            if value:
                note(event='reached', what=label)
                return value
            time.sleep(3)
        try:
            tree = [(r['id'], r.get('text')) for r in bridge.ui_tree() if r.get('text')][:60] if bridge is not None else None
        except Exception as error:
            tree = str(error)[:60]
        try:
            from PIL import ImageGrab
            shots = Path(__file__).resolve().parents[2] / 'work/lan-lab-shots'
            shots.mkdir(parents=True, exist_ok=True)
            ImageGrab.grab(all_screens=True).save(shots / f'{label}-{int(time.time())}.png')
        except Exception as error:
            note(event='shot-error', error=str(error)[:80])
        note(event='timeout', what=label, ui=tree)
        raise SystemExit(f'timeout waiting for {label}')

    @staticmethod
    def map_of(index):
        import crossplay_lobby
        return crossplay_lobby.ROOM_MAPS[index]

    @staticmethod
    def humans_seated(path):
        """Humans in the host participant's roster (the last room_watch record), 0 while nothing was logged."""
        try:
            last = 0
            for line in Path(path).read_text(encoding='utf-8', errors='replace').splitlines():
                if '"room_watch"' in line:
                    last = int(json.loads(line).get('humans') or 0)
            return last
        except (OSError, ValueError):
            return 0

    def announce_map(self, bridge, host, note):
        """What the host's lobby sends as soon as it is shown (lobby_ui.lua / neo_lobby.lua): its map behind the
        MAP_ANNOUNCE prefix. A game copy whose menu Lua already sent it answers false here (the launcher ignores repeats)."""
        self.lock_room(bridge, host, note, prefix='weplay:map:', required=False)

    def lock_room(self, bridge, host, note, prefix='', required=True):
        """What the lobby button sends: the host's map and its player count, with the directory snapshot's nonce."""
        nonce = self.nonce(bridge)
        players = int(bridge.eval('Network.GetNbPlayerSlots()'))
        path = bridge.eval('Network.GetMap()')
        encoded = (prefix + str(path)).encode('ascii').hex()
        if host == 'gold':
            answer = self.cmd(bridge, f'room-lock:{nonce}:{players}:{encoded}')
        else:
            answer = bridge.query('return UI.WriteToConsole("weplay-room-lock-v1:%s:%d:%s")' % (nonce, players, encoded), timeout=10.0)
        note(event='room-map' if prefix else 'room-lock', players=players, map=path, answer=answer)
        if required and answer in (None, False, '0', 0):
            raise SystemExit('the room lock request was not accepted')

    def host_creates_session(self, bridge, note, force_map=None):
        """After the bind the game shows the session browser: the host presses Create session (and OK) as a player would."""
        found = self.wait(lambda: [w for w in bridge.find(text='Create session') if w.get('enabled')], 60, note, 'create-session-button', bridge)
        bridge.activate(found[0]['id'])
        time.sleep(5)
        note(event='after-create-session', ui=[(r['id'], r.get('text')) for r in bridge.ui_tree() if r.get('text')][:40])
        # The host must create its session on the ROOM's map: the game's own map list would start on its default selection, and
        # the native room compares the session's map with the bound room map (NEO reconciliation, ready and start checks).
        # The dev.7 acceptance clicks the map in the list; the earlier lab scripts force it through the bridge like this.
        # A room without a map reports none (`room-map` is empty): the lab then stands in for the host's choice in the game's own
        # map list and forces `force_map` the same way.
        fallback = str(force_map or '').replace('\\', '\\\\')
        forced = bridge.query('''local m=UI.WriteToConsole("weplay-crossplay-v1:room-map")
if type(m)~="string" or m=="" then m="%s" end
if m=="" then return false end
local origCreate, origLoad = Network.SessionCreate, map.loadSetupMapConfig
Network.SessionCreate = function(path, ...) return origCreate(m, ...) end
map.loadSetupMapConfig = function(path, ...) return origLoad(m, ...) end
return m''' % fallback)
        note(event='room-map-forced', map=forced)
        ok = bridge.find(text='OK')
        if ok:
            bridge.activate(ok[0]['id'])
            time.sleep(6)
        note(event='host-lobby', mode=self.phase(bridge), in_session=bridge.query('return Network.SessionIsInSession()', timeout=8.0),
             ui=[(r['id'], r.get('text')) for r in bridge.ui_tree() if r.get('text')][:40])

    def start_match(self, bridges, host, members, note, seats=None):
        for name in members[1:]:
            found = self.wait(lambda n=name: [w for w in (bridges[n].find(text='READY') or bridges[n].find(text='Ready'))
                                              if w.get('enabled')], 120, note, 'ready-widget-' + name, bridges[name])
            note(event='ready-widget', member=name, found=[(w['id'], w.get('enabled')) for w in found])
            if seats and seats > len(members) and name == members[-1] and not os.environ.get('S7LAB_NO_FILL'):  # S7LAB_NO_FILL: leave the seats closed
                self.fill_open_slots(bridges[host], seats, note, humans=len(members))
                time.sleep(8)
                self.dump_state(bridges, note, 'after-ai')
                try:
                    found = self.wait(lambda n=name: [w for w in (bridges[n].find(text='READY') or bridges[n].find(text='Ready'))
                                                      if w.get('enabled')], 40, note, 'ready-widget-again-' + name, bridges[name])
                except SystemExit:
                    self.dump_state(bridges, note, 'ready-timeout')
                    raise
            bridges[name].activate(found[0]['id'])
            time.sleep(3)
        time.sleep(4)
        self.dump_state(bridges, note, 'after-ready')
        start = self.wait(lambda: [w for w in bridges[host].find(text='START') if w.get('enabled')], 90, note, 'start-enabled', bridges[host])
        self.dump_state(bridges, note, 'before-start')
        note(event='start-widget', found=[(w['id'], w.get('enabled')) for w in start])
        bridges[host].activate(start[0]['id'])

    def wait_world(self, bridges, members, note, broker=None):
        """Wait for the map in every game (4 minutes at most), then sample 70 s of the match: broker counters and in-map state."""
        def texts(bridge, needle):
            try:
                return [r.get('text') for r in bridge.ui_tree() if needle in (r.get('text') or '')][:4]
            except Exception:
                return None

        def counters():
            if broker is None:
                return {}
            try:
                return dict(ready=len(broker.members), roster_sent=getattr(broker, 'roster_sent', None), rejections=broker.rejections,
                            relayed=getattr(broker, 'relayed', None),
                            world=str(broker.world_summary())[:400] if hasattr(broker, 'world_summary') else None)
            except Exception as error:
                return dict(counters_error=str(error)[:80])
        reached = False
        for _ in range(40):
            time.sleep(6)
            state = {}
            for n in members:
                try:
                    state[n] = bridges[n].in_map()
                except Exception as error:  # a loading game does not answer the bridge
                    state[n] = 'loading' if 'No bridge answer' in str(error) else str(error)[:40]
            note(event='world-wait', in_map=state, neo=texts(bridges[members[0]], 'NEO'), **counters())
            if _ in (0, 1, 3, 8):
                self.dump_state(bridges, note, f'wait-{_}')
            if _ % 4 == 0:
                for n in members:
                    try:
                        note(event='ui', member=n, texts=[(r['id'], (r.get('text') or '')[:60], r.get('enabled')) for r in bridges[n].ui_tree() if r.get('text')][:30])
                    except Exception as error:
                        note(event='ui', member=n, error=str(error)[:60])
            if all(value is True for value in state.values()):
                reached = True
                break
        if reached:
            for _ in range(7):
                time.sleep(10)
                note(event='played', in_map={n: bridges[n].in_map() for n in members}, **counters())

    DUMP = ('Network.InNetworkMode()', 'Network.IsHost()', 'Network.SessionIsInSession()', 'Network.IsLoggedIn()',
            'Network.GetLocalPlayerSlot()', 'Network.GetNbPlayerSlots()', 'Network.GetMap()', 'Network.GetMapForgeTemplateName()',
            'Network.GetGameMode()', 'Network.GetIsTeams()', 'Network.GetIsCoop()', 'Network.IsQuickMatch()',
            *[f'Network.GetPlayerSlotState({i})' for i in range(0, 10)],
            'map.FilePath()', 'Game.InMapMode()')

    def dump_state(self, bridges, note, tag):
        for n, bridge in bridges.items():
            state = {}
            for expression in self.DUMP:
                try:
                    state[expression] = bridge.eval(expression, timeout=6)
                except Exception as error:
                    state[expression] = 'ERR ' + str(error).replace(chr(10), ' ')[:50]
            for command in ('mode', 'room-map', 'room-capacity', 'room-players', 'room-configured', 'room-ready-action', 'room-all-ready',
                            'room-start-capture', 'room-sync-teams', 'room-teams-confirmed', 'room-setup-confirmed', 'room-world-state',
                            'room-ai-configured', 'room-saved-state', 'network-state', 'phase', 'room-diag'):
                try:
                    state['console:' + command] = bridge.eval(f'UI.WriteToConsole("weplay-crossplay-v1:{command}")', timeout=6)
                except Exception as error:
                    state['console:' + command] = 'ERR ' + str(error).replace(chr(10), ' ')[:50]
            note(event='dump', tag=tag, member=n, state=state)

    AI_CHUNK = """
local N, M = Network, MapSetup
local states = N.Services.SessionConfig.PlayerSlotState
local humans, seats, difficulty, only = %d, %d, %d, %d
local players = M.GetActivePlayers(true)
if _G.type(players) ~= 'table' or #players ~= seats then return 'layout:' .. _G.tostring(players and #players) end
local profiles, known = {}, {}
for _, row in _G.ipairs(M.GetAINamesListSorted()) do
  local id = _G.type(row) == 'table' and row.profileID
  if id and not known[id] then
    known[id] = true
    profiles[#profiles + 1] = id
    if #profiles == seats - humans then break end
  end
end
if #profiles ~= seats - humans then return 'profiles:' .. #profiles end
for slot = only, only do
  local profile = profiles[slot - humans]
  M.SetProfileID(slot, profile)
  M.SetAIDifficultyLevelByPlayerID(players[slot], difficulty)
  M.SetAIPeacefulFlagByPlayerID(players[slot], false)
  N.SetPlayerSlotState(slot, states.CPU)
  N.SetAIPlayerProfileID(slot, profile)
end
return 'requested'
"""

    def fill_open_slots(self, bridge, count, note, humans=2):
        """After every human joined: the host gives each remaining seat an AI through the original host AI APIs (as the Gold pair roster does)."""
        def states():
            return [int(bridge.eval(f'Network.GetPlayerSlotState({i})')) for i in range(1, count + 1)]
        time.sleep(3)
        note(event='slots', stage='before', states=states())
        for slot in range(humans + 1, count + 1):  # one seat at a time, as the original chooser dialog adds them
            try:
                note(event='ai-requested', slot=slot, result=bridge.call(self.AI_CHUNK % (humans, count, 2, slot), timeout=20))
            except Exception as error:
                note(event='ai-requested', slot=slot, error=str(error)[:200])
            deadline = time.monotonic() + 30
            time.sleep(3)
            while time.monotonic() < deadline:
                try:
                    if bridge.eval('UI.WriteToConsole("weplay-crossplay-v1:room-configured")') == '1' and states()[slot - 1] == 4:
                        break
                except Exception:
                    pass
                time.sleep(1)
            note(event='slots', stage=f'seat-{slot}-done', states=states())
        time.sleep(3)
        note(event='slots', stage='after', states=states())

    def set_ai_for_open_slots(self, bridge, note):
        """Four-player map with two humans: the two other seats are set to "Against computer" (not closed)."""
        rows = bridge.ui_tree()
        against = [r for r in rows if 'Against' in (r.get('text') or '') and r.get('enabled')]
        opens = {r['id'] for r in rows if 'Open' in (r.get('text') or '')}
        chosen = [r for r in against if r['id'] + 3 in opens]
        note(event='ai-slots', against=[r['id'] for r in against], open=sorted(opens), chosen=[r['id'] for r in chosen])
        for row in chosen[:2]:
            bridge.activate(row['id'])
            time.sleep(2)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--repo', required=True)
    parser.add_argument('--lab', required=True)
    parser.add_argument('--copies-from', help='use the installed instances of a release stage (<dir>/1,2,3) instead of the lab copies')
    parser.add_argument('--package', help='package folder matching the instances (default: the stage built from this tree)')
    parser.add_argument('--prepare', action='store_true')
    parser.add_argument('--dry', action='store_true')
    parser.add_argument('--policy', action='store_true')
    parser.add_argument('--case', choices=sorted(CASES))
    args = parser.parse_args()
    lab = Lab(args)
    if args.prepare:
        lab.prepare(args.dry)
    elif args.policy:
        lab.policy()
    elif args.case:
        lab.run(args.case)
    else:
        parser.error('one of --prepare, --policy, --case')


if __name__ == '__main__':
    main()
