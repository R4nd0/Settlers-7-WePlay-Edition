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
            stream.write(json.dumps(dict(t=round(time.time(), 3), kind=kind, **values), default=str) + '\n')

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


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('repo', 'root', 'package', 'log'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--pid', type=int, required=True)
    parser.add_argument('--address', required=True)
    parser.add_argument('--prefix', type=int, default=24)
    parser.add_argument('--name', required=True)
    parser.add_argument('--consent', required=True, help='late-join:yes[:N][:lan] or late-join:no')
    args = parser.parse_args()
    sys.path.insert(0, str(args.repo / 'tools/installer'))
    import crossplay_content
    import crossplay_lan
    import crossplay_late_join
    import ingame_directory
    from lobby_directory import LanInterface

    class Everything(set):
        def __contains__(self, item):
            return True
    crossplay_content.APPROVED_DIGESTS = Everything()
    interface = LanInterface(args.address, args.prefix, 'LabLAN')
    crossplay_lan._enumerate = lambda: [interface]
    args.log.mkdir(parents=True, exist_ok=True)
    backend = Backend(args.package, args.consent, args.log / (args.name + '.jsonl'), None)
    manifest = backend.package_manifest()
    digest = crossplay_content.package_catalog(backend.package, manifest).digest.hex()
    listener = crossplay_lan.Listener(own=crossplay_lan.local_addresses).start()
    bridge = ingame_directory.Bridge(args.root, None, {digest}, lan_rows=listener.rows).start()
    game = Game(args.pid)

    def watch(owner, service):
        """Lab: log the host room's view every 3 s (members, rejections, roster, service failure)."""
        import threading

        def loop():
            while game.poll() is None:
                try:
                    broker = owner.room.broker if getattr(owner, 'room', None) is not None else None
                    backend.emit('room_watch', members=sorted(broker.members) if broker else None,
                                 rejections=getattr(broker, 'rejections', None), roster_sent=getattr(broker, 'roster_sent', None),
                                 failure=str(getattr(service, 'failure', None)), state=getattr(owner.roster, 'state', None),
                                 world=str(broker.world_summary())[:400] if broker and getattr(broker, 'roster_sent', False) else None)
                except Exception as error:
                    backend.emit('room_watch_error', error=repr(error)[:200])
                time.sleep(3)
        threading.Thread(target=loop, daemon=True, name='lab-room-watch').start()
    original = crossplay_late_join.Steps.open_host_lan

    def traced(self, *a, **k):
        result = original(self, *a, **k)
        watch(result[0], result[1])
        return result
    crossplay_late_join.Steps.open_host_lan = traced
    join = crossplay_late_join.LateJoin(backend, args.root, game, bridge, name=args.name,
                                        steps=crossplay_late_join.Steps(backend, args.root, listener)).start()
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
    main()
