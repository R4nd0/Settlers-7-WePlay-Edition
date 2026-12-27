"""Source-bound SDK worker and x86 client; explicit end-to-end GPU fixture."""
from contextlib import ExitStack
import argparse
import json
import os
import secrets
import shutil
import subprocess
import time

from . import recover, on12_fsr as fsr, on12_dlss as dlss, on12_reconstruction_resolve as resolve, reconstruction_sdk
from .capture_bootstrap import digest
from .on12_reconstruction_transport import process_identity

ROOT = recover.ROOT
SOURCES = ('on12_reconstruction_protocol.h', 'on12_reconstruction_worker_protocol.h', 'on12_reconstruction_link.h', 'on12_reconstruction_worker_fixture.cpp',
           'on12_reconstruction_depth.h', 'on12_reconstruction_depth_pass.h', 'on12_reconstruction_depth_cases.h', 'on12_reconstruction_transport_gpu.h',
           'on12_reconstruction_resolve.h', 'on12_reconstruction_resolve.cpp', 'on12_spatial_pass.h', 'on12_spatial_pass.cpp',
           'on12_reconstruction_backend.h','on12_fsr_parameters.h', 'on12_fsr_selection.h', 'on12_fsr_rest.h', 'on12_fsr_rest.hlsl', 'on12_fsr_still.h', 'on12_fsr_still.hlsl', 'on12_fsr_device.h', 'on12_fsr_backend.h', 'on12_fsr_backend.cpp', 'on12_reconstruction_worker.cpp', 'on12_temporal.h', 'on12_temporal.cpp', 'on12_temporal_camera.h', 'on12_temporal_camera.cpp', 'on12_reconstruction_client_gpu.cpp')
SOURCES += ('on12_dlss_backend.h','on12_dlss_backend.cpp','on12_dlss_generation.h','on12_dlss_generation.cpp','on12_dlss_generation_gpu.cpp','on12_dlss_parameters.h','on12_reconstruction_provider.h','on12_reconstruction_provider.cpp')
SOURCES += ('on12_frame_generation.h', 'on12_frame_generation.cpp', 'on12_frame_generation_movers.h', 'on12_frame_generation_movers.hlsl', 'on12_frame_generation_movers_fixture.cpp', 'on12_frame_generation_wire.h', 'on12_frame_generation_camera.h', 'on12_frame_generation_camera_fixture.cpp')
SOURCES += ('on12_frame_pacing_policy.h', 'remaster_frame_contract.h', 'on12_remaster_passes.h', 'on12_remaster_worker.h', 'remaster_graph.h', 'remaster_graph.cpp',
            'remaster_effects.h', 'remaster_effects.cpp', 'remaster_common.hlsli', 'remaster_ao.hlsl', 'remaster_look.hlsl')
SHADERS = ('resolve-vs.bin', 'prepare-ps.bin', 'compose-ps.bin', 'spatial-vs.bin', 'spatial-ps.bin')
RUNTIME = ('amd_fidelityfx_loader_dx12.dll', 'amd_fidelityfx_upscaler_dx12.dll', 'AMD-FSR-LICENSE.txt','nvngx_dlss.dll','nvngx_dlssg.dll','NVIDIA-DLSS-LICENSE.txt','amd_fidelityfx_framegeneration_dx12.dll')
MODES = dict(auto=4,fsr=1,fsr31=2,fsr41=3,dlss=5,fsr23=6)
FSR_VERSIONS = dict(fsr41='4.1.', fsr31='3.1.', fsr23='2.3.')
ENCODINGS = dict(linear=1,srgb=2,perceptual=3)
MANIFEST = 'on12-reconstruction-worker-build.json'
BUILDER = ROOT / 'native/on12_reconstruction_worker_build.ps1'


def program(role): return 'on12_reconstruction_worker.exe' if role == 'worker' else 'on12_reconstruction_client_gpu.exe'


PRODUCT_MANIFEST = 'on12-product-worker-build.json'
# The release worker (native/on12_product_worker_build.ps1); NVIDIA NGX/DLSS only with -DlssBuild.
PRODUCT_RUNTIME = ('amd_fidelityfx_loader_dx12.dll', 'amd_fidelityfx_upscaler_dx12.dll', 'AMD-FSR-LICENSE.txt',
                   'amd_fidelityfx_framegeneration_dx12.dll')


def runtime(manifest):
    """Runtime files staged next to the worker for this build."""
    return PRODUCT_RUNTIME if manifest.get('format') == 's7-on12-product-worker-build-v1' and not manifest.get('dlss') else RUNTIME


