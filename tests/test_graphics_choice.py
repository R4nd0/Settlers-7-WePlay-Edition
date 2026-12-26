import json
import os
from pathlib import Path
import subprocess
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools/installer'), str(ROOT / 'tools/lan'), str(Path(__file__).parent)]
import graphics_choice as choice
import graphics_profile as graphics
import compatibility as content
import test_graphics_profile as fixtures


class GraphicsChoiceTests(unittest.TestCase):
    def setUp(self):
        fixtures.GraphicsProfileTests.setUp(self)
        self.install()
        # No card determined: every start as before. test_strongest_card.py has the PCs with cards.
        cards = patch.object(choice.strongest_card, 'cards', return_value=[])
        self.cards = cards.start()
        self.addCleanup(cards.stop)
        enumeration = patch.object(choice.display, 'enumerate_displays', return_value=[{
            'device': r'\\.\DISPLAY1', 'adapter': 'Fixture GPU', 'primary': True,
            'x': 0, 'y': 0, 'width': 1920, 'height': 1080, 'resolutions': [[1280,720],[1920,1080]]}])
        self.displays = enumeration.start()
        self.addCleanup(enumeration.stop)
        preparation = patch.object(choice.display, 'prepare_windowed')
        self.prepare_display = preparation.start()
        self.addCleanup(preparation.stop)
        # Hosted CI runners are elevated; the product then refuses ReShade.
        # Tests run as an ordinary user unless they patch elevation themselves.
        import reshade_runtime
        integrity = patch.object(reshade_runtime, 'high_integrity', return_value=False)
        integrity.start()
        self.addCleanup(integrity.stop)
    snapshot = fixtures.GraphicsProfileTests.snapshot
    install = fixtures.GraphicsProfileTests.install
    state_dir = fixtures.GraphicsProfileTests.state_dir

    def result(self, model=None, code=0, raw=None):
        return SimpleNamespace(returncode=code, stdout=raw if raw is not None else graphics.encoded(
            {'format': choice.FORMAT, 'choice': model}), stderr=b'')

    def choose(self, result, inherited=None):
        with patch.object(subprocess, 'run', return_value=result) as runner:
            environment = choice.choose_launch_environment(self.root, inherited)
        return environment, runner

    def saved(self):
        return json.loads((self.root / choice.CHOICE_FILE).read_bytes())

    def test_dxvk_has_hidden_gpu_gui_every_start_and_clears_stale_filter(self):
        before = self.snapshot()
        inherited = {'PATH': 'fixture', 'dxvk_filter_device_name': 'old GPU'}
        environment, runner = self.choose(self.result(), inherited)
        self.assertEqual(environment['PATH'], 'fixture')
        self.assertNotIn('dxvk_filter_device_name',environment)
        self.assertEqual(inherited['dxvk_filter_device_name'], 'old GPU')
        self.assertEqual(self.snapshot(), before)
        self.assertEqual(self.saved(), {'format': choice.FORMAT, 'choice': None})
        command = runner.call_args.args[0]
        self.assertIn('-STA', command)
        self.assertIn('-NonInteractive', command)
        self.assertEqual(command[command.index('-WindowStyle') + 1], 'Hidden')
        self.assertEqual(command[-2:], ['-RendererMode', 'dxvk'])
        self.assertEqual(runner.call_args.kwargs['creationflags'], subprocess.CREATE_NO_WINDOW)
        self.assertNotIn('shell', runner.call_args.kwargs)
        self.assertEqual(json.loads(runner.call_args.kwargs['input'])['previous'], dict(self.saved(), simple_menu=True))
        _, second = self.choose(self.result(), inherited)
        second.assert_called_once()

    def test_dxvk_selection_reuses_profile_interface_and_keeps_content_id(self):
        self.install()
        before = content.verify(self.root)
        old_environment = dict(os.environ)
        with patch.object(content, 'inventory', side_effect=AssertionError('startup full inventory')):
            environment, runner = self.choose(self.result('Fixture GPU'))
        self.assertEqual(environment['DXVK_FILTER_DEVICE_NAME'], 'Fixture GPU')
        self.assertEqual(Path(environment['DXVK_CONFIG_FILE']), self.root / graphics.CONF)
        self.assertEqual(self.saved()['choice'], 'Fixture GPU')
        self.assertEqual(runner.call_args.args[0][-1], 'dxvk')
        self.assertEqual(content.verify(self.root), before)
        self.assertEqual(dict(os.environ), old_environment)
        environment, runner = self.choose(self.result())
        self.assertNotIn('DXVK_FILTER_DEVICE_NAME', environment)
        self.assertEqual(json.loads(runner.call_args.kwargs['input'])['previous']['choice'], 'Fixture GPU')

    def test_legacy_picker_restores_saved_standard_aa_after_turning_off_smaa(self):
        import quality_settings as quality
        options = self.root / 'LocalData' / 'Options.ini'
        options.write_bytes(b'[Effects]\nAntialiasing = 0\n')
        previous = {'format': choice.FORMAT, 'choice': None, 'enhanced_aa': True}
        (self.root / choice.CHOICE_FILE).write_bytes(graphics.encoded(previous))
        (self.root / quality.FILE).write_bytes(graphics.encoded(quality.DEFAULTS))
        with patch.object(choice.display, 'uses_portable_profile', return_value=True), \
                patch.object(choice.display, 'options_path', return_value=options):
            self.choose(self.result(raw=graphics.encoded({**previous, 'enhanced_aa': False})))
        self.assertIn(b'Antialiasing = 1', options.read_bytes())
        self.assertEqual(quality.load(self.root), quality.DEFAULTS)
        self.assertIs(self.saved()['enhanced_aa'], False)

    def test_legacy_picker_starts_with_game_aa_at_high_integrity(self):
        import reshade_runtime
        options = self.root / 'LocalData' / 'Options.ini'
        options.write_bytes(b'[Effects]\nAntialiasing = 0\n')
        selected = {'format': choice.FORMAT, 'choice': None, 'enhanced_aa': True}
        with patch.object(choice.display, 'uses_portable_profile', return_value=True), \
                patch.object(choice.display, 'options_path', return_value=options), \
                patch.object(reshade_runtime, 'high_integrity', return_value=True), \
                patch.object(reshade_runtime, 'prepare') as prepare:
            environment, _ = self.choose(self.result(raw=graphics.encoded(selected)))
        self.assertNotIn('VK_INSTANCE_LAYERS', environment)
        self.assertIn(b'Antialiasing = 1', options.read_bytes())
        self.assertTrue(self.saved()['enhanced_aa'])
        prepare.assert_not_called()

    def test_visual_options_are_independent_child_only_and_keep_game_content(self):
        self.install()
        before = content.verify(self.root)
        parent = {'s7_extended_detail': '1', 'S7_DETAILED_SHADOWS': '1',
                  's7_extended_shadow_range': '1', 'PATH': 'fixture'}
        with patch.object(choice, 'VISUAL_ADAPTER_SHA256', content.digest(self.root / graphics.LOADER)):
            from itertools import product
            for detail, shadows, shadow_range in product((False, True), repeat=3):
                selected = {'format': choice.FORMAT, 'choice': None,
                            'extended_detail': detail, 'detailed_shadows': shadows,
                            'extended_shadow_range': shadow_range}
                choice.save_choice(self.root, selected)
                environment = choice.saved_launch_environment(self.root, parent)
                self.assertEqual(environment.get('S7_EXTENDED_DETAIL'), '1' if detail else None)
                self.assertEqual(environment.get('S7_DETAILED_SHADOWS'), '1' if shadows else None)
                self.assertEqual(environment.get('S7_EXTENDED_SHADOW_RANGE'), '1' if shadow_range else None)
                self.assertNotIn('s7_extended_detail', environment)
                self.assertNotIn('s7_extended_shadow_range', environment)
                self.assertNotIn('samplerLodBias', environment['DXVK_CONFIG'])
                self.assertNotIn('clampNegativeLodBias', environment['DXVK_CONFIG'])
                self.assertIn(graphics.SHADER_COMPATIBILITY, environment['DXVK_CONFIG'])
                self.assertEqual(content.verify(self.root), before)
                self.assertEqual(self.saved(), selected)
        self.assertEqual(parent, {'s7_extended_detail': '1', 'S7_DETAILED_SHADOWS': '1',
                                  's7_extended_shadow_range': '1', 'PATH': 'fixture'})

    def test_legacy_visual_choices_cannot_be_enabled_by_inherited_environment(self):
        environment=choice.saved_launch_environment(self.root, {
            's7_extended_detail': '1', 's7_detailed_shadows': '1',
            's7_extended_shadow_range': '1', 'PATH': 'fixture'})
        self.assertEqual(environment['PATH'],'fixture')
        self.assertFalse(any(name.lower().startswith('s7_') for name in environment))

    def test_visual_options_need_capable_adapter_and_strict_booleans(self):
        before = self.snapshot()
        for field in ('extended_detail', 'detailed_shadows', 'extended_shadow_range', 'midsummer_tone', 'enhanced_aa', 'contact_shadows', 'ultra_shadows', 'maximum_fx'):
            record = {'format': choice.FORMAT, 'choice': None, field: True}
            with self.assertRaises(ValueError):
                choice.save_choice(self.root, record)
            self.assertFalse((self.root / choice.CHOICE_FILE).exists())
            for bad in ('true', 1, 0, None, [], {}):
                with self.subTest(field=field, value=bad), self.assertRaises(ValueError):
                    choice.validate_choice({**record, field: bad})
        self.assertEqual(self.snapshot(), before)
        with self.assertRaises(ValueError):
            graphics.launch_environment(self.root, {}, extended_detail='true')

    def test_native_recovery_state_cannot_launch_even_with_valid_visual_preferences(self):
        graphics.restore(self.root)
        with patch.object(choice, 'VISUAL_ADAPTER_SHA256', content.digest(self.root / graphics.LOADER)):
            choice.save_choice(self.root, {'format': choice.FORMAT, 'choice': None,
                                          'extended_detail': True, 'detailed_shadows': True,
                                          'extended_shadow_range': True})
            before=self.snapshot()
            with self.assertRaisesRegex(ValueError,'renderer_unsupported'):
                choice.saved_launch_environment(self.root,{})
            self.assertEqual(self.snapshot(),before)

    def test_tone_is_explicit_and_download_failure_preserves_saved_choice(self):
        import reshade_runtime
        self.install()
        original = {'format': choice.FORMAT, 'choice': None}
        choice.save_choice(self.root, original)
        selected = {**original, 'midsummer_tone': True}
        with patch.object(reshade_runtime, 'prepare', side_effect=ValueError('fixture offline')):
            with self.assertRaises(ValueError):
                choice.save_choice(self.root, selected)
        self.assertEqual(self.saved(), original)
        with patch.object(reshade_runtime, 'prepare') as prepare:
            choice.save_choice(self.root, selected)
            prepare.assert_called_once_with(self.root,options=selected)
        with patch.object(reshade_runtime, 'launch_environment', side_effect=lambda root, env, **kwargs: {**env, 'TONE': 'fixture'}):
            self.assertEqual(choice.saved_launch_environment(self.root, {})['TONE'], 'fixture')
        choice.save_choice(self.root, original)
        with patch.object(reshade_runtime, 'prepare', side_effect=AssertionError('implicit download')):
            self.assertNotIn('TONE', choice.saved_launch_environment(self.root, {}))

    def test_aa_contacts_and_ultra_are_independent_and_strip_inherited_ultra(self):
        import reshade_runtime
        self.install()
        selected={'format':choice.FORMAT,'choice':None,'enhanced_aa':True,
                  'contact_shadows':True,'ultra_shadows':True,'midsummer_tone':False}
        with patch.object(choice,'visual_supported',return_value=True), patch.object(reshade_runtime,'prepare') as prepare:
            choice.save_choice(self.root,selected)
            prepare.assert_called_once_with(self.root,options=selected)
        self.assertEqual(choice.visual_environment(selected,{'s7_ultra_shadows':'0','OTHER':'kept'}),
                         {'S7_ULTRA_SHADOWS':'1','OTHER':'kept'})
        self.assertEqual(choice.visual_environment({'format':choice.FORMAT,'choice':None},
                         {'s7_ultra_shadows':'1'}),{})
        for name in ('enhanced_aa','contact_shadows','maximum_fx'):
            with self.subTest(name=name),self.assertRaises(ValueError):
                choice.tone_environment(self.root,{'format':choice.FORMAT,'choice':None,name:True},'native',{})

    def test_saved_launch_applies_only_the_aa_available_for_the_active_renderer(self):
        import quality_settings as quality
        import reshade_runtime
        options=self.parent/'Options.ini'
        options.write_bytes(b'[Effects]\nAntialiasing = 1\n')
        (self.root/choice.CHOICE_FILE).write_bytes(graphics.encoded({
            'format':choice.FORMAT,'choice':None,'enhanced_aa':True}))
        (self.root/quality.FILE).write_bytes(graphics.encoded(quality.DEFAULTS))
        with patch.object(choice.display,'options_path',return_value=options), \
                patch.object(reshade_runtime,'launch_environment',side_effect=lambda root,env,**kw:env) as reshade:
            choice.saved_launch_environment(self.root,{})
            self.assertIn(b'Antialiasing = 0',options.read_bytes())
            choice.saved_launch_environment(self.root,{},renderer='native')
            self.assertIn(b'Antialiasing = 1',options.read_bytes())
            reshade.assert_called_once()

    def test_compatibility_uses_only_verified_smaa_and_falls_back_to_game_aa(self):
        import quality_settings as quality
        import reshade_runtime
        options=self.parent/'Options.ini'
        (self.root/choice.CHOICE_FILE).write_bytes(graphics.encoded({
            'format':choice.FORMAT,'choice':None,'enhanced_aa':True,'midsummer_tone':True}))
        (self.root/quality.FILE).write_bytes(graphics.encoded({**quality.DEFAULTS,'Antialiasing':0}))
        with patch.object(choice.display,'options_path',return_value=options), \
                patch.object(reshade_runtime,'probe_compatibility_smaa',side_effect=['Fixture GPU',None]), \
                patch.object(reshade_runtime,'launch_environment',side_effect=lambda root,env,**kwargs:env) as layer:
            environment=choice.saved_launch_environment(self.root,{},renderer='gplasync',renderer_package=self.parent)
            self.assertEqual(environment['DXVK_FILTER_DEVICE_NAME'],'Fixture GPU')
            self.assertEqual(layer.call_args.kwargs['options'],{'enhanced_aa':True})
            self.assertIn(b'Antialiasing = 0',options.read_bytes())
            environment=choice.saved_launch_environment(self.root,{},renderer='async',renderer_package=self.parent)
            self.assertNotIn('DXVK_FILTER_DEVICE_NAME',environment)
            self.assertIn(b'Antialiasing = 1',options.read_bytes())
            layer.assert_called_once()
            self.assertEqual(quality.load(self.root)['Antialiasing'],0)

    def test_linked_shadow_range_uses_the_model_step_and_legacy_is_unchanged(self):
        base={'format':choice.FORMAT,'choice':None,'extended_detail':True,'extended_shadow_range':True}
        self.assertEqual(choice.visual_environment(base,{}),
            {'S7_EXTENDED_DETAIL':'1','S7_EXTENDED_SHADOW_RANGE':'1'})
        for step in range(6):
            linked={**base,'detail_level':step,'link_shadow_range':True}
            self.assertEqual(choice.visual_environment(linked,{}),
                {'S7_EXTENDED_DETAIL':str(step),'S7_EXTENDED_SHADOW_RANGE':str(step)} if step else {})
        independent={**base,'detail_level':5,'link_shadow_range':False}
        self.assertEqual(choice.visual_environment(independent,{}),
            {'S7_EXTENDED_DETAIL':'5','S7_EXTENDED_SHADOW_RANGE':'1'})
        for invalid in (True,-1,6,'4'):
            with self.subTest(invalid=invalid),self.assertRaises(ValueError):
                choice.validate_choice({**base,'detail_level':invalid})
        with patch.object(choice,'visual_supported',return_value=True),patch.object(choice,'lod_maximum',return_value=4):
            with self.assertRaisesRegex(ValueError,'update_required'):
                choice._require_visual_support(self.root,independent)

    def test_filtering_opt_in_is_fixed_child_only_reversible_and_keeps_identity(self):
        self.install()
        before = content.verify(self.root)
        parent = {'dxvk_config': 'd3d9.maxFrameRate = -1', 'PATH': 'fixture'}
        for enabled in (True, False):
            raw = graphics.encoded({'format': choice.FORMAT, 'choice': 'Fixture GPU',
                                    'anisotropic_filtering': enabled})
            environment, _ = self.choose(self.result(raw=raw), parent)
            expected = graphics.SHADER_COMPATIBILITY + ('; d3d9.samplerAnisotropy = 16' if enabled else '')
            self.assertEqual(environment['DXVK_CONFIG'], expected)
            self.assertEqual(environment['DXVK_FILTER_DEVICE_NAME'], 'Fixture GPU')
            self.assertNotIn('dxvk_config', environment)
            self.assertEqual(choice.saved_launch_environment(self.root, parent)['DXVK_CONFIG'], expected)
            self.assertEqual(content.verify(self.root), before)
        self.assertEqual(parent['dxvk_config'], 'd3d9.maxFrameRate = -1')
        record = (self.root / choice.CHOICE_FILE).read_bytes()
        self.choose(self.result(code=choice.CANCELLED))
        self.assertEqual((self.root / choice.CHOICE_FILE).read_bytes(), record)
        raw = graphics.encoded({'format': choice.FORMAT, 'choice': None, 'anisotropic_filtering': True})
        graphics.restore(self.root)
        with self.assertRaisesRegex(ValueError,'renderer_unsupported'):
            self.choose(self.result(raw=raw), {})
        with self.assertRaisesRegex(ValueError,'renderer_unsupported'):
            choice.saved_launch_environment(self.root, {})

    def test_filtering_rejects_coercion_and_arbitrary_config(self):
        for value in (None, 0, 1, '16', 'true', [], {}, '16; d3d9.maxFrameRate = -1'):
            with self.subTest(value=value), self.assertRaises(ValueError):
                choice.validate_choice({'format': choice.FORMAT, 'choice': None, 'anisotropic_filtering': value})
            with self.assertRaises(ValueError):
                graphics.launch_environment(self.root, {}, anisotropic_filtering=value)

    def test_cancellation_writes_nothing_and_returns_no_launch_environment(self):
        before = self.snapshot()
        environment, _ = self.choose(self.result(code=choice.CANCELLED, raw=b'ignored'))
        self.assertIsNone(environment)
        self.assertEqual(self.snapshot(), before)
        self.assertFalse((self.root / choice.CHOICE_FILE).exists())
        self.install()
        self.choose(self.result('Fixture GPU'))
        record = (self.root / choice.CHOICE_FILE).read_bytes()
        environment, _ = self.choose(self.result(code=choice.CANCELLED))
        self.assertIsNone(environment)
        self.assertEqual((self.root / choice.CHOICE_FILE).read_bytes(), record)

    def test_native_renderer_rejects_launch_before_child(self):
        graphics.restore(self.root)
        with patch.object(subprocess,'run') as runner:
            with self.assertRaisesRegex(ValueError,'renderer_unsupported'):
                choice.choose_launch_environment(self.root,{})
        runner.assert_not_called()
        self.assertFalse((self.root / choice.CHOICE_FILE).exists())

    def test_previous_model_passed_privately_and_stale_auto_saved(self):
        self.install()
        self.choose(self.result('Old graphics model'))
        environment, runner = self.choose(self.result())
        self.assertNotIn('DXVK_FILTER_DEVICE_NAME', environment)
        self.assertIsNone(self.saved()['choice'])
        self.assertEqual(json.loads(runner.call_args.kwargs['input'])['previous']['choice'], 'Old graphics model')
        self.assertFalse(any('Old graphics model' in argument for argument in runner.call_args.args[0]))

    def test_record_schema_strings_and_unicode_bounds(self):
        for name in (None, 'Intel Fixture', 'AMD Fixture', 'NVIDIA Fixture', 'Other Vendor', 'GPU é'):
            self.assertEqual(choice.validate_choice({'format': choice.FORMAT, 'choice': name})['choice'], name)
        invalid = [True, 7, [], {}, '', '  ', ' GPU ', 'bad\0', 'bad\n', '\u200fGPU',
                   '\ud800', 'a' * 257, 'é' * 129]
        for name in invalid:
            with self.subTest(value=repr(name)):
                with self.assertRaises(ValueError): choice.validate_choice({'format': choice.FORMAT, 'choice': name})
        for value in ({}, {'format': choice.FORMAT, 'choice': None, 'device_id': 'forbidden'},
                      {'format': 'other', 'choice': None}, []):
            with self.assertRaises(ValueError): choice.validate_choice(value)

    def test_malformed_failed_or_excessive_child_output_is_not_persisted(self):
        bad = [b'not json', b'\xff', b'{}', b'[]', b'x' * 4097,
               b'{"format":"s7-graphics-choice-v1","choice":null,"choice":"GPU"}',
               graphics.encoded({'format': choice.FORMAT, 'choice': None, 'serial': 'forbidden'})]
        for raw in bad:
            with self.assertRaises(ValueError): self.choose(self.result(raw=raw))
            self.assertFalse((self.root / choice.CHOICE_FILE).exists())
        with self.assertRaises(ValueError): self.choose(self.result(code=2))

    def test_damaged_preference_is_preserved_and_no_dialog_started(self):
        path = self.root / choice.CHOICE_FILE
        path.parent.mkdir(exist_ok=True)
        path.write_bytes(b'foreign file')
        with patch.object(subprocess, 'run') as runner:
            with self.assertRaises(ValueError): choice.choose_launch_environment(self.root, {})
        runner.assert_not_called()
        self.assertEqual(path.read_bytes(), b'foreign file')

    def test_unknown_renderer_never_runs_selection(self):
        (self.root / graphics.DLL).write_bytes(b'foreign d3d9')
        with patch.object(subprocess, 'run') as runner:
            with self.assertRaises(ValueError): choice.choose_launch_environment(self.root, {})
        runner.assert_not_called()

    def test_inactive_owned_profile_cannot_fall_back_to_native(self):
        graphics.restore(self.root)
        with self.assertRaisesRegex(ValueError,'renderer_unsupported'):
            self.choose(self.result(), {})

    def test_pending_profile_journal_rejects_dialog(self):
        self.install()
        (self.state_dir() / 'transaction.json').write_bytes(graphics.encoded(
            {'format': graphics.PROFILE, 'from': False, 'to': True}))
        with patch.object(subprocess, 'run') as runner:
            with self.assertRaises(ValueError): choice.choose_launch_environment(self.root, {})
        runner.assert_not_called()

    def test_choice_file_changed_while_dialog_open_is_preserved(self):
        self.choose(self.result())
        altered = graphics.encoded({'format': choice.FORMAT, 'choice': 'New external choice'})
        def dialog(*args, **kwargs):
            (self.root / choice.CHOICE_FILE).write_bytes(altered)
            return self.result()
        with patch.object(subprocess, 'run', side_effect=dialog):
            with self.assertRaises(ValueError): choice.choose_launch_environment(self.root, {})
        self.assertEqual((self.root / choice.CHOICE_FILE).read_bytes(), altered)

    def test_renderer_changed_during_dialog_aborts_without_saving(self):
        def dialog(*args, **kwargs):
            (self.root / graphics.DLL).write_bytes(b'unexpected renderer')
            return self.result()
        with patch.object(subprocess, 'run', side_effect=dialog):
            with self.assertRaises(ValueError): choice.choose_launch_environment(self.root, {})
        self.assertFalse((self.root / choice.CHOICE_FILE).exists())
        self.assertEqual((self.root / graphics.DLL).read_bytes(), b'unexpected renderer')

    def test_existing_session_lock_can_be_owned_by_caller(self):
        with graphics.session_lock(self.root):
            environment, _ = self.choose(self.result(), {})
        self.assertIn('DXVK_CONFIG_FILE',environment)

    def test_atomic_save_failure_preserves_previous_choice(self):
        self.install()
        self.choose(self.result('Old model'))
        before = (self.root / choice.CHOICE_FILE).read_bytes()
        with patch.object(graphics, 'atomic_write', side_effect=OSError('fixture disk failure')):
            with self.assertRaises(OSError): self.choose(self.result('New model'))
        self.assertEqual((self.root / choice.CHOICE_FILE).read_bytes(), before)

    def test_actual_linked_preferences_are_rejected(self):
        outside = self.parent / 'external.json'
        outside.write_bytes(graphics.encoded({'format': choice.FORMAT, 'choice': None}))
        path = self.root / choice.CHOICE_FILE
        path.parent.mkdir(exist_ok=True)
        try:
            path.symlink_to(outside)
        except OSError as exc:
            self.skipTest('Host disallows fixture symlink: ' + str(exc.winerror))
        with patch.object(subprocess, 'run') as runner:
            with self.assertRaises(ValueError): choice.choose_launch_environment(self.root, {})
        runner.assert_not_called()
        self.assertEqual(json.loads(outside.read_bytes())['choice'], None)
        path.unlink()

    def test_simple_menu_defaults_legacy_toggle_and_fixed_arguments(self):
        # Simple main menu is the default when nothing or no field is saved; explicit False stays False.
        simple = ('-vSynch', '-noMapInMainMenu')
        self.assertEqual(choice.game_arguments(self.root), simple)
        self.assertFalse((self.root / choice.CHOICE_FILE).exists())
        self.choose(self.result())  # Legacy v1 record, no new field.
        self.assertEqual(choice.game_arguments(self.root), simple)
        before = content.verify(self.root)
        for enabled, expected in [(True, ('-vSynch', '-noMapInMainMenu')), (False, ())]:
            raw = graphics.encoded({'format': choice.FORMAT, 'choice': None, 'simple_menu': enabled})
            self.choose(self.result(raw=raw))
            self.assertEqual(choice.game_arguments(self.root), expected)
            self.assertIs(self.saved()['simple_menu'], enabled)
            self.assertEqual(content.verify(self.root), before)

    def test_simple_menu_rejects_coerced_bools_and_extra_argv(self):
        for value in (None, 0, 1, 'true', 'false', [], {}, '-developerMode'):
            with self.subTest(value=value):
                raw = graphics.encoded({'format': choice.FORMAT, 'choice': None, 'simple_menu': value})
                with self.assertRaises(ValueError): self.choose(self.result(raw=raw))
                self.assertFalse((self.root / choice.CHOICE_FILE).exists())
        with self.assertRaises(ValueError):
            choice.validate_choice({'format': choice.FORMAT, 'choice': None,
                                    'simple_menu': True, 'arguments': ['-developerMode']})

    def test_saved_bad_menu_bool_is_not_ignored_and_environment_cannot_enable_it(self):
        with patch.dict(os.environ, {'S7_SIMPLE_MENU': 'true', 'S7_GAME_ARGS': '-noMapInMainMenu'}):
            self.assertEqual(choice.game_arguments(self.root), ('-vSynch', '-noMapInMainMenu'))
        path = self.root / choice.CHOICE_FILE; path.parent.mkdir(exist_ok=True)
        raw = graphics.encoded({'format': choice.FORMAT, 'choice': None, 'simple_menu': 1})
        path.write_bytes(raw)
        with patch.object(subprocess, 'run') as runner:
            with self.assertRaises(ValueError): choice.choose_launch_environment(self.root, {})
            with self.assertRaises(ValueError): choice.game_arguments(self.root)
        runner.assert_not_called()
        self.assertEqual(path.read_bytes(), raw)

    def test_cancel_preserves_previously_selected_simple_menu(self):
        raw = graphics.encoded({'format': choice.FORMAT, 'choice': None, 'simple_menu': True})
        self.choose(self.result(raw=raw))
        previous = (self.root / choice.CHOICE_FILE).read_bytes()
        environment, _ = self.choose(self.result(code=choice.CANCELLED))
        self.assertIsNone(environment)
        self.assertEqual((self.root / choice.CHOICE_FILE).read_bytes(), previous)

    def display_record(self, **changes):
        value = {'device': r'\\.\DISPLAY1', 'width': 1280, 'height': 720, 'mode': 'windowed'}
        return {'format': choice.FORMAT, 'choice': None, 'simple_menu': True,
                'display': dict(value, **changes)}

    def test_display_choice_persists_and_builds_only_fixed_game_arguments(self):
        before = content.verify(self.root)
        record = self.display_record()
        self.choose(self.result(raw=graphics.encoded(record)))
        self.assertEqual(self.saved(), record)
        self.assertEqual(choice.game_arguments(self.root), ('-vSynch','-noMapInMainMenu',
            '-width','1280','-height','720','-screenNumber','0','-x','320','-y','180'))
        self.prepare_display.assert_called_once()
        self.assertEqual(content.verify(self.root), before)

    def test_unavailable_display_resolution_or_gpu_is_never_saved(self):
        for changes in ({'device':r'\\.\DISPLAY2'}, {'width':1600,'height':900}):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                self.choose(self.result(raw=graphics.encoded(self.display_record(**changes))))
            self.assertFalse((self.root / choice.CHOICE_FILE).exists())
        self.install()
        record = self.display_record(); record['choice'] = 'Other GPU'
        with self.assertRaises(ValueError): self.choose(self.result(raw=graphics.encoded(record)))
        self.assertFalse((self.root / choice.CHOICE_FILE).exists())

    def test_display_hotplug_before_game_arguments_aborts_and_preserves_preferences(self):
        record = self.display_record()
        self.choose(self.result(raw=graphics.encoded(record)))
        self.displays.return_value = []
        with self.assertRaises(ValueError): choice.game_arguments(self.root)
        self.assertEqual(self.saved(), record)

    def test_display_removed_while_dialog_open_does_not_overwrite_previous_choice(self):
        self.choose(self.result())
        before = (self.root / choice.CHOICE_FILE).read_bytes()
        screens = self.displays.return_value
        self.displays.side_effect = [screens, []]
        with self.assertRaises(ValueError):
            self.choose(self.result(raw=graphics.encoded(self.display_record())))
        self.assertEqual((self.root / choice.CHOICE_FILE).read_bytes(), before)

    def test_legacy_arguments_never_query_displays(self):
        self.choose(self.result(raw=graphics.encoded({'format':choice.FORMAT,'choice':None,'simple_menu':True})))
        self.displays.reset_mock()
        self.assertEqual(choice.game_arguments(self.root), ('-vSynch','-noMapInMainMenu'))
        self.displays.assert_not_called()
        self.prepare_display.assert_not_called()

    def test_borderless_uses_desktop_resolution_and_clears_saved_fullscreen(self):
        self.choose(self.result(raw=graphics.encoded(self.display_record(mode='borderless',width=1920,height=1080))))
        arguments = choice.game_arguments(self.root)
        self.assertEqual(arguments, ('-vSynch','-noMapInMainMenu','-width','1920','-height','1080',
            '-screenNumber','0','-x','0','-y','0'))
        self.prepare_display.assert_called_once()

    def test_legacy_and_windowed_never_start_window_controller(self):
        import window_mode
        with patch.object(window_mode,'start') as start:
            self.assertIsNone(choice.start_window_mode(self.root, object()))
            self.choose(self.result(raw=graphics.encoded(self.display_record())))
            self.displays.reset_mock()
            self.assertIsNone(choice.start_window_mode(self.root, object()))
            self.displays.assert_not_called()
            start.assert_not_called()

    def test_explicit_display_rejects_an_existing_game_before_options_preparation(self):
        self.choose(self.result(raw=graphics.encoded(self.display_record())))
        with patch.object(graphics,'ensure_closed',side_effect=ValueError('existing game')):
            with self.assertRaises(ValueError): choice.game_arguments(self.root)
        self.prepare_display.assert_not_called()

    def test_display_enumeration_failure_and_cancel_leave_legacy_usable(self):
        self.displays.side_effect = RuntimeError('fixture enumeration unavailable')
        environment, runner = self.choose(self.result(), {})
        self.assertIn('DXVK_CONFIG_FILE',environment)
        self.assertEqual(json.loads(runner.call_args.kwargs['input'])['displays'], [])
        before = (self.root / choice.CHOICE_FILE).read_bytes()
        self.choose(self.result(code=choice.CANCELLED))
        self.assertEqual((self.root / choice.CHOICE_FILE).read_bytes(), before)

    def test_display_record_rejects_injection_and_coerced_numbers(self):
        for changes in ({'width':True}, {'height':'720'}, {'mode':'windowed -developerMode'},
                        {'device':'-developerMode'}, {'mode':None}, {'width':7680,'height':4320}):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                choice.validate_choice(self.display_record(**changes))


