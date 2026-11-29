"""Automatic history commands remain bounded and source-pinned; no game starts."""
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
from . import on12_auto_motion as automatic,on12_motion,on12_reactive_sources


class Tests(unittest.TestCase):
    def setUp(self):
        temporary=tempfile.TemporaryDirectory(dir=automatic.recover.ROOT/'work');self.addCleanup(temporary.cleanup);self.case=Path(temporary.name)
        self.live=dict(format='s7-on12-spatial-live-v1',initialized=True,stopped=False,scene_only=True,failure=0,automatic_supported=True,automatic_sequence=0,motion_pose_sequence=0)
        self.save_live();self.payload=on12_motion.authored_programs();self.asset=self.case/'prepared.private.bin';self.asset.write_bytes(self.payload['motion-native-assets.bin'])

    def save_live(self):
        (self.case/'on12-spatial-live.private.json').write_text(json.dumps(self.live))

    def test_ready_native_host_and_fresh_bounded_command(self):
        self.live['automatic_supported']=False;self.save_live()
        with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset)
        self.live['automatic_supported']=True;self.save_live();automatic.request(self.case,1,self.asset)
        self.assertEqual((self.case/'on12-auto-motion.private.command').read_bytes(),struct.pack('<4I32s',48,1,1,4,hashlib.sha256(self.asset.read_bytes()).digest()))
        self.assertFalse((self.case/'on12-motion-pose.private.command').exists())
        with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset)
        with self.assertRaises(ValueError):automatic.request(self.case,2,self.asset,5)
        self.live['motion_pose_sequence']=3;self.save_live()
        with self.assertRaises(ValueError):automatic.request(self.case,2,self.asset)
        automatic.request(self.case,4,self.asset,2)

    def test_full_shader_keys_and_changed_native_assets_are_rejected(self):
        self.asset.write_bytes(self.payload['motion-assets.bin'])
        with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset)
        self.asset.write_bytes(self.payload['motion-native-assets.bin']);automatic.request(self.case,1,self.asset)
        changed=bytearray(self.asset.read_bytes());struct.pack_into('<I',changed,52+72,2);changed[20:52]=hashlib.sha256(changed[52:]).digest();self.asset.write_bytes(changed)
        with self.assertRaises(ValueError):automatic.request(self.case,2,self.asset)
        self.assertEqual(struct.unpack_from('<I',(self.case/'on12-auto-motion.private.command').read_bytes(),8)[0],1)

    def test_reactive_sources_require_export_and_immutable_exact_roles(self):
        roles=self.case/'roles.private.bin';payload=on12_reactive_sources.assemble([(b'w'*32,b'p'*32,1),(b'a'*32,b'p'*32,2)]);roles.write_bytes(payload)
        with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset,4,roles)
        self.live['reactive_supported']=True;self.save_live();automatic.request(self.case,1,self.asset,4,roles)
        self.assertEqual((self.case/'on12-auto-motion.private.command').read_bytes(),struct.pack('<4I32s32s',80,2,1,4,hashlib.sha256(self.asset.read_bytes()).digest(),hashlib.sha256(payload).digest()))
        automatic.request(self.case,2,self.asset,2,roles)
        roles.write_bytes(on12_reactive_sources.assemble([(b'x'*32,b'p'*32,1),(b'a'*32,b'p'*32,2)]))
        with self.assertRaises(ValueError):automatic.request(self.case,3,self.asset,2,roles)
        self.assertEqual(struct.unpack_from('<I',(self.case/'on12-auto-motion.private.command').read_bytes(),8)[0],2)

    def test_reactive_sources_need_both_roles_and_reject_corruption(self):
        self.live['reactive_supported']=True;self.save_live();roles=self.case/'roles.private.bin'
        roles.write_bytes(on12_reactive_sources.assemble([(b'w'*32,b'p'*32,1)]))
        with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset,4,roles)
        roles.write_bytes(b'corrupt')
        with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset,4,roles)
        self.assertFalse((self.case/'on12-auto-motion.private.command').exists())

    def test_joint_jitter_is_atomic_and_requires_the_ready_projection_path(self):
        roles=self.case/'roles.private.bin';roles.write_bytes(on12_reactive_sources.assemble([(b'w'*32,b'p'*32,1),(b'a'*32,b'p'*32,2)]))
        self.live['reactive_supported']=True;self.save_live()
        with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset,4,roles,jitter=True)
        self.live['projection_jitter_hr']=0;self.save_live();automatic.request(self.case,1,self.asset,4,roles,jitter=True)
        payload=(self.case/'on12-auto-motion.private.command').read_bytes();self.assertEqual(struct.unpack_from('<4I',payload),(88,3,1,4));self.assertEqual(struct.unpack_from('<2I',payload,80),(1,0))
        automatic.request(self.case,2,self.asset,2,roles,jitter=True)
        self.live['native_jitter_remaining']=2;self.save_live()
        with self.assertRaises(ValueError):automatic.request(self.case,3,self.asset,2,roles,jitter=True)
        with self.assertRaises(ValueError):automatic.request(self.case,3,self.asset,2,jitter=True)

    def test_taa_pilot_requires_all_inputs_and_explicit_capability(self):
        roles=self.case/'roles.private.bin';roles.write_bytes(on12_reactive_sources.assemble([(b'w'*32,b'p'*32,1),(b'a'*32,b'p'*32,2)]))
        self.live.update(reactive_supported=True,projection_jitter_hr=0);self.save_live()
        with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset,4,roles,jitter=True,taa=True)
        self.live['taa_supported']=True;self.save_live()
        with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset,4,roles,taa=True)
        automatic.request(self.case,1,self.asset,4,roles,jitter=True,taa=True)
        payload=(self.case/'on12-auto-motion.private.command').read_bytes();self.assertEqual(struct.unpack_from('<4I',payload),(88,4,1,4));self.assertEqual(struct.unpack_from('<2I',payload,80),(3,0))
        automatic.request(self.case,2,self.asset,4,roles,jitter=True,taa=True)

    def test_scene_sequence_is_explicit_bounded_and_capability_checked(self):
        roles=self.case/'roles.private.bin';roles.write_bytes(on12_reactive_sources.assemble([(b'w'*32,b'p'*32,1),(b'a'*32,b'p'*32,2)]))
        self.live.update(reactive_supported=True,projection_jitter_hr=0,taa_supported=True);self.save_live()
        with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset,4,roles,jitter=True,taa=True,capture_sequence=True)
        self.live['scene_sequence_capture_supported']=True;self.save_live()
        for kwargs in ({'taa':False,'capture_sequence':True},{'taa':True,'capture_sequence':1},{'taa':True,'capture_sequence':True,'continuous':True}):
            with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset,4,roles,jitter=True,**kwargs)
        automatic.request(self.case,1,self.asset,4,roles,jitter=True,taa=True,capture_sequence=True)
        command=self.case/'on12-auto-motion.private.command';raw=command.read_bytes()
        self.assertEqual(struct.unpack_from('<4I',raw),(88,6,1,4));self.assertEqual(struct.unpack_from('<2I',raw,80),(11,0))
        automatic.request(self.case,2,self.asset,2,roles,jitter=True,taa=True,capture_sequence=True)
        corrupted=bytearray(command.read_bytes());struct.pack_into('<I',corrupted,80,7);command.write_bytes(corrupted)
        with self.assertRaises(ValueError):automatic.request(self.case,3,self.asset,4,roles,jitter=True,taa=True,capture_sequence=True)
        self.assertEqual(command.read_bytes(),bytes(corrupted))

    def test_continuous_start_and_explicit_stop(self):
        roles=self.case/'roles.private.bin';roles.write_bytes(on12_reactive_sources.assemble([(b'w'*32,b'p'*32,1),(b'a'*32,b'p'*32,2)]))
        self.live.update(reactive_supported=True,projection_jitter_hr=0,taa_supported=True);self.save_live()
        with self.assertRaises(ValueError):automatic.request(self.case,1,self.asset,0,roles,jitter=True,taa=True,continuous=True)
        self.live['continuous_taa_supported']=True;self.save_live();automatic.request(self.case,1,self.asset,0,roles,jitter=True,taa=True,continuous=True)
        command=self.case/'on12-auto-motion.private.command';raw=command.read_bytes();self.assertEqual(struct.unpack_from('<4I',raw),(88,5,1,0));self.assertEqual(struct.unpack_from('<2I',raw,80),(7,0))
        self.live['automatic_sequence']=1;self.save_live();automatic.stop(self.case,2)
        self.assertEqual(command.read_bytes(),struct.pack('<4I32s32s2I',88,5,2,0,bytes(32),bytes(32),0,0))
        with self.assertRaises(ValueError):automatic.stop(self.case,2)
        with self.assertRaises(ValueError):automatic.request(self.case,3,self.asset,4,roles,jitter=True,taa=True,continuous=True)

    def test_warm_sdk_burst_preserves_the_active_render_command(self):
        render=self.case/'on12-auto-motion.private.command';render.write_bytes(b'unchanged-continuous-command')
        with self.assertRaises(ValueError):automatic.capture_live(self.case,2)
        self.live.update(automatic_continuous=True,reconstruction_ready=True,sdk_warm_capture_supported=True,automatic_sequence=1,scene_capture_sequence=0,scene_capture_remaining=0)
        self.save_live();automatic.capture_live(self.case,2)
        self.assertEqual((self.case/'on12-scene-capture.private.command').read_bytes(),struct.pack('<5I',20,1,2,4,64))
        self.assertEqual(render.read_bytes(),b'unchanged-continuous-command')
        with self.assertRaises(ValueError):automatic.capture_live(self.case,2)
        self.live['scene_capture_remaining']=4;self.save_live()
        with self.assertRaises(ValueError):automatic.capture_live(self.case,3)
        self.live['scene_capture_remaining']=0;self.save_live();automatic.capture_live(self.case,3,2,128)
        for kwargs in (dict(frames=5),dict(frames=True),dict(warmup_frames=0),dict(warmup_frames=257),dict(warmup_frames=True)):
            with self.assertRaises(ValueError):automatic.capture_live(self.case,4,**kwargs)


if __name__=='__main__':unittest.main()
