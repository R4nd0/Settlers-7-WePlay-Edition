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
import os
import shutil
import statistics
import struct
import subprocess
import sys
import threading
import time
import uuid
from pathlib import Path

from . import on12_background_pacing, pacing
from .s7_lua_bridge import Bridge
from .s7_measure import ROOT, live, wait_until, warm
from .s7_play import frame_generation, publish

SOURCE = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(SOURCE / 'tools/installer'), str(SOURCE / 'tools/offline-ui')]

COUNTERS = ('presents', 'fg_presents', 'fg_hudless_presents', 'fg_timeouts', 'fg_failures', 'reconstruction_applied', 'reconstruction_fallbacks',
            'fg_off_frames', 'fg_resets', 'limiter_frames', 'limiter_late', 'taa_skipped_frames', 'jitter_held_frames', 'pacing_camera_changes')
PRESENTMON = 'perf-tools-20261126/PresentMon-2.6.0-x64.exe'
# name: generation, pacing (0 SDK spin, 1 hybrid sleep), swap latency, camera moves
VARIANTS = {'fg-shipped-pan': (1, 1, 1, True), 'fg-shipped-still': (1, 1, 1, False), 'fg-spin-pan': (1, 0, 1, True),
            'fg-unbounded-pan': (1, 1, 0, True), 'fg-off-pan': (0, 1, 1, True),
            'fg-off-still': (0, 1, 1, False)}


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
            entry.update(even=round(max(periods.values()) / len(shown), 3), displayed=len(shown), not_displayed=len(chain) - len(shown),
                         displayed_ms=dict(median=round(statistics.median(shown), 2), sd=round(statistics.pstdev(shown), 2), p5=percentile(shown, .05), p95=percentile(shown, .95)),
                         refreshes_per_frame={str(k): round(v / len(shown), 3) for k, v in sorted(periods.items()) if v / len(shown) >= .005})
        result.append(entry)
    return result


def limited(host, generation, pacing, latency, fps, phase, queue=2):
    """v5 command: frame generation plus the host's own frame limiter."""
    sequence = live(host)['fg_sequence'] + 1
    publish(host, 'on12-frame-generation.private.command',
            struct.pack('<12I', 48, 5, sequence, generation, 1, pacing, 0, queue, latency, 1, fps, phase))


def world_open(bridge):
    """A save really runs: play camera exists and no message box is on screen.

    Game.InMapMode() is no such test: it is already true on the loading screen
    and stays true when a message box has aborted the load.
    One load per start: after a third or fourth load in the same session this
    was seen true while the loading screen was still up. Combine it with
    world_drawn(), and load only once where a capture must be certain."""
    state = answer(bridge, """
        local box = false
        for id, w in pairs(ui.widgetList) do
          if type(w) == 'table' and type(w.content) == 'string' and UI.WidgetIsValid(id) and UI.WidgetIsVisible(id)
              and string.gsub(string.gsub(w.content, '{.-}', ''), '%s', '') == 'OK' then box = true end
        end
        return {menu = state.currentMode ~= 2, created = focalizer.created == true, mode = focalizer.mode, box = box,
                x = focalizer.lookAt.x, y = focalizer.lookAt.y}""")
    return state if playable(state) else None


def world_drawn(host, seconds=2):
    """The host keeps drawing skinned units and reconstructing frames."""
    first = live(host)
    time.sleep(seconds)
    last = live(host)
    return all(last[k] > first[k] for k in ('automatic_skinned_draws', 'reconstruction_applied'))


def answer(bridge, code):
    lost = False
    for _ in range(20):
        try:
            return bridge.query(code)
        except PermissionError:  # the bridge can still hold its answer file open for a moment
            time.sleep(.05)
        except TimeoutError:  # one request was lost right after a sweep; a dead game fails again
            if lost:
                raise
            lost = True
    raise TimeoutError('No readable bridge answer.')


def playable(state):
    return (state.get('menu') is False and state.get('created') is True and (state.get('mode') or 0) != 0 and state.get('box') is False
            and bool(state.get('x') or state.get('y')))


