"""Lab only: the launcher side of one LAN participant next to a plain game (no UI, no consent dialog).

It runs the real pieces a launcher runs next to a plain game - the directory bridge with the LAN listener,
`crossplay_late_join.LateJoin` and `Steps` (join or create over the LAN transport) - bound to one explicit LAN
address, and answers the consent question itself. The game is started and driven by the lab scripts (Lua bridge widget
ids); this script only needs its process id and its game copy root.

Lab-only differences from the product, on purpose and visible here:
* the LAN interface is the given address (the product enumerates adapters through the Windows helper);
* the catalog digest is accepted without being in APPROVED_DIGESTS (the new digest is not approved yet).

  python -I lan_participant.py --repo <worktree> --root <game copy> --package <App\\Package> --pid <game pid>
         --address <LAN address> --prefix 24 --name LabHost --consent late-join:yes:lan --log <dir>

Consent for the host: `late-join:yes:<humans>:lan` (answer to "Create lobby"); for the guest: `late-join:yes`.
The log directory receives `<name>.jsonl` with every backend event (no secrets). Stops when the game exits.
"""
import argparse
import ctypes
import json
import os
from pathlib import Path
import sys
import time


class Game:
    """poll() like subprocess.Popen for a process id started by someone else."""
    def __init__(self, pid):
        kernel = ctypes.windll.kernel32
        kernel.OpenProcess.restype = ctypes.c_void_p
        self.handle = kernel.OpenProcess(0x100000 | 0x1000, False, pid)  # SYNCHRONIZE | QUERY_LIMITED_INFORMATION
        if not self.handle:
            raise SystemExit('process not found: %d' % pid)

    def poll(self):
        return None if ctypes.windll.kernel32.WaitForSingleObject(ctypes.c_void_p(self.handle), 0) == 0x102 else 0


class Backend:
    def __init__(self, package, answer, log, state):
        self.package, self.answer, self.log, self.state = Path(package), answer, log, state
        self.app = self.package.parent
        self.asked = False

    def emit(self, kind, **values):
        if kind == 'warning':  # lab: say where it came from (the product reports the code only)
            import traceback
            values['trace'] = traceback.format_exc()[-1500:]
        with self.log.open('a', encoding='utf-8') as stream:
            stream.write(json.dumps(dict(values, ts=round(time.time(), 3), kind=kind), default=str) + '\n')

    def progress(self, *args, **kwargs):
        return None

    def package_manifest(self):
        import install
        return install.package_manifest(self.package)

    def read(self, path, default):
        try:
            return json.loads(Path(path).read_bytes())
        except (OSError, ValueError):
            return default

    def lobby_command(self):
        if self.asked:
            return None
        self.asked = True
        return self.answer


