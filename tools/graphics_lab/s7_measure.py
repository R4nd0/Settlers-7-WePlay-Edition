"""One command for an S7 graphics measurement, without mouse or keyboard input.

    python -m tools.graphics_lab.s7_measure --output work/<new-case> \
        --bridge-build work/lua-bridge-build-<date> \
        --variant colour:on --variant colour:off --repeat 2

Steps: start the isolated lab copy (tools.graphics_lab.on12_game) -> inject
the Lua bridge -> remove the inactive-window frame sleep -> load the save
through the UI's own Lua -> wait for a warm reconstruction -> restore the
recorded four-core budget -> per variant: switch, settle, 15 s PresentMon
capture (repeated) -> regular exit via system.exitApi() -> launcher
restoration result. Everything lands in <output>/s7-measure.json.

The game never needs focus. Captures are rejected (marked incomplete) if
the camera, scene or rendering state changes during them.
"""
import argparse
import ctypes as C
from ctypes import wintypes as W
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import time
import uuid

from . import on12_auto_motion, on12_background_pacing, on12_colour_control
from . import on12_pacing as pacing
from .s7_lua_bridge import Bridge

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_GAME = dict(
    bundle='work/sg24', dxwrapper_package='work/dxwrapper-20261126/release',
    runtime_build='work/on12-motion-upload-runtime-build-20261130-01',
    probe_build='work/on12-cooperative-probe-build-20261130-01',
    host_build='work/on12-static-host-build-20261201-claude-01',
    assets='work/on12-colour-scene-assets-20261201-02/motion-native-assets.private.bin',
    reactive_sources='work/on12-static-reactive-sources-20261201-claude-01/reactive-sources.private.bin',
    worker_build='work/on12-source-grid-worker-build-20261130-03',
    mode='fsr41', original_aa='off', width=1920, height=1080)
FOUR_CORES = 85
VARIANTS = ('baseline', 'colour:on', 'colour:off', 'static:on', 'static:off', 'taa:on', 'taa:off', 'taa:pause', 'fg:on', 'fg:off', 'camera:on', 'camera:off', 'camera:skip', 'camera:prepare')
# camera:<0..4095> sets the host's camera-motion mode bits directly (see on12_spatial_hook.cpp).


def log(event, **fields):
    print(json.dumps(dict(event=event, **fields), ensure_ascii=False), flush=True)


def wait_until(predicate, timeout, what, poll=0.5, abort=None):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if abort and abort():
            raise RuntimeError(f'Aborted while waiting for {what}.')
        try:
            value = predicate()
        except (OSError, ValueError, KeyError):
            value = None
        if value:
            return value
        time.sleep(poll)
    raise TimeoutError(f'Timed out waiting for {what}.')


def live(case):
    return json.loads((case / 'on12-spatial-live.private.json').read_text())


def warm(case, minimum_applied=128):
    state = live(case)
    return (state.get('reconstruction_ready') is True and state.get('reconstruction_applied', 0) >= minimum_applied
            and state.get('pacing_camera_valid') is True and not state.get('failure'))


GRADED = 0x80000000


def grade_value(text):
    """grade:off -> binary mask; grade:on -> graded particles, full water;
    grade:wN (1..254) -> graded particles and water value N/255."""
    value = text.split(':', 1)[1]
    if value == 'off':
        return 0
    if value == 'on':
        return GRADED | 255
    # wN[pM]: water N/255, optional particle coverage scale M/255 (1..255).
    water, _, particles = value[1:].partition('p') if value.startswith('w') else ('', '', '')
    if water.isdigit() and 1 <= int(water) <= 254 and (not particles or (particles.isdigit() and 1 <= int(particles) <= 255)):
        return GRADED | int(water) | (int(particles) << 8 if particles else 0)
    raise ValueError(text)