class Pan(threading.Thread):
    """Camera sweep around a map point; the game eases between the steps."""
    def __init__(self, bridge, centre, reach=4000, seconds=4.0):
        super().__init__(daemon=True)
        self.bridge, self.centre, self.reach, self.seconds, self.ended, self.error, self.last = bridge, centre, reach, seconds, threading.Event(), None, None

    def run(self):
        start = time.monotonic()
        x, y = self.centre
        try:
            while not self.ended.wait(0.03):
                phase = ((time.monotonic() - start) / self.seconds + .5) % 2
                offset = (2 * (2 - phase if phase > 1 else phase) - 1) * self.reach
                try:
                    result = self.bridge.run(f'focalizer.setLookAt({x + offset:.0f}, {y:.0f}) focalizer.alpha=0.8')
                    self.last = result['status'], result['value']
                except PermissionError:
                    pass  # the bridge can still hold its answer file open for a moment
        except Exception as error:
            self.error = f'{type(error).__name__}: {error}'


def record(presentmon, directory, name, seconds):
    output = directory / f'{name}.csv'
    session = 'S7Cadence-' + uuid.uuid4().hex
    line = [str(presentmon), '--process_name', 'Settlers7R.exe', '--process_name', 'on12_reconstruction_worker.exe',
            '--timed', str(seconds), '--terminate_after_timed', '--no_console_stats', '--no_track_input', '--track_frame_type',
            '--session_name', session, '--output_file', str(output), '--v2_metrics']
    with (directory / f'{name}.log').open('wb') as log:
        subprocess.run(line, stdout=log, stderr=subprocess.STDOUT, timeout=seconds + 30, creationflags=subprocess.CREATE_NO_WINDOW)
    return output


def profile_state(root):
    folder = root / 'LocalData/ProfileRoot'
    return {p.relative_to(folder).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in folder.rglob('*') if p.is_file() and (p.suffix == '.s7s' or p.name in ('Options.ini', 'Profiles.xml'))}


def layout(root):
    """(edition, executable) of a test copy. Gold has another folder layout; an unknown copy raises."""
    import platform_standalone
    value, executable, _ = platform_standalone.load(root)
    return value['edition'], executable


def start_gold(root, arguments, renderer, started, extra=None):
    """Gold has no local service: the launcher starts it directly, and so does this. Gives its exit code.
    extra: DXVK_ variables of this start; those of the calling shell never reach the game."""
    import platform_standalone
    inherited = {name: value for name, value in os.environ.items()
                 if not name.upper().startswith(('DXVK_', 'WEPLAY_'))}
    game = platform_standalone.launch(root, environment={**inherited, **(extra or {})}, arguments=arguments, renderer=renderer)
    try:
        started(game)
        return game.wait(close=False)
    finally:
        if game.poll() is not None:
            game.close()


