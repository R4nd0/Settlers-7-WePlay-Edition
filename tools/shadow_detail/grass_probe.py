"""Stage exact original Clutter/grass pass observation; no activation or game IO."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct

from . import pass_inventory as passes
from tools.graphics_lab.reconfigure import validate_config

CLUTTER='Graphics/Shaders/Clutter_ATI_High.ShaderLib'
CLUTTER_SHA='a28ab2171e8ae0bf44290cca4f0037f4caf25b14ebd7c5cf743ec78e4eaf36a9'
ENTITY='Graphics/Shaders/Entity_ATI_High.ShaderLib'
ENTITY_SHA='bbe6625d3198f3da21bd2c078ec9ab5d3805c37c3ea33d1a2af34ef328fef8d2'
RESOURCES=passes.DEFAULT_RESOURCES+(ENTITY,CLUTTER)


def capture_config(metadata,*,diffuse=False,lighting=False):
    rows=metadata['entries'];targets=[]
    pins={r['resource_name']:r['resource_sha256'] for r in metadata['resources']}
    if pins.get(CLUTTER)!=CLUTTER_SHA or pins.get(ENTITY)!=ENTITY_SHA:
        raise ValueError('Exact original Clutter/Entity source identities required')
    def row(resource,record,stage):
        found=[r for r in rows if r['resource_name']==resource and r['shader_record']==record and r['stage']==stage and r['model']=='3.0']
        if len(found)!=1:raise ValueError('A unique encoded original program is required')
        return found[0]
    def target(resource,vertex,pixel,requests,samplers,label):
        stages={'vertex':row(resource,vertex,'vertex'),'pixel':row(resource,pixel,'pixel')};constants=[]
        for stage,name,index,count,mask in requests:
            found=[b for b in stages[stage]['bindings'] if b['name']==name]
            if (len(found)!=1 or found[0]['register_set']!='float4' or index<found[0]['register_index']
                    or index+count>found[0]['register_index']+found[0]['register_count']):
                raise ValueError('Grass probe CTAB range/name mismatch')
            constants.extend((1 if stage=='vertex' else 2,index+i,mask) for i in range(count))
        sampler_mask=0
        for name,index in samplers:
            found=[b for b in stages['pixel']['bindings'] if b['name']==name]
            if len(found)!=1 or found[0]['register_set']!='sampler' or found[0]['register_index']!=index or found[0]['register_count']!=1:
                raise ValueError('Grass probe CTAB sampler mismatch')
            sampler_mask|=1<<index
        if len(constants)>8:raise ValueError('Existing8-register budget exceeded')
        targets.append({'label':label,'resource':resource,'vertex_record':vertex,'pixel_record':pixel,
            'vertex_id':stages['vertex']['id'],'pixel_id':stages['pixel']['id'],
            'vertex_sha256':stages['vertex']['compiled_sha256'],'pixel_sha256':stages['pixel']['compiled_sha256'],
            'requests':constants,'sampler_mask':sampler_mask,
            'pair_status':'same-source-record; runtime unverified' if vertex==pixel else 'candidate tuple; runtime pairing must be observed'})
    # Copy validated River, SSAO and Mask target recipes, resolving this catalog's IDs.
    _,base=passes.capture_config(metadata)
    targets.append({**base['targets'][0],'label':'River camera/light/UV','pair_status':'previously runtime-observed original identity'})
    for instanced in (True,False):
        vertex=('DiffuseGrass' if diffuse else 'Grass')+('InstancingShader' if instanced else 'Shader')
        pixel=('DiffuseGrass' if diffuse else 'Grass')+'InstancingShader'
        if diffuse:
            requests=[('vertex','g_VSMainViewProjectionMatrix',12,4,15),('vertex','g_VSScreenSize',18,1,15),
                ('vertex','g_VSSunDirection',20,1,7),('vertex','g_VSSunDiffuseColor',21,1,7),('pixel','g_PSSkyColor',8,1,7)]
            samplers=[('g_DiffuseMap',0),('g_AOMap',3),('g_ShadowMap',4)]
        elif lighting:
            requests=[('vertex','g_WorldSize',73,1,15),('vertex','g_Wind',74,1,15),('vertex','g_MainAnimation',75,1,15),
                ('vertex','g_SeasonColorArray',80,1,15),('vertex','g_SeasonColorArray',89,1,15),
                ('pixel','g_PSShadowFactor',2,1,15),('pixel','g_PSSkyColor',8,1,7),('pixel','g_TerrainLightMultiplier',33,1,15)]
            samplers=[('g_DiffuseMap',0),('g_AOMap',3),('g_ShadowMap',4),('g_TerrainMap',5),('g_TerrainNormalMap',6)]
        else:
            requests=[('vertex','g_VSMainViewProjectionMatrix',12,4,15),('vertex','g_VSScreenSize',18,1,15),
                ('pixel','g_PSShadowFactor',2,1,15),('pixel','g_PSSkyColor',8,1,7),('pixel','g_TerrainLightMultiplier',33,1,15)]
            samplers=[('g_DiffuseMap',0),('g_AOMap',3),('g_ShadowMap',4),('g_TerrainMap',5),('g_TerrainNormalMap',6)]
        target(CLUTTER,vertex,pixel,requests,samplers,('Diffuse ' if diffuse else '')+('instanced grass' if instanced else 'static grass'))
    for instanced in (True,False):
        vertex='DepthGrass'+('InstancingShader' if instanced else 'Shader')
        requests=[('vertex','g_VSMainViewProjectionMatrix',12,4,15),('vertex','g_MainAnimation',75,1,15),('vertex','g_Wind',74,1,15)]
        requests+=([('vertex','g_VSEye',16,1,7),('vertex','g_VSCamera',17,1,8)] if instanced else
                   [('vertex','g_Misc1',77,1,15),('vertex','g_Misc2',78,1,15)])
        target(CLUTTER,vertex,'DepthGrassInstancingShader',requests,[('g_DiffuseMap',0)],'Depth grass '+('instanced' if instanced else 'static'))
    target(CLUTTER,'VegetationInstancingShader','VegetationInstancingShader',[
        ('vertex','g_VSMainViewProjectionMatrix',12,4,15),('vertex','g_VSSunDirection',20,1,7),
        ('vertex','g_VSSunDiffuseColor',21,1,7),('vertex','g_Wind',74,1,15),('pixel','g_PSSkyColor',8,1,7)],
        [('g_DiffuseMap',0),('g_AOMap',3)],'Vegetation instanced color')
    targets.extend(({**base['targets'][4],'label':'Native SSAO','pair_status':'previously observed original pair'},
                    {**base['targets'][3],'label':'Cascade mask','pair_status':'previously observed original pair'}))
    raw=struct.pack('<4IQ',952,1,len(targets),1,0)
    for target in targets:
        raw+=struct.pack('<5I',target['vertex_id'],target['pixel_id'],3,len(target['requests']),target['sampler_mask'])
        raw+=b''.join(struct.pack('<3I',*request) for request in target['requests'])+bytes((8-len(target['requests']))*12)
    sha=passes.shaderlib.digest(raw);validate_config(raw,sha)
    return raw,{'format':'s7-original-grass-observation-config-v1','catalog_sha256':metadata['catalog_sha256'],
        'config_sha256':sha,'targets':targets,'frame_stride':1,'sample_limit':3,'diffuse_variant':diffuse,'lighting_variant':lighting,
        'read_only':True,'runtime_pairing_verified':False,'geometry_or_streak_cause_proven':False,'suppression_enabled':False,
        'notes':['Array slices are checked against compiled CTAB ranges, not reinterpreted as a camera.',
                 'Static tuples combine separately encoded stages and require actual pair observation.',
                 'VS seasonal register80 is distinct from the River PS80 diagnostic.']}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archive',type=Path,required=True)
    parser.add_argument('--directory-sha256',required=True)
    parser.add_argument('--output-directory',type=Path,required=True)
    args=parser.parse_args();binary,metadata=passes.from_archive(args.archive,args.directory_sha256,RESOURCES)
    primary,proof=capture_config(metadata);light,light_proof=capture_config(metadata,lighting=True);diffuse,diffuse_proof=capture_config(metadata,diffuse=True)
    passes.catalog.write(binary,metadata,args.output_directory)
    for name,raw,data in (('capture',primary,proof),('capture-lighting',light,light_proof),('capture-diffuse',diffuse,diffuse_proof)):
        with (args.output_directory/(name+'.bin')).open('xb') as stream:stream.write(raw)
        with (args.output_directory/(name+'.private.json')).open('x',encoding='utf-8') as stream:json.dump(data,stream,indent=2)
    print(json.dumps({'entries':metadata['entry_count'],'catalog_sha256':metadata['catalog_sha256'],
        'config_sha256':proof['config_sha256'],'read_only':True,'runtime_pairing_verified':False}))


if __name__=='__main__':main()
