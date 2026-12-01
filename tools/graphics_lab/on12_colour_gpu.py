"""Source-bound authored GPU checks for original-colour temporal coverage."""
from contextlib import ExitStack
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
from . import recover,on12_motion_scene as scene,on12_previous_source as compiler,on12_motion_assets as assets,on12_colour_motion as colour,on12_pose_constants

ROOT=recover.ROOT
NATIVE=('on12_colour_motion_gpu.cpp','on12_native_motion_client.h','on12_native_colour_packet.h','on12_native_motion_packet.h','on12_native_mailbox.h','on12_native_mailbox_link.h',
        'on12_motion_assets.h','on12_pose_history.h','on12_pose_bindings.h','on12_alpha_history_policy.h','on12_alpha_dependencies.h','on12_colour_motion_policy.h','water_on12_identity.h')
SOURCES=tuple('native/'+name for name in NATIVE)+('native/on12_colour_motion_build.ps1','tools/graphics_lab/on12_colour_gpu.py',
    'tools/graphics_lab/on12_motion_scene.py','tools/graphics_lab/on12_previous_source.py','tools/graphics_lab/on12_motion_program.py','tools/graphics_lab/on12_motion_pixel.py',
    'tools/graphics_lab/on12_alpha_history_program.py','tools/graphics_lab/on12_motion_assets.py','tools/graphics_lab/on12_colour_motion.py','tools/graphics_lab/on12_pose_constants.py',
    'tools/material_shaders/bytecode.py','tools/material_shaders/semantics.py','tools/material_shaders/inventory.py','tools/material_shaders/shaderlib.py')
PAYLOAD=('on12_colour_motion_gpu.exe','colour.vs.bin','colour.ps.bin','probe.vs.bin','probe.ps.bin','depth.ps.bin','colour-assets.bin','cpu-result.private.json')
MANIFEST='on12-colour-motion-build.json'
CURRENT='''float4x4 g_VSMainViewProjectionMatrix:register(c12);float4x4 g_WorldMatrix:register(c68);float4 g_ColourOnly:register(c40);
struct Input {float4 position:POSITION0;float2 uv:TEXCOORD0;};
struct Output {float4 position:POSITION0;float2 uv:TEXCOORD0;float3 tint:TEXCOORD1;};
Output Scene(Input input){Output o;o.position=mul(g_VSMainViewProjectionMatrix,mul(g_WorldMatrix,input.position));o.uv=input.uv;o.tint=g_ColourOnly.rgb;return o;}
'''
COLOUR='''sampler2D Surface:register(s0);sampler2D Noise:register(s2);float4 Sky:register(c8);
float4 Color(float2 uv:TEXCOORD0,float3 tint:TEXCOORD1):COLOR0 {float noise=tex2D(Noise,uv*8).r;float4 base=tex2D(Surface,uv);
return float4(base.rgb*tint*Sky.rgb,step(.5,base.a*noise));}'''
PROBE='''sampler2D Original:register(s15);float4 SavedA:register(c222);float4 SavedB:register(c223);
struct Result {float4 colour:COLOR0;float4 state:COLOR1;float4 coverage:COLOR2;};
Result Probe(float2 uv:TEXCOORD0,float3 tint:TEXCOORD1){Result o;o.colour=tex2D(Original,uv)*float4(tint,1);
o.state=float4(SavedA.x,SavedA.y,SavedB.z,SavedB.w);o.coverage=float4(SavedA.z+SavedB.x,0,0,.5);return o;}'''

def digest(path):return hashlib.sha256(Path(path).read_bytes()).hexdigest()

def prepare(output):
    output=recover.lab(output)
    if output.exists() or not output.parent.is_dir():raise ValueError('Use a fresh colour-motion build below work/.')
    pins={name:digest(ROOT/name) for name in SOURCES};output.mkdir()
    for name in NATIVE:shutil.copy2(ROOT/'native'/name,output/name)
    vs=compiler.compile_vertex(CURRENT,'Scene');ps=compiler.compile_shader(COLOUR,'Color','ps_3_0')
    generated,_=compiler.prepare(CURRENT,'Scene');prior=compiler.compile_previous(generated);coverage=colour.coverage_vertex(CURRENT,'Scene','uv')
    pair=scene.compose(vs,ps,prior,True,True,coverage)
    raw=on12_pose_constants.opt_in(assets.assemble([pair],native_keys=True))
    probe_vs=CURRENT+'\nfloat4 ProbeA:register(c248);float4 ProbeB:register(c252);Output Probe(Input input){Output o=Scene(input);o.tint=(ProbeA.rgb+ProbeB.rgb)*.5;return o;}'
    shaders={'colour.vs.bin':vs,'colour.ps.bin':ps,'probe.vs.bin':compiler.compile_vertex(probe_vs,'Probe'),
        'probe.ps.bin':compiler.compile_shader(PROBE,'Probe','ps_3_0'),'depth.ps.bin':compiler.compile_shader('float4 Depth():COLOR0{return 0;}','Depth','ps_3_0'),'colour-assets.bin':raw}
    for name,data in shaders.items():(output/name).write_bytes(data)
    record=dict(format='s7-on12-colour-motion-build-v1',architecture='x86',sources=pins,files={name:digest(output/name) for name in shaders},sealed=False)
    (output/MANIFEST).write_text(json.dumps(record,indent=2));return output

