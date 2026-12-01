"""Prepare a GPU alpha-stability guard for an otherwise qualified motion PS.

The caller must provide a valid previous image with identical view, mip and
sampler semantics, stable material coordinates and unchanged other coverage
dependencies. This does not allocate snapshots or relax runtime proofs.
"""
from dataclasses import dataclass
import math
import struct

from tools.material_shaders.bytecode import register_type
from tools.material_shaders.semantics import reflect
from . import on12_motion_program as vertex,on12_motion_pixel as pixel

MOV=1;ADD=2;MUL=5;ABS=35;KILL=65;TEX=66;CMP=88
SAMPLER=10;TEMP=0;FLOAT=2;OUTPUT=8
FLOW=set(range(20,31))|{38,39,40,41,42,43,44,45,94,96}
DIRECT={0,1,2,3,4,5,6,7,8,9,10,11,14,15,18,19,32,33,35,36,37,KILL,TEX,CMP,90,91,92,93,95}


@dataclass(frozen=True)
class AlphaHistoryPixelProgram:
    code:bytes
    target:int
    source_sampler:int
    history_sampler:int
    scratch_register:int
    motion_shadow_register:int
    zero_register:int
    original_execution_offsets:tuple
    original_sample_offset:int
    history_sample_offset:int
    material_qualifier:tuple|None=None


def stable_alpha(current,previous):
    return all(math.isfinite(x)and 0<=x<=1 for x in(current,previous))and current==previous


def _source(kind,index,component):
    return vertex.register(kind,index)|((component*0x55)<<16)


def _destination(kind,index,mask,modifiers=0):
    return vertex.register(kind,index)|(mask<<16)|modifiers


def _instruction(opcode,*parameters):
    return [(len(parameters)<<24)|opcode,*parameters]


def _alpha_load(instructions,source_sampler,*,colour_coverage=False):
    loads=[];declaration=None
    for index,ins in enumerate(instructions):
        if ins.opcode in FLOW:raise ValueError('Alpha provenance requires straight-line explicit register accesses.')
        if ins.opcode not in vertex.SETUP and ins.opcode not in DIRECT:raise ValueError('Unsupported alpha provenance instruction.')
        for at in vertex.parameters(ins):
            if ins.words[at]&vertex.RELATIVE:raise ValueError('Relative alpha provenance is unsupported.')
        if ins.opcode==vertex.DCL:
            token=ins.words[2]
            if register_type(token)==SAMPLER and token&vertex.INDEX==source_sampler:
                if declaration is not None:raise ValueError('Duplicate alpha source sampler.')
                declaration=ins
        elif any(register_type(ins.words[at])==SAMPLER and ins.words[at]&vertex.INDEX==source_sampler for at in vertex.parameters(ins)):
            if ins.opcode!=TEX or len(ins.words)!=4 or (ins.words[0]>>16)&255:
                raise ValueError('Alpha history requires one ordinary 2D texture sample.')
            loads.append(index)
    if declaration is None or (declaration.words[1]>>27)&15!=2 or len(loads)!=1:
        raise ValueError('Alpha history requires one declared 2D texture sample.')
    index=loads[0];destination=instructions[index].words[1]
    if register_type(destination)!=TEMP or not destination&0x80000 or destination&0x0f000000:
        raise ValueError('Alpha sample must write an ordinary temporary alpha component.')
    number=destination&vertex.INDEX;live_rgb=(destination>>16)&7;alpha_read=False
    if colour_coverage:return index,declaration
    for ins in instructions[index+1:]:
        if ins.opcode in vertex.SETUP:continue
        if ins.opcode in(TEX,91,92,93,95):raise ValueError('Alpha derivatives and subsequent texture dependencies require a separate proof.')
        if ins.opcode==KILL:
            token=ins.words[1]
            if register_type(token)==TEMP and token&vertex.INDEX==number and live_rgb:
                raise ValueError('Texture RGB contributes to visibility.')
            continue
        for token in ins.words[2:]:
            if register_type(token)==TEMP and token&vertex.INDEX==number:
                if (token>>24)&15 not in(0,1,11,12):raise ValueError('Implicit alpha source modifiers are unsupported.')
                components={(token>>(16+2*n))&3 for n in range(4)}
                if any(live_rgb&(1<<component)for component in components):raise ValueError('Texture RGB is still observed.')
                alpha_read|=3 in components
        token=ins.words[1]
        if register_type(token)==TEMP and token&vertex.INDEX==number:live_rgb&=~((token>>16)&15)
    if not alpha_read:raise ValueError('No observed alpha dependency.')
    return index,declaration


