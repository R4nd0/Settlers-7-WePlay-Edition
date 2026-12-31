"""Windows network isolation failures carry a support code and the helper's Windows result."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools/installer'))
import desktop_backend as backend
import platform_standalone as platform

FAILED=b'Standalone Windows filtering failed: 0x8032000d\n'


def completed(code,stderr=b''):
    return subprocess.CompletedProcess([],code,b'',stderr)


class NetworkIsolationDiagnosticsTests(unittest.TestCase):
    def setUp(self):
        self.root=Path(tempfile.mkdtemp());self.addCleanup(lambda:__import__('shutil').rmtree(self.root,True))
        self.executable=self.root/'Base/Bin/Settlers7R.exe'
        self.executable.parent.mkdir(parents=True);self.executable.write_bytes(b'x')
        self.load=patch.object(platform,'load',return_value=({'files':{}},self.executable,None))
        self.load.start();self.addCleanup(self.load.stop)

    def test_helper_result_is_parsed_as_signed_windows_code(self):
        self.assertEqual(platform.policy_result(FAILED),0x8032000d-(1<<32))
        self.assertEqual(platform.policy_result(b'Standalone Windows filtering failed: 0x0000000d'),13)
        self.assertIsNone(platform.policy_result(b'unrelated'))
        self.assertIsNone(platform.policy_result(None))

    def test_reparse_folder_above_the_game_is_detected(self):
        real=os.lstat
        cloud=self.root/'Base'
        def lstat(path,*args,**kwargs):
            value=real(path,*args,**kwargs)
            if Path(path)==cloud:
                return SimpleNamespace(st_file_attributes=getattr(value,'st_file_attributes',0)|platform.FILE_ATTRIBUTE_REPARSE_POINT)
            return value
        self.assertFalse(platform.reparse_ancestor(self.executable))
        with patch.object(platform.os,'lstat',side_effect=lstat):
            self.assertTrue(platform.reparse_ancestor(self.executable))
            with self.assertRaises(platform.NetworkPolicyError) as raised:
                platform.configure(self.root,'check')
        self.assertEqual(raised.exception.code,'network_isolation_cloud_path')
        self.assertEqual(backend.error_code(raised.exception),'network_isolation_cloud_path')

    def test_failed_check_reports_code_and_windows_result(self):
        with patch.object(platform,'reparse_ancestor',return_value=False), \
                patch.object(platform.subprocess,'run',return_value=completed(2,FAILED)):
            with self.assertRaises(platform.NetworkPolicyError) as raised:
                platform.configure(self.root,'check')
        self.assertEqual(backend.error_code(raised.exception),'network_isolation_unavailable')
        fault=backend.diagnostic_failure(raised.exception)
        self.assertEqual(fault['system_code'],0x8032000d-(1<<32))
        self.assertEqual(fault['kind'],'runtime_error')

    def test_rejected_sublayer_is_named_without_paths(self):
        # Discord report 2026-12-07: Windows reported WePlay's sublayer with weight 65533.
        stderr=b'Policy sublayer: name=1 flags=1 weight=65533\r\nStandalone Windows filtering failed: 0x0000000d\r\n'
        with patch.object(platform,'reparse_ancestor',return_value=False), \
                patch.object(platform.subprocess,'run',return_value=completed(13,stderr)):
            with self.assertRaises(platform.NetworkPolicyError) as raised:
                platform.configure(self.root,'check')
        fault=backend.diagnostic_failure(raised.exception)
        self.assertEqual((fault['system_code'],fault['policy_reason']),(13,'sublayer'))
        self.assertIsNone(platform.policy_reason(b'Policy C:/Users/x: secret'))

    def test_failed_elevated_install_is_explained_by_an_unelevated_check(self):
        import network_elevation
        with patch.object(platform,'reparse_ancestor',return_value=False), \
                patch.object(platform.subprocess,'run',side_effect=[completed(5),completed(2,FAILED)]), \
                patch.object(network_elevation,'run',side_effect=RuntimeError('Windows-Netzfilter: Rückgabecode 2')):
            with self.assertRaises(platform.NetworkPolicyError) as raised:
                platform.configure(self.root,'install')
        self.assertEqual(raised.exception.winerror,0x8032000d-(1<<32))

    def test_elevated_failure_without_a_diagnosable_cause_keeps_the_original_error(self):
        import network_elevation
        original=RuntimeError('Windows-Netzfilter: Rückgabecode 2')
        with patch.object(platform,'reparse_ancestor',return_value=False), \
                patch.object(platform.subprocess,'run',side_effect=[completed(5),completed(5)]), \
                patch.object(network_elevation,'run',side_effect=original):
            with self.assertRaises(RuntimeError) as raised:
                platform.configure(self.root,'install')
        self.assertIs(raised.exception,original)

    def test_diagnose_is_silent_when_the_check_passes(self):
        with patch.object(platform,'reparse_ancestor',return_value=False), \
                patch.object(platform.subprocess,'run',return_value=completed(0)):
            self.assertIsNone(platform.diagnose(self.root))

    def test_install_warning_names_a_cloud_folder(self):
        desktop=backend.Desktop.__new__(backend.Desktop)
        cloud=platform.NetworkPolicyError('network_isolation_cloud_path','cloud')
        import windows_system
        with patch.object(platform,'enabled',return_value=True), \
                patch.object(platform,'configure',side_effect=cloud), \
                patch.object(windows_system,'lan_firewall'):
            self.assertEqual(desktop.prepare_install_network(self.root,False),['network_isolation_cloud_path'])
        with patch.object(platform,'enabled',return_value=True), \
                patch.object(platform,'configure',side_effect=RuntimeError('declined')), \
                patch.object(windows_system,'lan_firewall'):
            self.assertEqual(desktop.prepare_install_network(self.root,False),['network_isolation_setup_failed'])

    def test_new_codes_have_launcher_strings(self):
        import json
        folder=Path(__file__).resolve().parents[1]/'tools/desktop'
        for language in ('de','en'):
            strings=json.loads((folder/f'Strings.{language}.json').read_text(encoding='utf-8-sig'))
            for code in ('network_isolation_cloud_path','network_isolation_unavailable','network_helper_blocked'):
                self.assertTrue(strings.get(code),language+' '+code)


if __name__=='__main__':
    unittest.main()
