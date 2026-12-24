r"""Display cadence of the shipped On12 frame-generation path (PresentMon on the worker).

Starts a separate test copy through the launcher's own On12 path (offline-ui
launch_local + on12_pipeline.Session with a qualified payload), windowed, loads
a save, moves the camera and records, per variant, the presents of the game and
of the worker that owns the swap chain. Reported are the display intervals in
refresh periods: a smooth sequence shows one value, judder shows a mixture.
The copy's profile is backed up first and compared afterwards.

    python -m tools.graphics_lab.s7_fg_cadence --bundle work/<copy> \
        --payload <package>/Payload/On12 --refresh 180 --output work/fg-cadence-<date>-01

--frame-limit replaces the launcher's 60 fps cap in this process only.
"""
import argparse
import collections
import csv
import hashlib
import json
import shutil
import statistics
import subprocess
import sys
import threading
import time
import uuid
from pathlib import Path

from . import on12_background_pacing, pacing
from .s7_lua_bridge import Bridge
from .s7_measure import ROOT, live, wait_until, warm
from .s7_play import frame_generation

SOURCE = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(SOURCE / 'tools/installer'), str(SOURCE / 'tools/offline-ui')]

COUNTERS = ('presents', 'fg_presents', 'fg_hudless_presents', 'fg_timeouts', 'fg_failures', 'reconstruction_applied', 'reconstruction_fallbacks',
            'temporal_skipped', 'jitter_held_frames', 'pacing_camera_changes')
PRESENTMON = 'perf-tools-20261126/PresentMon-2.6.0-x64.exe'
# name: generation, pacing (0 SDK spin, 1 hybrid sleep), swap latency, camera moves
VARIANTS = {'fg-shipped-pan': (1, 1, 1, True), 'fg-shipped-still': (1, 1, 1, False), 'fg-spin-pan': (1, 0, 1, True),
            'fg-unbounded-pan': (1, 1, 0, True), 'fg-off-pan': (0, 1, 1, True)}


def number(row, key):
    try:
        return float(row[key])
    except (KeyError, TypeError, ValueError):
        return None


def percentile(values, share):
    ordered = sorted(values)
    return round(ordered[min(len(ordered) - 1, int(share * len(ordered)))], 2)


def summarize(path, refresh_hz):
    """One entry per swap chain with at least 100 presents."""
    with open(path, encoding='utf-8-sig', newline='') as source:
        rows = list(csv.DictReader(source))
    chains = collections.defaultdict(list)
    for row in rows:
        chains[row['Application'], row['ProcessID'], row['SwapChainAddress']].append(row)
    result = []
    for (application, _, _), chain in chains.items():
        if len(chain) < 100:
            continue
        frame = [v for v in (number(r, 'FrameTime') for r in chain) if v is not None]
        shown = [v for v in (number(r, 'DisplayedTime') for r in chain) if v is not None]
        entry = dict(application=application, presents=len(chain), modes=dict(collections.Counter(r['PresentMode'] for r in chain)),
                     tearing=dict(collections.Counter(r['AllowsTearing'] for r in chain)), types=dict(collections.Counter(r.get('FrameType', '') for r in chain)),
                     present_ms=dict(median=round(statistics.median(frame), 2), p5=percentile(frame, .05), p95=percentile(frame, .95), p99=percentile(frame, .99)))
        if shown:
            periods = collections.Counter(round(v * refresh_hz / 1000) for v in shown)
            entry.update(displayed=len(shown), not_displayed=len(chain) - len(shown),
                         displayed_ms=dict(median=round(statistics.median(shown), 2), sd=round(statistics.pstdev(shown), 2), p5=percentile(shown, .05), p95=percentile(shown, .95)),
                         refreshes_per_frame={str(k): round(v / len(shown), 3) for k, v in sorted(periods.items()) if v / len(shown) >= .005})
        result.append(entry)
    return result


class Pan(threading.Thread):
    """Camera sweep between two map points; the game eases between the steps."""
    def __init__(self, bridge, points=((24000, 87000), (36000, 87000)), seconds=4.0):
        super().__init__(daemon=True)
        self.bridge, self.points, self.seconds, self.ended, self.error, self.last = bridge, points, seconds, threading.Event(), None, None

    def run(self):
        start = time.monotonic()
        try:
            while not self.ended.wait(0.03):
                phase = (time.monotonic() - start) / self.seconds % 2
                phase = 2 - phase if phase > 1 else phase
                (ax, ay), (bx, by) = self.points
                try:
                    result = self.bridge.run(f'focalizer.setLookAt({ax + (bx - ax) * phase:.0f}, {ay + (by - ay) * phase:.0f}) focalizer.alpha=0.8')
                    self.last = result['status'], result['value']
                except PermissionError:
                    pass  # the bridge can still hold its answer file open for a moment
        except Exception as error:
            self.error = f'{type(error).__name__}: {error}'


