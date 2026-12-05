"""CPU-only reactive source roles from an explicitly pinned private game archive.

Roles identify exact executable vertex/pixel pairs. They do not prove target
identity, frame completeness or temporal readiness. No game programs are shipped.
"""
import argparse
import hashlib
import json
import mmap
import os
from pathlib import Path
import re
import struct

from tools.material_shaders import inventory,shaderlib
from . import recover,on12_motion_scene as scene,on12_motion_assets as assets

MAGIC=b'S7REACT1'
HEADER=struct.Struct('<8s3I32s')
ENTRY=struct.Struct('<32s32sI')
WATER,ANCHOR,COLOUR_MOTION,STATIC_BLEND=1,2,3,4
ROLES=(WATER,ANCHOR,COLOUR_MOTION,STATIC_BLEND)
MAX_PAIRS=1024
# Blended passes onto static geometry. Measured on 2026-12-01 as the dominant
# reactive-mask writers next to particles, water and waterfalls; their colour
# moves exactly with the opaque base pass, so they need no reactive mask.
STATIC_BLEND_RECORDS={'Terrain':('LayerShader','ParallaxLayerShader','BumpLayerShader'),
    'Decal':('InnerShader','OuterShader'),
    'Entity':('DecalShader','DecalInstancingShader','DetailDecalShader','DetailDecalInstancingShader')}


def assemble(rows):
    chosen={}
    for vertex,pixel,role in rows:
        if len(vertex)!=32 or len(pixel)!=32 or not any(vertex) or not any(pixel) or role not in ROLES:
            raise ValueError('Invalid exact reactive shader role.')
        key=vertex,pixel
        if key in chosen and chosen[key]!=role:raise ValueError('Ambiguous shader source roles.')
        chosen[key]=role
    if not chosen or len(chosen)>MAX_PAIRS:raise ValueError('Reactive source pair bound exceeded.')
    body=b''.join(ENTRY.pack(v,p,chosen[v,p])for v,p in sorted(chosen))
    return HEADER.pack(MAGIC,1,len(chosen),len(body),hashlib.sha256(body).digest())+body


def inspect(raw):
    if len(raw)<HEADER.size:raise ValueError('Truncated reactive source header.')
    magic,version,count,size,pin=HEADER.unpack_from(raw)
    if magic!=MAGIC or version!=1 or not 1<=count<=MAX_PAIRS or size!=count*ENTRY.size or len(raw)!=HEADER.size+size:
        raise ValueError('Invalid reactive source extent.')
    body=raw[HEADER.size:]
    if hashlib.sha256(body).digest()!=pin:raise ValueError('Reactive source checksum changed.')
    rows=[ENTRY.unpack_from(body,n*ENTRY.size)for n in range(count)]
    if assemble(rows)!=raw:raise ValueError('Reactive shader roles must be unique and canonical.')
    return rows


def vertex(family,name,seen=()):
    if name in seen or len(seen)>=16:raise ValueError('Cyclic vertex sharing reference.')
    _,_,body=family.body(name)
    if any(shaderlib.BYTECODE.finditer(body)):
        found=[b for b in family.library(name).blocks if b.stage=='vertex']
        if found:
            if len(found)!=1:raise ValueError('Ambiguous original vertex shader.')
            return found[0].code
    shares=re.findall(rb'(?m)^\s*vs_share\s*=\s*([A-Za-z_]\w*)\s*;',body)
    if len(shares)!=1:raise ValueError('Missing explicit vertex sharing reference.')
    return vertex(family,shares[0].decode(),(*seen,name))


def prepare(archive_path,output,expected_sha256,flavor='ATI_High',*,colour_motion=False,static_blend=False):
    archive_path=recover.lab(archive_path);output=recover.lab(output)
    if output.exists()or not output.parent.is_dir()or archive_path.is_relative_to(output):raise ValueError('Use a fresh separate output below work/.')
    payload,report=build(archive_path,expected_sha256,flavor,colour_motion=colour_motion,static_blend=static_blend)
    output.mkdir();recover._write_new(output/'reactive-sources.private.bin',payload)
    recover._write_new(output/'result.private.json',json.dumps(report,indent=2).encode());return report


