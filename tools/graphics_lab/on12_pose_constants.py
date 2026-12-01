"""Opt in to literal-address previous-pose constants; dynamic programs fall back.

Only a bounded SM3 COMMENT is added. Every executable word, original shader key,
pixel program, alpha qualifier and binding field remains unchanged. The native
compiler independently validates each literal read and every free constant slot.
"""
import argparse
import hashlib
import struct
from . import recover,on12_motion_assets as assets

MARKER=struct.pack('<4I',0x0003fffe,0x43503753,1,1)

def opt_in(raw):
    rows=assets.inspect(raw);magic,version,count,_,_=assets.HEADER.unpack_from(raw)
    body=bytearray();at=assets.HEADER.size
    for row in rows:
        fields=list(assets.ENTRY.unpack_from(raw,at));at+=assets.ENTRY.size
        vbytes,pbytes=fields[2:4];vertex=raw[at:at+vbytes];pixel=raw[at+vbytes:at+vbytes+pbytes];at+=vbytes+pbytes
        if MARKER in vertex:raise ValueError('Previous-pose constant opt-in is already present.')
        tagged=vertex[:4]+MARKER+vertex[4:]
        if len(tagged)>65536:raise ValueError('Previous-pose opt-in exceeds the shader size bound.')
        if assets.executable(tagged)!=assets.executable(vertex):raise RuntimeError('Opt-in altered executable instructions.')
        fields[2]=len(tagged);body.extend(assets.ENTRY.pack(*fields));body.extend(tagged);body.extend(pixel)
    result=assets.HEADER.pack(magic,version,count,len(body),hashlib.sha256(body).digest())+body
    checked=assets.inspect(result)
    if len(checked)!=len(rows):raise RuntimeError('Opt-in changed the shader pair count.')
    return result

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--assets',required=True);p.add_argument('--output',required=True);a=p.parse_args()
    source=recover.lab(a.assets);target=recover.lab(a.output)
    if target.exists() or not target.parent.is_dir():raise ValueError('Use a fresh output file below work/.')
    raw,pin=recover._read(source,assets.MAX_BYTES);converted=opt_in(raw);recover._write_new(target,converted)
    print(dict(cpu_only=True,input_sha256=pin['sha256'],output_sha256=hashlib.sha256(converted).hexdigest(),pairs=len(assets.inspect(converted))))

if __name__=='__main__':main()
