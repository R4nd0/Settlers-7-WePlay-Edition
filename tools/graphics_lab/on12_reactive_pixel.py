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
    zero_alpha_noop:bool=False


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


def ignore_zero_alpha(current):
    """For SRC_ALPHA/INV_SRC_ALPHA ADD only; unsupported programs keep full coverage.

    An exactly zero output alpha with finite RGB contributes no RGB. Duplicate
    each COLOR0 ALU write into private scratch immediately after its write;
    retain every original execution word and all original outputs unchanged.
    """
    baseline=prepare(current);original=pixel.checked(current);used=set();writes=[];written=0
    flow=set(range(20,31))|set(range(38,46))|{94,96}
    for ins in original:
        if ins.opcode in flow:return baseline
        for at in vertex.parameters(ins):
            token=ins.words[at];kind=vertex.register_type(token)
            if kind==vertex.TEMP:used.add(token&vertex.INDEX)
            if kind==pixel.OUTPUT and at!=1:return baseline
        if ins.opcode not in vertex.SETUP and ins.opcode!=65 and len(ins.words)>1 and vertex.register_type(ins.words[1])==pixel.OUTPUT and ins.words[1]&vertex.INDEX==0:
            writes.append(ins);written|=ins.words[1]&vertex.MASK
    free=[n for n in reversed(range(32))if n not in used]
    alu={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,32,35,36,88,90}
    if (written!=vertex.MASK or any(i.opcode not in alu or len(i.words)<3 for i in writes)
            or len(free)<2 or sum(i.opcode not in vertex.SETUP for i in original)+len(writes)+6>512):return baseline
    shadow,scratch=free[:2];constant=baseline.constant
    def dst(kind,index,mask=15):return vertex.register(kind,index)|(mask<<16)
    def src(kind,index,component=None):return vertex.register(kind,index)|((0xe4 if component is None else component*0x55)<<16)
    def instruction(op,*parameters):return struct.pack('<'+'I'*(len(parameters)+1),(len(parameters)<<24)|op,*parameters)
    definition=struct.pack('<2I4I',0x05000051,dst(vertex.FLOAT,constant),0x3f800000,0,0x40400000,0x7f7fffff)
    offsets={i.offset for i in writes}
    body=bytearray()
    for ins in original:
        body.extend(struct.pack('<'+'I'*len(ins.words),*ins.words))
        if ins.offset in offsets:
            mirror=list(ins.words);mirror[1]=vertex.replaced(mirror[1],vertex.TEMP,shadow)
            body.extend(struct.pack('<'+'I'*len(mirror),*mirror))
    # pixel.checked omits the version/END records; insert setup before execution.
    first=next(i.offset for i in original if i.opcode not in vertex.SETUP)-4
    body=body[:first]+definition+body[first:]
    tail=instruction(35,dst(vertex.TEMP,scratch),src(vertex.TEMP,shadow))
    tail+=instruction(12,dst(vertex.TEMP,scratch,7),src(vertex.TEMP,scratch),src(vertex.FLOAT,constant,3))
    tail+=instruction(8,dst(vertex.TEMP,scratch,1),src(vertex.TEMP,scratch),src(vertex.FLOAT,constant,0))
    tail+=instruction(2,dst(vertex.TEMP,scratch,1),src(vertex.TEMP,scratch,0),src(vertex.FLOAT,constant,2)|0x01000000)
    tail+=instruction(88,dst(vertex.TEMP,shadow,1),src(vertex.TEMP,scratch,3)|0x01000000,src(vertex.FLOAT,constant,1),src(vertex.FLOAT,constant,0))
    tail+=instruction(88,dst(pixel.OUTPUT,baseline.target),src(vertex.TEMP,scratch,0),src(vertex.TEMP,shadow,0),src(vertex.FLOAT,constant,0))
    changed=struct.pack('<I',0xffff0300)+body+tail+struct.pack('<I',0xffff)
    if len(changed)>65536:return baseline
    pixel.checked(changed)
    return CoveragePixel(bytes(changed),baseline.target,constant,True)
