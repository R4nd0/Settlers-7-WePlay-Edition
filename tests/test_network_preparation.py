"""Firewall rules of a game copy stand before anything of it listens: no Windows prompt while the game runs."""
import hashlib
import inspect
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/installer'))
import desktop_backend
import windows_system


class Backend:
    """The parts of Desktop that ensure_network uses, on a temporary copy folder."""
    ensure_network = desktop_backend.Desktop.ensure_network
    lan_rules_marker = desktop_backend.Desktop.lan_rules_marker
    network_setup_preferred = desktop_backend.Desktop.network_setup_preferred
    remember_network_setup = desktop_backend.Desktop.remember_network_setup
    lan_rules = desktop_backend.Desktop.lan_rules

    def __init__(self, folder, *, gold=False):
        self.state = Path(folder) / 'State'
        self.root = Path(folder) / 'Copy'
        (self.root / 'LocalData').mkdir(parents=True)
        self.state.mkdir()
        self.gold, self.events = gold, []

    def read(self, path, default=None, limit=4096):
        return json.loads(Path(path).read_bytes()) if Path(path).exists() else default

    def is_gold(self, root=None):
        return self.gold

    def emit(self, kind, **values):
        self.events.append((kind, values))

    def write(self, path, value):
        Path(path).write_text(json.dumps(value))

    def prefer(self, prepare=True, version=2):
        (self.state / 'network-setup.json').write_text(
            json.dumps({'format': 'weplay-network-setup-v%d' % version, 'prepare': prepare}))

    def mark(self, version):
        key = hashlib.sha256(str(self.root).lower().encode('utf-8')).hexdigest()[:16].upper()
        (self.root / 'LocalData/desktop-firewall.json').write_text(
            json.dumps({'format': 's7-private-firewall-v%d' % version, 'key': key}))


