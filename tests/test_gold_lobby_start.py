"""A plain Gold start serves the in-game WePlay Online list and joins the lobby the player picks."""
from contextlib import ExitStack
from pathlib import Path
import sys
import types
import unittest
from unittest.mock import MagicMock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/installer'))
import desktop_backend


class FakeBackend:
    state = Path('no-such-state-folder')
    online_bridge = desktop_backend.Desktop.online_bridge

    def panel_status(self):
        return True

    def allow_running_renderer(self):
        pass

    def __init__(self, manifest, catalog='c' * 64):
        self.manifest, self.catalog, self.events = manifest, catalog, []

    def package_manifest(self):
        return self.manifest

    def lobby_catalog(self):
        return self.catalog

    def emit(self, kind, **values):
        self.events.append((kind, values))


ORDER = []


def start(manifest, *, url='https://directory.invalid', capable=True, prepared=None, backend=None):
    backend, cleanup = backend or FakeBackend(manifest), ExitStack()
    ORDER.clear()
    bridge = MagicMock()
    bridge.start.return_value = bridge
    bridge.close.side_effect = lambda: ORDER.append('bridge')
    late = MagicMock()
    late.start.return_value = late
    late.close.side_effect = lambda: ORDER.append('late')
    with patch('game_directory.configured', return_value=url), \
            patch('ingame_directory.Bridge', return_value=bridge) as bridge_class, \
            patch('platform_standalone.late_bind_capable', return_value=capable), \
            patch('crossplay_late_join.LateJoin', return_value=late) as late_class, \
            patch('online_session.system_language', return_value='en'), \
            patch.object(desktop_backend.player_settings, 'load', return_value='Gold Player'):
        result = desktop_backend.Desktop.start_gold_lobby(backend, Path('gold-root'), object(), cleanup, None, prepared)
    return backend, cleanup, bridge, bridge_class, late, late_class, result


class GoldLobbyStartTests(unittest.TestCase):
    def test_a_manifest_and_catalog_taken_before_the_start_are_not_checked_again(self):
        # After the start the operation's package proof has expired: checked again, a slow disk hashes the whole
        # package while the menu waits (a minute in the Windows Sandbox, chain lab 2026-12-17).
        manifest = {'game_directory': True, 'crossplay_mixed': True}
        backend = FakeBackend(manifest)
        backend.package_manifest = backend.lobby_catalog = MagicMock(side_effect=AssertionError('checked after the start'))
        _, cleanup, bridge, bridge_class, _, late_class, result = start(manifest, prepared=(manifest, 'd' * 64), backend=backend)
        self.assertIs(result, bridge)
        self.assertEqual(bridge_class.call_args.args[2], {'d' * 64})
        self.assertTrue(late_class.called)
        cleanup.close()

    def test_the_history_start_takes_the_list_flags_and_catalog_before_the_game_runs(self):
        import inspect
        source = inspect.getsource(desktop_backend.Desktop.play_history)
        monitor = source[source.index('def monitor('):source.index('class GameObserver')]
        self.assertNotIn('self.package_manifest()', monitor)
        self.assertNotIn('self.lobby_catalog(', monitor)
        self.assertLess(source.index('self.lobby_catalog(manifest)'), source.index('def monitor('))

    def test_bridge_and_late_join_start_and_close_in_order(self):
        backend, cleanup, bridge, bridge_class, late, late_class, result = start({'game_directory': True, 'crossplay_mixed': True})
        self.assertIs(result, bridge)
        self.assertEqual(bridge_class.call_args.args[2], {'c' * 64})
        # The panel of this package gets the status line in the launcher's language (no saved choice: Windows);
        # nothing asks it to open by itself without a restart request.
        self.assertEqual({key: bridge_class.call_args.kwargs[key] for key in ('status', 'language', 'auto_open')},
                         {'status': True, 'language': 'e', 'auto_open': False})
        self.assertEqual(late_class.call_args.kwargs['name'], 'Gold Player')
        cleanup.close()
        self.assertEqual(ORDER, ['late', 'bridge'])
        self.assertEqual(backend.events, [])

    def test_directory_without_late_bind_adapter_is_display_only(self):
        _, cleanup, bridge, _, _, late_class, _ = start({'game_directory': True, 'crossplay_mixed': True}, capable=False)
        late_class.assert_not_called()
        cleanup.close()
        bridge.close.assert_called_once()

    def test_package_without_directory_leaves_a_plain_game(self):
        _, _, _, bridge_class, _, late_class, result = start({}, url='https://x.invalid')
        self.assertIsNone(result)
        bridge_class.assert_not_called()
        late_class.assert_not_called()

    def test_without_the_directory_address_the_panel_says_so(self):
        _, cleanup, bridge, bridge_class, _, _, result = start({'game_directory': True}, url=None)
        self.assertIs(result, bridge)
        self.assertEqual({key: bridge_class.call_args.kwargs[key] for key in ('state', 'reason')},
                         {'state': 'failed', 'reason': 'directory_down'})
        cleanup.close()

    def test_unreadable_player_settings_never_leave_a_list_without_a_request_reader(self):
        # Dev.13 started the list first; a ValueError from the player settings then left it running without
        # LateJoin: the panel took clicks nobody answered.
        backend, cleanup = FakeBackend({'game_directory': True, 'crossplay_mixed': True}), ExitStack()
        bridge, late = MagicMock(), MagicMock()
        bridge.start.return_value = bridge
        late.start.return_value = late
        with patch('game_directory.configured', return_value='https://x.invalid'), \
                patch('ingame_directory.Bridge', return_value=bridge), \
                patch('platform_standalone.late_bind_capable', return_value=True), \
                patch('crossplay_late_join.LateJoin', return_value=late) as late_class, \
                patch.object(desktop_backend.player_settings, 'load', side_effect=ValueError('unknown settings')):
            result = desktop_backend.Desktop.start_gold_lobby(backend, Path('gold-root'), object(), cleanup)
        self.assertIs(result, bridge)
        self.assertEqual(late_class.call_args.kwargs['name'], desktop_backend.player_settings.DEFAULT_NAME)
        late.start.assert_called_once_with()
        self.assertEqual(backend.events, [])

    def test_a_reader_that_cannot_start_takes_the_list_down_with_it(self):
        backend, cleanup = FakeBackend({'game_directory': True, 'crossplay_mixed': True}), ExitStack()
        bridge = MagicMock()
        bridge.start.return_value = bridge
        with patch('game_directory.configured', return_value='https://x.invalid'), \
                patch('ingame_directory.Bridge', return_value=bridge), \
                patch('platform_standalone.late_bind_capable', return_value=True), \
                patch('crossplay_late_join.LateJoin', side_effect=OSError('no thread')), \
                patch.object(desktop_backend.player_settings, 'load', return_value='Gold Player'):
            self.assertIsNone(desktop_backend.Desktop.start_gold_lobby(backend, Path('gold-root'), object(), cleanup))
        bridge.close.assert_called()
        self.assertEqual(backend.events, [('warning', {'code': 'directory_unavailable'})])

    def test_failed_bridge_warns_and_keeps_the_game_running(self):
        backend, cleanup = FakeBackend({'game_directory': True}), ExitStack()
        with patch('game_directory.configured', return_value='https://x.invalid'), \
                patch('ingame_directory.Bridge', side_effect=OSError('busy')):
            self.assertIsNone(desktop_backend.Desktop.start_gold_lobby(backend, Path('r'), object(), cleanup))
        self.assertEqual(backend.events, [('warning', {'code': 'directory_unavailable'})])


if __name__ == '__main__':
    unittest.main()
