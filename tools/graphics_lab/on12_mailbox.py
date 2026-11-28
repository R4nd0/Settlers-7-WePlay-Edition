"""GPU conformance for the ordered native metadata probe; no game effect."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
from . import on12_runtime as runtime,dxwrapper,recover


def gpu(build,package,output):
    directory,manifest,_=runtime.verify_build(build);output=recover.lab(output)
    if manifest['variant']!='mailbox-worker':raise ValueError('Use the exact deferred metadata runtime.')
    if output.exists()or not output.parent.is_dir()or output.is_relative_to(directory)or directory.is_relative_to(output):raise ValueError('Use a fresh separate GPU result below work/.')
    runtime.validate_runtime();recover._no_games();payload=dxwrapper.artifacts(package,'dxwrapper-d3d9on12');output.mkdir()
    for name,pin in manifest['files'].items():
        shutil.copyfile(directory/name,output/name)
        if runtime.build.digest(output/name)!=pin:raise RuntimeError('Native metadata artifact changed.')
    for name,data in payload.items():
        if name=='dxwrapper.ini':data=data.replace(b'IncludeProcess=Settlers7R.exe',b'IncludeProcess=on12_runtime_gpu.exe')
        recover._write_new(output/name,data)
    runtime.verify_build(directory);recover._no_games()
    done=subprocess.run([str(output/'on12_runtime_gpu.exe'),manifest['files']['d3d9on12.dll']],cwd=output,capture_output=True,timeout=45,creationflags=subprocess.CREATE_NO_WINDOW)
    result=dict(exit_code=done.returncode,stdout=done.stdout.decode(errors='replace'),stderr=done.stderr.decode(errors='replace'),synthetic_only=True,game_taa_enabled=False)
    recover._write_new(output/'result.private.json',json.dumps(result,indent=2).encode());print(json.dumps(result),flush=True)
    if done.returncode:raise RuntimeError('Native ordered metadata GPU probe failed.')
    value=json.loads(result['stdout'])
    if any(value.get(key)is not True for key in('passed','synthetic_only','ordered_driver_metadata','colorfill_inside_scene','current_image_unchanged','buffer_versions_verified','dynamic_discard_verified','current_shader_streams_verified'))or value.get('rendering_enabled')is not False:
        raise RuntimeError('Unexpected native metadata GPU result.')
    return result


def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--build',type=Path,required=True);parser.add_argument('--package',type=Path,required=True);parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();gpu(args.build,args.package,args.output)


if __name__=='__main__':main()
