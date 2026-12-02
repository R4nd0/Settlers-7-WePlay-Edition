"""Play the isolated S7 lab copy with the current On12 TAA settings.

Starts the same isolated On12 game as s7_measure (FSR 4.1 reconstruction,
native 1080p), then, once the scene host is live, switches on the graded
reactive mask (particles by alpha/brightness, water 0.25) and camera motion
for static geometry. The player uses mouse and keyboard as usual; the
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

DEFAULT_PLAY = dict(DEFAULT_GAME, runtime_build='work/on12-camera-runtime-build-20261202-claude-06',
                    host_build='work/on12-fg-host-build-20261202-claude-03',
                    worker_build='work/on12-fg-worker-build-20261202-claude-02')


def command(case, name, sequence_key, value):
    state = live(case)
    if sequence_key not in state:
        raise ValueError(f'Host without {name} support.')
    sequence = state[sequence_key] + 1
    target = case / name
    temporary = target.with_suffix('.tmp')
    temporary.write_bytes(struct.pack('<4I', 16, 1, sequence, value))
    os.replace(temporary, target)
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
    p.add_argument('--frame-generation', action='store_true', help='AMD FSR frame generation (2x) presented by the SDK worker')
    # The lab launcher caps one isolated session at 30 minutes.
    p.add_argument('--game-seconds', type=int, default=1800)
    args = p.parse_args()
    if not 1 <= args.water <= 254:
        p.error('--water must be 1..254')
    case = (ROOT / args.output).resolve()
    if (ROOT / 'work').resolve() not in case.parents or case.exists():
        p.error('Use a fresh case directory below work/.')
    environment = dict(os.environ, S7_LAB_FRAME_LIMIT='0', S7_LAB_FORCE_VSYNC='2')
    launcher = subprocess.Popen(launch_command(args), cwd=ROOT, env=environment)
    print('Starting the lab copy; settings are applied once the world is loaded.', flush=True)
    applied = False
    while launcher.poll() is None:
        time.sleep(2)
        if applied:
            continue
        try:
            state = live(case)
        except (OSError, ValueError):
            continue
        if state.get('reconstruction_ready') is True and state.get('automatic_continuous') is True:
            grade = command(case, 'on12-reactive-grade.private.command', 'reactive_grade_sequence', GRADED | args.water | (args.particles << 8))
            camera = None if args.per_draw_motion else command(case, 'on12-camera-motion.private.command', 'camera_motion_sequence', args.camera_mode)
            fg = command(case, 'on12-frame-generation.private.command', 'fg_sequence', 1) if args.frame_generation else None
            applied = True
            print(json.dumps(dict(event='settings-applied', grade_sequence=grade, camera_sequence=camera, camera_mode=None if camera is None else args.camera_mode, water=args.water, frame_generation=fg)), flush=True)
    result = case / 'result.private.json'
    if result.exists():
        r = json.loads(result.read_text())
        print(json.dumps({k: r.get(k) for k in ('exit_code', 'shared_profiles_unchanged', 'game_binaries_unchanged', 'private_options_restored')}))
    return launcher.returncode


if __name__ == '__main__':
    sys.exit(main())