def record(presentmon, directory, name, seconds):
    output = directory / f'{name}.csv'
    session = 'S7Cadence-' + uuid.uuid4().hex
    line = [str(pacing.telemetry.validate_presentmon(presentmon)), '--process_name', 'Settlers7R.exe', '--process_name', 'on12_reconstruction_worker.exe',
            '--timed', str(seconds), '--terminate_after_timed', '--no_console_stats', '--no_track_input', '--track_frame_type',
            '--session_name', session, '--output_file', str(output), '--v2_metrics']
    with (directory / f'{name}.log').open('wb') as log:
        subprocess.run(line, stdout=log, stderr=subprocess.STDOUT, timeout=seconds + 30, creationflags=subprocess.CREATE_NO_WINDOW)
    return output


def profile_state(root):
    folder = root / 'LocalData/ProfileRoot'
    return {p.relative_to(folder).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in folder.rglob('*') if p.is_file() and (p.suffix == '.s7s' or p.name in ('Options.ini', 'Profiles.xml'))}


class Game(threading.Thread):
    """One regular launcher start of the copy with the On12 renderer."""
    def __init__(self, root, payload, case, size, upscale, frame_limit):
        super().__init__(daemon=True)
        import display_settings
        import on12_pipeline
        self.case, self.code, self.error, self.pid = case, None, None, None
        ini = on12_pipeline.dxwrapper_ini().replace(b'LimitPerFrameFPS=60', b'LimitPerFrameFPS=%d' % frame_limit)
        on12_pipeline.dxwrapper_ini = lambda: ini
        files = on12_pipeline.payload(None, directory=payload)
        probe = on12_pipeline.compatibility(files)
        if not probe['ok']:
            raise ValueError('on12_incompatible_' + probe['stage'])
        executable = root / 'Base/Bin/Settlers7R.exe'
        displays = display_settings.enumerate_displays()
        device = next(d for d in displays if d['primary'])['device']
        display_settings.prepare_windowed(root)
        self.arguments = ('-vSynch',) + tuple(display_settings.game_arguments(
            dict(device=device, width=size[0], height=size[1], mode='windowed'), displays))
        self.session = on12_pipeline.Session(root, executable, files, dict(frame_generation='on', upscale=upscale), size,
                                             on12_pipeline.scene_inputs(root, files, python=sys.executable))
        self.root = root

    def started(self, game):
        path = self.root / 'Base/Bin/Settlers7R.exe'
        self.pid = game.pid
        (self.case / 'owned.private.json').write_text(json.dumps(dict(
            pid=game.pid, path=str(path), sha256=hashlib.sha256(path.read_bytes()).hexdigest())))

    def run(self):
        import launch_local
        spawn = launch_local.spawn_game
        launch_local.spawn_game = lambda root, _, environment, **options: spawn(root, self.arguments, environment, **options)
        server = self.root / 'Server/S7Patcher.dll'
        try:
            self.code = launch_local.run(argparse.Namespace(
                bundle=str(self.root), dotnet=str(self.root / 'Runtime/dotnet/dotnet.exe'), server=str(server), launch_game=True,
                local_connect_probe=False, choose_graphics=False, renderer=('on12', self.session), game_startup=self.started))
        except Exception as error:
            cause = error.__cause__
            self.error = f'{type(error).__name__}: {error}' + (f' <- {type(cause).__name__}: {cause}' if cause else '')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--output', type=Path, required=True, help='fresh case directory below work/')
    p.add_argument('--bundle', type=Path, required=True, help='separate test copy with its network filter installed')
    p.add_argument('--payload', type=Path, required=True)
    p.add_argument('--bridge-build', type=Path, help='default: <work>/lua-bridge-build-20261201-claude-05')
    p.add_argument('--work', type=Path, default=ROOT / 'work', help='private work folder (of the main checkout)')
    p.add_argument('--save', default='68')
    p.add_argument('--variant', action='append', choices=VARIANTS)
    p.add_argument('--seconds', type=int, default=10)
    p.add_argument('--refresh', type=float, required=True, help='refresh rate of the display the window is on')
    p.add_argument('--frame-limit', type=int, default=60)
    p.add_argument('--upscale', choices=('native', 'quality', 'performance'), default='quality')
    p.add_argument('--size', type=int, nargs=2, default=(1280, 720))
    args = p.parse_args()
    root, case = args.bundle.resolve(), args.output.resolve()
    work = args.work.resolve()
    if work not in case.parents or case.exists() or work not in root.parents:
        p.error('Use a test copy and a fresh case directory below work/.')
    import launch_local
    import platform_standalone
    launch_local.verify_bundle(root)
    _, executable, _ = platform_standalone.load(root)
    if subprocess.run([str(root / platform_standalone.POLICY_FILE), 'check', str(executable)], capture_output=True, timeout=15).returncode:
        p.error('The copy has no network filter; this tool never asks for elevation.')
    case.mkdir()
    shutil.copytree(root / 'LocalData/ProfileRoot', case / 'profile-backup')
    before_profile = profile_state(root)
    report = dict(format='s7-fg-cadence-v2', refresh_hz=args.refresh, frame_limit=args.frame_limit, upscale=args.upscale,
                  size=list(args.size), captures={})
    game = Game(root, args.payload.resolve(), case, tuple(args.size), args.upscale, args.frame_limit)
    host = game.session.directory  # the host's live report and command files
    started = time.monotonic()
    game.start()
    ended = lambda: not game.is_alive()
    bridge = Bridge(case)
    try:
        wait_until(lambda: (case / 'owned.private.json').exists(), 90, 'game process', abort=ended)
        wait_until(lambda: bridge.inject(args.bridge_build or work / 'lua-bridge-build-20261201-claude-05'), 90, 'bridge injection', poll=2, abort=ended)
        wait_until(lambda: (bridge.live() or {}).get('state_present'), 90, 'UI Lua state', abort=ended)
        on12_background_pacing.set_background_pacing(case, True)
        bridge.load_save(int(args.save) if args.save.isdigit() else args.save)
        report['load_seconds'] = round(time.monotonic() - started, 1)
        for _ in range(6):  # reject reasons right after the world opened
            state = live(host)
            print(json.dumps({k: state.get(k) for k in ('presents', 'temporal_reject_reason', 'taa_skipped_frames', 'reconstruction_applied', 'automatic_projection_applied',
                              'jitter_suspended_frames', 'automatic_skinned_draws', 'fg_presents')}), flush=True)
            time.sleep(4)
        wait_until(lambda: warm(host), 110, 'warm scene', abort=ended)
        for name in args.variant or VARIANTS:
            generation, spin_or_sleep, latency, moving = VARIANTS[name]
            # Pacing and latency apply from a new binding: unbind first.
            if live(host).get('fg_ready'):
                frame_generation(host, 0, True, spin_or_sleep, 0, 2, latency)
                wait_until(lambda: live(host).get('fg_ready') is False, 30, 'worker released the window', abort=ended)
            if generation:
                frame_generation(host, generation, True, spin_or_sleep, 0, 2, latency)
                wait_until(lambda: live(host).get('fg_ready') is True, 30, name, abort=ended)
            pan = Pan(bridge) if moving else None
            if pan:
                pan.start()
            time.sleep(3)
            before = live(host)
            output = record(work / PRESENTMON, case, name, args.seconds)
            after = live(host)
            if pan:
                pan.ended.set()
                pan.join(20)
            report['captures'][name] = dict(chains=summarize(output, args.refresh), pan_error=pan.error if pan else None, pan_last=pan.last if pan else None,
                                            camera_moved=after['jitter_held_frames'] - before['jitter_held_frames'] < after['presents'] - before['presents'],
                                            counters={k: after[k] - before[k] for k in COUNTERS if isinstance(after.get(k), int) and isinstance(before.get(k), int)})
            (case / f'{name}.live.json').write_text(json.dumps(after))
            print(json.dumps({name: report['captures'][name]}), flush=True)
    except Exception as error:
        report['error'] = f'{type(error).__name__}: {error}'
        print(report['error'], flush=True)
        if host.exists():
            shutil.copytree(host, case / 'host-at-error')
    finally:
        if game.is_alive() and game.pid:
            try:
                bridge.quit()
            except Exception as error:
                report['quit_error'] = f'{type(error).__name__}: {error}'
        game.join(60)
        report.update(exit_code=game.code, launch_error=game.error, still_running=game.is_alive(), on12_reason=game.session.reason)
        if not game.is_alive():
            after_profile = profile_state(root)
            report['profile_changes'] = sorted(k for k in {*before_profile, *after_profile} if before_profile.get(k) != after_profile.get(k))
        (case / 'fg-cadence.json').write_text(json.dumps(report, indent=2))
    print(json.dumps({k: v for k, v in report.items() if k != 'captures'}), flush=True)
    return 1 if 'error' in report else 0


if __name__ == '__main__':
    sys.exit(main())