class EnsureNetworkTests(unittest.TestCase):
    def run_case(self, *, elevated=True, preferred=None, record=2, marker=None, helper=3, gold=False, failing=False,
                 launcher='C:/App/Package/Runtime/python/python.exe'):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        backend = Backend(folder.name, gold=gold)
        if preferred is not None:
            backend.prefer(preferred, record)
        if marker:
            backend.mark(marker)
        calls = []

        def lan(root, **options):
            calls.append(('rules', options.get('listener')) if options.get('listener') else 'rules')
            if failing:
                raise ValueError('helper_failed')
        with patch.object(desktop_backend.os, 'name', 'nt'), \
                patch.object(windows_system, 'elevated', return_value=elevated), \
                patch.object(windows_system, 'capability', return_value=helper) as capability, \
                patch.object(windows_system, 'launcher_python', return_value=launcher), \
                patch.object(windows_system, 'lan_firewall', side_effect=lan), \
                patch.object(windows_system, 'firewall_sweep', side_effect=lambda root=None: calls.append('sweep')):
            result = backend.ensure_network(backend.root)
        # The rules are made by the app package's helper, so its capabilities decide, not the copy's.
        for call in capability.call_args_list:
            self.assertEqual(call.args, (None, 'network_rules'))
        return calls, result, backend

    RULES = ('rules', 'C:/App/Package/Runtime/python/python.exe')

    def test_a_fresh_copy_gets_its_rules_before_anything_starts_without_any_saved_decision(self):
        # After an update the copy has a new path and nobody was ever asked: the normal case of every player who
        # comes through the updater. The rules are made, with the one of the launcher's own Python.
        calls, result, backend = self.run_case()
        self.assertEqual((calls, result, backend.events), ([self.RULES, 'sweep'], [], []))

    def test_only_a_saved_deselection_switches_the_preparation_off(self):
        calls, _, _ = self.run_case(preferred=False)
        self.assertEqual(calls, [])
        calls, _, _ = self.run_case(preferred=True)
        self.assertEqual(calls, [self.RULES, 'sweep'])
        # The earlier record came from a box that started empty: its "false" was no decision.
        calls, _, _ = self.run_case(preferred=False, record=1)
        self.assertEqual(calls, [self.RULES, 'sweep'])
        calls, _, _ = self.run_case(preferred=True, record=1)
        self.assertEqual(calls, [self.RULES, 'sweep'])

    def test_the_saved_choice_is_written_in_the_new_form_and_an_unreadable_record_means_on(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        backend = Backend(folder.name)
        self.assertTrue(backend.network_setup_preferred())
        self.assertTrue(backend.remember_network_setup(False))
        self.assertEqual(json.loads((backend.state / 'network-setup.json').read_text()),
                         {'format': 'weplay-network-setup-v2', 'prepare': False})
        self.assertFalse(backend.network_setup_preferred())
        self.assertTrue(backend.remember_network_setup(True))
        self.assertTrue(backend.network_setup_preferred())
        for text in ('{"format":"weplay-network-setup-v2","prepare":0}', '[]', '{broken',
                     '{"format":"weplay-network-setup-v2","prepare":false,"more":1}'):
            (backend.state / 'network-setup.json').write_text(text)
            self.assertTrue(backend.network_setup_preferred(), text)

    def test_rules_of_an_older_form_are_renewed_once(self):
        for marker in (1, 2):
            calls, _, _ = self.run_case(marker=marker)
            self.assertEqual(calls, [self.RULES, 'sweep'])
        # A copy whose rules are current is left alone: no helper call that changes rules at every start.
        calls, _, _ = self.run_case(marker=3)
        self.assertEqual(calls, ['sweep'])
        # A helper of the previous form: every profile, but neither the launcher's Python nor a Gold copy.
        calls, _, _ = self.run_case(marker=1, helper=2)
        self.assertEqual(calls, ['rules', 'sweep'])
        calls, _, _ = self.run_case(marker=2, helper=2)
        self.assertEqual(calls, ['sweep'])
        # An older helper writes the first marker: it is not asked again at every start.
        calls, _, _ = self.run_case(marker=1, helper=0)
        self.assertEqual(calls, [])
        calls, _, _ = self.run_case(marker=None, helper=0)
        self.assertEqual(calls, ['rules'])

    def test_nothing_happens_without_administrator_rights_so_no_windows_prompt_can_come_from_here(self):
        calls, result, _ = self.run_case(elevated=False)
        self.assertEqual((calls, result), ([], []))

    def test_a_gold_copy_gets_its_rules_in_the_same_step(self):
        calls, _, _ = self.run_case(gold=True)
        self.assertEqual(calls, [self.RULES, 'sweep'])
        calls, _, _ = self.run_case(gold=True, marker=3)
        self.assertEqual(calls, ['sweep'])
        # A helper before 3 refuses a Gold copy: it is not called for one.
        calls, _, _ = self.run_case(gold=True, helper=2)
        self.assertEqual(calls, ['sweep'])

    def test_without_a_launcher_python_of_its_own_only_the_copys_programs_get_rules(self):
        # A start from the sources, or an interpreter that is not the copy's: no rule for a foreign program.
        calls, _, _ = self.run_case(launcher=None)
        self.assertEqual(calls, ['rules', 'sweep'])

    def test_a_failure_is_reported_for_the_history_and_never_stops_the_start(self):
        calls, result, backend = self.run_case(failing=True)
        self.assertEqual(result, ['network_private_lan_setup_failed'])
        self.assertEqual(backend.events, [('warning', {'code': 'network_private_lan_setup_failed'})])
        self.assertEqual(calls, [self.RULES, 'sweep'])

    def test_every_start_runs_the_preparation_before_anything_of_the_copy_starts(self):
        source = inspect.getsource(desktop_backend.Desktop.play)
        self.assertIn('self.ensure_network(root)', source)
        self.assertLess(source.index('self.ensure_network(root)'), source.index('self.graphics_startup(root)'))

    def test_the_marker_of_every_rule_form_is_this_copys_own(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        backend = Backend(folder.name)
        self.assertIsNone(backend.lan_rules_marker(backend.root))
        for version in (1, 2, 3):
            backend.mark(version)
            self.assertEqual(backend.lan_rules_marker(backend.root), version)
        (backend.root / 'LocalData/desktop-firewall.json').write_text('{"format":"s7-private-firewall-v2","key":"0000000000000000"}')
        self.assertIsNone(backend.lan_rules_marker(backend.root))
        # Removing an old copy accepts every form as its own (cleanup_instance).
        self.assertIn('if self.lan_rules_marker(root) is None:raise ValueError(\'ownership_invalid\')',
                      inspect.getsource(desktop_backend.Desktop.cleanup_instance))

    def test_the_helper_calls_are_fixed(self):
        with patch.object(windows_system, 'command', return_value=b'{"ok":true,"removed":0}') as command:
            windows_system.firewall_sweep(Path('C:/fixture/copy'))
            self.assertEqual(command.call_args.args, ('firewall-sweep',))
        with patch.object(windows_system, 'command',
                          return_value=b'{"format":"weplay-windows-capabilities-v1","internet_firewall":3,"network_rules":2}'):
            self.assertEqual(windows_system.capability(Path('C:/fixture/copy'), 'network_rules'), 2)
            self.assertEqual(windows_system.capability(Path('C:/fixture/copy'), 'missing'), 0)
        with patch.object(windows_system, 'command', return_value=b'{"ok":true}') as command, \
                patch.object(windows_system.compatibility, 'plain', side_effect=lambda path: Path(path)):
            windows_system.lan_firewall(Path('C:/fixture/copy'), listener=Path('C:/App/python.exe'))
            self.assertEqual(command.call_args.args,
                             ('lan-firewall', Path('C:/fixture/copy'), 'apply', 'listener', Path('C:/App/python.exe')))
            windows_system.lan_firewall(Path('C:/fixture/copy'))
            self.assertEqual(command.call_args.args, ('lan-firewall', Path('C:/fixture/copy'), 'apply'))
            # Removal names no program: the helper takes the rule by its name and its own group.
            windows_system.lan_firewall(Path('C:/fixture/copy'), remove=True, listener=Path('C:/App/python.exe'))
            self.assertEqual(command.call_args.args, ('lan-firewall', Path('C:/fixture/copy'), 'remove'))

    def test_the_launchers_python_is_named_only_when_it_is_the_copys_interpreter_in_another_place(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        copy = Path(folder.name) / 'Copy/Runtime/python/python.exe'
        app = Path(folder.name) / 'App/Package/Runtime/python/python.exe'
        for path in (copy, app):
            path.parent.mkdir(parents=True)
            path.write_bytes(b'same interpreter')
        root = copy.parents[2]
        with patch.object(windows_system.sys, 'executable', str(app)):
            self.assertEqual(windows_system.launcher_python(root), windows_system.compatibility.plain(app))
            app.write_bytes(b'another interpreter')
            self.assertIsNone(windows_system.launcher_python(root))
        with patch.object(windows_system.sys, 'executable', str(copy)):
            self.assertIsNone(windows_system.launcher_python(root))
        other = app.with_name('pythonw.exe')
        other.write_bytes(b'same interpreter')
        with patch.object(windows_system.sys, 'executable', str(other)):
            self.assertIsNone(windows_system.launcher_python(root))
        with patch.object(windows_system.sys, 'executable', str(app.with_name('missing.exe'))):
            self.assertIsNone(windows_system.launcher_python(root))

    def test_setup_and_settings_make_the_same_rules_as_the_start(self):
        for method in ('prepare_install_network', 'configure_firewall'):
            source = inspect.getsource(getattr(desktop_backend.Desktop, method))
            self.assertIn('self.lan_rules(', source)
            self.assertNotIn('windows_system.lan_firewall(', source)


if __name__ == '__main__':
    unittest.main()
