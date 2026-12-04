"""Prepare exact native motion shader pairs from a pinned private game archive.

CPU only. Original execution words are preserved; neither draw identity nor
temporal readiness is inferred from shader coverage. Derived game data stays
below work/ and is never part of the repository.
"""
import argparse
import hashlib
import json
import mmap
import os
from pathlib import Path
import re

from tools.material_shaders import inventory,shaderlib
from . import recover,on12_previous_source as previous,on12_motion_program as vertex,on12_motion_pixel as pixel,on12_motion_assets as assets,on12_alpha_history_program as alpha
from . import on12_pose_constants as pose_constants
from . import on12_colour_motion as colour

ASSETS='motion-native-assets.private.bin'
REPORT='motion-scene.private.json'
SOURCES=('tools/graphics_lab/on12_motion_scene.py','tools/graphics_lab/on12_previous_source.py',
    'tools/graphics_lab/on12_motion_program.py','tools/graphics_lab/on12_motion_pixel.py','tools/graphics_lab/on12_motion_assets.py',
    'tools/material_shaders/inventory.py','tools/material_shaders/shaderlib.py','tools/material_shaders/bytecode.py',
    'tools/material_shaders/semantics.py','tools/lan/bba.py')
SOURCES+=('tools/graphics_lab/on12_alpha_history_program.py',)
SOURCES+=('tools/graphics_lab/on12_pose_constants.py',)
SOURCES+=('tools/graphics_lab/on12_colour_motion.py',)


class Family:
    def __init__(self,archive,resource,read):
        self.name=resource.rsplit('/',1)[-1].rsplit('_',2)[0]
        self.data=read(resource);self.masked=shaderlib._masked(self.data)
        match=shaderlib.SOURCE.search(self.data)
        if not match:raise ValueError('Shader library lacks its original HLSL source.')
        end=self.data.index(b'}$'+match[1],match.end())
        self.prefix=self.data[:end+2+len(match[1])]+b'\n'
        self.records={r[1].decode():r for r in shaderlib.RECORD.finditer(self.masked)}
        self.source=previous.preprocess(self.data[match.end():end],resource,read)

    def body(self,name):
        record=self.records[name];end=previous.closing(self.masked.decode('ascii'),record.end()-1,'{','}')
        return record,end,self.data[record.end():end]

    def library(self,name):
        record,end,_=self.body(name)
        return shaderlib.parse(self.prefix+self.data[record.start():end+1])

    def pixel(self,name,seen=()):
        if name in seen or len(seen)>=16:raise ValueError('Cyclic pixel shader sharing.')
        _,_,body=self.body(name)
        if any(shaderlib.BYTECODE.finditer(body)):
            found=[b for b in self.library(name).blocks if b.stage=='pixel']
            if found:
                if len(found)!=1:raise ValueError('Ambiguous original pixel shader.')
                return found[0]
        shares=re.findall(rb'(?m)^\s*ps_share\s*=\s*([A-Za-z_]\w*)\s*;',body)
        if len(shares)!=1:raise ValueError('Missing explicit pixel shader sharing reference.')
        return self.pixel(shares[0].decode(),(*seen,name))


def compatible(vs,ps):
    outputs={vertex.semantic(v[0]):v[1]for v in vertex.declarations(vertex.checked(vs))[1].values()}
    required={vertex.semantic(i.words[1]):i.words[2]&vertex.MASK for i in pixel.checked(ps)
        if i.opcode==vertex.DCL and vertex.register_type(i.words[2])==vertex.INPUT}
    return all(semantic in outputs and not mask&~outputs[semantic]for semantic,mask in required.items())


def compose(vs,ps,prior,alpha_history=False,colour_motion=False,coverage=None):
    merged=vertex.merge_vertex(vs,prior,pixel_program=ps)
    combined=pixel.merge_pixel(ps,merged.texcoord,merged.current_components)
    original=[i.words for i in vertex.checked(vs)if i.opcode not in vertex.SETUP]
    if len(original)!=len(merged.original_execution_offsets):raise RuntimeError('Original vertex instructions changed.')
    import struct
    if any(struct.unpack_from('<'+'I'*len(words),merged.code,offset)!=words for offset,words in zip(merged.original_execution_offsets,original)):
        raise RuntimeError('Original vertex execution changed.')
    old=[i.words for i in pixel.checked(ps)if i.opcode not in vertex.SETUP]
    new=[i.words for i in pixel.checked(combined.code)if i.opcode not in vertex.SETUP]
    if new[:len(old)]!=old:raise RuntimeError('Original pixel execution changed.')
    enabled=False
    if colour_motion:
        if not alpha_history:raise ValueError('Colour motion requires the explicit alpha-history guard.')
        guarded=alpha.guard_alpha_history(combined.code,combined.target,material_qualifier=(combined.confidence_register,1),colour_coverage=True)
        extended=colour.annotate(guarded.code,combined.raster_register,combined.confidence_register,combined.target,coverage)
        return assets.Pair(vs,ps,merged.code,extended.code,combined.target,combined.raster_register,combined.confidence_register,alpha_history=True,colour_motion=True)
    if alpha_history:
        try:
            guarded=alpha.guard_alpha_history(combined.code,combined.target,material_qualifier=(combined.confidence_register,1));enabled=True
            combined=type(combined)(guarded.code,combined.target,combined.raster_register,combined.confidence_register,combined.previous_input,combined.current_input,combined.current_inputs)
        except ValueError:pass
    return assets.Pair(vs,ps,merged.code,combined.code,combined.target,combined.raster_register,combined.confidence_register,alpha_history=enabled)


