"""Interval counterexamples; no process, collector, game or GPU starts."""
import copy
import unittest
from . import on12_pacing as pacing


class Tests(unittest.TestCase):
    def state(self):
        return dict(format='s7-on12-spatial-live-v1',initialized=True,scene_only=True,stopped=False,failure=0,
                    automatic_continuous=True,pacing_camera_valid=True,scene_capture_remaining=0,reconstruction_config_complete=True,
                    reconstruction_device_ready=True,presents=100,pacing_camera_frame=100,pacing_camera_changes=1,pacing_camera_invalid_frames=2,
                    automatic_pixel_readbacks=0,automatic_sequence=1,automatic_epoch=1,reconstruction_sequence=1,reconstruction_device_generation=1,
                    scene_capture_sequence=0,scene_captured_frames=0,scene_width=1280,scene_height=720,output_width=1920,output_height=1080,
                    native_aa_last_frame=100,native_aa_sample_hr=0,native_aa_kernel=.72,reconstruction_fallback_antialiasing=0,
                    reconstruction_ready=True,reconstruction_failed=0,reconstruction_submitted=100,reconstruction_ready_frame=100,
                    reconstruction_provider='4.1.2',reconstruction_desired=True,taa_hr=0,taa_applied_frames=100,taa_ready_frame=100)

    def test_progress_preserves_identity_but_camera_capture_or_epoch_change_does_not(self):
        state=self.state();identity=pacing.interval_identity(state,'sdk')
        state.update(presents=160,pacing_camera_frame=160,native_aa_last_frame=160,reconstruction_ready_frame=160,reconstruction_submitted=160)
        self.assertEqual(pacing.interval_identity(state,'sdk'),identity)
        for field in ('pacing_camera_changes','pacing_camera_invalid_frames','automatic_pixel_readbacks','automatic_epoch','reconstruction_sequence'):
            changed={**state,field:state[field]+1}
            self.assertNotEqual(pacing.interval_identity(changed,'sdk'),identity)

    def test_unready_stale_or_pending_intervals_are_rejected(self):
        for field,value in (('pacing_camera_valid',False),('pacing_camera_frame',90),('scene_capture_remaining',4),('reconstruction_ready',False),
                            ('reconstruction_config_complete',False),('reconstruction_device_ready',False),('native_aa_last_frame',90),
                            ('reconstruction_fallback_antialiasing',1),('native_aa_kernel',float('nan')),('reconstruction_ready_frame',90)):
            with self.subTest(field=field),self.assertRaises(ValueError):pacing.interval_identity({**self.state(),field:value},'sdk')

    def test_taa_requires_explicit_disable_and_warmup(self):
        state=self.state();state.update(reconstruction_ready=False,reconstruction_desired=False,reconstruction_provider='')
        pacing.interval_identity(state,'taa')
        for changed in (dict(reconstruction_desired=True),dict(taa_applied_frames=0),dict(taa_ready_frame=90)):
            with self.assertRaises(ValueError):pacing.interval_identity({**state,**changed},'taa')

    def receipts(self):
        state=self.state();common=dict(format='s7-on12-pacing-v1',measurement_complete=True,budget=dict(affinity_mask=5,priority_class=32),
                                      source=dict(pid=1,creation=2),host_sha256='host',options_sha256='options',seconds=15,
                                      observations=[dict(state=state),dict(state=copy.deepcopy(state))])
        sdk={**copy.deepcopy(common),'mode':'sdk','frames':dict(swapchains=[dict(cpu_frame_rate_hz=50,mean_frame_ms=20)])}
        taa={**copy.deepcopy(common),'mode':'taa','frames':dict(swapchains=[dict(cpu_frame_rate_hz=60,mean_frame_ms=1000/60)])}
        return sdk,taa

    def test_comparison_includes_fixed_cpu_budget_and_same_camera_across_the_gap(self):
        sdk,taa=self.receipts();result=pacing.compare(sdk,taa)
        self.assertAlmostEqual(result['sdk_cpu_frame_rate_change_percent'],-100/6)
        for field,bad in (('budget',dict(affinity_mask=1,priority_class=32)),('options_sha256','changed'),('measurement_complete',False)):
            changed={**taa,field:bad}
            with self.assertRaises(ValueError):pacing.compare(sdk,changed)
        taa['observations'][0]['state']['pacing_camera_changes']+=1
        with self.assertRaises(ValueError):pacing.compare(sdk,taa)

if __name__=='__main__':unittest.main()
