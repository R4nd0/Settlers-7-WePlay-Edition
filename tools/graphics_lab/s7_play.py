"""Play the isolated S7 lab copy with the current On12 TAA settings.

Starts the same isolated On12 game as s7_measure (FSR 4.1 reconstruction,
native 1080p) with the graded reactive mask (particles by alpha/brightness,
water 0.25), camera motion for static geometry and, optionally, frame
generation. The settings are published before the world loads, so the scene
host applies them with its first frame instead of seconds later. The player uses mouse and keyboard as usual; the
launcher restores options and profiles when the game is closed.

    python -m tools.graphics_lab.s7_play --output work/s7-play-<date>-01
"""
import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import time

from .s7_measure import DEFAULT_GAME, GRADED, ROOT, launch_command, live

DEFAULT_PLAY = dict(DEFAULT_GAME, runtime_build='work/on12-camera-runtime-build-20261203-claude-14',
                    host_build='work/on12-fg-host-build-20261203-claude-29',
                    worker_build='work/on12-fg-worker-build-20261203-claude-20')


FG_MODES = {'off': 0, 'on': 1, 'auto': 2}


def publish(case, name, payload):
    target = case / name
    temporary = target.with_suffix('.tmp')
    temporary.write_bytes(payload)
    os.replace(temporary, target)


def frame_generation(case, generation, hudless, pacing=1, debug=0, queue=2, swap_latency=0, sequence=None):
    """Write the v4 frame-generation command (generation 0/1/2, HUD-less 0/1, pacing 0 SDK / 1 hybrid sleep,
    debug 1 = present only generated frames, 64/128 = the runtime without one of its cheaper draws, queue = frames in flight to the worker (1 or 2),
    swap_latency = frames the FFX swap chain may hold (0 unbounded, 1)).
    Without a sequence, the next one after the running host's is used."""
    if sequence is None:
        state = live(case)
        if 'fg_mode' not in state:
            raise ValueError('Host without worker presentation support.')
        sequence = state['fg_sequence'] + 1
    publish(case, 'on12-frame-generation.private.command', struct.pack('<9I', 36, 4, sequence, generation, int(hudless), pacing, debug, queue, swap_latency))
    return sequence