def build(archive_path,expected_sha256,flavor='ATI_High',*,colour_motion=False,static_blend=False):
    """Return (roles, report) without writing anything (see on12_motion_scene.build)."""
    if type(colour_motion)is not bool or type(static_blend)is not bool:raise ValueError('Colour motion and static blend require explicit booleans.')
    if not isinstance(expected_sha256,str)or re.fullmatch('[0-9a-f]{64}',expected_sha256)is None:raise ValueError('An exact archive SHA256 is required.')
    if re.fullmatch(r'(?:ATI|ATIx|NV)_(?:High|Medium|Low)',flavor)is None:raise ValueError('Unknown shader flavor.')
    archive_path=Path(archive_path)
    rows=[];resources={};rejected=[]
    with archive_path.open('rb')as stream:
        before=os.fstat(stream.fileno())
        if hashlib.file_digest(stream,'sha256').hexdigest()!=expected_sha256:raise ValueError('Game shader archive identity changed.')
        stream.seek(0)
        with mmap.mmap(stream.fileno(),0,access=mmap.ACCESS_READ)as data:
            archive=inventory.bba.Archive(data,copy=False)
            def read(name):
                value=inventory.read_payload(archive,name);resources[name]=hashlib.sha256(value).hexdigest();return value
            groups=[('Water',WATER),('Terrain',ANCHOR),*([('SpeedTree',COLOUR_MOTION)] if colour_motion else []),
                    *([(name,STATIC_BLEND) for name in STATIC_BLEND_RECORDS] if static_blend else [])]
            for name,role in groups:
                family=scene.Family(archive,'Graphics/Shaders/'+name+'_'+flavor+'.ShaderLib',read)
                # BaseShader is a known terrain colour pass, distinct from the
                # depth, shadow and fullscreen pipelines. The runtime must also
                # verify the main camera and a unique retained colour surface.
                records=(list(family.records)if role==WATER else ['BaseShader'] if role==ANCHOR
                         else ['VerticalBillboardCombinedShader'] if role==COLOUR_MOTION else list(STATIC_BLEND_RECORDS[name]))
                for record in records:
                    try:vs=vertex(family,record);ps=family.pixel(record).code
                    except ValueError as error:
                        rejected.append(dict(family=name,record=record,error=str(error)));continue
                    if not scene.compatible(vs,ps):raise ValueError('Original shader pair semantics disagree.')
                    rows.append((hashlib.sha256(assets.executable(vs)).digest(),hashlib.sha256(assets.executable(ps)).digest(),role))
        after=os.fstat(stream.fileno())
    identity=lambda s:(s.st_dev,s.st_ino,s.st_size,s.st_mtime_ns)
    if identity(before)!=identity(after)or identity(after)!=identity(archive_path.stat()):raise RuntimeError('Shader archive changed during preparation.')
    payload=assemble(rows);checked=inspect(payload)
    if not any(r[2]==ANCHOR for r in checked)or not any(r[2]==WATER for r in checked):raise ValueError('Both water and main-colour anchor roles are required.')
    report=dict(format='s7-on12-reactive-sources-v1',archive_sha256=expected_sha256,flavor=flavor,pairs=len(checked),
        water_pairs=sum(r[2]==WATER for r in checked),anchor_pairs=sum(r[2]==ANCHOR for r in checked),
        static_blend_pairs=sum(r[2]==STATIC_BLEND for r in checked),
        asset_sha256=hashlib.sha256(payload).hexdigest(),resources=resources,rejected=rejected,cpu_only=True,reactive_qualified=False)
    return payload,report


def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--archive',type=Path,required=True);parser.add_argument('--archive-sha256',required=True)
    parser.add_argument('--output',type=Path,required=True);parser.add_argument('--flavor',default='ATI_High');parser.add_argument('--colour-motion',action='store_true')
    parser.add_argument('--static-blend',action='store_true');args=parser.parse_args()
    report=prepare(args.archive,args.output,args.archive_sha256,args.flavor,colour_motion=args.colour_motion,static_blend=args.static_blend)
    print(json.dumps({k:report[k]for k in ('pairs','water_pairs','anchor_pairs','static_blend_pairs','rejected','cpu_only','reactive_qualified')}))


if __name__=='__main__':main()
