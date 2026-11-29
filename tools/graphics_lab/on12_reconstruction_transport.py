"""Explicit x86/x64 GPU transport counterexample with parent-launched siblings.

Only the fixture reads pixels back. No game, SDK, network service or child
process launched by the producer is involved. Runtime SDK dispatch is separate.
"""
from contextlib import ExitStack
import argparse
import ctypes as C
from ctypes import wintypes as W
import json
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import time

from . import recover, on12_reconstruction_depth as depth
from .capture_bootstrap import digest

ROOT = recover.ROOT
SOURCES = ('on12_reconstruction_protocol.h', 'on12_reconstruction_protocol_fixture.cpp',
           'on12_reconstruction_transport_gpu.h', 'on12_reconstruction_transport_gpu.cpp',
           'on12_reconstruction_depth.h', 'on12_reconstruction_depth_pass.h',
           'on12_reconstruction_depth_pass.cpp', 'on12_reconstruction_depth_cases.h')
ARTIFACTS = ('on12_reconstruction_protocol_fixture.exe', 'on12_reconstruction_transport_gpu.exe',
             'depth-vs.bin', 'depth-ps.bin', 'cpu-result.private.json')
MANIFEST = 'on12-reconstruction-transport-build.json'
BUILDER = ROOT / 'native/on12_reconstruction_transport_build.ps1'


def verify_build(build):
    build = recover.lab(build); value = json.loads(recover._read(build / MANIFEST, 16384)[0].decode('utf-8-sig'))
    if (not isinstance(value, dict) or set(value) != {'format', 'architecture', 'cpu_only', 'wire_bytes', 'build_sha256', 'depth_build', 'depth_manifest_sha256', 'files'}
            or value['format'] != 's7-on12-reconstruction-transport-build-v1' or value['architecture'] not in ('x86', 'x64')
            or value['cpu_only'] is not True or value['wire_bytes'] != [40, 160, 144, 64] or value['build_sha256'] != digest(BUILDER)
            or not isinstance(value['files'], dict) or set(value['files']) != {*SOURCES, *ARTIFACTS}):
        raise ValueError('Unknown or stale cross-process reconstruction preparation.')
    dependency, dep = depth.verify_build(ROOT / value['depth_build'])
    if digest(dependency / depth.MANIFEST) != value['depth_manifest_sha256']:
        raise ValueError('Depth dependency changed.')
    for name, pin in value['files'].items():
        if digest(build / name) != pin or name in SOURCES and digest(ROOT / 'native' / name) != pin:
            raise ValueError('Transport source or payload changed.')
    for name in ('depth-vs.bin', 'depth-ps.bin'):
        if value['files'][name] != dep['files'][name]:
            raise ValueError('Transport depth shader differs from its checked dependency.')
    cpu = json.loads(recover._read(build / 'cpu-result.private.json', 4096)[0].decode('utf-8-sig'))
    if (cpu.get('passed') is not True or cpu.get('cpu_only') is not True
            or [cpu.get(k) for k in ('header_bytes', 'bind_bytes', 'frame_bytes', 'status_bytes')] != value['wire_bytes']
            or cpu.get('pointer_bytes') != (8 if value['architecture'] == 'x64' else 4)):
        raise ValueError('Cross-architecture ABI checks did not complete.')
    return build, value


def process_identity(process, executable, expected):
    """Keep the actual Popen process handle, not a re-opened/reused PID."""
    kernel = C.WinDLL('kernel32', use_last_error=True)
    kernel.GetProcessTimes.argtypes = [W.HANDLE, C.POINTER(W.FILETIME), C.POINTER(W.FILETIME), C.POINTER(W.FILETIME), C.POINTER(W.FILETIME)]
    kernel.GetProcessTimes.restype = W.BOOL
    kernel.QueryFullProcessImageNameW.argtypes = [W.HANDLE, W.DWORD, W.LPWSTR, C.POINTER(W.DWORD)]
    kernel.QueryFullProcessImageNameW.restype = W.BOOL
    created, exited, system, user = W.FILETIME(), W.FILETIME(), W.FILETIME(), W.FILETIME()
    if not kernel.GetProcessTimes(int(process._handle), C.byref(created), C.byref(exited), C.byref(system), C.byref(user)):
        raise C.WinError(C.get_last_error())
    name = C.create_unicode_buffer(32768); length = W.DWORD(len(name))
    if not kernel.QueryFullProcessImageNameW(int(process._handle), 0, name, C.byref(length)):
        raise C.WinError(C.get_last_error())
    if Path(name.value).resolve() != executable.resolve() or digest(executable) != expected:
        raise RuntimeError('Fixture process path or binary identity changed.')
    return dict(pid=process.pid, parent=os.getpid(), creation=(created.dwHighDateTime << 32) | created.dwLowDateTime, sha256=expected)