def command(case, name, sequence_key, value, sequence=None):
    if sequence is None:
        state = live(case)
        if sequence_key not in state:
            raise ValueError(f'Host without {name} support.')
        sequence = state[sequence_key] + 1
    # The remaster passes also take a debug view and a reserved value, both 0 here.
    publish(case, name, struct.pack('<6I', 24, 1, sequence, value, 0, 0) if name.startswith('on12-remaster.')
            else struct.pack('<4I', 16, 1, sequence, value))
    return sequence


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('--output', type=Path, required=True, help='fresh case directory below work/')
    p.add_argument('--water', type=int, default=64, help='water reactive value 1..254 (/255)')
    p.add_argument('--particles', type=int, default=128, help='particle coverage scale 1..255 (/255)')
    p.add_argument('--per-draw-motion', action='store_true', help='keep the old per-draw motion vectors')
    # 471: camera reprojection for all geometry, particle difference mask, state
    # cache, no colour-motion or water coverage draws (TAA cost under 10 %).
    p.add_argument('--camera-mode', type=int, default=2519, help='host camera-motion mode bits 0..4095 (2519 = 471 + sky reprojection; 4055 adds leaf-card motion)')
    for key, value in DEFAULT_PLAY.items():
        p.add_argument('--' + key.replace('_', '-'), default=value, type=type(value))
    p.add_argument('--upscale', choices=('native', 'quality', 'performance'), default='native',
                   help='FSR render scale: quality renders at 1280x720 for 1080p output')
    p.add_argument('--frame-generation', nargs='?', const='on', default='off', choices=('off', 'on', 'auto'),
                   help='AMD FSR frame generation presented by the SDK worker: on (2x), auto (2x only if the refresh rate is a whole multiple of twice the game rate)')
    p.add_argument('--no-fg-hudless', action='store_true', help='do not pass the HUD-less frame to frame generation')
    p.add_argument('--fg-pacing', choices=('sdk', 'sleep'), default='sleep', help='frame pacing of the FFX swap chain: hybrid sleep (default) or the SDK spin')
    p.add_argument('--fg-generated-only', action='store_true', help='diagnostics: present only generated frames')
    p.add_argument('--fg-queue', type=int, choices=(1, 2), default=2,
                   help='frames the game may have in flight to the frame-generation worker (1: lower latency)')
    p.add_argument('--fg-swap-latency', type=int, choices=(0, 1), default=1,
                   help='frames the FFX swap chain may hold: 1 bounded by its frame latency waitable (default), 0 unbounded')
    # The lab launcher caps one isolated session at 30 minutes.
    p.add_argument('--game-seconds', type=int, default=1800)
    args = p.parse_args()
    if not 1 <= args.water <= 254:
        p.error('--water must be 1..254')
    case = (ROOT / args.output).resolve()
    if (ROOT / 'work').resolve() not in case.parents or case.exists():
        p.error('Use a fresh case directory below work/.')
    # Worker presentation paces the display on the worker; keep it off the game's CPUs.
    args.worker_cpus = 'separate' if args.frame_generation != 'off' else 'shared'
    environment = dict(os.environ, S7_LAB_FRAME_LIMIT='0', S7_LAB_FORCE_VSYNC='2')
    launcher = subprocess.Popen(launch_command(args), cwd=ROOT, env=environment)
    print('Starting the lab copy; the settings apply from the first world frame.', flush=True)
    # The fresh case starts every host sequence at 0: publish sequence 1 as soon
    # as the launcher created the case, long before the scene host's first frame
    # reads its commands. Frame generation binds once FSR is ready.
    published = applied = False
    while launcher.poll() is None:
        time.sleep(0.1 if not published else 0.5)
        if not published:
            if not case.is_dir() or (case / 'on12-spatial-live.private.json').exists():
                continue
            command(case, 'on12-reactive-grade.private.command', 'reactive_grade_sequence', GRADED | args.water | (args.particles << 8), sequence=1)
            if not args.per_draw_motion:
                command(case, 'on12-camera-motion.private.command', 'camera_motion_sequence', args.camera_mode, sequence=1)
            if args.frame_generation != 'off':
                frame_generation(case, FG_MODES[args.frame_generation], not args.no_fg_hudless, int(args.fg_pacing == 'sleep'),
                                 int(args.fg_generated_only), args.fg_queue, args.fg_swap_latency, sequence=1)
            published = True
            continue
        if applied:
            continue
        try:
            state = live(case)
        except (OSError, ValueError):
            continue
        if state.get('reconstruction_ready') is True and state.get('automatic_continuous') is True:
            if (state.get('reactive_grade_sequence') != 1 or state.get('camera_motion_sequence') != (0 if args.per_draw_motion else 1)
                    or state.get('fg_sequence') != (1 if args.frame_generation != 'off' else 0)):
                # Report, never end the launcher: it owns the running game's restoration.
                print(json.dumps(dict(event='settings-not-taken', grade_sequence=state.get('reactive_grade_sequence'),
                                      camera_sequence=state.get('camera_motion_sequence'), fg_sequence=state.get('fg_sequence'))), flush=True)
            applied = True
            print(json.dumps(dict(event='settings-applied', presents=state.get('presents'), camera_mode=None if args.per_draw_motion else args.camera_mode,
                                  water=args.water, frame_generation=args.frame_generation, fg_queue=state.get('fg_queue'), fg_swap_latency=state.get('fg_swap_latency'))), flush=True)
    result = case / 'result.private.json'
    if result.exists():
        r = json.loads(result.read_text())
        print(json.dumps({k: r.get(k) for k in ('exit_code', 'shared_profiles_unchanged', 'game_binaries_unchanged', 'private_options_restored')}))
    return launcher.returncode


if __name__ == '__main__':
    sys.exit(main())