def parse_variant(text):
    if text.startswith('exclude:'):
        value = text.split(':', 1)[1]
        if value != 'off' and (len(value) != 64 or any(c not in '0123456789abcdef' for c in value)):
            raise argparse.ArgumentTypeError('Use exclude:off or exclude:<64 lowercase hex>.')
        return text
    if text.startswith('grade:'):
        try:
            grade_value(text)
        except ValueError:
            raise argparse.ArgumentTypeError(f'Unknown grade variant {text!r}; use grade:off, grade:on or grade:w1..w254.')
        return text
    if text.startswith('camera:') and text[7:].isdigit():
        if int(text[7:]) > 4095:
            raise argparse.ArgumentTypeError('camera:<n> must be 0..4095.')
        return text
    if text not in VARIANTS:
        raise argparse.ArgumentTypeError(f'Unknown variant {text!r}; use one of {", ".join(VARIANTS)}.')
    return text


# -- four-core budget (the launcher keeps two cores until the scene is warm) --
def restore_cpu_budget(case):
    owned = json.loads((case / 'owned.private.json').read_text())
    parent = json.loads((case / 'on12-reconstruction-parent.private.json').read_text())
    priority = json.loads((case / 'worker-priority.private.json').read_text())
    target = owned['cpu_affinity_mask']
    if target != FOUR_CORES:
        raise ValueError('Unexpected recorded original CPU budget.')
    k = C.WinDLL('kernel32', use_last_error=True)
    for name, args, result in (
        ('OpenProcess', [W.DWORD, W.BOOL, W.DWORD], W.HANDLE), ('CloseHandle', [W.HANDLE], W.BOOL),
        ('QueryFullProcessImageNameW', [W.HANDLE, W.DWORD, W.LPWSTR, C.POINTER(W.DWORD)], W.BOOL),
        ('GetProcessTimes', [W.HANDLE] + [C.POINTER(W.FILETIME)] * 4, W.BOOL),
        ('GetThreadTimes', [W.HANDLE] + [C.POINTER(W.FILETIME)] * 4, W.BOOL),
        ('GetProcessAffinityMask', [W.HANDLE, C.POINTER(C.c_size_t), C.POINTER(C.c_size_t)], W.BOOL),
        ('SetProcessAffinityMask', [W.HANDLE, C.c_size_t], W.BOOL),
        ('OpenThread', [W.DWORD, W.BOOL, W.DWORD], W.HANDLE), ('GetProcessIdOfThread', [W.HANDLE], W.DWORD),
        ('SetThreadAffinityMask', [W.HANDLE, C.c_size_t], C.c_size_t)):
        fn = getattr(k, name)
        fn.argtypes, fn.restype = args, result

    def need(ok):
        if not ok:
            raise C.WinError(C.get_last_error())

    def creation(handle, thread=False):
        t = [W.FILETIME() for _ in range(4)]
        need((k.GetThreadTimes if thread else k.GetProcessTimes)(handle, *(C.byref(x) for x in t)))
        return t[0].dwLowDateTime | t[0].dwHighDateTime << 32

    handles, report = [], dict(target_mask=target, processes=[], threads=[])
    try:
        for identity, path in ((parent['source'], Path(owned['path'])),
                               (parent['worker'], case / 'reconstruction-worker/on12_reconstruction_worker.exe')):
            handle = k.OpenProcess(0x1200, False, identity['pid'])
            need(handle)
            handles.append(handle)
            image, size = C.create_unicode_buffer(32768), W.DWORD(32768)
            need(k.QueryFullProcessImageNameW(handle, 0, image, C.byref(size)))
            if (Path(image.value) != path or creation(handle) != identity['creation']
                    or hashlib.sha256(path.read_bytes()).hexdigest() != identity['sha256']):
                raise ValueError('Owned process identity mismatch.')
            mask, system = C.c_size_t(), C.c_size_t()
            need(k.GetProcessAffinityMask(handle, C.byref(mask), C.byref(system)))
            if mask.value not in (5, target) or target & ~system.value:
                raise ValueError('Unexpected current CPU budget.')
            need(k.SetProcessAffinityMask(handle, target))
            need(k.GetProcessAffinityMask(handle, C.byref(mask), C.byref(system)))
            if mask.value != target:
                raise ValueError('CPU budget did not verify.')
            report['processes'].append(dict(pid=identity['pid'], after=mask.value))
        for name in ('render', 'worker'):
            handle = k.OpenThread(0x60, False, priority[name + '_tid'])
            need(handle)
            handles.append(handle)
            if k.GetProcessIdOfThread(handle) != owned['pid'] or creation(handle, True) != priority['after'][name + '_created']:
                raise ValueError('Owned render/worker thread identity mismatch.')
            need(k.SetThreadAffinityMask(handle, target))
            report['threads'].append(dict(name=name, after=target))
    finally:
        for handle in reversed(handles):
            k.CloseHandle(handle)
    return report