class PowerShellChoiceFixtureTests(unittest.TestCase):
    @unittest.skipUnless(sys.platform == 'win32', 'Windows graphics dialog')
    def test_legacy_picker_accepts_the_current_highest_saved_lod(self):
        # Exercise the actual request validation before display/WMI or GUI work.
        script = ROOT / 'tools/installer/Choose-Graphics.ps1'
        command = r'''
$source = Get-Content -Raw -LiteralPath $args[0]
$beforeUi = $source.IndexOf('    $enumerationFailed = $false')
if ($beforeUi -lt 0) { throw 'Graphics request validation boundary missing.' }
$validated = $source.Substring(0, $beforeUi) + @'
[Console]::Out.WriteLine($previous.detail_level)
} catch {
    [Console]::Error.WriteLine($_.Exception.Message)
    exit 2
}
'@
& ([scriptblock]::Create($validated)) -RendererMode dxvk
'''
        invocation = '& { ' + command + ' } ' + "'" + str(script).replace("'", "''") + "'"
        request = {'previous': {'format': choice.FORMAT, 'choice': None,
                                'detail_level': 5}, 'displays': []}
        result = subprocess.run(['powershell.exe', '-NoLogo', '-NoProfile', '-NonInteractive',
                                 '-WindowStyle', 'Hidden', '-Command', invocation],
                                input=graphics.encoded(request), capture_output=True,
                                timeout=30, creationflags=subprocess.CREATE_NO_WINDOW)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))
        self.assertEqual(result.stdout.strip(), b'5')

    def test_actual_pure_functions_without_ui_or_cim(self):
        # Parse the production script, load ONLY its pure function definitions,
        # and invoke them with literal fixtures. No top-level code, GUI or CIM.
        script = ROOT / 'tools/installer/Choose-Graphics.ps1'
        command = r'''
$ErrorActionPreference = 'Stop'
$tokens = $null; $parseErrors = $null
$ast = [Management.Automation.Language.Parser]::ParseFile($args[0], [ref]$tokens, [ref]$parseErrors)
if ($parseErrors.Count) { throw 'PowerShell syntax failure.' }
$functions = $ast.FindAll({param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst]}, $true)
foreach ($function in $functions) { . ([scriptblock]::Create($function.Extent.Text)) }
$models = @(Normalize-ModelNames @(' NVIDIA Fixture ', 'Intel Fixture', 'AMD Fixture', 'nvidia fixture', 'Other Vendor', "bad`nname", 13, '', ('x' * 257)))
$invalidMenuRejected = $false
try { [void](ConvertTo-ChoiceJson $null 'false') } catch { $invalidMenuRejected = $true }
$invalidFilteringRejected = $false
try { [void](ConvertTo-ChoiceJson $null $false $null 'true') } catch { $invalidFilteringRejected = $true }
$output = @{
    models = $models
    selected = Resolve-PreferredChoice 'nvidia fixture' $models $true
    stale = Resolve-PreferredChoice 'Removed GPU' $models $true
    native = Resolve-PreferredChoice 'AMD Fixture' $models $false
    automatic = ConvertTo-ChoiceJson $null
    record = ConvertTo-ChoiceJson 'Other Vendor'
    simpleMenu = ConvertTo-ChoiceJson $null $true
    filtering = ConvertTo-ChoiceJson $null $false $null $true
    visual = ConvertTo-ChoiceJson $null $false $null $false $true $true $true $true $true $true $true
    invalidFilteringRejected = $invalidFilteringRejected
    displayRecord = ConvertTo-ChoiceJson $null $true @{device='\\.\DISPLAY1';width=1280;height=720;mode='windowed'}
    badDisplayBoolean = Test-DisplayChoice @{device='\\.\DISPLAY1';width=$true;height=720;mode='windowed'}
    badDisplayMode = Test-DisplayChoice @{device='\\.\DISPLAY1';width=1280;height=720;mode=@('windowed')}
    invalidMenuRejected = $invalidMenuRejected
    invalidControl = Test-ModelName "bad`tname"
    tooManyBytes = Test-ModelName (([char]0x00e9).ToString() * 129)
}
$output | ConvertTo-Json -Compress
'''
        # Use a literal path as an argument, not interpolated executable code.
        invocation = '& { ' + command + ' } ' + "'" + str(script).replace("'", "''") + "'"
        result = subprocess.run(['powershell.exe', '-NoLogo', '-NoProfile', '-NonInteractive',
                                 '-WindowStyle', 'Hidden', '-Command', invocation],
                                capture_output=True, timeout=30, creationflags=subprocess.CREATE_NO_WINDOW)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))
        value = json.loads(result.stdout.decode('utf-8-sig'))
        self.assertEqual(value['models'], ['AMD Fixture', 'Intel Fixture', 'NVIDIA Fixture', 'Other Vendor'])
        self.assertEqual(value['selected'], 'NVIDIA Fixture')
        self.assertIsNone(value['stale'])
        self.assertIsNone(value['native'])
        self.assertEqual(json.loads(value['automatic']), {'format': choice.FORMAT, 'choice': None, 'simple_menu': True})
        self.assertEqual(json.loads(value['record'])['choice'], 'Other Vendor')
        self.assertIs(json.loads(value['simpleMenu'])['simple_menu'], True)
        self.assertIs(json.loads(value['filtering'])['anisotropic_filtering'], True)
        self.assertIs(json.loads(value['visual'])['extended_detail'], True)
        self.assertIs(json.loads(value['visual'])['detailed_shadows'], True)
        self.assertIs(json.loads(value['visual'])['extended_shadow_range'], True)
        self.assertIs(json.loads(value['visual'])['midsummer_tone'], True)
        self.assertIs(json.loads(value['visual'])['enhanced_aa'], True)
        self.assertIs(json.loads(value['visual'])['contact_shadows'], True)
        self.assertIs(json.loads(value['visual'])['ultra_shadows'], True)
        self.assertTrue(value['invalidFilteringRejected'])
        self.assertEqual(json.loads(value['displayRecord'])['display'],
                         {'device':r'\\.\DISPLAY1','width':1280,'height':720,'mode':'windowed'})
        self.assertFalse(value['badDisplayBoolean'])
        self.assertFalse(value['badDisplayMode'])
        self.assertTrue(value['invalidMenuRejected'])
        self.assertFalse(value['invalidControl'])
        self.assertFalse(value['tooManyBytes'])


if __name__ == '__main__':
    unittest.main()
