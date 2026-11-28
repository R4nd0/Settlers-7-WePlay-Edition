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


def _program(code,vertex):
    if (not isinstance(code,bytes)or not 16<=len(code)<=65536 or len(code)%4
            or struct.unpack_from('<I',code)[0]!=(0xfffe0300 if vertex else 0xffff0300)
            or code[-4:]!=b'\xff\xff\0\0'):
        raise ValueError('Expected a bounded complete SM3 program.')


def assemble(pairs):
    if not 1<=len(pairs)<=256:raise ValueError('Use one to 256 shader pairs.')
    body=bytearray();seen=set()
    for pair in pairs:
        for code,vertex in ((pair.vertex,True),(pair.pixel,False),(pair.combined_vertex,True),(pair.combined_pixel,False)):_program(code,vertex)
        if (any(type(v)is not int for v in(pair.target,pair.raster,pair.confidence,pair.previous_sampler))
                or not 1<=pair.target<=3 or not 0<=pair.raster<224 or not 0<=pair.confidence<224
                or pair.raster==pair.confidence or pair.previous_sampler!=3):raise ValueError('Unsupported motion binding layout.')
        key=(hashlib.sha256(pair.vertex).digest(),hashlib.sha256(pair.pixel).digest())
        if key in seen:raise ValueError('Duplicate original shader pair.')
        seen.add(key)
        body.extend(ENTRY.pack(*key,len(pair.combined_vertex),len(pair.combined_pixel),pair.target,pair.raster,pair.confidence,pair.previous_sampler,3,0))
        body.extend(pair.combined_vertex);body.extend(pair.combined_pixel)
    if len(body)+HEADER.size>MAX_BYTES:raise ValueError('Motion assets exceed the bound.')
    return HEADER.pack(b'S7MOTN1\0',1,len(pairs),len(body),hashlib.sha256(body).digest())+body


def inspect(data):
    if not HEADER.size<=len(data)<=MAX_BYTES:raise ValueError('Invalid motion asset size.')
    magic,version,count,size,digest=HEADER.unpack_from(data)
    body=data[HEADER.size:]
    if (magic!=b'S7MOTN1\0'or version!=1 or not 1<=count<=256 or size!=len(body)
            or hashlib.sha256(body).digest()!=digest):raise ValueError('Invalid motion asset envelope.')
    at=0;seen=set();rows=[]
    for _ in range(count):
        if at+ENTRY.size>len(body):raise ValueError('Truncated motion entry.')
        vs,ps,vbytes,pbytes,target,raster,confidence,sampler,flags,reserved=ENTRY.unpack_from(body,at);at+=ENTRY.size
        if ((vs,ps)in seen or vs==bytes(32)or ps==bytes(32)or flags!=3 or reserved!=0
                or not 1<=target<=3 or not 0<=raster<224 or not 0<=confidence<224 or raster==confidence or sampler!=3
                or vbytes>len(body)-at or pbytes>len(body)-at-vbytes):raise ValueError('Invalid motion binding entry.')
        vertex=body[at:at+vbytes];pixel=body[at+vbytes:at+vbytes+pbytes];at+=vbytes+pbytes
        _program(vertex,True);_program(pixel,False);seen.add((vs,ps))
        rows.append(dict(vertex_sha256=vs.hex(),pixel_sha256=ps.hex(),vertex=vertex,pixel=pixel,target=target,raster=raster,confidence=confidence,previous_sampler=sampler))
    if at!=len(body):raise ValueError('Trailing motion asset data.')
    return rows