# -- one capture (PresentMon + native counters), focus not required ---------
def _find(value, key):
    if isinstance(value, dict):
        if key in value:
            return value[key]
        value = list(value.values())
    if isinstance(value, list):
        for item in value:
            found = _find(item, key)
            if found is not None:
                return found
    return None


def capture(case, name, seconds=15, taa=True, paused=False):
    parent = json.loads((case / 'on12-reconstruction-parent.private.json').read_text())
    api = pacing.telemetry.Windows()
    owned = json.loads((case / 'owned.private.json').read_text())
    source = pacing.Reader(api, Path(owned['path']), parent['source'])
    # With TAA off the SDK worker has exited; only the game is observed.
    worker = pacing.Reader(api, case / 'reconstruction-worker/on12_reconstruction_worker.exe', parent['worker']) if taa or paused else None
    collector = pacing.telemetry.validate_presentmon(ROOT / 'work/perf-tools-20261126/PresentMon-2.6.0-x64.exe')
    output = case / name
    output.mkdir()
    rows, violations = [], []
    keys = ('colour_motion_sequence', 'colour_motion_enabled', 'pacing_camera_changes', 'pacing_camera_invalid_frames',
            'automatic_sequence', 'automatic_epoch', 'automatic_pixel_readbacks', 'scene_width', 'scene_height',
            'output_width', 'output_height')

    def observe():
        state = live(case)
        processes = [source.observe(), worker.observe() if worker else None]
        if processes[0]['budget']['affinity_mask'] != FOUR_CORES or (worker and processes[1]['budget'] != processes[0]['budget']):
            raise RuntimeError('Four-core budget not active on both owned processes.')
        if state['failure'] or state['automatic_failures'] or state['reconstruction_failed']:
            raise RuntimeError('The active reconstruction state changed.')
        # taa:pause keeps the SDK session ready while its inputs are stopped.
        if bool(state['reconstruction_ready']) != (taa or paused) or bool(state.get('automatic_continuous')) != taa:
            raise RuntimeError('TAA state differs from the requested variant.')
        foreground = pacing.W.DWORD()
        api.u.GetWindowThreadProcessId(api.u.GetForegroundWindow(), pacing.C.byref(foreground))
        # Without TAA the camera-validity counters keep running by design.
        identity_keys = keys if taa else tuple(k for k in keys if not k.startswith(('pacing_', 'automatic_')))
        return dict(time=time.monotonic(), state=state, identity=tuple(state.get(k) for k in identity_keys),
                    focused=foreground.value == parent['source']['pid'])

    try:
        rows.append(observe())
        with (output / 'presentmon.log').open('xb') as presentmon_log:
            process = subprocess.Popen(
                pacing.telemetry.presentmon_command(collector, parent['source']['pid'], seconds, output / 'frames.csv',
                                                    'S7Measure-' + uuid.uuid4().hex),
                stdout=presentmon_log, stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW)
            while process.poll() is None:
                try:
                    rows.append(observe())
                    if rows[-1]['identity'] != rows[0]['identity']:
                        violations.append('Camera, scene or rendering command changed')
                except (OSError, ValueError, RuntimeError) as error:
                    violations.append(str(error))
                if time.monotonic() - rows[0]['time'] > seconds + 10:
                    process.terminate()
                    violations.append('Collector exceeded its capture budget')
                time.sleep(.5)
        rows.append(observe())
        if rows[-1]['identity'] != rows[0]['identity']:
            violations.append('Final camera or scene changed')
        first, last = rows[0]['state'], rows[-1]['state']
        frames = pacing.telemetry.summarize_frames(output / 'frames.csv', parent['source']['pid'])
        diagnostics = pacing.telemetry.collector_diagnostics(output / 'presentmon.log')
        count = last['automatic_finished_frames'] - first['automatic_finished_frames']
        result = dict(
            name=name, fps=_find(frames, 'cpu_frame_rate_hz'), mean_frame_ms=_find(frames, 'mean_frame_ms'),
            p95_frame_ms=_find(frames, 'p95_frame_ms'),
            native_motion_ms=((last['automatic_motion_ticks'] - first['automatic_motion_ticks']) * 1000
                              / last['automatic_qpc_frequency'] / count) if count else None,
            applied_frames=last['reconstruction_applied'] - first['reconstruction_applied'],
            colour_motion_enabled=last.get('colour_motion_enabled'),
            focused=any(r['focused'] for r in rows), violations=sorted(set(violations)), frames=frames,
            collector=diagnostics)
        result['taa'] = taa
        result['complete'] = ((result['applied_frames'] > 0 and count > 0 if taa else result['applied_frames'] == 0)
                              and not violations and process.returncode == 0
                              and diagnostics['recording_started'] and diagnostics['recording_stopped']
                              and not diagnostics['etw_events_lost'] and frames['status'] == 'frames-observed')
        (output / 'receipt.private.json').write_text(json.dumps(result, indent=2))
        return result
    finally:
        source.close()
        if worker:
            worker.close()


