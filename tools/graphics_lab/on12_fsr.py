"""Source-bound official AMD FSR backend; real GPU/SDK runs are explicit."""
from contextlib import ExitStack
import argparse
import json
import shutil
import subprocess

from . import recover, reconstruction_sdk as sdk
from .capture_bootstrap import digest

ROOT = recover.ROOT
SOURCES = ('on12_reconstruction_depth.h', 'on12_reconstruction_depth_pass.h', 'on12_reconstruction_depth_cases.h',
           'on12_reconstruction_protocol.h', 'on12_reconstruction_transport_gpu.h', 'on12_reconstruction_backend.h',
           'on12_fsr_parameters.h', 'on12_fsr_selection.h', 'on12_fsr_rest.h', 'on12_fsr_rest.hlsl', 'on12_fsr_still.h', 'on12_fsr_still.hlsl', 'on12_fsr_backend.h', 'on12_fsr_backend.cpp', 'on12_fsr_fixture.cpp', 'on12_fsr_gpu.cpp')
ARTIFACTS = ('on12_fsr_fixture.exe', 'on12_fsr_gpu.exe', 'on12_fsr_rest.shader.h', 'cpu-result.private.json', sdk.MANIFEST)
MANIFEST = 'on12-fsr-build.json'
BUILDER = ROOT / 'native/on12_fsr_build.ps1'


def verify_build(build):
    build = recover.lab(build); value = json.loads(recover._read(build / MANIFEST, 16384)[0].decode('utf-8-sig'))
    if (not isinstance(value, dict) or set(value) != {'format', 'architecture', 'cpu_only', 'sdk_commit', 'build_sha256', 'files'}
            or value['format'] != 's7-on12-fsr-build-v1' or value['architecture'] != 'x64' or value['cpu_only'] is not True
            or value['sdk_commit'] != sdk.AMD_COMMIT or value['build_sha256'] != digest(BUILDER)
            or not isinstance(value['files'], dict) or set(value['files']) != {*SOURCES, *ARTIFACTS, *(f'sdk/{name}' for name in sdk.AMD_FILES)}):
        raise ValueError('Unknown or stale official FSR backend build.')
    for name, pin in value['files'].items():
        if digest(build / name) != pin or name in SOURCES and digest(ROOT / 'native' / name) != pin:
            raise ValueError('FSR backend source or artifact changed.')
    for name, (blob, size) in sdk.AMD_FILES.items():
        if sdk.fingerprints(build / 'sdk' / name, size)[0] != blob:
            raise ValueError('Frozen SDK payload differs from the official release.')
    cpu = json.loads(recover._read(build / 'cpu-result.private.json', 4096)[0].decode('utf-8-sig'))
    if any(cpu.get(k) is not v for k, v in dict(passed=True, cpu_only=True, sdk_loaded=False, gpu_created=False).items()):
        raise ValueError('FSR CPU checks did not complete.')
    return build, value


def adapters(build):
    """Read current DXGI identities without creating a device or loading the SDK."""
    build, manifest = verify_build(build)
    executable = build / 'on12_fsr_gpu.exe'
    from .load_hook import file_lease
    with file_lease(executable):
        if digest(executable) != manifest['files'][executable.name]:
            raise RuntimeError('Adapter inventory executable changed.')
        done = subprocess.run([str(executable), '--adapters'], cwd=build,
                              capture_output=True, timeout=15, creationflags=subprocess.CREATE_NO_WINDOW)
    if done.returncode:
        raise RuntimeError('DXGI adapter inventory failed.')
    report = json.loads(done.stdout)
    if (not isinstance(report, dict) or report.get('format') != 's7-on12-adapters-v1'
            or report.get('gpu_created') is not False or report.get('sdk_loaded') is not False
            or not isinstance(report.get('adapters'), list) or not report['adapters']):
        raise RuntimeError('Invalid adapter inventory report.')
    seen = set()
    for row in report['adapters']:
        if (not isinstance(row, dict) or set(row) != {'luid', 'vendor_id', 'device_id', 'software'}
                or type(row['luid']) is not int or not 0 < row['luid'] <= 0xffffffffffffffff
                or row['luid'] in seen or type(row['software']) is not bool
                or any(type(row[key]) is not int or not 0 <= row[key] <= 0xffffffff for key in ('vendor_id', 'device_id'))):
            raise RuntimeError('Invalid or duplicate adapter identity.')
        seen.add(row['luid'])
    return report


