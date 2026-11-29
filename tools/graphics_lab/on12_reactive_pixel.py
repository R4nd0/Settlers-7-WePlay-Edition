"""Append coverage to an unused SM3 MRT without changing original color writes.

This is a CPU program builder, not a reactive proof. The native caller must
preserve original blending, apply independent MAX blending to the extra target,
and qualify the scene target and frame ownership.
"""
from dataclasses import dataclass
import struct
from tools.material_shaders.semantics import reflect
from . import on12_motion_program as vertex,on12_motion_pixel as pixel


@dataclass(frozen=True)
class CoveragePixel:
    code:bytes
    target:int
    constant:int


def prepare(current):
    original=pixel.checked(current);occupied=set();outputs=set();body=[]
    for binding in reflect(current):
        if binding['register_set']=='float4':occupied.update(range(binding['register_index'],binding['register_index']+binding['register_count']))
    executable=False
    for instruction in original:
        if instruction.opcode not in vertex.SETUP:executable=True;body.append(instruction.words)
        elif executable and instruction.opcode!=vertex.COMMENT:raise ValueError('Late shader declarations are unsupported.')
        for offset in vertex.parameters(instruction):
            token=instruction.words[offset];kind=vertex.register_type(token);index=token&vertex.INDEX
            if kind==vertex.FLOAT:
                if token&vertex.RELATIVE:raise ValueError('Relative pixel constants require an explicit coverage layout.')
                occupied.add(index)
            if kind==pixel.OUTPUT:outputs.add(index)
    if not body or 0 not in outputs:raise ValueError('Expected an original COLOR0 program.')
    if len(body)+1>512:raise ValueError('Coverage exceeds the minimum SM3 instruction budget.')
    target=next((index for index in range(1,4)if index not in outputs),None)
    constant=next((index for index in reversed(range(224))if index not in occupied),None)
    if target is None:raise ValueError('No unused coverage MRT.')
    if constant is None:raise ValueError('No unused coverage constant.')
    first=next(i.offset for i in original if i.opcode not in vertex.SETUP)
    definition=struct.pack('<2I4f',0x05000051,vertex.register(vertex.FLOAT,constant)|vertex.MASK,1,1,1,1)
    write=struct.pack('<3I',0x02000001,vertex.register(pixel.OUTPUT,target)|vertex.MASK,vertex.register(vertex.FLOAT,constant)|0xe40000)
    changed=current[:first]+definition+current[first:-4]+write+current[-4:]
    if len(changed)>65536:raise ValueError('Coverage shader exceeds its size bound.')
    observed=[i.words for i in pixel.checked(changed)if i.opcode not in vertex.SETUP]
    if observed[:-1]!=body or observed[-1]!=struct.unpack('<3I',write):raise RuntimeError('Original pixel execution changed.')
    return CoveragePixel(changed,target,constant)
