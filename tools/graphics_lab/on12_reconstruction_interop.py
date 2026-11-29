"""Real D3D9On12 checkout -> sibling SDK -> D3D9 output; authored fixture only."""
from contextlib import ExitStack
import argparse
import json
import os
import secrets
import shutil
import subprocess
import time

from . import recover, dxwrapper, on12_spatial, on12_reconstruction_resolve as resolve, on12_reconstruction_worker as worker
from .capture_bootstrap import digest
from .on12_reconstruction_transport import process_identity

ROOT = recover.ROOT
EXTRA = ('on12_reconstruction_transport_gpu.h', 'on12_reconstruction_depth_cases.h', 'on12_reconstruction_interop_gpu.cpp')
MANIFEST = 'on12-reconstruction-interop-build.json'
BUILDER = ROOT / 'native/on12_reconstruction_interop_build.ps1'
PROGRAM = 'on12_reconstruction_interop_gpu.exe'


def verify_build(build):
    build = recover.lab(build); value = json.loads(recover._read(build / MANIFEST, 32768)[0].decode('utf-8-sig'))
    if (not isinstance(value, dict) or set(value) != {'format', 'architecture', 'cpu_only', 'build_sha256', 'spatial_build', 'spatial_manifest_sha256', 'resolve_build', 'resolve_manifest_sha256', 'sources', 'files'}
            or value['format'] != 's7-on12-reconstruction-interop-build-v1' or value['architecture'] != 'x86' or value['cpu_only'] is not True
            or value['build_sha256'] != digest(BUILDER) or not isinstance(value['sources'], list) or set(value['sources']) != {*on12_spatial.SOURCES, *EXTRA}
            or len(value['sources']) != len(set(value['sources']))
            or not isinstance(value['files'], dict) or set(value['files']) != {*value['sources'], *worker.SHADERS, PROGRAM}):
        raise ValueError('Unknown or stale D3D9 SDK interop build.')
    host, _ = on12_spatial.verify_build(ROOT / value['spatial_build']); passes, pm = resolve.verify_build(ROOT / value['resolve_build'])
    if digest(host / on12_spatial.MANIFEST) != value['spatial_manifest_sha256'] or digest(passes / resolve.MANIFEST) != value['resolve_manifest_sha256']:
        raise ValueError('D3D9 SDK interop dependency changed.')
    for name, pin in value['files'].items():
        if digest(build / name) != pin or name in value['sources'] and digest(ROOT / 'native' / name) != pin:
            raise ValueError('D3D9 SDK interop source or binary changed.')
    for name in worker.SHADERS:
        if value['files'][name] != pm['files'][name]: raise ValueError('Interop SDK pass shader changed.')
    return build, value