def verify_product_build(build):
    build = recover.lab(build); value = json.loads(recover._read(build / PRODUCT_MANIFEST, 16384)[0].decode('utf-8-sig'))
    if (not isinstance(value, dict) or value.get('format') != 's7-on12-product-worker-build-v1' or type(value.get('dlss')) is not bool
            or value.get('build_sha256') != digest(ROOT / 'native/on12_product_worker_build.ps1')
            or not isinstance(value.get('files'), dict) or not {program('worker'), *runtime(value)} <= set(value['files'])
            or any('nvngx' in name.lower() for name in value['files']) is not value['dlss']):
        raise ValueError('Unknown or stale release SDK worker.')
    for name, pin in value['files'].items():
        if digest(build / name) != pin:
            raise ValueError('Release SDK worker artifact changed.')
    return build, {**value, 'role': 'worker', 'architecture': 'x64'}


def verify_build(build):
    if not (recover.lab(build) / MANIFEST).exists() and (recover.lab(build) / PRODUCT_MANIFEST).exists():
        return verify_product_build(build)
    build = recover.lab(build); value = json.loads(recover._read(build / MANIFEST, 16384)[0].decode('utf-8-sig'))
    if (not isinstance(value, dict) or set(value) != {'format', 'role', 'architecture', 'cpu_only', 'wire_bytes', 'build_sha256', 'resolve_build', 'resolve_manifest_sha256', 'fsr_build', 'fsr_manifest_sha256','dlss_build','dlss_manifest_sha256','fg_sdk','fg_manifest_sha256', 'files'}
            or value['format'] != 's7-on12-reconstruction-worker-build-v2' or value['role'] not in ('producer', 'worker')
            or value['architecture'] != ('x64' if value['role'] == 'worker' else 'x86') or value['cpu_only'] is not True
            or value['wire_bytes'] != [160, 168, 128] or value['build_sha256'] != digest(BUILDER)):
        raise ValueError('Unknown or stale SDK worker/client preparation.')
    expected = {*SOURCES, *SHADERS, 'on12_reconstruction_worker_fixture.exe', 'cpu-result.private.json', program(value['role'])}
    if value['role'] == 'worker': expected.update(RUNTIME)
    if not isinstance(value['files'], dict) or set(value['files']) != expected: raise ValueError('Incomplete SDK worker payload.')
    resolved, rm = resolve.verify_build(ROOT / value['resolve_build']); sdk, sm = fsr.verify_build(ROOT / value['fsr_build'])
    nvidia,nm = dlss.verify_build(ROOT/value['dlss_build'])
    fg, fm = reconstruction_sdk.verify_amd_fg(ROOT / value['fg_sdk'])
    if digest(fg / reconstruction_sdk.FG_MANIFEST) != value['fg_manifest_sha256']: raise ValueError('The frame generation SDK dependency changed.')
    if digest(resolved / resolve.MANIFEST) != value['resolve_manifest_sha256'] or digest(sdk / fsr.MANIFEST) != value['fsr_manifest_sha256'] or digest(nvidia/dlss.MANIFEST) != value['dlss_manifest_sha256']:
        raise ValueError('A verified SDK worker dependency changed.')
    for name, pin in value['files'].items():
        if digest(build / name) != pin or name in SOURCES and digest(ROOT / 'native' / name) != pin:
            raise ValueError('SDK worker source or artifact changed.')
    for name in SHADERS:
        if value['files'][name] != rm['files'][name]: raise ValueError('SDK preparation/composition shader changed.')
    if value['role'] == 'worker':
        for name in RUNTIME:
            if name == 'amd_fidelityfx_framegeneration_dx12.dll':
                if value['files'][name] != fm['files']['Kits/FidelityFX/signedbin/' + name]['sha256']: raise ValueError('Official frame generation runtime changed.')
                continue
            if name in ('nvngx_dlss.dll','nvngx_dlssg.dll','NVIDIA-DLSS-LICENSE.txt'):
                source='sdk/LICENSE.txt' if name.endswith('.txt') else 'sdk/lib/Windows_x86_64/rel/'+name
                if value['files'][name] != nm['files'][source]:raise ValueError('Official NVIDIA runtime or license changed.')
                continue
            source = 'sdk/Kits/FidelityFX/docs/license.md' if name.endswith('.txt') else 'sdk/Kits/FidelityFX/signedbin/' + name
            if value['files'][name] != sm['files'][source]: raise ValueError('Official SDK runtime or license changed.')
    cpu = json.loads(recover._read(build / 'cpu-result.private.json', 4096)[0].decode('utf-8-sig'))
    if (cpu.get('passed') is not True or cpu.get('cpu_only') is not True or cpu.get('legacy_abi_unchanged') is not True
            or cpu.get('pointer_bytes') != (8 if value['role'] == 'worker' else 4)
            or [cpu.get(k) for k in ('bind_bytes', 'frame_bytes', 'status_bytes')] != value['wire_bytes']):
        raise ValueError('SDK worker ABI checks did not complete.')
    return build, value


