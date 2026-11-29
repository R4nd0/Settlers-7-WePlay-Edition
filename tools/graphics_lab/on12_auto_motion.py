"""Opt-in bounded native motion/reactive capture and explicit four-frame TAA pilot."""
import argparse
import json
from pathlib import Path
import struct
from . import recover,on12_motion_assets,on12_reactive_sources


def request(case,sequence,assets,frames=4,reactive_sources=None,*,jitter=False,taa=False,continuous=False,capture_sequence=False):
    if type(continuous)is not bool:raise ValueError('Explicit continuous mode is required.')
    if type(capture_sequence)is not bool or capture_sequence and (continuous or not taa):raise ValueError('Scene sequence capture requires bounded TAA.')
    if type(sequence)is not int or not 1<=sequence<=0xffffffff or type(frames)is not int or (frames!=0 if continuous else not 2<=frames<=4):
        raise ValueError('Use two to four frames and a fresh positive sequence.')
    if continuous and not(taa and jitter and reactive_sources is not None):raise ValueError('Continuous mode requires explicit TAA, jitter and native reactive inputs.')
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
    if continuous and value.get('continuous_taa_supported')is not True:raise ValueError('This host does not support continuous TAA.')
    if capture_sequence and value.get('scene_sequence_capture_supported')is not True:raise ValueError('This host does not support bounded scene sequence capture.')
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
        shape=(len(old),struct.unpack_from('<2I',old)if len(old)>=8 else None)in ((48,(48,1)),(80,(80,2)),(88,(88,3)),(88,(88,4)),(88,(88,5)),(88,(88,6)))
        version=struct.unpack_from('<I',old,4)[0]if len(old)>=8 else 0
        valid_flags=len(old)!=88 or struct.unpack_from('<2I',old,80)in(((11,0),)if version==6 else((0,0),(7,0))if version==5 else((3,0),)if version==4 else((0,0),(1,0)))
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
        payload=(struct.pack('<4I32s32s2I',88,6 if capture_sequence else 5 if continuous else 4 if taa else 3,sequence,frames,bytes.fromhex(pin['sha256']),bytes.fromhex(roles_pin['sha256']),11 if capture_sequence else 7 if continuous else 3 if taa else 1,0) if jitter else
                 struct.pack('<4I32s32s',80,2,sequence,frames,bytes.fromhex(pin['sha256']),bytes.fromhex(roles_pin['sha256'])))
    else:payload=struct.pack('<4I32s',48,1,sequence,frames,bytes.fromhex(pin['sha256']))
    recover._atomic(command,payload)


def capture_live(case,sequence,frames=4,warmup_frames=64):
    """Capture a bounded burst after SDK warmup without replacing rendering commands."""
    if (type(sequence)is not int or not 1<=sequence<=0xffffffff or type(frames)is not int or not 2<=frames<=4
            or type(warmup_frames)is not int or not 8<=warmup_frames<=256):raise ValueError('Use a fresh sequence, two to four captures and eight to 256 warmup frames.')
    case=recover.lab(case)
    if(case/'result.private.json').exists():raise ValueError('The game diagnostic already finished.')
    live=json.loads(recover._read(case/'on12-spatial-live.private.json',32768)[0])
    if (live.get('format')!='s7-on12-spatial-live-v1' or live.get('initialized')is not True or live.get('scene_only')is not True
            or live.get('stopped')is not False or live.get('failure')!=0 or live.get('automatic_continuous')is not True
            or live.get('reconstruction_ready')is not True or live.get('sdk_warm_capture_supported')is not True
            or sequence<=max(live.get('automatic_sequence',0),live.get('scene_capture_sequence',0))
            or live.get('scene_capture_remaining',0)!=0):raise ValueError('Use an active continuous SDK path with no pending capture.')
    command=case/'on12-scene-capture.private.command'
    if command.exists():
        raw=recover._read(command,20)[0]
        if len(raw)!=20:raise ValueError('Unknown previous capture command.')
        size,version,old,count,warmup=struct.unpack('<5I',raw)
        if size!=20 or version!=1 or not 2<=count<=4 or not 8<=warmup<=256 or sequence<=old:raise ValueError('Do not replace a newer or invalid capture command.')
    recover._atomic(command,struct.pack('<5I',20,1,sequence,frames,warmup_frames))


def stop(case,sequence):
    case=recover.lab(case)
    if type(sequence)is not int or not 1<=sequence<=0xffffffff or(case/'result.private.json').exists():raise ValueError('Use a live case and fresh stop sequence.')
    live=json.loads(recover._read(case/'on12-spatial-live.private.json',32768)[0])
    if live.get('initialized')is not True or live.get('stopped')is not False or sequence<=live.get('automatic_sequence',0):raise ValueError('A live initialized host and fresh sequence are required.')
    command=case/'on12-auto-motion.private.command'
    if command.exists():
        raw=recover._read(command,88)[0]
        if len(raw)<16 or struct.unpack_from('<I',raw,8)[0]>=sequence:raise ValueError('Do not replace a newer pending command.')
    recover._atomic(command,struct.pack('<4I32s32s2I',88,5,sequence,0,bytes(32),bytes(32),0,0))


def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--case',type=Path,required=True);parser.add_argument('--assets',type=Path)
    parser.add_argument('--sequence',type=int,default=1);parser.add_argument('--frames',type=int,default=4);parser.add_argument('--reactive-sources',type=Path);parser.add_argument('--jitter',action='store_true');parser.add_argument('--taa',action='store_true');parser.add_argument('--continuous',action='store_true');parser.add_argument('--capture-sequence',action='store_true');parser.add_argument('--stop',action='store_true');args=parser.parse_args()
    if args.stop:
        if args.assets or args.reactive_sources or args.continuous or args.jitter or args.taa or args.capture_sequence:parser.error('--stop only needs --case and --sequence')
        stop(args.case,args.sequence);print(json.dumps(dict(automatic_stop_requested=True)));return
    if args.assets is None:parser.error('--assets is required to start')
    request(args.case,args.sequence,args.assets,0 if args.continuous else args.frames,args.reactive_sources,jitter=args.jitter,taa=args.taa,continuous=args.continuous,capture_sequence=args.capture_sequence);print(json.dumps(dict(automatic_history_requested=True,reactive_requested=args.reactive_sources is not None,jitter_requested=args.jitter,taa_requested=args.taa,continuous=args.continuous,capture_sequence=args.capture_sequence,frames=0 if args.continuous else args.frames)))


if __name__=='__main__':main()
