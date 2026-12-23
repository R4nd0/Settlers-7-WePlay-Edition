"""The launcher backend stays usable after a damaged renderer file, a bad record, a full drive or a failed query."""
import errno
import json
import shutil
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

import test_desktop_backend as fixtures

backend = fixtures.backend
choice = backend.choice
graphics = backend.graphics
display = backend.display


class RecoveryTests(unittest.TestCase):
    def setUp(self):
        self.case = fixtures.DesktopTests()
        self.case.setUp()
        self.addCleanup(self.case.doCleanups)
        self.d = self.case.desktop

    def request(self, action, data=None):
        return backend.dispatch(self.d, {'format': backend.REQUEST, 'action': action, 'data': data or {}})

    def warnings(self):
        return [fields.get('code') for kind, fields in self.case.events if kind == 'warning']

    def test_a_copy_that_cannot_be_put_in_order_can_still_be_opened_and_reset(self):
        self.case.prepare()
        journal = self.d.game() / 'LocalData/on12-renderer.json'
        journal.parent.mkdir(exist_ok=True)
        journal.write_text('{}')
        with patch.object(self.d, 'recover_launch_renderer', side_effect=ValueError('renderer_payload_invalid')), \
                patch.object(self.d, 'reset_installation', return_value={'reset': True}):
            self.assertTrue(self.request('snapshot')['needs_repair'])
            self.assertEqual(self.request('reset-installation'), {'reset': True})
            with self.assertRaisesRegex(ValueError, 'renderer_payload_invalid'):
                self.request('play')
        self.assertIn('renderer_recovery_failed', self.warnings())

    def test_a_faulty_version_can_be_replaced_even_when_its_own_recovery_fails(self):
        self.case.prepare()
        for name in ('installation-transaction.json', backend.desktop_settings.NAME):
            (self.d.state / name).write_text('{}')
        with patch.object(self.d, 'recover_publication', side_effect=ValueError('recovery_unresolved')), \
                patch.object(self.d, 'recover_settings', side_effect=OSError('locked')), \
                patch.object(self.d, 'recover_launch_renderer', side_effect=ValueError('renderer_payload_invalid')), \
                patch.object(self.d, 'install_update', return_value={'started': True}) as update:
            self.assertEqual(self.request('update-install', {'x': 1}), {'started': True})
        update.assert_called_once_with({'x': 1})
        with patch.object(self.d, 'recover_publication', side_effect=backend.GameRunningError('running')), \
                patch.object(self.d, 'install_update') as update:
            with self.assertRaises(backend.GameRunningError):
                self.request('update-install')
        update.assert_not_called()

    def test_a_running_game_still_stops_a_repair(self):
        self.case.prepare()
        with patch.object(self.d, 'recover_launch_renderer', side_effect=backend.GameRunningError('running')), \
                patch.object(self.d, 'install_game') as install:
            with self.assertRaises(backend.GameRunningError):
                self.request('repair')
        install.assert_not_called()

    def test_an_unreadable_preparation_record_is_set_aside(self):
        self.case.prepare()
        folder = self.d.state / 'Preparations'
        folder.mkdir(exist_ok=True)
        for name, raw in (('a' * 32, b'{broken'), ('b' * 32, b'{"format":"other"}')):
            (folder / (name + '.json')).write_bytes(raw)
        self.d.cleanup_preparations()
        self.assertEqual(list(folder.glob('*.json')), [])
        self.assertEqual(len(list((folder / 'Retained').glob('*-unreadable.json'))), 2)

    def copy(self, names, error):
        self.case.prepare()
        old, new = self.d.game(), self.case.fixture.root / 'fresh'
        new.mkdir()
        saves = old / 'LocalData/saves'
        saves.mkdir(exist_ok=True)
        for name in names:
            (saves / name).write_bytes(b'x')
        original = shutil.copyfileobj

        def refuse(incoming, outgoing, *rest):
            if Path(incoming.name).name == names[0]:
                raise error
            return original(incoming, outgoing, *rest)
        with patch.object(shutil, 'copyfileobj', refuse):
            self.d.transfer_preferences(old, new)
        return new / 'LocalData/saves'

    def test_an_unreadable_log_or_dump_does_not_stop_the_update(self):
        for name in ('crash.dmp', 'game.LOG'):
            with self.subTest(name=name):
                case = RecoveryTests(); case.setUp()
                try:
                    target = case.copy([name, 'keep.s7s'], PermissionError(errno.EACCES, 'denied'))
                    self.assertEqual([p.name for p in target.iterdir()], ['keep.s7s'])
                    self.assertIn('reports_left_out', case.warnings())
                finally:
                    case.doCleanups()

    def test_an_unreadable_save_stops_the_update_and_is_named(self):
        with self.assertRaises(ValueError) as failure:
            self.copy(['match.s7s'], PermissionError(errno.EACCES, 'denied'))
        self.assertEqual(backend.error_code(failure.exception), 'profile_file_unreadable')
        self.assertEqual(str(failure.exception), 'saves/match.s7s')

    def test_a_full_drive_is_named_and_a_path_does_not_choose_the_text(self):
        with self.assertRaises(ValueError) as failure:
            self.copy(['match.s7s'], OSError(errno.ENOSPC, 'No space left on device'))
        self.assertEqual(backend.error_code(failure.exception), 'disk_low')
        self.assertEqual(backend.error_code(shutil.Error([('a', 'b', '[Errno 28] No space left')])), 'disk_low')
        self.assertEqual(backend.error_code(PermissionError(errno.EACCES, 'denied', r'D:\LAN Lobby\running.txt')),
                         'operation_failed')
        try:
            try:
                raise OSError(errno.ENOSPC, 'full')
            except OSError as error:
                raise ValueError('copy failed') from error
        except ValueError as error:
            self.assertEqual(backend.error_code(error), 'disk_low')

    def test_named_codes_reach_the_player(self):
        for code in ('on12_start_failed', 'on12_display_required', 'crossplay_lobby_kicked', 'crossplay_lobby_name_taken',
                     'crossplay_lobby_busy', 'crossplay_lobby_lost'):
            self.assertEqual(backend.error_code(ValueError(code)), code)

    def test_a_failed_display_query_keeps_the_saved_monitor(self):
        self.d.displays = backend.Desktop.displays.__get__(self.d)
        saved = dict(format=choice.FORMAT, choice=None, simple_menu=True,
                     display=dict(device=r'\\.\DISPLAY2', width=1920, height=1080, mode='windowed'))
        with patch.object(backend.time, 'sleep'):
            with patch.object(display, 'enumerate_displays', side_effect=OSError('asleep')) as query:
                kept = self.d.default_choice(None, 'dxvk', {'devices': []}, saved)
            self.assertEqual(query.call_count, 3)
            with patch.object(display, 'enumerate_displays', return_value=[]):
                gone = self.d.default_choice(None, 'dxvk', {'devices': []}, saved)
        self.assertEqual(kept['display'], choice.validate_choice(saved)['display'])
        self.assertIsNone(gone['display'])

    def test_a_failed_update_is_no_longer_reported_after_a_later_setup(self):
        import update_client
        path = self.d.package / 'package.json'
        manifest = json.loads(path.read_text())
        manifest['update_patcher'] = True
        path.write_text(json.dumps(manifest), encoding='utf-8')
        updates = self.d.state / 'Updates'
        updates.mkdir()
        (updates / 'status.json').write_text(json.dumps(dict(
            format='weplay-update-status-v1', phase='failed', code='update_install_failed', version='x', sequence=90)))
        now = dict(update_sequence=80, update_channel='preview', version='x')
        with patch.object(update_client, 'current', side_effect=lambda app: dict(now)):
            for _ in range(2):
                self.assertEqual(self.d.snapshot()['update_last_error'], 'update_install_failed')
            for sequence in (90, 91):
                now['update_sequence'] = sequence
                self.assertIsNone(self.d.snapshot()['update_last_error'])

    def test_an_on12_choice_can_be_remembered_and_its_failure_restores_the_old_one(self):
        settings = dict(renderer_policy='on12', choice=choice.validate_choice(
            dict(format=choice.FORMAT, choice=None, simple_menu=True, display=None)),
            quality=dict(backend.quality.DEFAULTS))
        self.case.prepare()
        root = self.d.game()
        backend.desktop_settings.remember_graphics(self.d, root, settings, confirmed=True)
        self.assertEqual(backend.desktop_settings.graphics_backup(self.d, root)[1]['renderer_policy'], 'on12')
        with patch.object(self.d, 'restore_graphics') as restore:
            with self.assertRaisesRegex(ValueError, 'graphics_start_reverted'):
                with self.d.graphics_startup(root):
                    raise ValueError('on12_start_failed')
        restore.assert_called_once()

    def test_windows_tools_are_named_by_their_full_path(self):
        run = Mock(return_value=SimpleNamespace(returncode=1, stdout=b'', stderr=b''))
        with patch.object(backend, '_run_quiet', run):
            backend.security_products()
            backend.filter_service()
        for call in run.call_args_list:
            self.assertTrue(Path(call.args[0][0]).is_absolute())
            self.assertTrue(Path(call.args[0][0]).is_file())


if __name__ == '__main__':
    unittest.main()