def close_window(case):
    """Post WM_CLOSE to the owned client's visible top-level windows (Alt+F4 path)."""
    pid = json.loads((case / 'owned.private.json').read_text())['pid']
    user = C.WinDLL('user32', use_last_error=True)
    found = []

    @C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def each(hwnd, _):
        owner = W.DWORD()
        user.GetWindowThreadProcessId(hwnd, C.byref(owner))
        if owner.value == pid and user.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True
    user.EnumWindows(each, 0)
    for hwnd in found:
        user.PostMessageW(hwnd, 0x0010, 0, 0)
    return len(found)


def static_request(case, sequence, enabled):
    """Switch the static-blend role (terrain layers/decals write no reactive mask) in the lab host."""
    state = live(case)
    if 'static_blend_sequence' not in state or sequence <= state['static_blend_sequence']:
        raise ValueError('Host without static-blend support or stale sequence.')
    target = case / 'on12-static-blend.private.command'
    temporary = target.with_suffix('.tmp')
    temporary.write_bytes(struct.pack('<4I', 16, 1, sequence, int(enabled)))
    os.replace(temporary, target)


def taa_pause(case):
    """Reversible TAA-off baseline: stop motion vectors, jitter and the reactive
    mask but keep the SDK reconstruction session; without jitter the host uses
    its spatial anti-aliasing fallback. taa:on re-arms the inputs."""
    state = live(case)
    sequence = max(state.get('automatic_sequence', 0), state.get('motion_pose_sequence', 0),
                   state.get('scene_capture_sequence', 0)) + 1
    on12_auto_motion.stop(case, sequence)
    wait_until(lambda: live(case).get('automatic_sequence', 0) >= sequence
               and live(case).get('automatic_continuous') is False, 60, 'TAA inputs paused')


def taa_request(case, enabled, args):
    """Stop or re-arm continuous TAA (motion vectors, jitter, reactive mask, SDK
    reconstruction). Off leaves the host's spatial anti-aliasing fallback."""
    state = live(case)
    sequence = max(state.get('automatic_sequence', 0), state.get('motion_pose_sequence', 0),
                   state.get('scene_capture_sequence', 0)) + 1
    if enabled:
        on12_auto_motion.request(case, sequence, ROOT / args.assets, 0, ROOT / args.reactive_sources,
                                 jitter=True, taa=True, continuous=True)
        wait_until(lambda: live(case).get('automatic_continuous') is True and warm(case), 120, 'TAA on')
    else:
        # Stop motion/jitter/reactive inputs, then disable the SDK reconstruction
        # itself (a native-owned explicit disable; it is not re-armed later).
        on12_auto_motion.stop(case, sequence)
        wait_until(lambda: live(case).get('automatic_sequence', 0) >= sequence
                   and live(case).get('automatic_continuous') is False, 60, 'TAA inputs off')
        state = live(case)
        from . import on12_reconstruction
        connection = bytes(on12_reconstruction.CONNECTION.size)
        packet = (on12_reconstruction.COMMAND.pack(on12_reconstruction.COMMAND.size + len(connection) + 8, 2,
                                                   state['reconstruction_sequence'] + 1, 0)
                  + connection + struct.pack('<Q', state['reconstruction_device_generation']))
        target = case / 'on12-reconstruction.private.command'
        temporary = target.with_suffix('.tmp')
        temporary.write_bytes(packet)
        os.replace(temporary, target)
        wait_until(lambda: live(case).get('reconstruction_desired') is False and live(case).get('reconstruction_ready') is False,
                   60, 'TAA off')


