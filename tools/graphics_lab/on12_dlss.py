"""Official DLSS backend admission and explicit availability/inference tests."""
from contextlib import ExitStack
import argparse
import json
import math
import shutil
import subprocess

from . import recover, reconstruction_sdk as sdk
from .capture_bootstrap import digest
from .on12_reconstruction_transport import process_identity

ROOT = recover.ROOT
SOURCES = ('on12_dlss_backend.h','on12_dlss_backend.cpp','on12_dlss_parameters.h','on12_dlss_fixture.cpp','on12_dlss_gpu.cpp',
           'on12_reconstruction_backend.h','on12_reconstruction_depth.h','on12_reconstruction_depth_pass.h','on12_reconstruction_depth_cases.h',
           'on12_reconstruction_protocol.h','on12_reconstruction_transport_gpu.h')
ARTIFACTS = ('on12_dlss_fixture.exe','on12_dlss_gpu.exe','cpu-result.private.json',sdk.DLSS_MANIFEST)
MANIFEST = 'on12-dlss-build.json'
BUILDER = ROOT / 'native/on12_dlss_build.ps1'


def verify_build(build):
    build = recover.lab(build); value = json.loads(recover._read(build / MANIFEST,16384)[0].decode('utf-8-sig'))
    if (not isinstance(value,dict) or set(value) != {'format','architecture','cpu_only','sdk_commit','build_sha256','files'}
            or value['format'] != 's7-on12-dlss-build-v1' or value['architecture'] != 'x64' or value['cpu_only'] is not True
            or value['sdk_commit'] != sdk.DLSS_COMMIT or value['build_sha256'] != digest(BUILDER)
            or not isinstance(value['files'],dict) or set(value['files']) != {*SOURCES,*ARTIFACTS,*(f'sdk/{name}' for name in sdk.DLSS_FILES)}):
        raise ValueError('Unknown or stale official DLSS backend build.')
    for name,pin in value['files'].items():
        if digest(build/name) != pin or name in SOURCES and digest(ROOT/'native'/name) != pin: raise ValueError('DLSS source or build artifact changed.')
    for name,(blob,size) in sdk.DLSS_FILES.items():
        if sdk.fingerprints(build/'sdk'/name,size)[0] != blob: raise ValueError('Frozen NVIDIA SDK differs from the official release.')
    cpu = json.loads(recover._read(build/'cpu-result.private.json',4096)[0].decode('utf-8-sig'))
    if any(cpu.get(k) is not v for k,v in dict(passed=True,cpu_only=True,gpu_created=False,alpha_external=True,reactive_not_reinterpreted=True).items()):
        raise ValueError('DLSS CPU parameter checks did not complete.')
    return build,value


def validate_result(report, *, adapter_luid=None, require_inference=False):
    if type(require_inference) is not bool:
        raise ValueError('An explicit inference requirement is needed.')
    if (not isinstance(report,dict) or any(report.get(k) is not v for k,v in dict(passed=True,availability_probe=True,sdk_executed=True,game_executed=False,synthetic_only=True,shutdown_passed=True).items())
            or type(report.get('available')) is not bool or type(report.get('inference_executed')) is not bool):
        raise ValueError('Incomplete real DLSS SDK result.')
    if (type(report.get('adapter_luid')) is not int or not 0 < report['adapter_luid'] <= 0xffffffffffffffff
            or report.get('software') is not False
            or any(type(report.get(k)) is not int or not 0 <= report[k] <= 0xffffffff for k in ('vendor_id', 'device_id'))
            or adapter_luid is not None and report['adapter_luid'] != adapter_luid):
        raise ValueError('The DLSS result does not identify the requested hardware adapter.')
    if not report['available']:
        known = (0xbad00001,0xbad00002,0xbad0000b,0xbad0000c,0xbad00012)
        if (report['inference_executed'] or report.get('frames') != 0 or report.get('initialize_hr') not in (-2005270524,-2147467259)
                or report.get('initialize_hr') == -2147467259 and report.get('init_result') not in known):
            raise ValueError('An unexpected initialization failure is not proof of DLSS unavailability.')
    elif (report['inference_executed'] is not True or report.get('frames') != 4 or report.get('recorded') != 4 or report.get('changed_rgb_pixels',0) <= 100
            or any(type(report.get(k)) not in (int,float) or not math.isfinite(report[k]) for k in ('minimum','maximum')) or report['maximum']-report['minimum'] <= .1):
        raise ValueError('DLSS inference output was not verified.')
    if require_inference and not report['inference_executed']:
        raise ValueError('DLSS was unavailable; no inference was executed on this hardware.')


