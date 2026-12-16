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

    def prefer(self, prepare=True):
        (self.state / 'network-setup.json').write_text(json.dumps({'format': 'weplay-network-setup-v1', 'prepare': prepare}))

    def mark(self, version):
        key = hashlib.sha256(str(self.root).lower().encode('utf-8')).hexdigest()[:16].upper()
        (self.root / 'LocalData/desktop-firewall.json').write_text(
            json.dumps({'format': 's7-private-firewall-v%d' % version, 'key': key}))


class EnsureNetworkTests(unittest.TestCase):
    def run_case(self, *, elevated=True, preferred=True, marker=None, helper=2, gold=False, failing=False):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        backend = Backend(folder.name, gold=gold)
        if preferred is not None:
            backend.prefer(preferred)
        if marker:
            backend.mark(marker)
        calls = []

        def lan(root, **options):
            calls.append('rules')
            if failing:
                raise ValueError('helper_failed')
        with patch.object(desktop_backend.os, 'name', 'nt'), \
                patch.object(windows_system, 'elevated', return_value=elevated), \
                patch.object(windows_system, 'capability', return_value=helper), \
                patch.object(windows_system, 'lan_firewall', side_effect=lan), \
                patch.object(windows_system, 'firewall_sweep', side_effect=lambda root=None: calls.append('sweep')):
            result = backend.ensure_network(backend.root)
        return calls, result, backend

    def test_a_fresh_copy_gets_its_rules_before_anything_starts_and_stale_own_rules_go(self):
        # After an update the copy has a new path: no rule of the old copy covers it.
        calls, result, backend = self.run_case()
        self.assertEqual((calls, result, backend.events), (['rules', 'sweep'], [], []))

    def test_rules_of_the_old_form_are_renewed_once_for_every_profile(self):
        calls, _, _ = self.run_case(marker=1)
        self.assertEqual(calls, ['rules', 'sweep'])
        # A copy whose rules are current is left alone: no helper call that changes rules at every start.
        calls, _, _ = self.run_case(marker=2)
        self.assertEqual(calls, ['sweep'])
        # An older helper writes the old marker: it is not asked again at every start.
        calls, _, _ = self.run_case(marker=1, helper=0)
        self.assertEqual(calls, [])
        calls, _, _ = self.run_case(marker=None, helper=0)
        self.assertEqual(calls, ['rules'])

    def test_nothing_happens_without_administrator_rights_so_no_windows_prompt_can_come_from_here(self):
        calls, result, _ = self.run_case(elevated=False)
        self.assertEqual((calls, result), ([], []))

    def test_a_player_who_declined_the_network_setup_gets_no_rules(self):
        calls, _, _ = self.run_case(preferred=False)
        self.assertEqual(calls, [])
        # Never asked and no rules of this copy: nothing either.
        calls, _, _ = self.run_case(preferred=None)
        self.assertEqual(calls, [])
        # Never asked, but this copy has its own rules (a setup before the preference existed): kept current.
        calls, _, _ = self.run_case(preferred=None, marker=1)
        self.assertEqual(calls, ['rules', 'sweep'])

    def test_a_gold_copy_has_no_lan_rules_but_own_stale_rules_are_still_swept(self):
        calls, _, _ = self.run_case(gold=True)
        self.assertEqual(calls, ['sweep'])

    def test_a_failure_is_reported_for_the_history_and_never_stops_the_start(self):
        calls, result, backend = self.run_case(failing=True)
        self.assertEqual(result, ['network_private_lan_setup_failed'])
        self.assertEqual(backend.events, [('warning', {'code': 'network_private_lan_setup_failed'})])
        self.assertEqual(calls, ['rules', 'sweep'])

    def test_every_start_runs_the_preparation_before_anything_of_the_copy_starts(self):
        source = inspect.getsource(desktop_backend.Desktop.play)
        self.assertIn('self.ensure_network(root)', source)
        self.assertLess(source.index('self.ensure_network(root)'), source.index('self.graphics_startup(root)'))

    def test_the_marker_of_both_rule_forms_is_this_copys_own(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        backend = Backend(folder.name)
        self.assertIsNone(backend.lan_rules_marker(backend.root))
        for version in (1, 2):
            backend.mark(version)
            self.assertEqual(backend.lan_rules_marker(backend.root), version)
        (backend.root / 'LocalData/desktop-firewall.json').write_text('{"format":"s7-private-firewall-v2","key":"0000000000000000"}')
        self.assertIsNone(backend.lan_rules_marker(backend.root))
        # Removing an old copy accepts both forms as its own (cleanup_instance).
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


if __name__ == '__main__':
    unittest.main()