def set_variant(case, variant, sequences, args=None):
    """sequences: dict with the last used command sequence per switch."""
    if variant == 'baseline':
        return
    switch, value = variant.split(':')
    enabled = value == 'on'
    if switch == 'taa':
        if value == 'pause':
            return taa_pause(case)
        return taa_request(case, enabled, args)
    if switch == 'exclude':
        # exclude:<64 hex pixel key> or exclude:off (diagnostic: omit one shader from the mask)
        state = live(case)
        sequence = state['reactive_exclude_sequence'] + 1
        key = bytes(32) if value == 'off' else bytes.fromhex(value)
        target = case / 'on12-reactive-exclude.private.command'
        temporary = target.with_suffix('.tmp')
        temporary.write_bytes(struct.pack('<4I', 48, 1, sequence, 0 if value == 'off' else 1) + key)
        os.replace(temporary, target)
        wait_until(lambda: live(case).get('reactive_exclude_sequence') == sequence, 30, f'variant {variant}')
        return
    if switch == 'fg':
        state = live(case)
        if 'fg_mode' not in state:
            raise ValueError('Host without worker presentation support.')
        sequence = state['fg_sequence'] + 1
        target = case / 'on12-frame-generation.private.command'
        temporary = target.with_suffix('.tmp')
        temporary.write_bytes(struct.pack('<7I', 28, 3, sequence, 1 if enabled else 0, 1, 1, 0))
        os.replace(temporary, target)
        wait_until(lambda: live(case).get('fg_sequence') == sequence and (live(case).get('fg_ready') is enabled or live(case).get('fg_failures', 0) > 0), 60, f'variant {variant}')
        return
    if switch == 'camera':
        state = live(case)
        if 'camera_motion_sequence' not in state:
            raise ValueError('Host without camera-motion support.')
        sequence = state['camera_motion_sequence'] + 1
        target = case / 'on12-camera-motion.private.command'
        temporary = target.with_suffix('.tmp')
        mode = {'on': 3, 'off': 0, 'skip': 1, 'prepare': 2}[value] if not value.isdigit() else int(value)
        temporary.write_bytes(struct.pack('<4I', 16, 1, sequence, mode))
        os.replace(temporary, target)
        wait_until(lambda: live(case).get('camera_motion_sequence') == sequence and live(case).get('camera_motion_mode') == mode,
                   30, f'variant {variant}')
        return
    if switch == 'grade':
        grade = grade_value(variant)
        state = live(case)
        if 'reactive_grade_sequence' not in state:
            raise ValueError('Host without reactive-grade support.')
        sequence = state['reactive_grade_sequence'] + 1
        target = case / 'on12-reactive-grade.private.command'
        temporary = target.with_suffix('.tmp')
        temporary.write_bytes(struct.pack('<4I', 16, 1, sequence, grade))
        os.replace(temporary, target)
        wait_until(lambda: live(case).get('reactive_grade_sequence') == sequence and live(case).get('reactive_grade') == grade,
                   30, f'variant {variant}')
        return
    sequences[switch] += 1
    sequence = sequences[switch]
    if switch == 'colour':
        on12_colour_control.request(case, sequence, enabled)
        keys = ('colour_motion_sequence', 'colour_motion_enabled')
    else:
        static_request(case, sequence, enabled)
        keys = ('static_blend_sequence', 'static_blend_enabled')
    wait_until(lambda: live(case).get(keys[0]) == sequence and live(case).get(keys[1]) is enabled, 30, f'variant {variant}')