def gpu(producer_build, worker_build, output, selection='auto', disconnect=False,delayed_bind=False,encoding='linear',adapter_luid=None):
    if adapter_luid is not None and (type(adapter_luid) is not int or not 0 < adapter_luid <= 0xffffffffffffffff): raise ValueError('Use a nonzero unsigned 64-bit adapter LUID.')
    modes = MODES
    if selection not in modes or type(disconnect) is not bool or type(delayed_bind) is not bool or encoding not in ENCODINGS: raise ValueError('Unknown SDK worker selection/close/color mode.')
    producer_build, pm = verify_build(producer_build); worker_build, wm = verify_build(worker_build)
    if pm['role'] != 'producer' or wm['role'] != 'worker': raise ValueError('Use the x86 client and x64 runtime worker.')
    output = recover.lab(output)
    if output.exists() or not output.parent.is_dir() or any(output.is_relative_to(p) or p.is_relative_to(output) for p in (producer_build, worker_build)):
        raise ValueError('Use a fresh separate SDK-worker GPU result below work/.')
    recover._no_games(); output.mkdir(); pins = {}
    for name, source, manifest in ((program('producer'), producer_build, pm), (program('worker'), worker_build, wm)):
        shutil.copyfile(source / name, output / name); pins[name] = manifest['files'][name]
    for name in (*SHADERS, *runtime(wm)):
        shutil.copyfile(worker_build / name, output / name); pins[name] = wm['files'][name]
    result = dict(synthetic_only=True, game_executed=False, requested=selection, disconnect=disconnect,delayed_bind=delayed_bind,color_encoding=ENCODINGS[encoding], parent_launched_siblings=True, processes={}, exit_codes={}, cleanup_errors=[])
    processes = []; fds = []; error = None; nonce = secrets.token_hex(16)
    from .load_hook import file_lease
    with ExitStack() as leases:
        for name, pin in pins.items():
            leases.enter_context(file_lease(output / name))
            if digest(output / name) != pin: raise RuntimeError('SDK worker payload changed while copying.')
        worker_errors = leases.enter_context((output / 'worker-errors.private.txt').open('wb')); producer_errors = leases.enter_context((output / 'producer-errors.private.txt').open('wb'))
        try:
            ar, aw = os.pipe(); fds.extend((ar, aw)); br, bw = os.pipe(); fds.extend((br, bw))
            verify_build(producer_build); verify_build(worker_build); recover._no_games()
            worker = subprocess.Popen([str(output / program('worker')), '--worker', nonce], cwd=output, stdin=ar, stdout=bw, stderr=worker_errors,
                                      close_fds=True, creationflags=subprocess.CREATE_NO_WINDOW)
            processes.append(('worker', worker, output / program('worker'), pins[program('worker')]))
            identity = process_identity(worker, output / program('worker'), pins[program('worker')]); result['processes']['worker'] = identity
            if delayed_bind:
                time.sleep(12)
                if worker.poll() is not None:raise RuntimeError('The idle worker exited before its delayed source bind.')
                result['alive_after_delayed_bind_seconds']=12
            producer_args = [str(output / program('producer')), '--producer', str(worker.pid), str(identity['creation']), nonce, str(modes[selection])]
            producer_args.extend(('--color-encoding',str(ENCODINGS[encoding])))
            if adapter_luid is not None: producer_args.extend(('--adapter-luid', str(adapter_luid)))
            if disconnect: producer_args.append('--disconnect')
            producer = subprocess.Popen(producer_args,
                                        cwd=output, stdin=br, stdout=aw, stderr=producer_errors, close_fds=True, creationflags=subprocess.CREATE_NO_WINDOW)
            processes.append(('producer', producer, output / program('producer'), pins[program('producer')]))
            result['processes']['producer'] = process_identity(producer, output / program('producer'), pins[program('producer')])
            for fd in fds: os.close(fd)
            fds.clear(); deadline = time.monotonic() + 45
            for label, proc, _, _ in processes: result['exit_codes'][label] = proc.wait(timeout=max(.1, deadline - time.monotonic()))
        except Exception as failure:
            error = failure; result['error_type'] = type(failure).__name__
        finally:
            for fd in fds: os.close(fd)
            for label, proc, executable, pin in processes:
                if proc.poll() is None:
                    try:
                        process_identity(proc, executable, pin); proc.terminate(); proc.wait(timeout=10)
                    except Exception as failure:
                        result['cleanup_errors'].append(dict(process=label, error_type=type(failure).__name__))
                result['exit_codes'][label] = proc.poll()
    for label in ('producer', 'worker'):
        path = output / f'{label}-result.private.json'
        if path.exists(): result[label] = json.loads(recover._read(path, 16384)[0])
    recover._write_new(output / 'result.private.json', json.dumps(result, indent=2).encode())
    if error is not None: raise error
    if result['exit_codes'] != dict(worker=0, producer=0) or result['cleanup_errors']:
        raise RuntimeError('SDK worker/client GPU chain failed; retain private results.')
    p, w = result.get('producer', {}), result.get('worker', {})
    if (any(r.get('passed') is not True or r.get('sdk_executed') is not True or r.get('frames') != 4 or r.get('epochs') != 2 or r.get('color_encoding')!=ENCODINGS[encoding] for r in (p, w))
            or p.get('producer_x86') is not True or p.get('no_child_process_creation') is not True or p.get('native_alpha_exact') is not True
            or w.get('worker_x64') is not True or w.get('pixel_readbacks') != 0 or w.get('resets') != 2 or w.get('committed') != 4 or w.get('recorded') != 4
            or w.get('peer_disconnected') is not disconnect or p.get('closed_without_stop') is not disconnect or not w.get('selected') or p.get('selected') != w['selected'] + (f" ({w['skipped']})" if w.get('skipped') else '')
            or p.get('alpha_pixels') != 4*960*540 or any(p.get(k, 0) <= 100 for k in ('known_pixels', 'current_pixels', 'changed_rgb_pixels'))):
        raise RuntimeError('Incomplete SDK worker/alpha/fallback evidence.')
    if selection in FSR_VERSIONS and not w['selected'].startswith(FSR_VERSIONS[selection]):
        raise RuntimeError('SDK worker selected a different provider.')
    validate_provider(w,selection)
    return result


