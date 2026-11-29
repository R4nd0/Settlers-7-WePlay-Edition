"""Prepare/verify source-bound depth conversion; run GPU checks only explicitly."""
import argparse
import json
import shutil
import struct
import subprocess

from . import recover
from .capture_bootstrap import digest

ROOT = recover.ROOT
SOURCES = ('on12_reconstruction_depth.h', 'on12_reconstruction_depth.hlsl',
           'on12_reconstruction_depth_pass.h', 'on12_reconstruction_depth_pass.cpp',
           'on12_reconstruction_depth_cases.h', 'on12_reconstruction_depth_reference.hlsl',
           'on12_reconstruction_depth_fixture.cpp', 'on12_reconstruction_depth_gpu.cpp')
ARTIFACTS = ('on12_reconstruction_depth_fixture.exe', 'on12_reconstruction_depth_gpu.exe',
             'depth-vs.bin', 'depth-ps.bin', 'reference-vs.bin', 'reference-ps.bin', 'cpu-result.private.json')
MANIFEST = 'on12-reconstruction-depth-build.json'
BUILDER = ROOT / 'native/on12_reconstruction_depth_build.ps1'


def verify_build(build):
    build = recover.lab(build); raw, _ = recover._read(build / MANIFEST, 16384)
    value = json.loads(raw.decode('utf-8-sig'))
    if (not isinstance(value, dict) or set(value) != {'format', 'architecture', 'cpu_only', 'parameter_bytes', 'build_sha256', 'files'}
            or value['format'] != 's7-on12-reconstruction-depth-build-v1' or value['architecture'] not in ('x86', 'x64')
            or value['cpu_only'] is not True or value['parameter_bytes'] != 32 or value['build_sha256'] != digest(BUILDER)
            or not isinstance(value['files'], dict) or set(value['files']) != {*SOURCES, *ARTIFACTS}):
        raise ValueError('Unknown or stale reconstruction depth build.')
    for name, pin in value['files'].items():
        if digest(build / name) != pin or name in SOURCES and digest(ROOT / 'native' / name) != pin:
            raise ValueError('Reconstruction depth source or artifact changed.')
    raw, _ = recover._read(build / 'cpu-result.private.json', 4096); cpu = json.loads(raw.decode('utf-8-sig'))
    if any(cpu.get(k) is not v for k, v in dict(passed=True, cpu_only=True, gpu_device_created=False, device_depth_mapping=True).items()):
        raise ValueError('The CPU depth conversion checks were not completed.')
    return build, value


def gpu(build, output, camera_case=None):
    build, manifest = verify_build(build); output = recover.lab(output)
    if output.exists() or not output.parent.is_dir() or output.is_relative_to(build) or build.is_relative_to(output):
        raise ValueError('Use a fresh separate GPU output below work/.')
    camera = camera_pin = None
    if camera_case is not None:
        from . import on12_scene_sequence
        case, rows = on12_scene_sequence.metadata(camera_case, 1); row = rows[-1]
        path = case / f'on12-scene-frame-1-{row["frame"]}.private.json'
        camera = struct.pack('<17f', *row['camera'], row['depth_scale']); camera_pin = digest(path)
    recover._no_games(); output.mkdir()
    for name in ARTIFACTS:
        shutil.copyfile(build / name, output / name)
        if digest(output / name) != manifest['files'][name]:
            raise RuntimeError('Reconstruction depth payload changed while copying.')
    command = [str(output / 'on12_reconstruction_depth_gpu.exe'), '--gpu']
    if camera is not None:
        recover._write_new(output / 'camera.private.bin', camera); command.append('camera.private.bin')
    verify_build(build); recover._no_games()
    done = subprocess.run(command, cwd=output, capture_output=True, timeout=45, creationflags=subprocess.CREATE_NO_WINDOW)
    result = dict(exit_code=done.returncode, stdout=done.stdout.decode(errors='replace'), stderr=done.stderr.decode(errors='replace'),
                  synthetic_only=True, game_executed=False, camera_metadata_sha256=camera_pin)
    recover._write_new(output / 'result.private.json', json.dumps(result, indent=2).encode())
    if done.returncode:
        raise RuntimeError('Depth GPU raster reference failed; retain the private result.')
    report = json.loads(result['stdout'])
    if (any(report.get(k) is not v for k, v in dict(passed=True, synthetic_only=True, x64=manifest['architecture'] == 'x64',
                                                 raster_depth_reference=True, invalid_depth_inputs_rejected=True, actual_camera=camera is not None, sdk_executed=False).items())
            or report.get('cases') != 16 + int(camera is not None) or report.get('covered_pixels', 0) < report['cases'] * 1000
            or not 0 <= report.get('maximum_error', float('inf')) <= 2e-5):
        raise RuntimeError('Incomplete GPU depth reference result.')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--build', required=True)
    parser.add_argument('--gpu', action='store_true'); parser.add_argument('--output'); parser.add_argument('--camera-case'); args = parser.parse_args()
    if args.gpu:
        if not args.output: parser.error('--gpu needs a fresh --output')
        print(json.dumps(gpu(args.build, args.output, args.camera_case)))
    else:
        if args.output or args.camera_case: parser.error('--output/--camera-case require explicit --gpu')
        _, value = verify_build(args.build); print(json.dumps(dict(verified=True, architecture=value['architecture'], gpu_executed=False)))


if __name__ == '__main__':
    main()