def capture_burst(case, frames=4):
    """Four consecutive reconstructed frames (output, depth, motion, reactive) for flicker analysis."""
    state = live(case)
    sequence = max(state.get('automatic_sequence', 0), state.get('scene_capture_sequence', 0)) + 1
    on12_auto_motion.capture_live(case, sequence, frames, 64)
    wait_until(lambda: live(case).get('scene_capture_sequence') == sequence and live(case).get('scene_capture_remaining') == 0,
               90, f'scene burst {sequence}')
    return sequence


def settle(case, frames=64, taa=True):
    if not taa:
        start = live(case)['presents']
        wait_until(lambda: live(case)['presents'] >= start + frames, 60, 'settled frames')
        return
    start = live(case)['reconstruction_applied']
    wait_until(lambda: live(case)['reconstruction_applied'] >= start + frames and warm(case), 60, 'settled frames')


def build_parser():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('--output', type=Path, required=True, help='fresh case directory below work/')
    p.add_argument('--bridge-build', type=Path, required=True)
    p.add_argument('--save', default='DXW Native 20261126 A', help='save name or slot number')
    p.add_argument('--variant', type=parse_variant, action='append', help=', '.join(VARIANTS) + ' (repeatable)')
    p.add_argument('--repeat', type=int, default=1, help='capture rounds; 0 only loads the save and exits')
    p.add_argument('--exit', choices=('lua', 'close'), default='lua',
                   help='lua: system.exitApi(); close: WM_CLOSE to the game window (like Alt+F4)')
    p.add_argument('--capture-seconds', type=int, default=15)
    p.add_argument('--dwell', type=int, default=0, help='seconds to stay in the world before exiting')
    p.add_argument('--bursts', action='store_true', help='after each capture, record a 4-frame scene burst')
    p.add_argument('--frame-limit', type=int, default=60, help='dxwrapper LimitPerFrameFPS for this run (0 = off)')
    # dxwrapper's windowed vsync emulation waits in DwmFlush on every present and
    # halved the On12 frame rate (docs/ON12-FRAME-GENERATION.md); 2 turns it off.
    p.add_argument('--force-vsync', type=int, choices=(0, 1, 2), default=2, help='dxwrapper ForceVsyncMode (0 = unchanged, 2 = off)')
    p.add_argument('--keep-inactive-sleep', action='store_true', help='do not remove the unfocused Sleep(50)')
    for key, value in DEFAULT_GAME.items():
        p.add_argument('--' + key.replace('_', '-'), default=value, type=type(value))
    p.add_argument('--upscale', choices=tuple(UPSCALE), default='native', help='render scale for SDK upscaling (quality = 1.5x)')
    p.add_argument('--game-seconds', type=int, default=1200, help='launcher budget for the whole run')
    return p


# Render-scale factors of the AMD presets that give an exact 1080p render size.
UPSCALE = {'native': 1, 'quality': 1.5, 'performance': 2}


def launch_command(args):
    command = [sys.executable, '-m', 'tools.graphics_lab.on12_game', '--output', str(args.output)]
    for key in DEFAULT_GAME:
        command += ['--' + key.replace('_', '-'), str(getattr(args, key))]
    scale = UPSCALE[getattr(args, 'upscale', 'native')]
    if scale != 1:
        width, height = round(args.width / scale), round(args.height / scale)
        if width * scale != args.width or height * scale != args.height:
            raise ValueError('The upscale factor needs an exact render size.')
        command += ['--render-width', str(width), '--render-height', str(height)]
    if getattr(args, 'worker_cpus', 'shared') != 'shared':
        command += ['--worker-cpus', args.worker_cpus]
    return command + ['--seconds', str(args.game_seconds)]


