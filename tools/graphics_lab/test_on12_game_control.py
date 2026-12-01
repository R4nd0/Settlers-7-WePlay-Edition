"""Actual scene commands, input leases and public launch admission, without a GPU."""
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from . import game, on12_game, on12_game_control as control, on12_motion, on12_reactive_sources


class ControllerTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=control.recover.ROOT / 'work')
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.case = self.root / 'case'
        self.case.mkdir()
        self.assets = self.root / 'motion.bin'
        self.assets.write_bytes(on12_motion.authored_programs()['motion-native-assets.bin'])
        self.roles = self.root / 'roles.bin'
        self.roles.write_bytes(on12_reactive_sources.assemble([
            (b'w' * 32, b'p' * 32, 1), (b'a' * 32, b'p' * 32, 2)]))
        self.state = dict(format='s7-on12-spatial-live-v1', initialized=True,
            stopped=False, scene_only=True, failure=0, scene_extent_ready=True,
            pacing_camera_valid=False, composite_draw_calls=1,
            automatic_supported=True, reactive_supported=True,
            taa_supported=True, continuous_taa_supported=True, projection_jitter_hr=0,
            automatic_sequence=0, motion_pose_sequence=0, native_aa_observed_draws=0,
            reconstruction_ready=True, presents=120)
        self.save()

    def save(self):
        (self.case / 'on12-spatial-live.private.json').write_text(json.dumps(self.state))

    def controller(self, mode='taa'):
        result = control.Controller(self.case, self.assets, self.roles, mode=mode)
        self.addCleanup(result.close)
        result.prepare()
        return result

    def test_waits_for_scene_then_arms_with_original_aa_disabled(self):
        controller = self.controller()
        self.state['composite_draw_calls'] = 0
        self.save(); controller.observe()
        self.assertFalse(controller.armed)
        self.state['composite_draw_calls'] = 1
        self.save(); controller.observe()
        self.assertTrue(controller.armed)
        raw = (self.case / 'on12-auto-motion.private.command').read_bytes()
        self.assertEqual(struct.unpack_from('<4I', raw), (88, 5, 1, 0))
        self.assertEqual(struct.unpack_from('<2I', raw, 80), (7, 0))
        self.assertEqual(raw[16:48].hex(), controller.pins['motion'])
        self.assertEqual(raw[48:80].hex(), controller.pins['reactive'])

    def test_sdk_waits_for_attachment_and_never_rearms_over_later_stop(self):
        controller = self.controller('fsr31')
        self.state['reconstruction_ready'] = False
        self.save(); controller.observe()
        self.assertFalse(controller.armed)
        self.state['reconstruction_ready'] = True
        self.save(); controller.observe()
        command = self.case / 'on12-auto-motion.private.command'
        command.write_bytes(b'later explicit stop')
        self.state.update(automatic_sequence=2, reconstruction_ready=False)
        self.save(); controller.observe()
        self.state['reconstruction_ready'] = True
        self.save(); controller.observe()
        self.assertEqual(command.read_bytes(), b'later explicit stop')

    def test_pending_manual_stop_is_preserved_and_reported_without_game_action(self):
        controller = self.controller()
        command = self.case / 'on12-auto-motion.private.command'
        command.write_bytes(b'pending stop')
        controller.observe()
        self.assertTrue(controller.failed)
        self.assertFalse(controller.armed)
        self.assertEqual(command.read_bytes(), b'pending stop')
        report = json.loads((self.case / 'on12-game-control.private.json').read_text())
        self.assertIn('already owns', report['errors'][0]['message'])

    def test_changed_or_incomplete_inputs_fail_before_preparation(self):
        controller = control.Controller(self.case, self.assets, self.roles, mode='taa')
        self.addCleanup(controller.close)
        self.roles.write_bytes(on12_reactive_sources.assemble([(b'w' * 32, b'p' * 32, 1)]))
        with self.assertRaises(ValueError): controller.prepare()
        self.assertFalse(controller.prepared)
        # Failed preparation must release its lease.
        self.roles.write_bytes(b'released')
        with self.assertRaises(ValueError):
            control.Controller(self.case, self.assets, self.roles, mode='taa')

    def test_prepared_inputs_are_locked_until_regular_cleanup(self):
        controller = self.controller()
        with self.assertRaises(PermissionError): self.assets.write_bytes(b'changed')
        controller.close()
        self.assets.write_bytes(b'released')

    def test_colour_role_cannot_select_an_unprepared_shader_pair(self):
        self.roles.write_bytes(on12_reactive_sources.assemble([
            (b'w'*32,b'p'*32,on12_reactive_sources.WATER),
            (b'a'*32,b'p'*32,on12_reactive_sources.ANCHOR),
            (b'c'*32,b'p'*32,on12_reactive_sources.COLOUR_MOTION)]))
        with self.assertRaisesRegex(ValueError,'must agree'):
            control.Controller(self.case,self.assets,self.roles,mode='fsr41')

    def test_malformed_or_unready_reports_cannot_publish_a_command(self):
        for index, changed in enumerate((dict(scene_only=False), dict(failure=1),
                dict(reactive_supported=False), dict(native_jitter_remaining=2))):
            controller = self.controller()
            with self.subTest(changed=changed):
                original = dict(self.state)
                self.state.update(changed); self.save(); controller.observe()
                self.assertFalse(controller.armed)
                self.assertFalse((self.case / 'on12-auto-motion.private.command').exists())
                self.state = original
            controller.close()
        controller = self.controller()
        (self.case / 'on12-spatial-live.private.json').write_text('[]')
        controller.observe()
        self.assertTrue(controller.failed)
        self.assertFalse((self.case / 'on12-auto-motion.private.command').exists())

    def arguments(self, **changes):
        values = dict(bundle=self.root / 'bundle', output=self.root / 'fresh',
            dxwrapper_package=self.root / 'wrapper', runtime_build=self.root / 'runtime',
            probe_build=self.root / 'probe', host_build=self.root / 'host',
            assets=self.assets, reactive_sources=self.roles, mode='taa')
        values.update(changes)
        return [part for key, value in values.items() for part in ('--' + key.replace('_', '-'), str(value))]

    def test_public_entry_rejects_incompatible_worker_extent_or_existing_output_before_launch(self):
        for changed in (dict(mode='auto'), dict(worker_build=self.root / 'worker'),
                        dict(render_width=1280), dict(render_width=1280, render_height=800),
                        dict(output=self.case)):
            with self.subTest(changed=changed), patch.object(on12_game.game, 'run') as start:
                with self.assertRaises((SystemExit, ValueError)): on12_game.main(self.arguments(**changed))
                start.assert_not_called()

    def test_public_entry_keeps_scene_and_ui_extents_and_matching_explicit_sdk_mode(self):
        for mode in ('taa', *on12_game.on12_reconstruction.MODES):
            changed = dict(mode=mode, render_width=1280, render_height=720)
            if mode != 'taa': changed['worker_build'] = self.root / 'worker'
            with self.subTest(mode=mode), patch.object(on12_game.game, 'run', return_value={'exit_code': 0}) as start, \
                    patch.object(on12_game.on12_reconstruction, 'Session') as session:
                session.return_value.failed = False
                self.assertEqual(on12_game.main(self.arguments(**changed)), {'exit_code': 0})
                options = start.call_args.kwargs
                self.assertEqual(options['on12_scene_size'], (1280, 720))
                self.assertEqual((options['width'], options['height']), (1920, 1080))
                self.assertEqual(options['on12_temporal_control'].mode, mode)
                self.assertTrue(options['water_backend'])
                if mode == 'taa':
                    session.assert_not_called()
                    self.assertIsNone(options['on12_reconstruction'])
                else:
                    self.assertEqual(session.call_args.kwargs['mode'], mode)

    def test_game_owner_refuses_foreign_case_or_sdk_control_before_loading(self):
        controller = control.Controller(self.case, self.assets, self.roles, mode='auto')
        with patch.object(game.platform, 'load') as load:
            with self.assertRaisesRegex(ValueError, 'matching owned scene'):
                game.run(self.root / 'bundle', self.case, water_backend=True,
                    water_probe=self.root / 'probe', on12_runtime_build=self.root / 'runtime',
                    on12_spatial_build=self.root / 'host', on12_scene_size=(1920,1080),
                    on12_temporal_control=controller)
            load.assert_not_called()

    def test_original_aa_override_is_explicit_and_stays_on_the_sdk_scene(self):
        for value, expected in (('preserve',None),('on',True),('off',False)):
            with self.subTest(value=value),patch.object(on12_game.game,'run',return_value={'exit_code':0}) as start, \
                    patch.object(on12_game.on12_reconstruction,'Session') as session:
                session.return_value.failed=False
                on12_game.main(self.arguments(mode='fsr41',worker_build=self.root/'worker',original_aa=value))
                self.assertIs(start.call_args.kwargs['on12_original_aa'],expected)
        with patch.object(on12_game.game,'run',return_value={'exit_code':0}) as start:
            on12_game.main(self.arguments(original_aa='off'))
            self.assertIs(start.call_args.kwargs['on12_original_aa'],False)
            self.assertIsNone(start.call_args.kwargs['on12_reconstruction'])

    def test_original_aa_override_rejects_unmatched_modes_before_loading(self):
        for changed in (dict(on12_original_aa=0),dict(on12_original_aa=False),
                        dict(on12_original_aa=False,high_quality=True,on12_scene_size=(1920,1080))):
            with self.subTest(changed=changed),patch.object(game.platform,'load') as load:
                with self.assertRaisesRegex(ValueError,'Original scene AA override'):
                    game.run(self.root/'bundle',self.root/'unused',**changed)
                load.assert_not_called()


if __name__ == '__main__':
    unittest.main()