def seal(output):
    output=recover.lab(output);record=json.loads((output/MANIFEST).read_text())
    if any(digest(ROOT/name)!=pin for name,pin in record['sources'].items()):raise ValueError('Colour-motion sources changed during build.')
    for name in PAYLOAD:record['files'][name]=digest(output/name)
    record['sealed']=True;(output/MANIFEST).write_text(json.dumps(record,indent=2));return verify(output)[0]

def verify(output):
    output=recover.lab(output);record=json.loads(recover._read(output/MANIFEST,32768)[0])
    if (set(record)!={'format','architecture','sources','files','sealed'} or record['format']!='s7-on12-colour-motion-build-v1' or record['architecture']!='x86' or record['sealed'] is not True
            or set(record['sources'])!=set(SOURCES) or set(record['files'])!=set(PAYLOAD)):raise ValueError('Unknown or incomplete colour-motion build.')
    if any(digest(ROOT/name)!=pin for name,pin in record['sources'].items()) or any(digest(output/name)!=pin for name,pin in record['files'].items()):raise ValueError('Colour-motion source or payload changed.')
    if any(digest(output/name)!=record['sources']['native/'+name] for name in NATIVE):raise ValueError('Frozen colour-motion headers changed.')
    cpu=json.loads(recover._read(output/'cpu-result.private.json',4096)[0])
    if cpu!=dict(passed=True,cpu_only=True,gpu_created=False,colour_assets_verified=True):raise ValueError('Colour-motion CPU admission did not complete.')
    return output,record

def gpu(build,runtime,package,output):
    from . import on12_runtime,dxwrapper
    from .load_hook import file_lease
    build,record=verify(build);runtime,runtime_record,_=on12_runtime.verify_build(runtime);output=recover.lab(output)
    if runtime_record['variant']!='mailbox-worker' or output.exists() or not output.parent.is_dir() or output.is_relative_to(build) or build.is_relative_to(output):raise ValueError('Use a fresh separate GPU case and source runtime.')
    recover._no_games();output.mkdir()
    for name in PAYLOAD:
        shutil.copy2(build/name,output/name)
        if digest(output/name)!=record['files'][name]:raise RuntimeError('Colour-motion payload changed while copying.')
    for name,raw in dxwrapper.artifacts(package,'dxwrapper-d3d9on12').items():
        if name=='dxwrapper.ini':raw=raw.replace(b'IncludeProcess=Settlers7R.exe',b'IncludeProcess=on12_colour_motion_gpu.exe')
        recover._write_new(output/name,raw)
    for name in on12_runtime.PAYLOAD:
        shutil.copy2(runtime/name,output/name)
        if digest(output/name)!=runtime_record['files'][name]:raise RuntimeError('Colour-motion runtime changed.')
    with ExitStack() as leases:
        for name in (*PAYLOAD,*on12_runtime.PAYLOAD,'d3d9.dll','dxwrapper.dll','dxwrapper.ini'):leases.enter_context(file_lease(output/name))
        verify(build);on12_runtime.verify_build(runtime);recover._no_games()
        done=subprocess.run([str(output/'on12_colour_motion_gpu.exe'),runtime_record['files']['d3d9on12.dll']],cwd=output,capture_output=True,timeout=60,creationflags=subprocess.CREATE_NO_WINDOW)
    result=dict(exit_code=done.returncode,stdout=done.stdout.decode(errors='replace'),stderr=done.stderr.decode(errors='replace'),synthetic_only=True,game_executed=False)
    recover._write_new(output/'result.private.json',json.dumps(result,indent=2).encode())
    if done.returncode:raise RuntimeError('Original-colour GPU counterexample failed; retain private diagnostics.')
    report=json.loads(result['stdout'])
    for name in ('passed','original_rgba_exact','holes_preserve_background','new_opaque_invalidates_background','motion_and_reactive_matched','lighting_only_changes_reuse','local_alpha_changes_reject','noise_sampler_epoch_geometry_guards','original_mrts_constants_sampler_restored'):
        if report.get(name)is not True:raise RuntimeError('Incomplete original-colour GPU evidence.')
    if report.get('frames')!=16 or report.get('game_executed')is not False:raise RuntimeError('Wrong colour-motion GPU extent.')
    return result

def main():
    p=argparse.ArgumentParser(description=__doc__);g=p.add_mutually_exclusive_group(required=True);g.add_argument('--prepare');g.add_argument('--seal');g.add_argument('--build');p.add_argument('--runtime');p.add_argument('--package');p.add_argument('--output');a=p.parse_args()
    if a.prepare:print(prepare(a.prepare))
    elif a.seal:print(seal(a.seal))
    elif a.output:
        if not a.runtime or not a.package:p.error('GPU cases require --runtime and --package')
        print(json.dumps(gpu(a.build,a.runtime,a.package,a.output)))
    else:verify(a.build);print(json.dumps(dict(verified=True,gpu_created=False)))

if __name__=='__main__':main()