def run(args):
    case = (ROOT / args.output).resolve() if not args.output.is_absolute() else args.output
    work = (ROOT / 'work').resolve()
    if work not in case.parents or case.exists():
        raise ValueError('Use a fresh case directory below work/.')
    if not 0 <= args.repeat <= 10:
        raise ValueError('Use zero to ten repeats.')
    variants = args.variant or ['baseline']
    report = dict(format='s7-measure-v1', save=args.save, variants=variants, repeat=args.repeat, captures=[])
    launcher_log = case.parent / (case.name + '.launcher.log')
    log('launch', case=str(case))
    if not 0 <= args.frame_limit <= 1000:
        raise ValueError('Use a frame limit between 0 and 1000.')
    report['frame_limit'], report['force_vsync'] = args.frame_limit, args.force_vsync
    environment = dict(os.environ, S7_LAB_FRAME_LIMIT=str(args.frame_limit), S7_LAB_FORCE_VSYNC=str(args.force_vsync))
    with launcher_log.open('w') as out:
        launcher = subprocess.Popen(launch_command(args), cwd=ROOT, stdout=out, stderr=subprocess.STDOUT, env=environment)
    ended = lambda: launcher.poll() is not None
    bridge = Bridge(case)
    try:
        wait_until(lambda: (case / 'owned.private.json').exists(), 600, 'game process', abort=ended)
        # The bridge needs the original main loop; retry until the menu runs it.
        report['bridge'] = wait_until(lambda: bridge.inject(args.bridge_build), 120, 'bridge injection', poll=3, abort=ended)
        wait_until(lambda: (bridge.live() or {}).get('state_present'), 120, 'UI Lua state', abort=ended)
        if not args.keep_inactive_sleep:
            report['background_pacing'] = on12_background_pacing.set_background_pacing(case, True)
        log('load', save=args.save)
        report['load'] = bridge.load_save(int(args.save) if str(args.save).isdigit() else args.save)
        wait_until(lambda: warm(case) and (case / 'worker-priority.private.json').exists(), 300, 'warm scene', abort=ended)
        report['cpu_budget'] = restore_cpu_budget(case)
        state = live(case)
        sequences = dict(colour=state.get('colour_motion_sequence', 0), static=state.get('static_blend_sequence', 0))
        taa_active = True
        for round_index in range(args.repeat):
            for position, variant in enumerate(variants):
                set_variant(case, variant, sequences, args)
                if variant.startswith('taa:'):
                    taa_active = variant == 'taa:on'
                settle(case, taa=taa_active)
                name = f'measure-{variant.replace(":", "-")}-{round_index + 1:02d}'
                if variants.count(variant) > 1:
                    name += f'-{position + 1}'
                result = capture(case, name, args.capture_seconds, taa=taa_active, paused=variant == 'taa:pause')
                result['variant'] = variant
                if args.bursts and taa_active:
                    result['burst_sequence'] = capture_burst(case)
                report['captures'].append(result)
                log('capture', variant=variant, round=round_index + 1, fps=result['fps'],
                    mean_frame_ms=result['mean_frame_ms'], complete=result['complete'])
        if args.dwell:
            time.sleep(min(args.dwell, 600))
    except Exception as error:
        report['error'] = f'{type(error).__name__}: {error}'
        log('error', detail=report['error'])
    finally:
        if launcher.poll() is None:
            try:
                if args.exit == 'close':
                    report['closed_windows'] = close_window(case)
                    log('quit', via='WM_CLOSE', windows=report['closed_windows'])
                else:
                    bridge.quit()
                    log('quit', via='system.exitApi')
            except Exception as error:  # the launcher budget still ends the game
                report['quit_error'] = f'{type(error).__name__}: {error}'
        report['exit_via'] = args.exit
        try:
            launcher.wait(timeout=240)
        except subprocess.TimeoutExpired:
            report['launcher'] = 'still running after quit request'
        result_path = case / 'result.private.json'
        if result_path.exists():
            result = json.loads(result_path.read_text())
            report['game_result'] = {k: result.get(k) for k in (
                'exit_code', 'owned_timeout_or_stop', 'shared_profiles_unchanged', 'game_binaries_unchanged',
                'private_options_restored', 'error_type')}
        if case.exists():
            (case / 's7-measure.json').write_text(json.dumps(report, indent=2, ensure_ascii=False))
    summary = [dict(variant=c['variant'], fps=c['fps'], mean_frame_ms=c['mean_frame_ms'], complete=c['complete'])
               for c in report['captures']]
    log('done', captures=summary, game_result=report.get('game_result'), error=report.get('error'))
    return 0 if 'error' not in report and all(c['complete'] for c in report['captures']) else 1


if __name__ == '__main__':
    sys.exit(run(build_parser().parse_args()))
