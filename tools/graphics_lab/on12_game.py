"""Start one isolated On12 scene with TAA or the source-verified FSR/DLSS worker.

Run as python -m tools.graphics_lab.on12_game --help. All payloads remain private
under work/. The existing game owner handles isolation and restoration; ending
the observation budget requests a regular close and never discards gameplay.
"""
import argparse
import os
from pathlib import Path

from . import game, on12_reconstruction
from .on12_game_control import Controller


def parser():
    result = argparse.ArgumentParser(description=__doc__)
    for flag in ('bundle', 'output', 'dxwrapper-package', 'runtime-build',
                 'probe-build', 'host-build', 'assets', 'reactive-sources'):
        result.add_argument('--' + flag, type=Path, required=True)
    result.add_argument('--mode', choices=('taa', *on12_reconstruction.MODES), default='auto')
    result.add_argument('--worker-build', type=Path,
                        help='Source-verified x64 SDK worker; required for every SDK mode')
    result.add_argument('--original-aa', choices=('preserve','on','off'), default='preserve',
                        help='Private original scene AA; temporal scene reconstruction stays independently selected')
    result.add_argument('--width', type=int, default=1920)
    result.add_argument('--height', type=int, default=1080)
    result.add_argument('--render-width', type=int)
    result.add_argument('--render-height', type=int)
    result.add_argument('--worker-cpus', choices=('shared', 'separate'), default='shared',
                        help='SDK worker CPUs: the game CPU budget (comparable measurements) or the remaining CPUs '
                             '(worker presentation: frame pacing must not take a core from the game)')
    result.add_argument('--seconds', type=int, default=900,
                        help='Observation budget; close the game normally afterwards')
    return result


def main(argv=None):
    options = parser()
    args = options.parse_args(argv)
    if (args.mode == 'taa') != (args.worker_build is None):
        options.error('--worker-build is required for SDK modes and excluded for TAA')
    if (args.render_width is None) != (args.render_height is None):
        options.error('Provide both render dimensions or neither')
    output = game.lab_path(args.output)
    if output.exists():
        options.error('Use a fresh output directory under work/')
    render_size = (args.render_width, args.render_height) if args.render_width is not None else (args.width, args.height)
    # The same wire validator enforces native AA or exact-aspect scene upscaling
    # for TAA and SDK modes, before changing files or starting any process.
    sample = dict(pid=1, creation=1, parent=os.getpid())
    on12_reconstruction.configuration(sample, {**sample, 'pid': 2}, (4, 8), '1' * 32,
        render_size, (args.width, args.height), encoding=3, units_to_meters=.01)
    controller = Controller(output, args.assets, args.reactive_sources, mode=args.mode)
    sdk = None if args.mode == 'taa' else on12_reconstruction.Session(
        args.worker_build, output, render_size, (args.width, args.height),
        encoding=3, units_to_meters=.01, mode=args.mode, worker_cpus=args.worker_cpus)
    result = game.run(args.bundle, output, width=args.width, height=args.height,
        seconds=args.seconds, high_quality=True,
        laboratory_renderer='dxwrapper-d3d9on12', dxwrapper_package=args.dxwrapper_package,
        water_probe=args.probe_build, water_backend=True, on12_runtime_build=args.runtime_build,
        on12_spatial_build=args.host_build, on12_scene_size=render_size,
        on12_reconstruction=sdk, on12_temporal_control=controller,
        on12_original_aa=None if args.original_aa=='preserve' else args.original_aa=='on')
    if controller.failed or sdk is not None and sdk.failed:
        raise RuntimeError('Scene activation failed; the isolated game has closed and restoration has finished. Retain the case reports.')
    return result


if __name__ == '__main__':
    main()
