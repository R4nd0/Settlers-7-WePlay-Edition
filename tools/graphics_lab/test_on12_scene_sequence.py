"""Numerical capture counterexamples; no game or GPU starts."""
import json
from pathlib import Path
import tempfile
import unittest

import numpy as np

from . import on12_scene_sequence as sequence


class Tests(unittest.TestCase):
    def setUp(self):
        self.before = dict(format='s7-on12-scene-frame-v1', sequence=1, frame=10, previous_frame=0, epoch=1,
                           render_size=[8, 8], output_size=[8, 8], jitter=[0, 0], camera=[0] * 16,
                           taa_applied=True, taa_reused=False, depth_scale=10, depth_threshold=[.01, .01])
        self.now = dict(self.before, frame=11, previous_frame=10, taa_reused=True)
        self.previous = self.planes(); self.current = self.planes()

    @staticmethod
    def planes():
        motion = np.zeros((8, 8, 4), np.float32); motion[:, :, 2:] = [5, 1]
        color = np.full((8, 8, 3), .5, np.float32)
        return {'geometry-motion': motion, 'depth': np.full((8, 8), .5, np.float32),
                'reactive-mask': np.zeros((8, 8), np.float32), 'output': color.copy(), 'spatial-reference': color.copy()}

    def result(self):
        return sequence.compare(self.before, self.now, self.previous, self.current)

    def test_unchanged_scene_has_zero_difference_without_quality_claim(self):
        result = self.result(); self.assertEqual(result['depth_and_reactive_qualified'], 64)
        self.assertEqual(result['groups']['stationary']['output']['mean'], 0)
        self.assertIsNone(result['groups']['all']['temporal_change_ratio'])

    def test_motion_direction_and_render_pixel_units(self):
        ramp = np.broadcast_to(np.arange(8)[None, :, None] / 8, (8, 8, 3)).copy()
        for kind in ('output', 'spatial-reference'):
            self.previous[kind] = ramp; self.current[kind] = np.minimum(ramp + 1 / 8, 1)
        self.current['geometry-motion'][:, :, 0] = 1
        result = self.result(); self.assertEqual(result['groups']['moving']['output']['count'], 56)
        self.assertAlmostEqual(result['groups']['moving']['output']['maximum'], 0)

    def test_jitter_difference_uses_previous_minus_current(self):
        self.before['jitter'] = [.25, 0]; self.now['jitter'] = [-.25, 0]
        ramp = np.broadcast_to(np.arange(8)[None, :, None] / 8, (8, 8, 3)).copy()
        for kind in ('output', 'spatial-reference'):
            self.previous[kind] = ramp; self.current[kind] = ramp + .5 / 8
        self.assertAlmostEqual(self.result()['groups']['stationary']['output']['maximum'], 0)

    def test_upscale_preserves_motion_units_and_texel_centres(self):
        self.before['output_size'] = [12, 12]; self.now['output_size'] = [12, 12]
        ramp = np.broadcast_to(np.arange(12)[None, :, None] / 12, (12, 12, 3)).copy()
        for kind in ('output', 'spatial-reference'):
            self.previous[kind] = ramp; self.current[kind] = np.minimum(ramp + 1.5 / 12, 1)
        self.current['geometry-motion'][:, :, 0] = 1
        result = self.result(); self.assertEqual(result['groups']['moving']['output']['count'], 56)
        self.assertAlmostEqual(result['groups']['moving']['output']['maximum'], 0)

    def test_occlusion_and_reactive_taps_reject_only_contributors(self):
        self.previous['depth'][0, 0] = .8
        self.assertEqual(self.result()['depth_and_reactive_qualified'], 63)
        self.previous['reactive-mask'][1, 1] = 1
        self.assertEqual(self.result()['depth_and_reactive_qualified'], 62)
        self.current['geometry-motion'][2, 2, 3] = 0
        self.assertEqual(self.result()['depth_and_reactive_qualified'], 61)
        self.current['geometry-motion'][:, :, 0] = .5
        # Fractional reprojection must reject both samples touching the changed depth/reactive texel.
        self.assertLess(self.result()['depth_and_reactive_qualified'], 56)

    def test_reduced_change_is_descriptive_and_zero_mask_is_not_success(self):
        self.previous['spatial-reference'][:] = .4; self.current['spatial-reference'][:] = .6
        self.assertEqual(self.result()['groups']['all']['temporal_change_ratio'], 0)
        self.current['reactive-mask'][:] = 1
        result = self.result(); self.assertEqual(result['depth_and_reactive_qualified'], 0)
        self.assertIsNone(result['groups']['all']['output']['mean'])

    def write_case(self, case):
        for row, planes in ((self.before, self.previous), (self.now, self.current)):
            frame = row['frame']; (case / f'on12-scene-frame-1-{frame}.private.json').write_text(json.dumps(row))
            for kind, values in planes.items():
                if kind in ('output', 'spatial-reference'):
                    bgra = np.full((8, 8, 4), 128, np.uint8); bgra[:, :, 3] = 255; payload = bgra.tobytes(); fmt = 21
                else:
                    payload = values.astype('<f4').tobytes(); fmt = sequence.KINDS[kind][0]
                prefix = 'on12-' + kind if kind in ('geometry-motion', 'reactive-mask') else 'on12-scene-' + kind
                (case / f'{prefix}-1-{frame}.private.bin').write_bytes(sequence.HEADER.pack(32, 1, 8, 8, frame, 1, fmt) + payload)

    def test_raw_source_is_optional_explicit_and_uses_render_dimensions(self):
        with tempfile.TemporaryDirectory(dir=sequence.recover.ROOT / 'work') as temporary:
            case=Path(temporary);self.write_case(case)
            row={**self.before,'output_size':[12,12]}
            path=case/'on12-scene-current-source-1-10.private.bin'
            pixels=np.empty((8,8,4),np.uint8);pixels[:]=[25,50,75,255]
            path.write_bytes(sequence.HEADER.pack(32,1,8,8,10,1,21)+pixels.tobytes())
            with self.assertRaisesRegex(ValueError,'raw current source'):sequence.plane(case,row,'current-source')
            row['current_source_captured']=True
            source=sequence.plane(case,row,'current-source')
            self.assertEqual(source.shape,(8,8,3))
            np.testing.assert_allclose(source[0,0],np.array([75,50,25])/255)
            path.write_bytes(sequence.HEADER.pack(32,1,8,8,11,1,21)+pixels.tobytes())
            with self.assertRaisesRegex(ValueError,'identity'):sequence.plane(case,row,'current-source')

    def test_sdk_coverage_excludes_shifted_and_integer_boundary_current_only_taps(self):
        row={**self.before,'jitter':[-.375,.25]}
        planes=self.planes()
        self.assertTrue(sequence.sdk_output_coverage(row,planes).all())
        # This lies outside the old unshifted 4x4 support of output (4,4),
        # but inside the corrected negative-jitter source footprint.
        planes['reactive-mask'][4,2]=1
        coverage=sequence.sdk_output_coverage(row,planes)
        self.assertFalse(coverage[4,4])
        self.assertTrue(coverage[0,7])
        row['jitter']=[0,0]
        # Older UV division could floor an exact centre one ULP to the left.
        self.assertFalse(sequence.sdk_output_coverage(row,planes)[4,4])

    def test_raw_source_and_reference_filter_metadata_cannot_be_ambiguous(self):
        for fields in ({'current_source_captured':1},{'spatial_reference_antialiasing':True},
                       {'spatial_reference_antialiasing':float('nan')},{'spatial_reference_antialiasing':2}):
            with self.subTest(fields=fields),tempfile.TemporaryDirectory(dir=sequence.recover.ROOT/'work') as temporary:
                case=Path(temporary);self.write_case(case)
                row={**self.before,**fields}
                (case/'on12-scene-frame-1-10.private.json').write_text(json.dumps(row))
                with self.assertRaises(ValueError):sequence.metadata(case,1)

    def test_complete_capture_and_truncated_or_mismatched_plane(self):
        with tempfile.TemporaryDirectory(dir=sequence.recover.ROOT / 'work') as temporary:
            case = Path(temporary); self.write_case(case); result = sequence.analyze(case, 1)
            self.assertEqual(result['frames'], [10, 11]); self.assertIsNone(result['quality_pass'])
            path = case / 'on12-scene-depth-1-11.private.bin'; raw = path.read_bytes()
            path.write_bytes(raw[:-1])
            with self.assertRaises(ValueError): sequence.analyze(case, 1)
            bad = bytearray(raw); bad[24] = 2; path.write_bytes(bad)
            with self.assertRaises(ValueError): sequence.analyze(case, 1)

    def test_missing_frame_epoch_change_and_nonfinite_metadata_rejected(self):
        with tempfile.TemporaryDirectory(dir=sequence.recover.ROOT / 'work') as temporary:
            case = Path(temporary); self.write_case(case)
            path = case / 'on12-scene-frame-1-11.private.json'
            for key, value in (('epoch', 2), ('previous_frame', 9), ('jitter', [float('nan'), 0]), ('taa_reused', False)):
                row = dict(self.now); row[key] = value; path.write_text(json.dumps(row))
                with self.assertRaises(ValueError): sequence.metadata(case, 1)
            path.unlink()
            with self.assertRaises(ValueError): sequence.metadata(case, 1)

    def sdk_rows(self):
        extra=dict(format='s7-on12-scene-frame-v2',taa_applied=False,taa_reused=False,sdk_applied=True,
                   sdk_provider='4.1.2',sdk_generation=1,sdk_command_sequence=1,jitter_phases=18)
        self.before.update(extra,sdk_submitted=100);self.now.update(extra,sdk_submitted=101)

    def test_sdk_capture_keeps_applied_method_and_context_identity(self):
        self.sdk_rows()
        with tempfile.TemporaryDirectory(dir=sequence.recover.ROOT/'work') as temporary:
            case=Path(temporary);self.write_case(case);result=sequence.analyze(case,1)
            self.assertEqual(result['method'],'sdk');self.assertEqual(result['sdk_provider'],'4.1.2');self.assertIsNone(result['quality_pass'])
            path=case/'on12-scene-frame-1-11.private.json'
            for key,bad in (('sdk_applied',False),('taa_applied',True),('taa_reused',True),('sdk_provider','3.1.6'),('sdk_submitted',103),('sdk_generation',2),('sdk_command_sequence',2),('jitter_phases',8),('fallback_antialiasing',1),('fallback_antialiasing',2)):
                row={**self.now,key:bad};path.write_text(json.dumps(row))
                with self.subTest(key=key),self.assertRaises(ValueError):sequence.metadata(case,1)
            path.write_text(json.dumps({**self.now,'output_unjittered':False}))
            with self.assertRaises(ValueError):sequence.metadata(case,1)

    def test_mixed_taa_and_sdk_capture_is_rejected(self):
        with tempfile.TemporaryDirectory(dir=sequence.recover.ROOT/'work') as temporary:
            case=Path(temporary);before=dict(self.before);self.sdk_rows();self.before=before;self.write_case(case)
            with self.assertRaises(ValueError):sequence.metadata(case,1)

    def test_sdk_warmup_and_sequence_are_both_required(self):
        self.sdk_rows();self.before.update(warmup_frames=64,sdk_submitted=65);self.now.update(warmup_frames=64,sdk_submitted=66)
        with tempfile.TemporaryDirectory(dir=sequence.recover.ROOT/'work') as temporary:
            case=Path(temporary);self.write_case(case);self.assertEqual(sequence.analyze(case,1)['warmup_frames'],64)
            path=case/'on12-scene-frame-1-10.private.json';row={**self.before,'sdk_submitted':64};path.write_text(json.dumps(row))
            with self.assertRaises(ValueError):sequence.metadata(case,1)

    def test_sdk_output_is_compared_on_its_unjittered_grid(self):
        self.sdk_rows();self.before['jitter']=[.25,0];self.now['jitter']=[-.25,0]
        ramp=np.broadcast_to(np.arange(8)[None,:,None]/8,(8,8,3)).copy()
        self.previous['spatial-reference']=ramp;self.current['spatial-reference']=np.minimum(ramp+.5/8,1)
        self.previous['output']=ramp.copy();self.current['output']=ramp.copy()
        result=self.result();self.assertGreater(result['depth_and_reactive_qualified'],0)
        self.assertAlmostEqual(result['groups']['all']['output']['maximum'],0)
        self.assertAlmostEqual(result['groups']['all']['spatial-reference']['maximum'],0)

    def test_sdk_current_only_footprint_is_excluded_from_quality_samples(self):
        self.sdk_rows();self.current['reactive-mask'][3,3]=1
        self.assertLess(self.result()['depth_and_reactive_qualified'],63)

    def test_unjittered_taa_grid_is_explicit_and_legacy_captures_keep_their_grid(self):
        self.before['output_unjittered']=self.now['output_unjittered']=True
        self.before['jitter']=[.25,0];self.now['jitter']=[-.25,0]
        ramp=np.broadcast_to(np.arange(8)[None,:,None]/8,(8,8,3)).copy()
        self.previous['spatial-reference']=ramp;self.current['spatial-reference']=ramp+.5/8
        self.previous['output']=ramp.copy();self.current['output']=ramp.copy()
        result=self.result();self.assertAlmostEqual(result['groups']['all']['output']['maximum'],0)
        with tempfile.TemporaryDirectory(dir=sequence.recover.ROOT/'work') as temporary:
            case=Path(temporary);self.write_case(case);sequence.metadata(case,1)
            path=case/'on12-scene-frame-1-11.private.json'
            for value in (False,1,'true'):
                path.write_text(json.dumps({**self.now,'output_unjittered':value}))
                with self.assertRaises(ValueError):sequence.metadata(case,1)

    def test_stable_wrong_color_is_not_mistaken_for_matching_current_content(self):
        self.previous['output'][:]=.25;self.current['output'][:]=.25
        result=self.result();self.assertEqual(result['groups']['all']['output']['mean'],0)
        self.assertAlmostEqual(result['current_reference_difference']['mean'],63.75)
        self.assertAlmostEqual(result['current_reference_rgb_difference']['mean'],63.75)

    def test_matrix_change_with_negligible_motion_is_not_reported_as_a_pan(self):
        self.now['camera'] = self.before['camera'].copy(); self.now['camera'][12] = .001
        self.current['geometry-motion'][:, :, 0] = .002
        result = self.result()
        self.assertTrue(result['camera_changed'])
        self.assertAlmostEqual(result['motion']['qualified_median'], .002)
        self.assertEqual(result['motion']['qualified_over_one_pixel'], 0)
        self.assertEqual(result['motion']['units'], 'render_pixels_per_frame')
        self.assertAlmostEqual(result['qualified_fraction'], 56 / 64)

    def test_motion_statistics_do_not_treat_unknown_or_rejected_pixels_as_stable(self):
        self.current['geometry-motion'][:4, :, 0] = 2
        self.current['geometry-motion'][4:, :, 3] = 0
        self.current['reactive-mask'][0, :] = 1
        result = self.result()
        self.assertEqual(result['motion']['known']['count'], 32)
        self.assertEqual(result['motion']['qualified']['count'], 18)
        self.assertEqual(result['motion']['qualified_median'], 2)
        self.assertEqual(result['motion']['qualified_over_one_pixel'], 18)
        self.assertAlmostEqual(result['qualified_fraction'], 18 / 64)
        self.current['reactive-mask'][:] = 1
        result = self.result()
        self.assertIsNone(result['motion']['qualified_median'])
        self.assertIsNone(result['current_reference_rgb_difference']['mean'])

    def test_constant_chroma_error_cannot_hide_behind_matching_luminance(self):
        color = [.5 + .1, .5 - .1 * .2126 / .7152, .5]
        self.previous['output'][:] = color; self.current['output'][:] = color
        result = self.result()
        self.assertAlmostEqual(result['current_reference_difference']['mean'], 0, places=5)
        self.assertGreater(result['current_reference_rgb_difference']['mean'], 10)


if __name__ == '__main__':
    unittest.main()
