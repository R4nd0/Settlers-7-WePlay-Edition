"""Private source-bound motion shader assets; never enables a game effect."""
from dataclasses import dataclass
import hashlib
import struct

HEADER=struct.Struct('<8s3I32s')
ENTRY=struct.Struct('<32s32s8I')
MAX_BYTES=16*1024*1024


@dataclass(frozen=True)
class Pair:
    vertex: bytes
    pixel: bytes
    combined_vertex: bytes
    combined_pixel: bytes
    target: int
    raster: int
    confidence: int
    previous_sampler: int=3
    alpha_history: bool=False
    colour_motion: bool=False


def _program(code,vertex):
    if (not isinstance(code,bytes)or not 16<=len(code)<=65536 or len(code)%4
            or struct.unpack_from('<I',code)[0]!=(0xfffe0300 if vertex else 0xffff0300)
            or code[-4:]!=b'\xff\xff\0\0'):
        raise ValueError('Expected a bounded complete SM3 program.')


def executable(code):
    """Remove only bounded SM3 COMMENT records; retain every executable word."""
    if not isinstance(code,bytes)or len(code)<16 or len(code)%4:raise ValueError('Invalid SM3 executable envelope.')
    version=struct.unpack_from('<I',code)[0]
    if version not in(0xfffe0300,0xffff0300):raise ValueError('Expected SM3.')
    _program(code,version==0xfffe0300);words=struct.unpack('<'+'I'*(len(code)//4),code);out=[words[0]];at=1
    while at<len(words):
        token=words[at];op=token&0xffff
        if token==0xffff:
            if at!=len(words)-1:raise ValueError('Trailing executable data.')
            out.append(token);return struct.pack('<'+'I'*len(out),*out)
        count=(token>>16)&0x7fff if op==0xfffe else(token>>24)&15
        if count>len(words)-at-1:raise ValueError('Truncated SM3 instruction or comment.')
        if op!=0xfffe:out.extend(words[at:at+count+1])
        at+=count+1
    raise ValueError('Missing SM3 end.')


def assemble(pairs,*,native_keys=False):
    if type(native_keys)is not bool:raise ValueError('Explicit shader key mode required.')
    if not 1<=len(pairs)<=256:raise ValueError('Use one to 256 shader pairs.')
    body=bytearray();seen=set();version=3 if any(pair.colour_motion for pair in pairs)else 2 if any(pair.alpha_history for pair in pairs)else 1
    for pair in pairs:
        for code,vertex in ((pair.vertex,True),(pair.pixel,False),(pair.combined_vertex,True),(pair.combined_pixel,False)):_program(code,vertex)
        if (any(type(v)is not int for v in(pair.target,pair.raster,pair.confidence,pair.previous_sampler))
                or not 1<=pair.target<=3 or not 0<=pair.raster<224 or not 0<=pair.confidence<224
                or pair.raster==pair.confidence or pair.previous_sampler!=3 or type(pair.alpha_history)is not bool or type(pair.colour_motion)is not bool
                or pair.colour_motion and not pair.alpha_history):raise ValueError('Unsupported motion binding layout.')
        if pair.colour_motion:
            from .on12_colour_motion import inspect_policy
            if pair.target!=1 or inspect_policy(pair.combined_pixel,pair.target,pair.raster,pair.confidence)!=2:raise ValueError('Colour motion requires its two explicit private MRTs.')
        key=(hashlib.sha256(executable(pair.vertex)if native_keys else pair.vertex).digest(),hashlib.sha256(executable(pair.pixel)if native_keys else pair.pixel).digest())
        if key in seen:raise ValueError('Duplicate original shader pair.')
        seen.add(key)
        body.extend(ENTRY.pack(*key,len(pair.combined_vertex),len(pair.combined_pixel),pair.target,pair.raster,pair.confidence,pair.previous_sampler,7 if native_keys else 3,int(pair.alpha_history)|(int(pair.colour_motion)<<1)))
        body.extend(pair.combined_vertex);body.extend(pair.combined_pixel)
    if len(body)+HEADER.size>MAX_BYTES:raise ValueError('Motion assets exceed the bound.')
    return HEADER.pack(b'S7MOTN1\0',version,len(pairs),len(body),hashlib.sha256(body).digest())+body


def inspect(data):
    if not HEADER.size<=len(data)<=MAX_BYTES:raise ValueError('Invalid motion asset size.')
    magic,version,count,size,digest=HEADER.unpack_from(data)
    body=data[HEADER.size:]
    if (magic!=b'S7MOTN1\0'or version not in(1,2,3) or not 1<=count<=256 or size!=len(body)
            or hashlib.sha256(body).digest()!=digest):raise ValueError('Invalid motion asset envelope.')
    at=0;seen=set();rows=[]
    for _ in range(count):
        if at+ENTRY.size>len(body):raise ValueError('Truncated motion entry.')
        vs,ps,vbytes,pbytes,target,raster,confidence,sampler,flags,reserved=ENTRY.unpack_from(body,at);at+=ENTRY.size
        if ((vs,ps)in seen or vs==bytes(32)or ps==bytes(32)or flags not in(3,7)or (reserved!=0 if version==1 else reserved not in(0,1) if version==2 else reserved not in(0,1,3))
                or not 1<=target<=3 or not 0<=raster<224 or not 0<=confidence<224 or raster==confidence or sampler!=3
                or vbytes>len(body)-at or pbytes>len(body)-at-vbytes):raise ValueError('Invalid motion binding entry.')
        vertex=body[at:at+vbytes];pixel=body[at+vbytes:at+vbytes+pbytes];at+=vbytes+pbytes
        _program(vertex,True);_program(pixel,False);seen.add((vs,ps))
        if reserved&2:
            from .on12_colour_motion import inspect_policy
            if target!=1 or inspect_policy(pixel,target,raster,confidence)!=2:raise ValueError('Invalid colour-motion policy.')
        rows.append(dict(vertex_sha256=vs.hex(),pixel_sha256=ps.hex(),vertex=vertex,pixel=pixel,target=target,raster=raster,confidence=confidence,previous_sampler=sampler,executable_keys=flags==7,alpha_history=bool(reserved&1),colour_motion=bool(reserved&2)))
    if at!=len(body):raise ValueError('Trailing motion asset data.')
    return rows