def gpu(build,output,*,adapter_luid=None,require_inference=False):
    if adapter_luid is not None and (type(adapter_luid)is not int or not 0 < adapter_luid <= 0xffffffffffffffff):
        raise ValueError('Use a nonzero unsigned 64-bit adapter LUID.')
    if type(require_inference)is not bool:raise ValueError('An explicit inference requirement is needed.')
    build,manifest = verify_build(build); output = recover.lab(output)
    if output.exists() or not output.parent.is_dir() or output.is_relative_to(build) or build.is_relative_to(output): raise ValueError('Use a fresh separate DLSS GPU result below work/.')
    recover._no_games(); output.mkdir(); pins = {}
    for name,key in (('on12_dlss_gpu.exe','on12_dlss_gpu.exe'),('nvngx_dlss.dll','sdk/lib/Windows_x86_64/rel/nvngx_dlss.dll'),('NVIDIA-DLSS-LICENSE.txt','sdk/LICENSE.txt')):
        shutil.copyfile(build/key,output/name); pins[name] = manifest['files'][key]
    result = dict(game_executed=False,synthetic_only=True,cleanup_errors=[],adapter_luid=adapter_luid,require_inference=require_inference); process = None; failure = None
    from .load_hook import file_lease
    with ExitStack() as leases:
        for name,pin in pins.items():
            leases.enter_context(file_lease(output/name))
            if digest(output/name) != pin: raise RuntimeError('Frozen DLSS payload changed.')
        logs = leases.enter_context((output/'stdout.private.txt').open('xb')); errors = leases.enter_context((output/'stderr.private.txt').open('xb'))
        try:
            verify_build(build); recover._no_games()
            process = subprocess.Popen([str(output/'on12_dlss_gpu.exe'),'--gpu',*(['--adapter-luid',str(adapter_luid)]if adapter_luid is not None else []),*(['--require-inference']if require_inference else [])],cwd=output,stdout=logs,stderr=errors,creationflags=subprocess.CREATE_NO_WINDOW)
            result['process'] = process_identity(process,output/'on12_dlss_gpu.exe',pins['on12_dlss_gpu.exe']); result['exit_code'] = process.wait(timeout=45)
        except Exception as error:
            failure = error; result['error_type'] = type(error).__name__
        finally:
            if process is not None and process.poll() is None:
                try:
                    process_identity(process,output/'on12_dlss_gpu.exe',pins['on12_dlss_gpu.exe']); process.terminate(); process.wait(timeout=10)
                except Exception as error: result['cleanup_errors'].append(type(error).__name__)
            if process is not None: result['exit_code'] = process.poll()
    path = output/'dlss-result.private.json'
    if path.exists(): result['native'] = json.loads(recover._read(path,16384)[0])
    recover._write_new(output/'result.private.json',json.dumps(result,indent=2).encode())
    if failure is not None: raise failure
    if result.get('exit_code') != 0 or result['cleanup_errors']: raise RuntimeError('DLSS availability/inference run failed; retain private diagnostics.')
    validate_result(result.get('native'),adapter_luid=adapter_luid,require_inference=require_inference); return result


def main():
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--build',required=True); parser.add_argument('--gpu',action='store_true'); parser.add_argument('--output');parser.add_argument('--adapter-luid',type=int);parser.add_argument('--require-inference',action='store_true'); args = parser.parse_args()
    if args.gpu:
        if not args.output: parser.error('--gpu requires a fresh --output')
        print(json.dumps(gpu(args.build,args.output,adapter_luid=args.adapter_luid,require_inference=args.require_inference)))
    else:
        if args.output or args.adapter_luid is not None or args.require_inference: parser.error('Runtime options require explicit --gpu')
        verify_build(args.build); print(json.dumps(dict(verified=True,gpu_created=False,sdk_executed=False)))


if __name__ == '__main__': main()
