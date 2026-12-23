"""The one session state of a running game's WePlay Online attempt, its reasons and the installation's choices."""
import json
from pathlib import Path
import re
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/installer'))
import online_session as session


class SessionTests(unittest.TestCase):
    def test_every_change_reaches_the_listeners_once_and_an_unchanged_state_does_not(self):
        seen = []
        state = session.Session(lambda *values: seen.append(values))
        self.assertEqual((state.state, state.busy), ('idle', False))
        self.assertTrue(state.set(session.CONNECTING))
        self.assertFalse(state.set(session.CONNECTING))
        self.assertTrue(state.busy)
        state.set(session.IN_LOBBY)
        self.assertFalse(state.busy)
        # A room that ended leaves no state of its own: the next request is answered like the first.
        state.set(session.IDLE)
        self.assertEqual(seen, [('connecting', '', ''), ('in_lobby', '', ''), ('idle', '', '')])
        self.assertNotIn('closed', session.STATES)

    def test_unknown_states_and_reasons_are_refused(self):
        state = session.Session()
        for arguments in (('joining',), ('failed', 'because'), ('idle', 'Player name')):
            with self.assertRaises(ValueError):
                state.set(*arguments)

    def test_a_listener_that_fails_never_breaks_the_attempt(self):
        seen = []

        def broken(*values):
            raise OSError('snapshot locked')
        state = session.Session(broken, lambda *values: seen.append(values))
        state.set(session.VERIFYING)
        self.assertEqual((state.state, seen), ('verifying', [('verifying', '', '')]))

    def test_a_failure_keeps_its_code_for_the_history_and_gives_the_panel_one_of_few_reasons(self):
        cases = {'crossplay_lobby_name_taken': 'name_taken', 'directory_full': 'directory_full',
                 'crossplay_lobby_full': 'lobby_full', 'crossplay_content_changed': 'files_changed',
                 'crossplay_catalog_unapproved': 'files_changed', 'version_mismatch': 'files_changed',
                 'directory_unavailable': 'directory_down', 'directory_not_connected': 'directory_down',
                 'directory_join_unavailable': 'no_answer', 'crossplay_lobby_closed': 'host_left',
                 'crossplay_lobby_kicked': 'kicked', 'crossplay_lobby_lost': 'connection_lost', 'crossplay_lobby_started': 'started',
                 'crossplay_lobby_refused': 'lobby_gone', 'crossplay_lobby_busy': 'overlay_failed',
                 'internet_connect_timeout': 'overlay_failed', 'internet_elevation_cancelled': 'overlay_failed',
                 'internet_network_overlap': 'overlay_failed', 'game_not_bound': 'game_not_bound',
                 'consent_missing': 'consent_missing', 'name_invalid': 'name_invalid',
                 'something_new': 'internal'}
        for code, reason in cases.items():
            state = session.Session()
            self.assertEqual(state.fail(ValueError(code)), code)
            self.assertEqual((state.state, state.reason, state.detail), ('failed', reason, code))
            self.assertIn(reason, session.REASONS)
        self.assertLessEqual(len(session.REASONS), 20)
        self.assertEqual([session.end_reason(code) for code in ('crossplay_lobby_closed', 'crossplay_lobby_kicked', 'OSError')],
                         ['host_left', 'kicked', 'connection_lost'])

    def test_the_two_short_states_are_states_but_not_an_attempt_in_progress_for_cancel(self):
        state = session.Session()
        for name in (session.CANCELLING, session.CLOSING):
            self.assertIn(name, session.STATES)
            state.set(name)
            # Not "busy": the panel offers no Cancel for them, and they are no live room either.
            self.assertFalse(state.busy)
        import ingame_directory
        self.assertEqual(ingame_directory.status_line('closing', '', 'd', 3), '#s|closing|-|d|3\n')
        self.assertEqual(ingame_directory.status_line('failed', 'restart_needed', '', 0), '#s|failed|restart_needed|-|0\n')

    def test_an_unexpected_exception_becomes_a_code_without_its_message(self):
        state = session.Session()
        code = state.fail(KeyError('C:\\Users\\Someone\\secret path'))
        self.assertEqual((code, state.reason), ('late_join_KeyError', 'internal'))
        self.assertEqual(session.error_code(PermissionError(13, 'Access denied: C:\\Users\\Someone')), 'late_join_PermissionError')
        self.assertEqual(session.error_code(ValueError('Sentence with spaces')), 'late_join_ValueError')


class SettingsTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.state = Path(folder.name)

    def write(self, **value):
        (self.state / session.SETTINGS_FILE).write_text(json.dumps(dict({'format': session.SETTINGS_FORMAT}, **value)),
                                                         encoding='utf-8')

    def test_no_record_is_no_consent(self):
        self.assertEqual(session.settings(self.state), (False, ''))

    def test_the_consent_counts_only_for_the_current_text_version(self):
        self.write(easytier_consent=session.CONSENT_VERSION, consent_asked=session.CONSENT_VERSION, lobby_title='')
        self.assertEqual(session.settings(self.state), (True, ''))
        # A changed text has a new version: the old consent does not carry over, the launcher asks again.
        for other in (0, session.CONSENT_VERSION + 1, session.CONSENT_VERSION - 1, True, '1', None):
            self.write(easytier_consent=other)
            self.assertFalse(session.settings(self.state)[0], other)

    def test_a_withdrawn_consent_takes_effect_at_the_next_read(self):
        self.write(easytier_consent=session.CONSENT_VERSION)
        self.assertTrue(session.settings(self.state)[0])
        self.write(easytier_consent=0)
        self.assertFalse(session.settings(self.state)[0])

    def test_unreadable_records_are_no_consent(self):
        path = self.state / session.SETTINGS_FILE
        for content in (b'', b'{', b'[]', b'{"format":"other","easytier_consent":1}', b'x' * 5000):
            path.write_bytes(content)
            self.assertEqual(session.settings(self.state), (False, ''))
        # The launcher UI writes UTF-8 with a byte order mark.
        path.write_bytes(b'\xef\xbb\xbf' + json.dumps({'format': session.SETTINGS_FORMAT, 'easytier_consent': session.CONSENT_VERSION}).encode())
        self.assertTrue(session.settings(self.state)[0])

    def test_a_typed_lobby_title_is_bounded_and_carries_no_contact(self):
        for typed, expected in (('Friday round', 'Friday round'), ('  padded  ', 'padded'), ('', ''), ('x' * 49, ''),
                                ('mail me@example', ''), ('join discord.gg/x', ''), ('a\nb', ''), (5, '')):
            self.write(easytier_consent=0, lobby_title=typed)
            self.assertEqual(session.settings(self.state)[1], expected, typed)

    def test_the_launcher_language_becomes_a_flag(self):
        # No saved choice: the Windows display language, as the launcher itself uses it.
        self.assertEqual(session.language(self.state, system=lambda: 'de'), 'd')
        self.assertEqual(session.language(self.state, system=lambda: 'en'), 'e')
        self.assertIn(session.language(self.state), ('d', 'e'))
        for value, flag in (('de', 'd'), ('en', 'e'), ('fr', 'd')):
            (self.state / 'language.json').write_bytes(b'\xef\xbb\xbf' + json.dumps({'language': value}).encode())
            self.assertEqual(session.language(self.state, system=lambda: 'de'), flag)
        (self.state / 'language.json').write_bytes(json.dumps({'language': 'de'}).encode())
        self.assertEqual(session.language(self.state, system=lambda: 'en'), 'd')

    def test_a_restart_request_opens_the_panel_once_at_the_next_start_and_expires(self):
        now = [1000]
        self.assertFalse(session.take_restart(self.state, clock=lambda: now[0]))
        session.request_restart(self.state, clock=lambda: now[0])
        now[0] += 20
        self.assertTrue(session.take_restart(self.state, clock=lambda: now[0]))
        self.assertFalse(session.take_restart(self.state, clock=lambda: now[0]))
        self.assertFalse((self.state / session.RESTART_FILE).exists())
        # A marker nobody used (the launcher was closed instead) does not open the panel days later.
        session.request_restart(self.state, clock=lambda: now[0])
        now[0] += session.RESTART_VALID_SECONDS + 1
        self.assertFalse(session.take_restart(self.state, clock=lambda: now[0]))
        self.assertFalse((self.state / session.RESTART_FILE).exists())
        (self.state / session.RESTART_FILE).write_text('garbage')
        self.assertFalse(session.take_restart(self.state, clock=lambda: now[0]))
        self.assertFalse((self.state / session.RESTART_FILE).exists())

    def test_the_launcher_ui_and_the_backend_agree_on_the_consent_version_and_the_record(self):
        source = (ROOT / 'tools/desktop/MainForm.InternetConsent.cs').read_text(encoding='utf-8')
        version = re.search(r'const int InternetConsentVersion\s*=\s*(\d+)\s*;', source)
        self.assertIsNotNone(version)
        self.assertEqual(int(version.group(1)), session.CONSENT_VERSION)
        for text in (session.SETTINGS_FILE, session.SETTINGS_FORMAT, 'easytier_consent', 'consent_asked', 'lobby_title'):
            self.assertIn('"' + text + '"', source)


class LauncherTextTests(unittest.TestCase):
    def test_every_reason_has_a_launcher_text_so_the_history_keeps_it(self):
        # LauncherDiagnostics only records codes that are keys of the launcher strings.
        for language in ('de', 'en'):
            texts = json.loads((ROOT / 'tools/desktop' / ('Strings.%s.json' % language)).read_text(encoding='utf-8-sig'))
            for reason in session.REASONS:
                self.assertIn('online_' + reason, texts)
        source = (ROOT / 'tools/desktop/LauncherDiagnostics.cs').read_text(encoding='utf-8-sig')
        self.assertIn('case "online_session":', source)
        self.assertIn('Warn("online_"+String(item,"reason"));', source)

    def test_the_launcher_neither_asks_nor_answers_while_the_game_handles_a_lobby(self):
        program = (ROOT / 'tools/desktop/Program.cs').read_text(encoding='utf-8-sig')
        consent = (ROOT / 'tools/desktop/MainForm.InternetConsent.cs').read_text(encoding='utf-8-sig')
        # The consent dialog on top of the game and its late-join answer are gone from the UI.
        self.assertNotIn('late-join:yes', program)
        self.assertNotIn('TopMost=true', consent)
        self.assertIn('if(gameRunning)return false;', consent)
        self.assertIn('if(gameRunning||code.StartsWith("memory_",StringComparison.Ordinal))return;', program)
        self.assertIn('AskInternetConsentBeforeStart();', program)


if __name__ == '__main__':
    unittest.main()
