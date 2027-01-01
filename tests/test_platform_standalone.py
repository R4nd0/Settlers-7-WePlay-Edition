"""Authored files only. Actual loader, image and WFP evidence is separate."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools/installer'))
import test_installer as fixtures
import compatibility as content
import install
import isolated_process
import network_peer_policy
import platform_standalone as platform
import display_settings


def sha(value):return hashlib.sha256(value).hexdigest()


class PlatformStandaloneTests(unittest.TestCase):
    def setUp(self):
        self.fixture=fixtures.InstallerTests('test_prepares_separate_copy_without_identity_or_original_changes')
        self.fixture.setUp();self.addCleanup(self.fixture.doCleanups)
        f=self.fixture
        self.original_miles=b'authored original Miles library'
        self.original_steam=b'authored original Steam SDK library'
        self.steam_executable=b'authored original packed Steam executable'
        self.payloads={'mss32.dll':b'authored forwarding gate','steam_api.dll':b'authored unavailable boundary',
                       'weplay_network_policy.exe':b'authored Windows policy helper'}
        for name,value in self.payloads.items():f.write(f.package,'Payload/Platform/'+name,value)
        for name in platform.TOOLS:f.write(f.package,'Tools/installer/'+name,(fixtures.TOOLS/name).read_bytes())
        for name in platform.GOLD_SERVICE_TOOLS:f.write(f.package,'Tools/gold/'+name,(fixtures.TOOLS.parent/'gold'/name).read_bytes())
        f.write(f.source,'Base/Bin/mss32.dll',self.original_miles)
        f.write(f.source,'Base/Bin/steam_api.dll',self.original_steam)
        f.write(f.source,'Base/Bin/Settlers7R.exe',self.steam_executable)
        constants={'MILES_ORIGINAL':sha(self.original_miles),'STEAM_ORIGINAL':sha(self.original_steam),
                   'MILES_GATE':sha(self.payloads['mss32.dll']),'STEAM_API':sha(self.payloads['steam_api.dll']),
                   'POLICY':sha(self.payloads['weplay_network_policy.exe']),
                   'HISTORY_PINS':{(False,False):content.digest(f.package/'Payload/uplay_r1_loader.dll')},
                   'PAYLOAD':{name:sha(value) for name,value in self.payloads.items()}}
        for key,value in constants.items():
            guard=patch.object(platform,key,value);guard.start();self.addCleanup(guard.stop)
        guard=patch.object(install,'STEAM_EXE',sha(self.steam_executable));guard.start();self.addCleanup(guard.stop)
        guard=patch.dict(isolated_process.PROFILES,{sha(self.steam_executable):(2,)})
        guard.start();self.addCleanup(guard.stop)
        f.manifest();f.data.update(platform_independent=True,steam_history=True)
        self.manifest()

    def manifest(self):
        f=self.fixture
        f.data['files']=content.inventory(f.package,('Payload','Runtime','Tools'))
        (f.package/'package.json').write_text(json.dumps(f.data))

    def prepare(self):
        return self.fixture.prepare()

    def test_original_steam_exe_and_source_stay_pristine_and_sdk_repair_bytes_are_retained(self):
        f=self.fixture;before=content.inventory(f.source,('Base',))
        root=self.prepare();content.verify(root)
        self.assertEqual(content.digest(root/'Base/Bin/Settlers7R.exe'),sha(self.steam_executable))
        self.assertEqual(content.inventory(f.source,('Base',)),before)
        self.assertEqual((root/'RepairSource/Base/Bin/mss32.dll').read_bytes(),self.original_miles)
        self.assertEqual((root/'RepairSource/Base/Bin/steam_api.dll').read_bytes(),self.original_steam)
        self.assertEqual((root/'Base/Bin/weplay_miles_original.dll').read_bytes(),self.original_miles)
        self.assertEqual((root/'Base/Bin/steam_api.dll').read_bytes(),self.payloads['steam_api.dll'])

    def test_managed_repair_works_after_original_source_is_removed_and_live_generated_files_are_corrupt(self):
        f=self.fixture;root=self.prepare()
        save=platform.options_path(root).parent/'Saves/newer.s7s';save.parent.mkdir();save.write_bytes(b'newer progress')
        f.source.rename(f.root/'SourceUnavailable')
        for name in ('mss32.dll','steam_api.dll','uplay_r1_loader.dll'):(root/'Base/Bin'/name).write_bytes(b'corrupt generated file')
        (root/'Base/Bin/Settlers7R.exe').unlink()
        repaired=f.root/'Repaired'
        install.prepare(f.package,root,repaired,managed=True,emit=lambda _:None)
        content.verify(repaired);platform.load(repaired)
        self.assertEqual(save.read_bytes(),b'newer progress')
        self.assertEqual((repaired/'Base/Bin/Settlers7R.exe').read_bytes(),self.steam_executable)
        self.assertEqual((repaired/'Base/Bin/steam_api.dll').read_bytes(),self.payloads['steam_api.dll'])

    def test_portable_profile_and_descriptor_resolve_after_relocation_without_absolute_paths(self):
        f=self.fixture;root=self.prepare()
        old=platform.options_path(root);old.write_bytes(b'portable settings')
        moved=f.root/'Moved';root.rename(moved)
        self.assertEqual(platform.options_path(moved).read_bytes(),b'portable settings')
        self.assertTrue(platform.options_path(moved).is_relative_to(moved/'LocalData/ProfileRoot'))
        self.assertNotIn(str(f.root),(moved/platform.RECORD).read_text())
        platform.load(moved);content.verify(moved)

    def test_missing_descriptor_never_falls_back_to_shared_documents(self):
        root=self.prepare();(root/platform.RECORD).unlink()
        with self.assertRaises(ValueError):platform.enabled(root)
        (root/'Launcher/platform_standalone.py').unlink()
        self.assertTrue(display_settings.uses_portable_profile(root))
        with self.assertRaises(ValueError):display_settings.options_path(root)

    def test_self_consistent_foreign_sdk_cannot_be_adopted(self):
        root=self.prepare();sdk=root/'Base/Bin/steam_api.dll';sdk.write_bytes(b'foreign SDK')
        record=json.loads((root/platform.RECORD).read_text())
        record['files']['Base/Bin/steam_api.dll']=content.digest(sdk)
        (root/platform.RECORD).write_text(json.dumps(record))
        with self.assertRaises(ValueError):platform.load(root)

    def test_package_rejects_missing_or_self_consistent_foreign_policy_payload_before_copy(self):
        f=self.fixture
        helper=f.package/'Payload/Platform/weplay_network_policy.exe'
        helper.write_bytes(b'foreign policy');self.manifest()
        with self.assertRaises(ValueError):self.prepare()
        self.assertFalse(f.destination.exists())
        helper.unlink();self.manifest()
        with self.assertRaises(ValueError):self.prepare()
        self.assertFalse(f.destination.exists())

    def test_old_pinned_policy_is_readable_for_repair_but_cannot_prepare_new_copies(self):
        root=self.prepare()
        old=b'invented previous pinned helper'
        legacy_hash=sha(old)
        helper=root/platform.POLICY_FILE
        helper.write_bytes(old)
        record=json.loads((root/platform.RECORD).read_bytes())
        record['files'][platform.POLICY_FILE]=legacy_hash
        (root/platform.RECORD).write_text(json.dumps(record),encoding='utf-8')
        runtime=self.fixture.package/'Payload/Platform'
        (runtime/'weplay_network_policy.exe').write_bytes(old)
        for version in ('POLICY_V1','POLICY_REFRESH_V1','POLICY_PEER_LEASE_V1','POLICY_PEER_GRANTS_V1',
                        'POLICY_SUBLAYER_V1'):
            with self.subTest(version=version), patch.object(platform,version,legacy_hash):
                self.assertEqual(platform.load(root)[0]['files'][platform.POLICY_FILE],legacy_hash)
                self.assertEqual(platform.payload(runtime,allow_legacy=True),runtime.resolve())
                self.assertEqual(legacy_hash in platform.policy_pins(refresh=True),version!='POLICY_V1')
                with self.assertRaisesRegex(ValueError,'Ungeprüfte Standalone-Laufzeit'):
                    platform.payload(runtime)

    def test_a_missing_or_blocked_helper_is_named_in_the_copy_and_in_the_package(self):
        import desktop_backend as backend
        root=self.prepare();helper=root/platform.POLICY_FILE;data=helper.read_bytes()
        desktop=backend.Desktop.__new__(backend.Desktop)
        def code(call):
            with self.assertRaises(platform.NetworkHelperError) as raised:call()
            return backend.error_code(raised.exception),backend.diagnostic_failure(raised.exception)['system_code']
        helper.unlink()
        self.assertEqual(code(lambda:desktop.verify_instance(root)),('network_helper_blocked',2))
        self.assertEqual(code(lambda:platform.load(root)),('network_helper_blocked',2))
        helper.write_bytes(data)
        real=Path.open
        def refuse(path,*args,**kwargs):
            if path.name==helper.name:raise OSError(22,'Invalid argument',str(path))
            return real(path,*args,**kwargs)
        with patch.object(Path,'open',refuse):
            self.assertEqual(code(lambda:platform.load(root)),('network_helper_blocked',22))
        blocked=OSError(22,'infected',str(helper),225)
        with patch.object(platform.subprocess,'run',side_effect=blocked), \
                patch.object(platform,'reparse_ancestor',return_value=False):
            self.assertEqual(code(lambda:platform.configure(root,'check')),('network_helper_blocked',225))
            self.assertEqual(code(lambda:platform.launch(root,environment={})),('network_helper_blocked',225))
        # A changed helper stays a changed copy, not an antivirus report.
        helper.write_bytes(b'changed')
        with self.assertRaises(ValueError) as raised:platform.load(root)
        self.assertNotIsInstance(raised.exception,platform.NetworkHelperError)
        (self.fixture.package/'Payload/Platform/weplay_network_policy.exe').unlink()
        self.assertEqual(code(lambda:install.package_manifest(self.fixture.package)),('network_helper_blocked',2))

    def test_known_tcp_isolation_error_refreshes_and_retries_only_once(self):
        from standalone_entry import NETWORK_PROBE_EXIT_PREFIX, NativeStartupError
        root=self.prepare()
        failure=NativeStartupError(11,NETWORK_PROBE_EXIT_PREFIX | (3<<20) | (9<<16))
        game=SimpleNamespace()
        with patch.object(platform.subprocess,'run',return_value=SimpleNamespace(returncode=0)), \
                patch.object(platform,'configure') as configure, \
                patch.object(isolated_process,'launch',side_effect=(failure,game)) as launch:
            self.assertIs(platform.launch(root,environment={}),game)
            self.assertEqual(launch.call_count,2)
            self.assertEqual(launch.call_args_list[0],launch.call_args_list[1])
            configure.assert_called_once_with(root,'refresh')
        with patch.object(platform.subprocess,'run',return_value=SimpleNamespace(returncode=0)), \
                patch.object(platform,'configure') as configure, \
                patch.object(isolated_process,'launch',side_effect=(failure,failure)) as launch:
            with self.assertRaises(NativeStartupError):
                platform.launch(root,environment={})
            self.assertEqual(launch.call_count,2)
            configure.assert_called_once_with(root,'refresh')
        with patch.object(platform.subprocess,'run',return_value=SimpleNamespace(returncode=0)), \
                patch.object(platform,'configure',side_effect=PermissionError) as configure, \
                patch.object(isolated_process,'launch',side_effect=failure) as launch:
            with self.assertRaises(NativeStartupError):
                platform.launch(root,environment={})
            launch.assert_called_once()
            configure.assert_called_once_with(root,'refresh')

    def test_smooth_detail_follows_the_adapter_hash_in_every_edition(self):
        import on12_pipeline
        root=self.prepare()
        value,executable,adapter=platform.load(root)
        name=adapter.relative_to(root).as_posix()
        class Session:
            def __init__(self):
                self.executable,self.files,self.output,self.smooth_lod=content.plain(executable),{},None,None
            def prepare(self):self.known=self.smooth_lod
            def adapter_environment(self):return {'S7_LOD_DISSOLVE':'1'} if self.known else {}
            def chain(self,callback):return callback
            def start(self,game):pass
            def close(self):pass
        for edition,pin in (('gold',platform.GOLD),('ubisoft',platform.HISTORY_GUARDED_READ),('steam',platform.HISTORY_GUARDED_READ)):
            record=dict(value,edition=edition,files=dict(value['files'],**{name:pin}))
            for listed in (False,True):
                session=Session()
                with self.subTest(edition=edition,listed=listed), patch.object(platform,'load',return_value=(record,executable,adapter)), \
                        patch.object(platform,'SMOOTH_LOD_ADAPTERS',frozenset((pin,) if listed else ())), \
                        patch.object(platform,'launch_environment',return_value={}), patch.object(on12_pipeline,'Session',Session), \
                        patch.object(on12_pipeline,'apply_renderer'), patch.object(on12_pipeline,'recover_renderer'), \
                        patch.object(on12_pipeline,'gold_screen_size'), \
                        patch.object(platform.subprocess,'run',return_value=SimpleNamespace(returncode=0)), \
                        patch.object(isolated_process,'launch',return_value=SimpleNamespace()) as launch:
                    platform.launch(root,environment={},renderer=('on12',session))
                    self.assertIs(session.known,listed)
                    self.assertEqual('S7_LOD_DISSOLVE' in repr(launch.call_args),listed)

    def test_smooth_detail_is_on_for_the_shipped_adapters_only(self):
        self.assertEqual(platform.SMOOTH_LOD_ADAPTERS,{platform.GOLD,platform.GOLD_SAVED_LOBBY,platform.GOLD_EIGHT_SEATS,platform.GOLD_SCARCE_GOODS,platform.GOLD_TURN_START,platform.GOLD_SAVED_TASKS,platform.GOLD_SMOOTH_LOD,platform.HISTORY_GUARDED_READ,platform.HISTORY_SAVED_LOBBY,platform.HISTORY_EIGHT_SEATS,platform.HISTORY_SCARCE_GOODS,platform.HISTORY_SMOOTH_LOD})
        for old in (platform.HISTORY_SAVED_ROOM,platform.GOLD_SAVED_ROOM):
            self.assertNotIn(old,platform.SMOOTH_LOD_ADAPTERS)
        self.assertIn(platform.HISTORY_SAVED_ROOM,platform.adapter_pins())
        self.assertIn(platform.GOLD_SAVED_ROOM,platform.adapter_pins(gold=True))
        self.assertIn(platform.GOLD_SMOOTH_LOD,platform.adapter_pins(gold=True))
        self.assertIn(platform.GOLD_SAVED_TASKS,platform.adapter_pins(gold=True))
        self.assertIn(platform.GOLD_TURN_START,platform.adapter_pins(gold=True))
        self.assertIn(platform.HISTORY_SMOOTH_LOD,platform.adapter_pins())
        self.assertIn(platform.GOLD_SAVED_LOBBY,platform.adapter_pins(gold=True))
        self.assertIn(platform.GOLD_EIGHT_SEATS,platform.adapter_pins(gold=True))
        self.assertIn(platform.GOLD_SCARCE_GOODS,platform.adapter_pins(gold=True))
        self.assertIn(platform.HISTORY_SAVED_LOBBY,platform.adapter_pins())
        self.assertIn(platform.HISTORY_EIGHT_SEATS,platform.adapter_pins())
        self.assertIn(platform.HISTORY_SCARCE_GOODS,platform.adapter_pins())

    def test_unrelated_native_start_error_does_not_refresh_the_policy(self):
        from standalone_entry import FAILURE_EXIT_BASE,NativeStartupError
        root=self.prepare()
        with patch.object(platform.subprocess,'run',return_value=SimpleNamespace(returncode=0)), \
                patch.object(platform,'configure') as configure, \
                patch.object(isolated_process,'launch',side_effect=NativeStartupError(12,FAILURE_EXIT_BASE+12)) as launch:
            with self.assertRaises(NativeStartupError):
                platform.launch(root,environment={})
            configure.assert_not_called()
            launch.assert_called_once()

    def test_failed_lan_policy_cleanup_preserves_native_stage_and_exit_code(self):
        from standalone_entry import FAILURE_EXIT_BASE, NativeStartupError
        root = self.prepare()
        failure = NativeStartupError(11, FAILURE_EXIT_BASE + 11)
        scope = Mock()
        scope.close.side_effect = TimeoutError()
        lan = dict(group=True, local='192.168.1.2', coordinator='192.168.1.3')
        with patch.object(platform.subprocess, 'run', return_value=SimpleNamespace(returncode=0)), \
                patch.object(network_peer_policy, 'Session', return_value=scope), \
                patch.object(isolated_process, 'launch', side_effect=failure):
            with self.assertRaises(NativeStartupError) as error:
                platform.launch(root, environment={}, lan=lan)
        self.assertIs(error.exception, failure)
        self.assertEqual(error.exception.native_start_stage, 11)
        self.assertEqual(error.exception.native_exit_code, FAILURE_EXIT_BASE + 11)
        scope.close.assert_called_once()

    def test_package_requires_complete_local_gold_service_dependencies(self):
        f=self.fixture
        (f.package/'Tools/gold/account_config.py').unlink();self.manifest()
        with self.assertRaisesRegex(ValueError,'Plattformisolation'):
            self.prepare()
        self.assertFalse(f.destination.exists())

    def test_child_environment_strips_platform_variables_without_touching_callers_settings(self):
        before={'SteamAppId':'invented','steamFoo':'invented','UBISOFT_CACHE':'invented','UplayId':'invented',
                'PATH':'authored path','WEPLAY_SETTING':'local'}
        self.assertEqual(isolated_process.child_environment(before),{'PATH':'authored path','WEPLAY_SETTING':'local'})
        self.assertEqual(before['SteamAppId'],'invented')

    def test_gold_dxvk_config_survives_working_directory_changes_and_relocation(self):
        inherited={'DXVK_CONFIG':'d3d9.floatEmulation = False','DxVk_CoNfIg_FiLe':'foreign.conf',
                   'DXVK_LOG_PATH':'private logs','PATH':'authored path'}
        for name in ('OriginalCopy','Relocated Gold Copy'):
            exe=self.fixture.root/name/'Data/Base/_Dbg/Bin/Release/Settlers7R.exe'
            result=platform.launch_environment({'edition':'gold'},exe,inherited)
            self.assertEqual(result,{'DXVK_CONFIG_FILE':str(exe.with_name('dxvk.conf').resolve()),
                                     'DXVK_LOG_PATH':'private logs','PATH':'authored path'})
        self.assertEqual(inherited['DXVK_CONFIG'],'d3d9.floatEmulation = False')
        self.assertEqual(platform.launch_environment({'edition':'history'},exe,inherited),inherited)

    def test_lease_configuration_rejects_public_addresses_noncanonical_values_and_unknown_fields(self):
        good={'group':False,'local':'192.168.1.2','coordinator':'192.168.1.3','peer':'192.168.1.4'}
        self.assertEqual(network_peer_policy.configuration(good),good)
        for changed in ({**good,'peer':'8.8.8.8'},{**good,'peer':'127.0.0.1'},
                        {**good,'peer':'192.168.1.0'},{**good,'peer':'192.168.01.4'},
                        {**good,'group':'false'},{**good,'extra':'value'}):
            with self.assertRaises(ValueError):
                network_peer_policy.configuration(changed)

    def test_peer_policy_closes_confirmed_failed_worker_and_reaps_owned_files(self):
        session = network_peer_policy.Session.__new__(network_peer_policy.Session)
        session.stop, session.thread = threading.Event(), None
        session.nonce = 'a' * 32
        session.path = self.fixture.root / 'peers.ini'
        session.ready = self.fixture.root / 'peers.ready'
        session.path.write_bytes(f'nonce={session.nonce}\n'.encode('ascii'))
        session.ready.write_bytes(f'{session.nonce}\n'.encode('ascii'))
        session._publish = Mock()
        child = session.process = Mock()
        child.wait.side_effect = [TimeoutError(), 2]

        with self.assertRaises(TimeoutError):
            session.close()
        session._publish.assert_called_once_with(expired=True)
        child.close.assert_not_called()
        self.assertIs(session.process, child)
        self.assertTrue(session.path.exists())

        with self.assertRaisesRegex(RuntimeError, 'Windows-Netzhelfer'):
            session.close()
        session.close()
        child.close.assert_called_once()
        self.assertIsNone(session.process)
        self.assertFalse(session.ready.exists())
        self.assertFalse(session.path.exists())

    def make_peer_policy(self):
        session = network_peer_policy.Session.__new__(network_peer_policy.Session)
        session.stop, session.thread = threading.Event(), None
        session.error, session.process = None, None
        session.nonce = 'a' * 32
        session.folder = self.fixture.root
        session.path = session.folder / 'wfp-peers.ini'
        session.ready = session.folder / 'wfp-peers.ready'
        session.api = Mock()
        session.api.k.GetTickCount64.return_value = 100
        session.lease_expires = 100 + network_peer_policy.LEASE_MS
        session.created = 12
        session.value = dict(group=True, local='192.168.1.2', coordinator='192.168.1.3')
        return session

    def test_peer_policy_heartbeat_survives_temporary_lease_file_sharing(self):
        session = self.make_peer_policy()
        session.stop = Mock()
        session.stop.wait.side_effect = [False, True]
        replace = network_peer_policy.os.replace
        calls = []
        def replace_after_sharing(source, target):
            calls.append(target)
            if len(calls) == 1:
                raise PermissionError()
            replace(source, target)
        with patch.object(network_peer_policy.os, 'replace', side_effect=replace_after_sharing):
            session._heartbeat()
        self.assertIsNone(session.error)
        self.assertIn('expires_tick_ms=25100', session.path.read_text('ascii'))
        self.assertEqual(calls, [session.path, session.path])

    @unittest.skipUnless(os.name == 'nt', 'requires an exclusive Windows file handle')
    def test_peer_policy_retries_locked_ownership_read_while_previous_lease_is_valid(self):
        session = self.make_peer_policy()
        session._publish()
        ctypes = network_peer_policy.C
        wintypes = network_peer_policy.W
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                                        wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
        kernel.CreateFileW.restype = wintypes.HANDLE
        kernel.CloseHandle.argtypes = [wintypes.HANDLE]
        kernel.CloseHandle.restype = wintypes.BOOL
        held = kernel.CreateFileW(str(session.path), 0x80000000, 0, None, 3, 0, None)
        self.assertNotEqual(held, ctypes.c_void_p(-1).value)
        self.assertTrue(held)
        session.stop = Mock()
        waits = 0

        def wait(_seconds):
            nonlocal held, waits
            waits += 1
            if waits == 2:
                self.assertTrue(kernel.CloseHandle(held))
                held = None
                session.api.k.GetTickCount64.return_value = 1250
            return waits > 2 or session.stop.set.called

        session.stop.wait.side_effect = wait
        try:
            session._heartbeat()
        finally:
            if held:
                kernel.CloseHandle(held)
        self.assertIsNone(session.error)
        self.assertIn('expires_tick_ms=26250', session.path.read_text('ascii'))

    def test_peer_policy_survives_a_pc_that_stands_still_for_some_seconds(self):
        session = self.make_peer_policy()
        session._publish()
        session.stop = Mock()
        session.stop.wait.side_effect = [False, True]
        session.api.k.GetTickCount64.return_value = 100 + 15000
        session._heartbeat()
        self.assertIsNone(session.error)
        self.assertIn('expires_tick_ms=40100', session.path.read_text('ascii'))
        # native/standalone_peer_policy.cpp refuses a longer one.
        self.assertLess(network_peer_policy.LEASE_MS, 30000)

    def test_peer_policy_does_not_renew_after_the_previous_lease_expired(self):
        session = self.make_peer_policy()
        session._publish()
        previous = session.path.read_bytes()
        session.stop = Mock()
        session.stop.wait.side_effect = [False, True]
        session.api.k.GetTickCount64.return_value = session.lease_expires
        session._heartbeat()
        self.assertEqual(session.path.read_bytes(), previous)
        self.assertIsInstance(session.error, TimeoutError)
        session.stop.set.assert_called_once()

    def test_peer_policy_cancels_write_if_lease_expires_before_replace(self):
        session = self.make_peer_policy()
        session._publish()
        previous = session.path.read_bytes()
        session.api.k.GetTickCount64.side_effect = [25000, 25100]
        with self.assertRaises(TimeoutError):
            session._publish(renew_before=session.lease_expires)
        self.assertEqual(session.path.read_bytes(), previous)
        self.assertEqual(list(session.folder.glob('wfp-lease-*.tmp')), [])

    def test_peer_policy_recovery_checks_readiness_ownership_before_moving_lease(self):
        session = self.make_peer_policy()
        session.api.k.OpenProcess.return_value = 0
        lease = f'format=weplay-wfp-peers-v1\nnonce={session.nonce}\nparent=123\nparent_created=12\nexpires_tick_ms=0\n'
        session.path.write_bytes(lease.encode('ascii'))
        session.ready.write_bytes(('b' * 32 + '\n').encode('ascii'))
        with self.assertRaises(ValueError):
            session._recover()
        self.assertEqual(session.path.read_bytes(), lease.encode('ascii'))
        self.assertEqual(list(session.folder.glob('wfp-peers-recovered-*.ini')), [])

    def test_peer_policy_recovers_interrupted_archive_with_owned_readiness_marker(self):
        session = self.make_peer_policy()
        archive = session.folder / ('wfp-peers-recovered-' + 'c' * 32 + '.ini')
        lease = f'format=weplay-wfp-peers-v1\nnonce={session.nonce}\nparent=123\nparent_created=12\nexpires_tick_ms=0\n'
        archive.write_text(lease, encoding='ascii', newline='\n')
        session.ready.write_bytes((session.nonce + '\n').encode('ascii'))
        session._recover()
        self.assertFalse(session.ready.exists())
        self.assertEqual(archive.read_bytes(), lease.encode('ascii'))

    def test_peer_policy_keeps_unmatched_orphan_readiness(self):
        session = self.make_peer_policy()
        marker = (session.nonce + '\n').encode('ascii')
        session.ready.write_bytes(marker)
        with self.assertRaises(ValueError):
            session._recover()
        self.assertEqual(session.ready.read_bytes(), marker)

    def test_peer_policy_keeps_lease_intact_if_stale_readiness_cannot_be_removed(self):
        session = self.make_peer_policy()
        lease = f'format=weplay-wfp-peers-v1\nnonce={session.nonce}\nparent=123\nparent_created=12\nexpires_tick_ms=0\n'
        session.path.write_bytes(lease.encode('ascii'))
        session.ready.write_bytes((session.nonce + '\n').encode('ascii'))
        session.api.k.OpenProcess.return_value = 0
        with patch.object(Path, 'unlink', side_effect=PermissionError), self.assertRaises(PermissionError):
            session._recover()
        self.assertEqual(session.path.read_bytes(), lease.encode('ascii'))
        session._recover()
        self.assertFalse(session.ready.exists())

    def test_peer_policy_cannot_retire_unexpired_lease_when_owner_lookup_is_denied(self):
        session = self.make_peer_policy()
        lease = f'format=weplay-wfp-peers-v1\nnonce={session.nonce}\nparent=123\nparent_created=12\nexpires_tick_ms=5100\n'
        session.path.write_bytes(lease.encode('ascii'))
        session.ready.write_bytes((session.nonce + '\n').encode('ascii'))
        session.api.k.OpenProcess.return_value = 0
        with patch.object(network_peer_policy.C, 'get_last_error', return_value=5, create=True), \
                patch.object(network_peer_policy.C, 'set_last_error', create=True), \
                self.assertRaisesRegex(RuntimeError, 'aktiven WePlay-Netzbereich'):
            session._recover()
        self.assertEqual(session.path.read_bytes(), lease.encode('ascii'))
        self.assertTrue(session.ready.exists())
        with patch.object(network_peer_policy.C, 'get_last_error', return_value=87, create=True), \
                patch.object(network_peer_policy.C, 'set_last_error', create=True):
            session._recover()
        self.assertFalse(session.path.exists())
        self.assertFalse(session.ready.exists())

    def test_peer_policy_reaps_helper_when_lease_cannot_be_expired_explicitly(self):
        session = self.make_peer_policy()
        session.path.write_bytes(f'nonce={session.nonce}\n'.encode('ascii'))
        session.ready.write_bytes(f'{session.nonce}\n'.encode('ascii'))
        child = session.process = Mock(wait=Mock(return_value=0))
        session._publish = Mock(side_effect=PermissionError())
        session.close()  # the helper ended by the short expiry and nothing is left: no error after a finished match
        self.assertEqual(session._publish.call_count, 5)
        self.assertGreater(child.wait.call_args.kwargs['timeout'], network_peer_policy.LEASE_MS / 1000)
        child.close.assert_called_once()
        self.assertIsNone(session.process)
        self.assertFalse(session.path.exists())
        self.assertFalse(session.ready.exists())

    def test_peer_policy_still_reports_a_lease_that_was_not_closed(self):
        for error, process, nonce in ((PermissionError(), None, 'own'), (PermissionError(), 0, 'foreign'),
                                      (ValueError(), 0, 'own'), (OSError(28, 'full'), 0, 'own')):
            with self.subTest(error=type(error).__name__, process=process, nonce=nonce):
                session = self.make_peer_policy()
                session.path.write_bytes(f'nonce={session.nonce}\n'.encode('ascii'))
                session.process = None if process is None else Mock(wait=Mock(return_value=process))
                def publish(expired, error=error, session=session, nonce=nonce):
                    if nonce == 'foreign': session.path.write_bytes(b'nonce=another\n')
                    raise error
                session._publish = publish
                with self.assertRaises(type(error)):
                    session.close()
                session.path.unlink(missing_ok=True)

    def test_desktop_repair_preserves_portable_progress_and_refuses_to_replace_a_newer_target_save(self):
        import desktop_backend
        root=self.prepare();f=self.fixture
        save=platform.options_path(root).parent/'Saves/progress.s7s';save.parent.mkdir();save.write_bytes(b'current progress')
        fresh=f.root/'Fresh';fresh.mkdir()
        target=fresh/'LocalData/ProfileRoot/THE SETTLERS 7 - History Edition/Saves/progress.s7s'
        dummy=SimpleNamespace(emit=lambda *a,**k:None)
        dummy.preference_bytes=lambda old:desktop_backend.Desktop.preference_bytes(dummy,old)
        desktop_backend.Desktop.transfer_preferences(dummy,root,fresh)
        self.assertEqual(target.read_bytes(),b'current progress')
        target.write_bytes(b'newer independently created progress')
        with self.assertRaises(ValueError):desktop_backend.Desktop.transfer_preferences(dummy,root,fresh)
        self.assertEqual(target.read_bytes(),b'newer independently created progress')


if __name__=='__main__':unittest.main()