def gpu(build, worker_build, package, output, selection='auto'):
    modes = worker.MODES
    if selection not in modes: raise ValueError('Unknown interop provider selection.')
    build, manifest = verify_build(build); worker_build, wm = worker.verify_build(worker_build)
    if wm['role'] != 'worker': raise ValueError('Use the real x64 runtime worker.')
    output = recover.lab(output)
    if output.exists() or not output.parent.is_dir() or any(output.is_relative_to(p) or p.is_relative_to(output) for p in (build, worker_build)):
        raise ValueError('Use a fresh separate D3D9 SDK result below work/.')
    payload = dxwrapper.artifacts(package, 'dxwrapper-d3d9on12'); recover._no_games(); output.mkdir(); pins = {}
    for name, source, pin in ((PROGRAM, build / PROGRAM, manifest['files'][PROGRAM]), (worker.program('worker'), worker_build / worker.program('worker'), wm['files'][worker.program('worker')])):
        shutil.copyfile(source, output / name); pins[name] = pin
    for name in (*worker.SHADERS, *worker.RUNTIME):
        source = build / name if name in worker.SHADERS else worker_build / name
        shutil.copyfile(source, output / name); pins[name] = manifest['files'][name] if name in worker.SHADERS else wm['files'][name]
    for name, raw in payload.items():
        if name == 'dxwrapper.ini': raw = raw.replace(b'IncludeProcess=Settlers7R.exe', b'IncludeProcess=on12_reconstruction_interop_gpu.exe')
        recover._write_new(output / name, raw); pins[name] = digest(output / name)
    result = dict(synthetic_only=True, game_executed=False, requested=selection, processes={}, exit_codes={}, cleanup_errors=[])
    processes = []; fds = []; error = None; nonce = secrets.token_hex(16)
    from .load_hook import file_lease
    with ExitStack() as leases:
        for name, pin in pins.items():
            leases.enter_context(file_lease(output / name))
            if digest(output / name) != pin: raise RuntimeError('Frozen D3D9 SDK payload changed.')
        we = leases.enter_context((output / 'worker-errors.private.txt').open('wb')); pe = leases.enter_context((output / 'producer-errors.private.txt').open('wb'))
        try:
            ar, aw = os.pipe(); fds.extend((ar, aw)); br, bw = os.pipe(); fds.extend((br, bw)); verify_build(build); worker.verify_build(worker_build); recover._no_games()
            wp = subprocess.Popen([str(output / worker.program('worker')), '--worker', nonce], cwd=output, stdin=ar, stdout=bw, stderr=we, close_fds=True, creationflags=subprocess.CREATE_NO_WINDOW)
            processes.append(('worker', wp, output / worker.program('worker'), pins[worker.program('worker')]))
            identity = process_identity(wp, output / worker.program('worker'), pins[worker.program('worker')]); result['processes']['worker'] = identity
            pp = subprocess.Popen([str(output / PROGRAM), '--producer', str(wp.pid), str(identity['creation']), nonce, str(modes[selection]), on12_spatial.WINDOWS_ON12],
                                  cwd=output, stdin=br, stdout=aw, stderr=pe, close_fds=True, creationflags=subprocess.CREATE_NO_WINDOW)
            processes.append(('producer', pp, output / PROGRAM, pins[PROGRAM])); result['processes']['producer'] = process_identity(pp, output / PROGRAM, pins[PROGRAM])
            for fd in fds: os.close(fd)
            fds.clear(); deadline = time.monotonic() + 45
            for label, process, _, _ in processes: result['exit_codes'][label] = process.wait(timeout=max(.1, deadline - time.monotonic()))
        except Exception as failure:
            error = failure; result['error_type'] = type(failure).__name__
        finally:
            for fd in fds: os.close(fd)
            for label, process, executable, pin in processes:
                if process.poll() is None:
                    try:
                        process_identity(process, executable, pin); process.terminate(); process.wait(timeout=10)
                    except Exception as failure: result['cleanup_errors'].append(dict(process=label, error_type=type(failure).__name__))
                result['exit_codes'][label] = process.poll()
    for label in ('producer', 'worker'):
        path = output / f'{label}-result.private.json'
        if path.exists(): result[label] = json.loads(recover._read(path, 16384)[0])
    recover._write_new(output / 'result.private.json', json.dumps(result, indent=2).encode())
    if error is not None: raise error
    if result['exit_codes'] != dict(worker=0, producer=0) or result['cleanup_errors']: raise RuntimeError('D3D9 SDK interop failed; retain private results.')
    p, w = result.get('producer', {}), result.get('worker', {})
    if (p.get('passed') is not True or p.get('sdk_executed') is not True or p.get('native_alpha_exact') is not True or p.get('frames') != 4
            or p.get('rejected_inputs') != 16 or p.get('spatial_fallback_exact') is not True
            or p.get('scene_sdk_routing') is not True or p.get('native_ui_pixels') != 4*960*540
            or p.get('alpha_pixels') != 4*960*540 or p.get('checkouts') != p.get('returns') or p.get('changed_rgb_pixels', 0) <= 100
            or w.get('passed') is not True or w.get('frames') != 4 or w.get('committed') != 4 or w.get('pixel_readbacks') != 0 or w.get('selected') != p.get('selected')):
        raise RuntimeError('Incomplete D3D9 SDK checkout/publication evidence.')
    worker.validate_provider(w,selection)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--build', required=True); parser.add_argument('--worker-build'); parser.add_argument('--package'); parser.add_argument('--gpu', action='store_true'); parser.add_argument('--output'); parser.add_argument('--selection', choices=tuple(worker.MODES), default='auto'); args = parser.parse_args()
    if args.gpu:
        if not all((args.worker_build, args.package, args.output)): parser.error('--gpu needs --worker-build, --package and a fresh --output')
        print(json.dumps(gpu(args.build, args.worker_build, args.package, args.output, args.selection)))
    else:
        if args.output or args.package or args.worker_build or args.selection != 'auto': parser.error('Runtime options require explicit --gpu')
        verify_build(args.build); print(json.dumps(dict(verified=True, gpu_created=False)))


if __name__ == '__main__': main()
