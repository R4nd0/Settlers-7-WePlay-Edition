"""Authored shader-only GPU counterexamples for local alpha-history eligibility."""
import argparse
import json
from pathlib import Path
import shutil
import struct
import subprocess
from . import on12_alpha_history_program as program,on12_motion_pixel as motion,on12_previous_source as compiler
from . import on12_spatial,dxwrapper,recover,on12_runtime

ROOT=on12_spatial.ROOT
SOURCES=('native/on12_alpha_history_gpu.cpp','native/water_on12_identity.h','tools/graphics_lab/on12_alpha_history.py',
    'tools/graphics_lab/on12_alpha_history_program.py','tools/graphics_lab/on12_motion_pixel.py','tools/graphics_lab/on12_motion_program.py','tools/graphics_lab/on12_previous_source.py')
ARTIFACTS=('on12_alpha_history_gpu.exe','current.vs.bin',*[f'{name}-{kind}.ps.bin'for kind in('float','half')for name in('original','guarded','reference')],*[f'layout-{kind}.bin'for kind in('float','half')])
MANIFEST='on12-alpha-history-build.json'


def prepare(output):
    output=recover.lab(output)
    if output.exists()or not output.parent.is_dir():raise ValueError('Use a fresh alpha-history build below work/.')
    vertex='''struct I{float4 p:POSITION0;float2 uv:TEXCOORD0;};struct O{float4 p:POSITION0;float2 uv:TEXCOORD0;float4 before:TEXCOORD1;float4 now:TEXCOORD2;};
O VS(I i){O o;o.p=i.p;o.uv=i.uv;o.now=i.p;o.before=i.p+float4(.03125,-.0625,0,0);return o;}'''
    payload={'current.vs.bin':compiler.compile_vertex(vertex,'VS')}
    for kind in('float','half'):
        body=f'''sampler2D atlas:register(s0);float4 PS(float2 uv:TEXCOORD0):COLOR0{{{kind}4 value=tex2D(atlas,uv);clip(value.a-.35);return float4(uv*.5+.25,.6,value.a);}}'''
        original=compiler.compile_shader(body,'PS','ps_3_0');merged=motion.merge_pixel(original,1,2)
        guarded=program.guard_alpha_history(merged.code,merged.target,material_qualifier=(merged.confidence_register,1))
        reference=f'''sampler2D currentAtlas:register(s0);sampler2D previousAtlas:register(s15);float Confidence:register(c37);float MaterialProof:register(c38);
float4 PS(float2 uv:TEXCOORD0):COLOR0{{{kind}4 a=tex2D(currentAtlas,uv);clip(a.a-.35);{kind}4 b=tex2D(previousAtlas,uv);
if(Confidence<=0)return 0;return float4(1,2,1,a.a==b.a&&MaterialProof==1?Confidence:0);}}'''
        payload.update({f'original-{kind}.ps.bin':original,f'guarded-{kind}.ps.bin':guarded.code,
            f'reference-{kind}.ps.bin':compiler.compile_shader(reference,'PS','ps_3_0'),
            f'layout-{kind}.bin':struct.pack('<3I',merged.target,merged.raster_register,merged.confidence_register)})
    output.mkdir()
    for name,raw in payload.items():recover._write_new(output/name,raw)


def verify(build):
    build=recover.lab(build);raw,_=recover._read(build/MANIFEST,32768);value=json.loads(raw.decode('utf-8-sig'))
    if (not isinstance(value,dict)or set(value)!={'format','files','build_sha256','gpu_executed'}or value['format']!='s7-on12-alpha-history-build-v1'
        or value['gpu_executed']is not False or value['build_sha256']!=on12_spatial.loader.digest(ROOT/'native/on12_alpha_history_build.ps1')
        or set(value['files'])!={*SOURCES,*ARTIFACTS}):raise ValueError('Unknown alpha-history preparation.')
    for name,pin in value['files'].items():
        path=ROOT/name if name in SOURCES else build/name
        if on12_spatial.loader.digest(path)!=pin:raise ValueError('Alpha-history source or artifact changed.')
        if name in SOURCES and on12_spatial.loader.digest(build/Path(name).name)!=pin:raise ValueError('Frozen alpha-history source changed.')
    return build,value


def gpu(build,package,output,runtime=None):
    build,manifest=verify(build);output=recover.lab(output)
    if output.exists()or not output.parent.is_dir():raise ValueError('Use a fresh GPU result directory.')
    local=metadata=None
    if runtime is not None:local,metadata,_=on12_runtime.verify_build(runtime)
    on12_runtime.validate_runtime();recover._no_games();output.mkdir();results=[]
    for label in(('windows-on12','local-on12')if local else('windows-on12',)):
        recover._no_games();case=output/label;case.mkdir()
        for name in ARTIFACTS:
            shutil.copyfile(build/name,case/name)
            if on12_spatial.loader.digest(case/name)!=manifest['files'][name]:raise RuntimeError('Alpha-history artifact changed.')
        for name,raw in dxwrapper.artifacts(package,'dxwrapper-d3d9on12').items():
            if name=='dxwrapper.ini':raw=raw.replace(b'IncludeProcess=Settlers7R.exe',b'IncludeProcess=on12_alpha_history_gpu.exe')
            recover._write_new(case/name,raw)
        expected=on12_spatial.WINDOWS_ON12
        if label=='local-on12':
            expected=metadata['files']['d3d9on12.dll']
            for name in on12_runtime.PAYLOAD:
                shutil.copyfile(local/name,case/name)
                if on12_spatial.loader.digest(case/name)!=metadata['files'][name]:raise RuntimeError('Alpha-history runtime changed.')
        verify(build);recover._no_games()
        done=subprocess.run([str(case/'on12_alpha_history_gpu.exe'),expected],cwd=case,capture_output=True,timeout=45,creationflags=subprocess.CREATE_NO_WINDOW)
        report=dict(case=label,exit_code=done.returncode,stdout=done.stdout.decode(errors='replace'),stderr=done.stderr.decode(errors='replace'),synthetic_only=True)
        results.append(report);recover._atomic(output/'result.private.json',json.dumps(results,indent=2).encode());print(json.dumps(report),flush=True)
        if done.returncode:raise RuntimeError('Alpha-history shader GPU comparison failed.')
        parsed=json.loads(report['stdout'])
        if any(parsed.get(k)is not True for k in('passed','synthetic_only','shader_only','original_color_exact','independent_confidence_matched','material_qualifier_verified'))or parsed.get('native_history_integrated')is not False:
            raise RuntimeError('Incomplete alpha-history shader evidence.')


def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--prepare',type=Path);parser.add_argument('--build',type=Path)
    parser.add_argument('--package',type=Path);parser.add_argument('--output',type=Path);parser.add_argument('--runtime',type=Path);args=parser.parse_args()
    if args.prepare is not None:
        if any(x is not None for x in(args.build,args.package,args.output,args.runtime)):parser.error('Use preparation or explicit GPU execution.')
        prepare(args.prepare)
    elif all(x is not None for x in(args.build,args.package,args.output)):gpu(args.build,args.package,args.output,args.runtime)
    else:parser.error('Use --prepare, or --build --package --output.')


if __name__=='__main__':main()