def gpu(build, output, selection='auto', render_size=(640, 360),*,reactive_ab=False,adapter_luid=None):
    if selection not in ('auto', 'fsr41', 'fsr31', 'fsr23'): raise ValueError('Unknown FSR version selection.')
    if type(reactive_ab)is not bool:raise ValueError('Reactivity observation requires explicit boolean intent.')
    if adapter_luid is not None and (type(adapter_luid)is not int or not 0<adapter_luid<=0xffffffffffffffff):
        raise ValueError('Use a nonzero unsigned 64-bit LUID from the current adapter inventory.')
    if (type(render_size) is not tuple or len(render_size) != 2 or any(type(v) is not int or v%2 for v in render_size)
            or not 64 <= render_size[0] <= 1920 or not 64 <= render_size[1] <= 1080): raise ValueError('Use bounded even fixture extents.')
    build, manifest = verify_build(build); output = recover.lab(output)
    if output.exists() or not output.parent.is_dir() or output.is_relative_to(build) or build.is_relative_to(output):
        raise ValueError('Use a fresh separate real-SDK result below work/.')
    recover._no_games(); output.mkdir(); pins = {'on12_fsr_gpu.exe': manifest['files']['on12_fsr_gpu.exe']}
    shutil.copyfile(build / 'on12_fsr_gpu.exe', output / 'on12_fsr_gpu.exe')
    for name in ('amd_fidelityfx_loader_dx12.dll', 'amd_fidelityfx_upscaler_dx12.dll'):
        key = f'sdk/Kits/FidelityFX/signedbin/{name}'; shutil.copyfile(build / key, output / name); pins[name] = manifest['files'][key]
    license_key = 'sdk/Kits/FidelityFX/docs/license.md'; shutil.copyfile(build / license_key, output / 'AMD-FSR-LICENSE.txt')
    from .load_hook import file_lease
    with ExitStack() as leases:
        for name, pin in pins.items():
            leases.enter_context(file_lease(output / name))
            if digest(output / name) != pin: raise RuntimeError('Frozen SDK runtime changed.')
        verify_build(build); recover._no_games()
        done = subprocess.run([str(output / 'on12_fsr_gpu.exe'), '--gpu', selection, *map(str, render_size),*(['--reactive-ab']if reactive_ab else []),*(['--adapter-luid',str(adapter_luid)]if adapter_luid is not None else [])], cwd=output,
                              capture_output=True, timeout=45, creationflags=subprocess.CREATE_NO_WINDOW)
    result = dict(exit_code=done.returncode, stdout=done.stdout.decode(errors='replace'), stderr=done.stderr.decode(errors='replace'),
                  requested=selection, render_size=list(render_size), adapter_luid=adapter_luid, game_executed=False, synthetic_only=True)
    recover._write_new(output / 'result.private.json', json.dumps(result, indent=2).encode())
    if done.returncode: raise RuntimeError('Official FSR GPU run failed; inspect private results.')
    report = json.loads(result['stdout'])
    if (type(report.get('adapter_luid')) is not int or not 0 < report['adapter_luid'] <= 0xffffffffffffffff
            or report.get('software') is not False or adapter_luid is not None and report['adapter_luid'] != adapter_luid):
        raise RuntimeError('Official FSR dispatch did not use the requested hardware adapter.')
    if (report.get('passed') is not True or report.get('sdk_executed') is not True or report.get('game_executed') is not False
            or report.get('frames') != (270 if reactive_ab else 4) or report.get('recorded') != (270 if reactive_ab else 4) or report.get('render_size') != list(render_size)
            or report.get('output_size') != [v*3//2 for v in render_size] or not report.get('selected') or report.get('changed_rgb_pixels', 0) <= 100):
        raise RuntimeError('Official FSR dispatch was not verified.')
    if selection != 'auto' and not report['selected'].startswith({'fsr41': '4.1.', 'fsr31': '3.1.', 'fsr23': '2.3.'}[selection]):
        raise RuntimeError('SDK did not select the requested FSR provider.')
    if reactive_ab and (report.get('reactive_ab')is not True or report.get('control_color_stream_identical')is not True or report.get('warmup_frames')!=64 or report.get('readback_frames')!=78):raise RuntimeError('Controlled reactivity observation did not complete.')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--build', required=True); intent=parser.add_mutually_exclusive_group();intent.add_argument('--gpu', action='store_true');intent.add_argument('--adapters',action='store_true')
    parser.add_argument('--output'); parser.add_argument('--selection', choices=('auto', 'fsr41', 'fsr31', 'fsr23'), default='auto')
    parser.add_argument('--render-width', type=int, default=640); parser.add_argument('--render-height', type=int, default=360);parser.add_argument('--reactive-ab',action='store_true');parser.add_argument('--adapter-luid',type=int); args = parser.parse_args()
    if args.gpu:
        if not args.output: parser.error('--gpu requires a fresh --output')
        print(json.dumps(gpu(args.build, args.output, args.selection, (args.render_width, args.render_height),reactive_ab=args.reactive_ab,adapter_luid=args.adapter_luid)))
    else:
        if args.output or args.selection != 'auto' or args.reactive_ab or args.adapter_luid is not None or (args.render_width, args.render_height) != (640, 360): parser.error('Runtime options require explicit --gpu')
        if args.adapters: print(json.dumps(adapters(args.build)))
        else: verify_build(args.build); print(json.dumps(dict(verified=True, sdk_executed=False, gpu_created=False)))


if __name__ == '__main__': main()