def run_seat(args, backend, listener, manifest, watch=lambda owner, service: None):
    """A launcher-started seat: join the first open LAN lobby, start the game with the room binding (the path a joining
    player takes without a running game; also the only way to run a second History game on this PC)."""
    import crossplay_content
    import crossplay_late_join
    import graphics_choice as choice
    import platform_standalone
    resources = []
    steps = crossplay_late_join.Steps(backend, args.root, listener)
    if args.host_seat:
        from crossplay_lobby import ROOM_MAPS, map_seats
        path = ROOM_MAPS[args.map_index]
        owner, service, overlay = steps.open_host_lan(args.name, map_seats(path), resources, lambda: True, map_path=path)
        # A launcher-started seat is joinable from the start (an in-game lobby is announced once its game took the room).
        steps.publish(service)
        backend.emit('host_seat_lobby', map=path, seats=map_seats(path))
        watch(owner, service)
    else:
        deadline = time.monotonic() + 240
        row = None
        while row is None and time.monotonic() < deadline:
            row = next((r for r in listener.rows() if r['state'] == 'open' and r['free_slots'] > 0), None)
            time.sleep(1)
        if row is None:
            backend.emit('seat_failed', reason='no open LAN lobby seen')
            return 2
        backend.emit('seat_row', row=row['id'], title=row['title'], players=row['players'], capacity=row['capacity'])
        owner, service, overlay = steps.open_lan(row['id'], args.name, resources, lambda: True)
    binding, runtime = service.next_start(lambda: None)
    backend.emit('seat_bound', slot=binding.slot)
    catalog = crossplay_content.package_catalog(backend.package, manifest)
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith(('DXVK_', 'S7_', 'WEPLAY_'))}
    env = choice.saved_launch_environment(args.root, env, renderer='dxvk')
    arguments = tuple(choice.game_arguments(args.root, renderer='dxvk')) + ('-noMapInMainMenu', '-width', '1024', '-height', '768',
                                                                         '-x', args.x, '-y', args.y)
    attached = [False]

    def attach(game):
        runtime.attach(game)
        if not attached[0]:
            attached[0] = True
            service.launched(True)
    options = None
    if binding.edition == 1:
        import gold_graphics
        options = gold_graphics.launch_options(args.root)
    game = platform_standalone.launch(args.root, environment=env, arguments=arguments, graphics_options=options,
                                      crossplay=binding, crossplay_catalog=catalog, on_initialized=attach)
    (args.log / (args.name + '.pid')).write_text(str(game.pid))
    backend.emit('seat_game_started', pid=game.pid)
    try:
        while game.poll() is None:
            time.sleep(1)
    finally:
        for close in reversed(resources):
            try:
                close()
            except Exception:
                pass
        service.close()
        backend.emit('participant_stopped')
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('repo', 'root', 'package', 'log'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--pid', type=int, default=0)
    parser.add_argument('--seat', action='store_true', help='no plain game: join the first LAN lobby seen and start the game with the seat (launcher-started seat)')
    parser.add_argument('--host-seat', action='store_true', help='with --seat: create the LAN lobby and start the HOST game with the room binding (launcher-started host)')
    parser.add_argument('--map-index', type=int, default=0)
    parser.add_argument('--loopback', action='store_true', help='lab: 127.0.0.N addresses and unicast announcements (tools/lan_lab/lan_loopback.py)')
    parser.add_argument('--listen-port', type=int, default=0)
    parser.add_argument('--announce-ports', default='')
    parser.add_argument('--x', default='460')
    parser.add_argument('--y', default='100')
    parser.add_argument('--address', required=True)
    parser.add_argument('--prefix', type=int, default=24)
    parser.add_argument('--name', required=True)
    parser.add_argument('--consent', required=True, help='late-join:yes[:N][:lan] or late-join:no')
    args = parser.parse_args()
    sys.path.insert(0, str(args.repo / 'tools/installer'))
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import lab_disguise
    lab_disguise.apply()
    import crossplay_content
    import crossplay_lan
    import crossplay_late_join
    import ingame_directory
    from lobby_directory import LanInterface

    class Everything(set):
        def __contains__(self, item):
            return True
    crossplay_content.APPROVED_DIGESTS = Everything()
    if args.loopback:
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        import lan_loopback
        lan_loopback.enable()
        ports = [int(item) for item in args.announce_ports.split(',') if item]
        crossplay_lan.Announcer._send = lan_loopback.unicast_sender(ports)
    interface = LanInterface(args.address, args.prefix, 'LabLAN')
    crossplay_lan._enumerate = lambda: [interface]
    args.log.mkdir(parents=True, exist_ok=True)
    backend = Backend(args.package, args.consent, args.log / (args.name + '.jsonl'), None)
    manifest = backend.package_manifest()
    digest = crossplay_content.package_catalog(backend.package, manifest).digest.hex()
    listener = crossplay_lan.Listener(port=args.listen_port or crossplay_lan.ANNOUNCE_PORT, own=crossplay_lan.local_addresses).start()
    def watch(owner, service):
        """Lab: log the host room's view every 3 s (members, rejections, roster, service failure)."""
        import threading

        def loop():
            while True:
                try:
                    broker = owner.room.broker if getattr(owner, 'room', None) is not None else None
                    backend.emit('room_watch', members=sorted(broker.members) if broker else None,
                                 humans=len(owner.roster.members), locked=getattr(broker, 'locked', None),
                                 rejections=getattr(broker, 'rejections', None), roster_sent=getattr(broker, 'roster_sent', None),
                                 failure=str(getattr(service, 'failure', None)), state=getattr(owner.roster, 'state', None),
                                 world=str(broker.world_summary())[:400] if broker and hasattr(broker, 'world_summary') else None,
                                 relayed=getattr(broker, 'relayed', None), connections=len(getattr(broker, 'connections', {}) or {}))
                except Exception as error:
                    backend.emit('room_watch_error', error=repr(error)[:200])
                time.sleep(3)
        threading.Thread(target=loop, daemon=True, name='lab-room-watch').start()
    if args.seat:
        try:
            return run_seat(args, backend, listener, manifest, watch)
        except BaseException as error:
            import traceback
            backend.emit('seat_crash', error=repr(error)[:300], trace=traceback.format_exc()[-2500:])
            raise
    bridge = ingame_directory.Bridge(args.root, None, {digest}, lan_rows=listener.rows).start()
    game = Game(args.pid)

    original = crossplay_late_join.Steps.open_host_lan

    def traced(self, *a, **k):
        result = original(self, *a, **k)
        watch(result[0], result[1])
        return result
    crossplay_late_join.Steps.open_host_lan = traced
    # Since dev.13 "Create lobby" always opens a public lobby (EasyTier overlay + directory). Two overlays cannot run on one
    # PC, so the lab serves the same open-seat lobby over the LAN transport on its loopback address: everything after the
    # overlay (seats, room lock, broker, room channel) is the product code path.
    crossplay_late_join.Steps.open_host = lambda self, *a, **k: self.open_host_lan(*a, **k)
    # The late join no longer asks through the launcher: the lab's --consent stands for the remembered permission.
    join = crossplay_late_join.LateJoin(backend, args.root, game, bridge, name=args.name,
                                        steps=crossplay_late_join.Steps(backend, args.root, listener),
                                        settings=lambda: (args.consent.startswith('late-join:yes'), ''),
                                        remember_restart=lambda: None).start()
    backend.emit('participant_ready', address=args.address, catalog=digest[:12], consent=args.consent)
    try:
        while game.poll() is None:
            time.sleep(1)
    finally:
        join.close()
        bridge.close()
        listener.close()
        backend.emit('participant_stopped')


if __name__ == '__main__':
    raise SystemExit(main())
