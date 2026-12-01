"""Change only the prepared native colour-motion path in one active lab case."""
import json
import struct
from . import recover
COMMAND=struct.Struct('<4I')

def request(case,sequence,enabled):
    if type(sequence)is not int or not 1<=sequence<=0xffffffff or type(enabled)is not bool:raise ValueError('Use a positive sequence and explicit boolean state.')
    case=recover.lab(case)
    if (case/'result.private.json').exists():raise ValueError('This graphics case has ended.')
    state=json.loads(recover._read(case/'on12-spatial-live.private.json',131072)[0])
    if (state.get('format')!='s7-on12-spatial-live-v1' or state.get('initialized')is not True or state.get('stopped')is not False
            or state.get('scene_only')is not True or state.get('failure')!=0 or state.get('automatic_continuous')is not True
            or state.get('colour_motion_supported')is not True or sequence<=state.get('colour_motion_sequence',0)):
        raise ValueError('Use an active native colour-motion case and a fresh sequence.')
    target=case/'on12-colour-motion.private.command'
    if target.exists():
        raw=recover._read(target,16)[0]
        if len(raw)!=16:raise ValueError('Unknown pending colour-motion command.')
        size,version,old,flag=COMMAND.unpack(raw)
        if size!=16 or version!=1 or not old or flag>1 or sequence<=old:raise ValueError('A newer or invalid command already owns this case.')
    recover._atomic(target,COMMAND.pack(16,1,sequence,int(enabled)))
