"""Opt-in bounded native motion/reactive capture and explicit four-frame TAA pilot."""
import argparse
import json
from pathlib import Path
import struct
from . import recover,on12_motion_assets,on12_reactive_sources


def request(case,sequence,assets,frames=4,reactive_sources=None,*,jitter=False,taa=False):
    if type(sequence)is not int or not 1<=sequence<=0xffffffff or type(frames)is not int or not 2<=frames<=4:
        raise ValueError('Use two to four frames and a fresh positive sequence.')
    if type(jitter)is not bool or jitter and reactive_sources is None:raise ValueError('Joint jitter capture requires pinned reactive sources.')
    if type(taa)is not bool or taa and(not jitter or reactive_sources is None):raise ValueError('TAA requires joint jitter, native motion and reactive inputs.')
    case=recover.lab(case)
    if(case/'result.private.json').exists():raise ValueError('The game diagnostic already finished.')
    value=json.loads(recover._read(case/'on12-spatial-live.private.json',32768)[0])
    if(value.get('format')!='s7-on12-spatial-live-v1'or value.get('initialized')is not True or value.get('stopped')is not False
        or value.get('scene_only')is not True or value.get('failure')!=0 or value.get('automatic_supported')is not True):
        raise ValueError('An initialized scene-only automatic-history host is required.')
    if sequence<=max(value.get('automatic_sequence',0),value.get('motion_pose_sequence',0)):
        raise ValueError('Use a fresh automatic and pose sequence.')
    if jitter and(value.get('projection_jitter_hr')!=0 or value.get('native_jitter_remaining',0)!=0):raise ValueError('An exclusive ordered projection-jitter path is required.')
    if taa and value.get('taa_supported')is not True:raise ValueError('This host does not support the bounded TAA pilot.')
    raw,pin=recover._read(recover.lab(assets),on12_motion_assets.MAX_BYTES)
    rows=on12_motion_assets.inspect(raw)
    if not all(row['executable_keys']for row in rows):raise ValueError('Use exact native executable shader keys.')
    roles=roles_pin=None
    if reactive_sources is not None:
        if value.get('reactive_supported')is not True:raise ValueError('Native reactive coverage is not supported by this host.')
        roles,roles_pin=recover._read(recover.lab(reactive_sources),52+1024*68)
        checked=on12_reactive_sources.inspect(roles)
        if not all(any(row[2]==role for row in checked)for role in (on12_reactive_sources.WATER,on12_reactive_sources.ANCHOR)):
            raise ValueError('Water and main-colour anchor shader roles are required.')
    command=case/'on12-auto-motion.private.command';target=case/'on12-motion-native-assets.private.bin'
    if command.exists():
        old=recover._read(command,88)[0]
        shape=(len(old),struct.unpack_from('<2I',old)if len(old)>=8 else None)in ((48,(48,1)),(80,(80,2)),(88,(88,3)),(88,(88,4)))
        valid_flags=len(old)!=88 or struct.unpack_from('<2I',old,80)in(((3,0),)if struct.unpack_from('<I',old,4)[0]==4 else((0,0),(1,0)))
        if not shape or not valid_flags or struct.unpack_from('<I',old,8)[0]>=sequence:
            raise ValueError('Use a fresh automatic-history command sequence.')
    if target.exists():
        _,current=recover._read(target,on12_motion_assets.MAX_BYTES)
        if current['sha256']!=pin['sha256']:raise ValueError('Keep native shader assets immutable within one game case.')
    else:recover._write_new(target,raw)
    if roles is not None:
        sources=case/'on12-reactive-sources.private.bin'
        if sources.exists():
            _,current=recover._read(sources,52+1024*68)
            if current['sha256']!=roles_pin['sha256']:raise ValueError('Keep reactive source roles immutable within one game case.')
        else:recover._write_new(sources,roles)
        payload=(struct.pack('<4I32s32s2I',88,4 if taa else 3,sequence,frames,bytes.fromhex(pin['sha256']),bytes.fromhex(roles_pin['sha256']),3 if taa else 1,0) if jitter else
                 struct.pack('<4I32s32s',80,2,sequence,frames,bytes.fromhex(pin['sha256']),bytes.fromhex(roles_pin['sha256'])))
    else:payload=struct.pack('<4I32s',48,1,sequence,frames,bytes.fromhex(pin['sha256']))
    recover._atomic(command,payload)


def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--case',type=Path,required=True);parser.add_argument('--assets',type=Path,required=True)
    parser.add_argument('--sequence',type=int,default=1);parser.add_argument('--frames',type=int,default=4);parser.add_argument('--reactive-sources',type=Path);parser.add_argument('--jitter',action='store_true');parser.add_argument('--taa',action='store_true');args=parser.parse_args()
    request(args.case,args.sequence,args.assets,args.frames,args.reactive_sources,jitter=args.jitter,taa=args.taa);print(json.dumps(dict(automatic_history_requested=True,reactive_requested=args.reactive_sources is not None,jitter_requested=args.jitter,taa_requested=args.taa,frames=args.frames)))


if __name__=='__main__':main()