def guard_alpha_history(code,target,*,source_sampler=0,history_sampler=15,material_qualifier=None,colour_coverage=False):
    if any(type(x)is not int for x in(target,source_sampler,history_sampler))or not 1<=target<=3 or not 0<=source_sampler<16 or not 0<=history_sampler<16 or source_sampler==history_sampler:
        raise ValueError('Invalid alpha-history binding layout.')
    if material_qualifier is not None and(type(material_qualifier)is not tuple or len(material_qualifier)!=2 or any(type(x)is not int for x in material_qualifier)
        or not 0<=material_qualifier[0]<224 or not 0<=material_qualifier[1]<4):raise ValueError('Invalid material qualifier register.')
    if type(colour_coverage)is not bool:raise ValueError('Colour coverage requires an explicit boolean.')
    if colour_coverage:
        from .on12_colour_motion import alpha_dependencies
        dependencies=alpha_dependencies(code)
        if (source_sampler!=0 or material_qualifier is None or not dependencies.binary_alpha or (0,3) not in dependencies.texture_components
                or any(s==0 and c<3 for s,c in dependencies.texture_components) or set(dependencies.source_zero_coordinate_samplers)&set(dependencies.samplers)):
            raise ValueError('Colour history requires proved binary alpha, alpha-only source coverage and a UV qualifier.')
    original=pixel.checked(code);load,declaration=_alpha_load(original,source_sampler,colour_coverage=colour_coverage)
    occupied={TEMP:set(),FLOAT:set(),SAMPLER:set()}
    for binding in reflect(code):
        kind={'float4':FLOAT,'sampler':SAMPLER}.get(binding['register_set'])
        if kind is not None:occupied[kind].update(range(binding['register_index'],binding['register_index']+binding['register_count']))
    writes=[]
    for index,ins in enumerate(original):
        for at in vertex.parameters(ins):
            token=ins.words[at];kind=register_type(token)
            if kind in occupied:occupied[kind].add(token&vertex.INDEX)
        if ins.opcode not in vertex.SETUP and ins.opcode!=KILL:
            token=ins.words[1]
            if register_type(token)==OUTPUT and token&vertex.INDEX==target:writes.append(index)
    if history_sampler in occupied[SAMPLER]:raise ValueError('Previous-image sampler is occupied.')
    if material_qualifier is not None:occupied[FLOAT].add(material_qualifier[0])
    if len(writes)!=1:raise ValueError('Expected one final motion output.')
    output=writes[0];motion=original[output]
    if output!=len(original)-1 or motion.words[1]&vertex.MASK!=vertex.MASK or motion.words[1]&0x0fc00000:
        raise ValueError('Expected one final full motion output.')
    free=[n for n in reversed(range(32))if n not in occupied[TEMP]]
    scratch,shadow=(free[:2]if len(free)>=2 else(None,None))
    zero=next((n for n in reversed(range(224))if n not in occupied[FLOAT]),None)
    if scratch is None or zero is None:raise ValueError('No free alpha-history register.')
    if sum(ins.opcode not in vertex.SETUP for ins in original)+7+(5 if material_qualifier else 0)>512:raise ValueError('Alpha history exceeds the SM3 instruction bound.')
    sample=original[load];destination,coordinate,sampler=sample.words[1:]
    previous=_instruction(TEX,_destination(TEMP,scratch,15,destination&0x00f00000),coordinate,vertex.replaced(sampler,SAMPLER,history_sampler))
    save=_instruction(MOV,_destination(TEMP,scratch,4),_source(TEMP,destination&vertex.INDEX,3))
    setup=_instruction(vertex.DCL,declaration.words[1],vertex.replaced(declaration.words[2],SAMPLER,history_sampler))
    setup+=_instruction(vertex.DEF,_destination(FLOAT,zero,15),0,0x3f800000,0,0)
    delta=_instruction(ADD,_destination(TEMP,scratch,1),_source(TEMP,scratch,2),_source(TEMP,scratch,3)|0x01000000)
    delta+=_instruction(ABS,_destination(TEMP,scratch,1),_source(TEMP,scratch,0))
    delta+=_instruction(CMP,_destination(TEMP,scratch,1),_source(TEMP,scratch,0)|0x01000000,_source(FLOAT,zero,1),_source(FLOAT,zero,0))
    if material_qualifier is not None:
        delta+=_instruction(MOV,_destination(TEMP,scratch,2),_source(FLOAT,*material_qualifier))
        delta+=_instruction(ADD,_destination(TEMP,scratch,2),_source(TEMP,scratch,1),_source(FLOAT,zero,1)|0x01000000)
        delta+=_instruction(ABS,_destination(TEMP,scratch,2),_source(TEMP,scratch,1))
        delta+=_instruction(CMP,_destination(TEMP,scratch,2),_source(TEMP,scratch,1)|0x01000000,_source(FLOAT,zero,1),_source(FLOAT,zero,0))
        delta+=_instruction(MUL,_destination(TEMP,scratch,1),_source(TEMP,scratch,0),_source(TEMP,scratch,1))
    delta+=_instruction(MUL,_destination(TEMP,shadow,8),_source(TEMP,shadow,3),_source(TEMP,scratch,0))
    delta+=_instruction(MOV,_destination(OUTPUT,target,15),vertex.register(TEMP,shadow)|0x00e40000)
    result=[0xffff0300];offsets=[];inserted=False;sample_at=previous_at=0
    for index,ins in enumerate(original):
        if not inserted and ins.opcode not in vertex.SETUP:result.extend(setup);inserted=True
        if index==load:previous_at=len(result)*4;result.extend(previous)
        words=list(ins.words)
        if index==output:words[1]=vertex.replaced(words[1],TEMP,shadow)
        offsets.append(len(result)*4);result.extend(words)
        if index==load:sample_at=offsets[-1];result.extend(save)
        if index==output:result.extend(delta)
    result.append(0xffff);compiled=struct.pack('<'+str(len(result))+'I',*result);pixel.checked(compiled)
    return AlphaHistoryPixelProgram(compiled,target,source_sampler,history_sampler,scratch,shadow,zero,tuple(offsets),sample_at,previous_at,material_qualifier)