class Game(threading.Thread):
    """One regular launcher start of the copy with the On12 renderer."""
    def __init__(self, root, payload, case, size, upscale, frame_limit, pin=None, remaster_data=False):
        super().__init__(daemon=True)
        import display_settings
        import on12_pipeline
        self.case, self.code, self.error, self.pid = case, None, None, None
        files = on12_pipeline.payload(None, directory=payload, qualified={pin} if pin else None)
        self.limiter = files['_limiter']
        if not self.limiter:  # payload with dxwrapper's fixed cap
            ini = on12_pipeline.dxwrapper_ini().replace(b'LimitPerFrameFPS=60', b'LimitPerFrameFPS=%d' % frame_limit)
            on12_pipeline.dxwrapper_ini = lambda limiter=False: ini
        probe = on12_pipeline.compatibility(files)
        if not probe['ok']:
            raise ValueError('on12_incompatible_' + probe['stage'])
        self.edition, self.executable = layout(root)
        displays = display_settings.enumerate_displays()
        device = next(d for d in displays if d['primary'])['device']
        display_settings.prepare_windowed(root)
        self.arguments = ('-vSynch',) + tuple(display_settings.game_arguments(
            dict(device=device, width=size[0], height=size[1], mode='windowed'), displays))
        self.session = on12_pipeline.Session(root, self.executable, files, dict(frame_generation='on', upscale=upscale, remaster='off'), size,
                                             on12_pipeline.scene_inputs(root, files, python=sys.executable, remaster_data=remaster_data),
                                             remaster_data=remaster_data)
        self.root = root

    def started(self, game):
        path = self.executable
        self.pid = game.pid
        (self.case / 'owned.private.json').write_text(json.dumps(dict(
            pid=game.pid, path=str(path), sha256=hashlib.sha256(path.read_bytes()).hexdigest())))

    def run(self):
        if self.edition == 'gold':
            try:
                self.code = start_gold(self.root, self.arguments, ('on12', self.session), self.started)
            except Exception as error:
                self.error = f'{type(error).__name__}: {error}'
            return
        import launch_local
        spawn = launch_local.spawn_game
        launch_local.spawn_game = lambda root, _, environment, **options: spawn(root, self.arguments, environment, **options)
        server = self.root / 'Server/S7Patcher.dll'
        try:
            self.code = launch_local.run(argparse.Namespace(
                bundle=str(self.root), dotnet=str(self.root / 'Runtime/dotnet/dotnet.exe'), server=str(server), launch_game=True,
                local_connect_probe=True, choose_graphics=False, renderer=('on12', self.session), game_startup=self.started))
        except Exception as error:
            cause = error.__cause__
            self.error = f'{type(error).__name__}: {error}' + (f' <- {type(cause).__name__}: {cause}' if cause else '')


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--output', type=Path, required=True, help='fresh case directory below work/')
    p.add_argument('--bundle', type=Path, required=True, help='separate test copy with its network filter installed')
    p.add_argument('--payload', type=Path, required=True)
    p.add_argument('--payload-pin', help='manifest SHA-256 of an own test payload that is not qualified for release')
    p.add_argument('--bridge-build', type=Path, help='default: <work>/lua-bridge-build-20261201-claude-05')
    p.add_argument('--work', type=Path, default=ROOT / 'work', help='private work folder (of the main checkout)')
    p.add_argument('--save', default='68')
    p.add_argument('--variant', action='append', choices=VARIANTS)
    p.add_argument('--view', type=float, nargs=2, help='map point to look at (default: the view of the save)')
    p.add_argument('--seconds', type=int, default=10)
    p.add_argument('--refresh', type=float, required=True, help='refresh rate of the display the window is on')
    p.add_argument('--frame-limit', type=int, default=60, help='dxwrapper cap; only for payloads without their own limiter')
    p.add_argument('--fps', type=int, action='append', help='frame rates the limiter should aim at (own limiter, default 60)')
    p.add_argument('--phase', type=int, action='append', help='release points in thousandths of a refresh (own limiter, default 100)')
    p.add_argument('--queue', type=int, choices=(1, 2), default=2, help='frames in flight to the worker')
    p.add_argument('--repeat', type=int, default=1)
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
    presentmon = pacing.telemetry.validate_presentmon(work / PRESENTMON)  # signature check, slow: once per run
    before_profile = profile_state(root)
    report = dict(format='s7-fg-cadence-v2', refresh_hz=args.refresh, frame_limit=args.frame_limit, upscale=args.upscale,
                  size=list(args.size), captures={})
    game = Game(root, args.payload.resolve(), case, tuple(args.size), args.upscale, args.frame_limit, args.payload_pin)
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
        wait_until(lambda: bridge.eval('state.currentMode == 1 and focalizer.created == true', 5), 90, 'main menu', poll=1, abort=ended)
        bridge.load_save(int(args.save) if args.save.isdigit() else args.save)
        world = wait_until(lambda: world_open(bridge), 60, 'open world (no message box, play camera active)', poll=1, abort=ended)
        centre = tuple(args.view) if args.view else (world['x'], world['y'])
        report['view'] = [round(v) for v in centre]
        report['load_seconds'] = round(time.monotonic() - started, 1)
        for _ in range(6):  # reject reasons right after the world opened
            state = live(host)
            print(json.dumps({k: state.get(k) for k in ('presents', 'temporal_reject_reason', 'taa_skipped_frames', 'reconstruction_applied', 'automatic_projection_applied',
                              'jitter_suspended_frames', 'automatic_skinned_draws', 'fg_presents')}), flush=True)
            time.sleep(4)
        wait_until(lambda: warm(host), 110, 'warm scene', abort=ended)
        plan = [(name, fps, phase, turn) for turn in range(args.repeat) for name in args.variant or VARIANTS
                for fps in (args.fps or [60] if game.limiter else [None]) for phase in (args.phase or [100] if game.limiter else [None])]
        for variant, fps, phase, turn in plan:
            name = variant + (f'-{fps}-p{phase}' if game.limiter else '') + (f'-{turn + 1}' if args.repeat > 1 else '')
            command = ((lambda mode, spin, latency: limited(host, mode, spin, latency, fps, phase, args.queue)) if game.limiter else
                       (lambda mode, spin, latency: frame_generation(host, mode, True, spin, 0, args.queue, latency)))
            # Every variant starts from the same view.
            answer(bridge, f'focalizer.setLookAt({centre[0]:.0f}, {centre[1]:.0f}) focalizer.alpha=0.8 return true')
            if not (world_drawn(host) and world_open(bridge)):
                raise RuntimeError('The world is not open; no capture.')
            generation, spin_or_sleep, latency, moving = VARIANTS[variant]
            # Pacing and latency apply from a new binding: unbind first.
            if live(host).get('fg_ready'):
                command(0, spin_or_sleep, latency)
                wait_until(lambda: live(host).get('fg_ready') is False, 30, 'worker released the window', abort=ended)
            if generation or game.limiter:
                command(generation, spin_or_sleep, latency)
            if generation:
                wait_until(lambda: live(host).get('fg_ready') is True, 30, name, abort=ended)
            pan = Pan(bridge, centre) if moving else None
            if pan:
                pan.start()
            time.sleep(3)
            before, before_time = live(host), time.monotonic()
            output = record(presentmon, case, name, args.seconds)
            after, after_time = live(host), time.monotonic()
            if pan:
                pan.ended.set()
                pan.join(20)
            if not (world_drawn(host) and world_open(bridge)):
                raise RuntimeError('The world closed during the capture.')
            frames = after['presents'] - before['presents']
            report['captures'][name] = dict(camera_moving=moving, game_fps=round(frames / (after_time - before_time), 1),
                                            chains=summarize(output, args.refresh), pan_error=pan.error if pan else None, pan_last=pan.last if pan else None,
                                            camera_moved=after['pacing_camera_changes'] - before['pacing_camera_changes'] >= .9 * frames,
                                            limiter={k: v for k, v in after.items() if k.startswith('limiter_')}, rejects=after.get('temporal_rejects'),
                                            counters={k: after[k] - before[k] for k in COUNTERS if isinstance(after.get(k), int) and isinstance(before.get(k), int)})
            (case / f'{name}.live.json').write_text(json.dumps(after))
            print(json.dumps({name: report['captures'][name]}), flush=True)
    except Exception as error:
        report['error'] = f'{type(error).__name__}: {error}'
        print(report['error'], flush=True)
        if host.exists():
            shutil.copytree(host, case / 'host-at-error')
    finally:
        for _ in range(6):  # a game that is still booting has no UI to quit yet
            if not game.is_alive() or not game.pid:
                break
            try:
                bridge.quit()
                game.join(30)
            except Exception as error:
                report['quit_error'] = f'{type(error).__name__}: {error}'
                game.join(10)
        if game.is_alive() and game.pid:
            # Our own test process, still held by the launcher thread: end it so
            # that the launcher restores the copy instead of leaving it staged.
            report['terminated'] = True
            subprocess.run(['taskkill', '/PID', str(game.pid), '/F'], capture_output=True)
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
