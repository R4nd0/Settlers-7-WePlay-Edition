"""Opt-in bounded game producer for automatic native pose history; TAA stays off."""
import argparse
import json
from pathlib import Path
import struct
from . import recover,on12_motion_assets


def request(case,sequence,assets,frames=4):
    if type(sequence)is not int or not 1<=sequence<=0xffffffff or type(frames)is not int or not 2<=frames<=4:
        raise ValueError('Use two to four frames and a fresh positive sequence.')
    case=recover.lab(case)
    if(case/'result.private.json').exists():raise ValueError('The game diagnostic already finished.')
    value=json.loads(recover._read(case/'on12-spatial-live.private.json',32768)[0])
    if(value.get('format')!='s7-on12-spatial-live-v1'or value.get('initialized')is not True or value.get('stopped')is not False
        or value.get('scene_only')is not True or value.get('failure')!=0 or value.get('automatic_supported')is not True):
        raise ValueError('An initialized scene-only automatic-history host is required.')
    if sequence<=max(value.get('automatic_sequence',0),value.get('motion_pose_sequence',0)):
        raise ValueError('Use a fresh automatic and pose sequence.')
    raw,pin=recover._read(recover.lab(assets),on12_motion_assets.MAX_BYTES)
    rows=on12_motion_assets.inspect(raw)
    if not all(row['executable_keys']for row in rows):raise ValueError('Use exact native executable shader keys.')
    command=case/'on12-auto-motion.private.command';target=case/'on12-motion-native-assets.private.bin'
    if command.exists():
        old=recover._read(command,48)[0]
        if len(old)!=48 or struct.unpack_from('<2I',old)!=(48,1)or struct.unpack_from('<I',old,8)[0]>=sequence:
            raise ValueError('Use a fresh automatic-history command sequence.')
    if target.exists():
        _,current=recover._read(target,on12_motion_assets.MAX_BYTES)
        if current['sha256']!=pin['sha256']:raise ValueError('Keep native shader assets immutable within one game case.')
    else:recover._write_new(target,raw)
    recover._atomic(command,struct.pack('<4I32s',48,1,sequence,frames,bytes.fromhex(pin['sha256'])))


def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--case',type=Path,required=True);parser.add_argument('--assets',type=Path,required=True)
    parser.add_argument('--sequence',type=int,default=1);parser.add_argument('--frames',type=int,default=4);args=parser.parse_args()
    request(args.case,args.sequence,args.assets,args.frames);print(json.dumps(dict(automatic_history_requested=True,frames=args.frames,game_taa_enabled=False)))


if __name__=='__main__':main()
