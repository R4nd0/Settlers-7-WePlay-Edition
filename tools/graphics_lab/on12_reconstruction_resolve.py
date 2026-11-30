"""Explicit GPU checks of SDK input preparation and native-alpha composition."""
from contextlib import ExitStack
import argparse
import json
import shutil
import subprocess

from . import recover, on12_reconstruction_depth as depth
from .capture_bootstrap import digest

ROOT = recover.ROOT
SOURCES = ('on12_reconstruction_depth.h', 'on12_reconstruction_depth_pass.h', 'on12_reconstruction_depth_pass.cpp', 'on12_reconstruction_depth_cases.h',
           'on12_reconstruction_protocol.h', 'on12_reconstruction_transport_gpu.h', 'on12_spatial_pass.h', 'on12_spatial_pass.cpp', 'on12_spatial_pass.hlsl',
           'on12_reconstruction_resolve.h', 'on12_reconstruction_resolve.cpp', 'on12_reconstruction_resolve.hlsl', 'on12_reconstruction_resolve_fixture.cpp', 'on12_reconstruction_resolve_gpu.cpp')
ARTIFACTS = ('on12_reconstruction_resolve_fixture.exe', 'on12_reconstruction_resolve_gpu.exe', 'resolve-vs.bin', 'prepare-ps.bin', 'compose-ps.bin',
             'spatial-vs.bin', 'spatial-ps.bin', 'depth-vs.bin', 'depth-ps.bin', 'cpu-result.private.json')
MANIFEST = 'on12-reconstruction-resolve-build.json'
BUILDER = ROOT / 'native/on12_reconstruction_resolve_build.ps1'


def verify_build(build):
    build = recover.lab(build); value = json.loads(recover._read(build / MANIFEST, 16384)[0].decode('utf-8-sig'))
    if (not isinstance(value, dict) or set(value) != {'format', 'architecture', 'cpu_only', 'build_sha256', 'depth_build', 'depth_manifest_sha256', 'files'}
            or value['format'] != 's7-on12-reconstruction-resolve-build-v1' or value['architecture'] != 'x64' or value['cpu_only'] is not True
            or value['build_sha256'] != digest(BUILDER) or not isinstance(value['files'], dict) or set(value['files']) != {*SOURCES, *ARTIFACTS}):
        raise ValueError('Unknown or stale reconstruction preparation/composition build.')
    dependency, dep = depth.verify_build(ROOT / value['depth_build'])
    if digest(dependency / depth.MANIFEST) != value['depth_manifest_sha256']: raise ValueError('Depth reference changed.')
    for name, pin in value['files'].items():
        if digest(build / name) != pin or name in SOURCES and digest(ROOT / 'native' / name) != pin:
            raise ValueError('Resolve source or artifact changed.')
    for name in ('depth-vs.bin', 'depth-ps.bin'):
        if value['files'][name] != dep['files'][name]: raise ValueError('Depth GPU reference shader changed.')
    cpu = json.loads(recover._read(build / 'cpu-result.private.json', 4096)[0].decode('utf-8-sig'))
    if cpu.get('passed') is not True or cpu.get('cpu_only') is not True or cpu.get('gpu_created') is not False or cpu.get('shaders_prepared') != 5:
        raise ValueError('CPU/shader preparation did not complete.')
    return build, value


def gpu(build, output):
    build, manifest = verify_build(build); output = recover.lab(output)
    if output.exists() or not output.parent.is_dir() or output.is_relative_to(build) or build.is_relative_to(output):
        raise ValueError('Use a fresh separate resolve GPU result below work/.')
    recover._no_games(); output.mkdir()
    for name in ARTIFACTS:
        shutil.copyfile(build / name, output / name)
        if digest(output / name) != manifest['files'][name]: raise RuntimeError('Resolve GPU payload changed while copying.')
    from .load_hook import file_lease
    with ExitStack() as leases:
        for name in ARTIFACTS: leases.enter_context(file_lease(output / name))
        verify_build(build); recover._no_games()
        done = subprocess.run([str(output / 'on12_reconstruction_resolve_gpu.exe'), '--gpu'], cwd=output, capture_output=True,
                              timeout=45, creationflags=subprocess.CREATE_NO_WINDOW)
    result = dict(exit_code=done.returncode, stdout=done.stdout.decode(errors='replace'), stderr=done.stderr.decode(errors='replace'),
                  synthetic_only=True, sdk_executed=False, game_executed=False)
    recover._write_new(output / 'result.private.json', json.dumps(result, indent=2).encode())
    if done.returncode: raise RuntimeError('SDK preparation/composition GPU counterexample failed.')
    report = json.loads(result['stdout'])
    if (any(report.get(k) is not v for k, v in dict(passed=True, synthetic_only=True, sdk_executed=False, game_executed=False,
                                                  legacy_native_alpha_exact=True, fused_depth_reference_exact=True, geometry_coordinates_preserved=True,fallback_antialiasing=True,thin_current_details_preserved=True,
                                                  source_jitter_removed=True,jitter_current_rgb_exact=True,jitter_alpha_exact=True,jitter_sdk_exact=True).items())
            or report.get('cases') != 6 or any(report.get(k, 0) <= 0 for k in ('known_pixels', 'current_pixels', 'partial_pixels', 'nonfinite_sdk_pixels', 'alpha_pixels','antialiased_current_pixels'))):
        raise RuntimeError('Incomplete SDK preparation/composition evidence.')
    if (report.get('jitter_cases')!=4 or report.get('jitter_phases')!=18 or report.get('jitter_pixels',0)<=0
            or not 0<=report.get('jitter_linear_max_error',float('inf'))<=1.5/255
            or not 0<=report.get('jitter_fence_rms',float('inf'))<.006):
        raise RuntimeError('Source-only jitter correction was not verified.')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--build', required=True); parser.add_argument('--gpu', action='store_true'); parser.add_argument('--output'); args = parser.parse_args()
    if args.gpu:
        if not args.output: parser.error('--gpu requires a fresh --output')
        print(json.dumps(gpu(args.build, args.output)))
    else:
        if args.output: parser.error('--output requires explicit --gpu')
        verify_build(args.build); print(json.dumps(dict(verified=True, gpu_created=False)))


if __name__ == '__main__': main()