def unique(pairs):
    chosen={}
    for pair in pairs:
        key=(assets.executable(pair.vertex),assets.executable(pair.pixel))
        if key in chosen:
            old=chosen[key]
            signature=lambda p:(assets.executable(p.combined_vertex),assets.executable(p.combined_pixel),p.target,p.raster,p.confidence)
            if signature(old)!=signature(pair):raise ValueError('Ambiguous native shader pair.')
        else:chosen[key]=pair
    return list(chosen.values())


def prepare(archive_path,output,expected_sha256,flavor='ATI_High',*,alpha_history=False,colour_motion=False):
    archive_path=recover.lab(archive_path);output=recover.lab(output)
    if output.exists()or not output.parent.is_dir()or archive_path.is_relative_to(output):raise ValueError('Use a fresh separate output below work/.')
    payload,report,first=build(archive_path,expected_sha256,flavor,alpha_history=alpha_history,colour_motion=colour_motion)
    output.mkdir();recover._write_new(output/ASSETS,payload)
    recover._write_new(output/'first-original-vs.private.bin',first[0]);recover._write_new(output/'first-original-ps.private.bin',first[1])
    recover._write_new(output/REPORT,json.dumps(report,indent=2).encode())
    return report


def build(archive_path,expected_sha256,flavor='ATI_High',*,alpha_history=False,colour_motion=False):
    """Return (assets, report, first original pair) without writing anything.

    The WePlay launcher runs this on the player's own Gfx.bba (On12 pipeline);
    the shipped package contains no game shader programs."""
    if type(alpha_history)is not bool:raise ValueError('Alpha history requires explicit boolean intent.')
    if type(colour_motion)is not bool or colour_motion and not alpha_history:raise ValueError('Colour motion requires explicit alpha history.')
    if not isinstance(expected_sha256,str)or re.fullmatch('[0-9a-f]{64}',expected_sha256)is None:
        raise ValueError('An exact archive SHA256 is required.')
    if re.fullmatch(r'(?:ATI|ATIx|NV)_(?:High|Medium|Low)',flavor)is None:raise ValueError('Unknown shader flavor.')
    archive_path=Path(archive_path)
    source_pins={name:hashlib.sha256((recover.ROOT/name).read_bytes()).hexdigest()for name in SOURCES}
    resources={};pairs=[];prepared=[];rejected=[];first=None;families=[]
    with archive_path.open('rb')as stream:
        before=os.fstat(stream.fileno())
        if hashlib.file_digest(stream,'sha256').hexdigest()!=expected_sha256:raise ValueError('Game shader archive identity changed.')
        stream.seek(0)
        with mmap.mmap(stream.fileno(),0,access=mmap.ACCESS_READ)as raw:
            archive=inventory.bba.Archive(raw,copy=False)
            def read(name):
                value=inventory.read_payload(archive,name);resources[name]=hashlib.sha256(value).hexdigest();return value
            suffix='_'+flavor+'.ShaderLib'
            for resource in sorted(n for n in archive.entries if n.startswith('Graphics/Shaders/')and n.endswith(suffix)):
                data=inventory.read_payload(archive,resource);masked=shaderlib._masked(data)
                if not any(b'Depth'in r[1]for r in shaderlib.RECORD.finditer(masked)):continue
                family=Family(archive,resource,read);families.append(family.name)
                if colour_motion and family.name=='SpeedTree':
                    record='VerticalBillboardCombinedShader';blocks=[b for b in family.library(record).blocks if b.stage=='vertex']
                    if len(blocks)!=1:raise ValueError('The billboard colour vertex program is ambiguous.')
                    generated,_=previous.prepare(family.source,'VSVerticalBillboardCombinedMain')
                    coverage=colour.coverage_vertex(family.source,'VSVerticalBillboardCombinedMain','m_DiffuseTexCoord')
                    pairs.append(compose(blocks[0].code,family.pixel(record).code,previous.compile_previous(generated),True,True,coverage))
                for name in family.records:
                    _,_,body=family.body(name)
                    if not any(m[1]==b'vs'for m in shaderlib.BYTECODE.finditer(body)):continue
                    entries=re.findall(rb'(?m)^\s*vs_function\s*=\s*"([A-Za-z_]\w*)"\s*;',body)
                    blocks=[b for b in family.library(name).blocks if b.stage=='vertex']
                    if len(entries)!=1 or len(blocks)!=1:continue
                    entry=entries[0].decode();vs=blocks[0].code
                    if 'Depth'not in entry and not(family.name=='Water'and entry in('VSRiverMain','VSOceanMain')):continue
                    try:
                        generated,_=previous.prepare(family.source,entry);prior=previous.compile_previous(generated)
                    except ValueError as error:rejected.append(dict(family=family.name,vertex=name,phase='previous',error=str(error)));continue
                    prepared.append((family,name,vs,prior))
                    try:
                        ps=family.pixel(name).code;pairs.append(compose(vs,ps,prior,alpha_history and family.name=='SpeedTree'and name=='VerticalBillboardCombinedDepthShader'))
                        if first is None:first=(vs,ps)
                        if family.name=='Entity'and name=='DepthSkinningShader':pairs.append(compose(vs,family.pixel('DepthAlphaShader').code,prior))
                    except ValueError as error:rejected.append(dict(family=family.name,vertex=name,phase='original_pair',error=str(error)))
            pixel_cache={}
            for family,name,vs,prior in prepared:
                if family.name not in pixel_cache:
                    candidates={}
                    for record in family.records:
                        if 'Depth'not in record:continue
                        block=family.pixel(record);candidates.setdefault(hashlib.sha256(block.code).hexdigest(),block)
                    pixel_cache[family.name]=list(candidates.values())
                for ps in pixel_cache[family.name]:
                    if not compatible(vs,ps.code):continue
                    try:pairs.append(compose(vs,ps.code,prior,alpha_history and family.name=='SpeedTree'and name=='VerticalBillboardCombinedDepthShader'))
                    except ValueError as error:rejected.append(dict(family=family.name,vertex=name,pixel=ps.shader,phase='cross_pair',error=str(error)))
        after=os.fstat(stream.fileno())
    identity=lambda s:(s.st_dev,s.st_ino,s.st_size,s.st_mtime_ns)
    if identity(before)!=identity(after)or identity(after)!=identity(archive_path.stat()):raise RuntimeError('Shader archive changed during preparation.')
    if any(hashlib.sha256((recover.ROOT/name).read_bytes()).hexdigest()!=pin for name,pin in source_pins.items()):raise RuntimeError('Shader preparation source changed.')
    chosen=unique(pairs)
    if not chosen or len(chosen)>256 or first is None:raise ValueError('The native shader package exceeds its supported pair bound.')
    payload=pose_constants.opt_in(assets.assemble(chosen,native_keys=True));assets.inspect(payload)
    report=dict(format='s7-on12-motion-scene-v1',archive_sha256=expected_sha256,flavor=flavor,families=families,
        pairs=len(chosen),asset_bytes=len(payload),asset_sha256=hashlib.sha256(payload).hexdigest(),resources=resources,sources=source_pins,
        rejected=rejected,cpu_only=True,gpu_verified=False,game_taa_enabled=False,alpha_history_pairs=sum(pair.alpha_history for pair in chosen),colour_motion_pairs=sum(pair.colour_motion for pair in chosen))
    if alpha_history and not report['alpha_history_pairs']:raise ValueError('No qualified alpha-history pair was prepared.')
    if colour_motion and not report['colour_motion_pairs']:raise ValueError('No guarded colour-motion pair was prepared.')
    return payload,report,first


def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--archive',type=Path,required=True)
    parser.add_argument('--archive-sha256',required=True);parser.add_argument('--output',type=Path,required=True);parser.add_argument('--flavor',default='ATI_High');parser.add_argument('--alpha-history',action='store_true');parser.add_argument('--colour-motion',action='store_true');args=parser.parse_args()
    report=prepare(args.archive,args.output,args.archive_sha256,args.flavor,alpha_history=args.alpha_history,colour_motion=args.colour_motion)
    print(json.dumps({k:report[k]for k in('pairs','asset_bytes','asset_sha256','families','cpu_only','gpu_verified','game_taa_enabled')}))


if __name__=='__main__':main()