def validate_provider(value,selection):
    selected=value.get('selected','');nvidia=selected.startswith('DLSS ')
    if selection=='auto':
        if value.get('dlss_attempted') is not True or value.get('fallback_used') is not (not nvidia):
            raise ValueError('Automatic selection did not verify DLSS or its fallback.')
        if not nvidia and (type(value.get('dlss_initialize_hr')) is not int or value['dlss_initialize_hr']>=0):
            raise ValueError('FSR fallback lacks a rejected DLSS initialization.')
    elif selection=='dlss':
        if not nvidia or value.get('fallback_used') is not False:raise ValueError('Explicit DLSS was silently replaced.')
    elif selection == 'fsr' or selection in FSR_VERSIONS:
        if nvidia or value.get('dlss_attempted') is not False or value.get('fallback_used') is not False:raise ValueError('Explicit FSR did not retain its backend.')
    else:raise ValueError('Unknown provider selection.')


def main():
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--producer-build', required=True); parser.add_argument('--worker-build', required=True)
    parser.add_argument('--gpu', action='store_true'); parser.add_argument('--output'); parser.add_argument('--selection', choices=tuple(MODES), default='auto'); parser.add_argument('--disconnect', action='store_true'); parser.add_argument('--delayed-bind',action='store_true'); parser.add_argument('--encoding',choices=tuple(ENCODINGS),default='linear'); parser.add_argument('--adapter-luid',type=int); args = parser.parse_args()
    if args.gpu:
        if not args.output: parser.error('--gpu requires a fresh --output')
        print(json.dumps(gpu(args.producer_build,args.worker_build,args.output,args.selection,args.disconnect,args.delayed_bind,args.encoding,args.adapter_luid)))
    else:
        if args.output or args.selection != 'auto' or args.disconnect or args.delayed_bind or args.encoding!='linear' or args.adapter_luid is not None: parser.error('Runtime options require explicit --gpu')
        verify_build(args.producer_build); verify_build(args.worker_build); print(json.dumps(dict(verified=True, sdk_executed=False, gpu_created=False)))


if __name__ == '__main__': main()