def gpu(producer_build, worker_build, output):
    producer_build, producer_manifest = verify_build(producer_build); worker_build, worker_manifest = verify_build(worker_build)
    if producer_manifest['architecture'] != 'x86' or worker_manifest['architecture'] != 'x64':
        raise ValueError('Use an x86 producer and x64 worker.')
    output = recover.lab(output)
    if output.exists() or not output.parent.is_dir() or any(output.is_relative_to(p) or p.is_relative_to(output) for p in (producer_build, worker_build)):
        raise ValueError('Use a fresh separate transport result below work/.')
    recover._no_games(); output.mkdir()
    payload = (('producer.exe', producer_build, producer_manifest), ('worker.exe', worker_build, worker_manifest))
    pins = {}
    for name, build, manifest in payload:
        shutil.copyfile(build / 'on12_reconstruction_transport_gpu.exe', output / name)
        pins[name] = manifest['files']['on12_reconstruction_transport_gpu.exe']
        if digest(output / name) != pins[name]: raise RuntimeError('Fixture changed while copying.')
    for name in ('depth-vs.bin', 'depth-ps.bin'):
        shutil.copyfile(worker_build / name, output / name); pins[name] = worker_manifest['files'][name]
        if digest(output / name) != pins[name]: raise RuntimeError('Worker shader changed while copying.')
    result = dict(synthetic_only=True, game_executed=False, sdk_executed=False, parent_launched_siblings=True,
                  processes={}, exit_codes={}, cleanup_errors=[])
    processes = []; pipe_fds = []; error = None; nonce = secrets.token_hex(16)
    from .load_hook import file_lease
    with ExitStack() as stack:
        for name, pin in pins.items():
            stack.enter_context(file_lease(output / name))
            if digest(output / name) != pin: raise RuntimeError('Frozen transport payload changed.')
        worker_errors = stack.enter_context((output / 'worker-errors.private.txt').open('wb'))
        producer_errors = stack.enter_context((output / 'producer-errors.private.txt').open('wb'))
        try:
            to_worker_read, to_worker_write = os.pipe(); pipe_fds.extend((to_worker_read, to_worker_write))
            to_producer_read, to_producer_write = os.pipe(); pipe_fds.extend((to_producer_read, to_producer_write))
            verify_build(producer_build); verify_build(worker_build); recover._no_games()
            worker = subprocess.Popen([str(output / 'worker.exe'), '--worker', nonce], cwd=output,
                                      stdin=to_worker_read, stdout=to_producer_write, stderr=worker_errors,
                                      close_fds=True, creationflags=subprocess.CREATE_NO_WINDOW)
            processes.append(('worker', worker, output / 'worker.exe', pins['worker.exe']))
            identity = process_identity(worker, output / 'worker.exe', pins['worker.exe']); result['processes']['worker'] = identity
            producer = subprocess.Popen([str(output / 'producer.exe'), '--producer', str(worker.pid), str(identity['creation']), nonce], cwd=output,
                                        stdin=to_producer_read, stdout=to_worker_write, stderr=producer_errors,
                                        close_fds=True, creationflags=subprocess.CREATE_NO_WINDOW)
            processes.append(('producer', producer, output / 'producer.exe', pins['producer.exe']))
            result['processes']['producer'] = process_identity(producer, output / 'producer.exe', pins['producer.exe'])
            for fd in pipe_fds: os.close(fd)
            pipe_fds.clear(); deadline = time.monotonic() + 45
            for label, process, _, _ in processes:
                result['exit_codes'][label] = process.wait(timeout=max(.1, deadline - time.monotonic()))
        except Exception as failure:
            error = failure; result['error_type'] = type(failure).__name__
        finally:
            for fd in pipe_fds: os.close(fd)
            for label, process, executable, pin in processes:
                if process.poll() is None:
                    try:
                        process_identity(process, executable, pin); process.terminate(); process.wait(timeout=10)
                    except Exception as failure:
                        result['cleanup_errors'].append(dict(process=label, error_type=type(failure).__name__))
                result['exit_codes'][label] = process.poll()
    for label in ('producer', 'worker'):
        path = output / f'{label}-result.private.json'
        if path.exists(): result[label] = json.loads(recover._read(path, 16384)[0])
    recover._write_new(output / 'result.private.json', json.dumps(result, indent=2).encode())
    if error is not None: raise error
    if result['exit_codes'] != dict(worker=0, producer=0) or result['cleanup_errors']:
        raise RuntimeError('Cross-process GPU fixture failed; inspect its private results.')
    producer_report, worker_report = result.get('producer', {}), result.get('worker', {})
    if (any(report.get(k) is not v for report in (producer_report, worker_report)
            for k, v in dict(passed=True, sdk_executed=False, game_executed=False).items())
            or producer_report.get('producer_x86') is not True or producer_report.get('no_child_process_creation') is not True
            or worker_report.get('worker_x64') is not True or worker_report.get('resources') != 7 or worker_report.get('resets') != 2
            or any(report.get('frames') != 4 or report.get('epochs') != 2 for report in (producer_report, worker_report))
            or len(producer_report.get('input_hashes', [])) != 4 or producer_report['input_hashes'] != worker_report.get('input_hashes')
            or not 0 <= producer_report.get('maximum_depth_error', float('inf')) < 2e-5):
        raise RuntimeError('Incomplete cross-architecture resource/fence evidence.')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--producer-build', required=True); parser.add_argument('--worker-build', required=True)
    parser.add_argument('--gpu', action='store_true'); parser.add_argument('--output'); args = parser.parse_args()
    if args.gpu:
        if not args.output: parser.error('--gpu requires a fresh --output')
        print(json.dumps(gpu(args.producer_build, args.worker_build, args.output)))
    else:
        if args.output: parser.error('--output requires explicit --gpu')
        for path in (args.producer_build, args.worker_build): verify_build(path)
        print(json.dumps(dict(verified=True, gpu_executed=False)))


if __name__ == '__main__':
    main()
