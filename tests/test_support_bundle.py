"""The launcher's support package collects recent game files without changing them."""
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import time
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools/installer'))
import desktop_backend as backend

LOG='THE SETTLERS 7 - History Edition_AGame_2026-12-06_16-16-02.log'


class SupportBundleTests(unittest.TestCase):
    def setUp(self):
        self.root=Path(tempfile.mkdtemp());self.addCleanup(shutil.rmtree,self.root,True)
        self.profile=self.root/'LocalData/ProfileRoot/THE SETTLERS 7 - History Edition'
        self.now=time.time()

    def write(self,relative,data,age=0):
        path=self.profile/relative
        path.parent.mkdir(parents=True,exist_ok=True)
        path.write_bytes(data)
        os.utime(path,(self.now-age,self.now-age))
        return path

    def test_recent_files_are_chosen_by_kind_and_age(self):
        self.write('Logfiles/'+LOG,b'Loading map: Maps\\Skirmish\\x\r\n')
        self.write('Logfiles/THE SETTLERS 7 - History Edition_AGame_2026-11-01_10-00-00.log',b'old',age=30*86400)
        self.write('Logfiles/notes.txt',b'not a game log')
        self.write('Minidumps/Settlers7_AGame_2026-12-06_16-19-32.dmp',b'MDMP')
        self.write('Savegames/DESYNCSAVE.s7s',b'desync')
        self.write('Savegames/s1001.s7s',b'ordinary save stays private')
        for index in range(6):
            self.write(f'Replays/settlers7_2026-12-06_16-{index:02d}-00.rpl',b'replay',age=index)
        entries,skipped=backend.collect_support_files(self.profile,now=self.now)
        names=[name for name,_,_ in entries]
        self.assertEqual(names[:3],['Logfiles/'+LOG,'Minidumps/Settlers7_AGame_2026-12-06_16-19-32.dmp','Savegames/DESYNCSAVE.s7s'])
        self.assertEqual([name for name in names if name.startswith('Replays/')],
                         [f'Replays/settlers7_2026-12-06_16-{index:02d}-00.rpl' for index in range(4)])
        self.assertNotIn('Savegames/s1001.s7s',names)
        self.assertEqual(skipped,[])

    def test_logs_lose_windows_account_and_computer_names(self):
        data=(b'The current directory is "C:\\Users\\Alice Example\\Games\\S7".\r\n'
              b'Host PC-ALICE ready, user alice.\r\n')
        with patch.dict(os.environ,{'USERNAME':'alice','COMPUTERNAME':'PC-ALICE'}):
            redacted=backend.redact_log(data)
        self.assertNotIn(b'Alice',redacted);self.assertNotIn(b'alice',redacted)
        self.assertNotIn(b'PC-ALICE',redacted)
        self.assertIn(b'C:\\Users\\<user>\\Games\\S7',redacted)
        self.assertIn(b'<pc>',redacted)

    def test_large_log_keeps_its_tail_and_budget_skips_the_rest(self):
        self.write('Logfiles/'+LOG,b'A'*(600*1024)+b'\r\nCRASH TAIL\r\n')
        self.write('Replays/settlers7_2026-12-06_16-30-00.rpl',os.urandom(64*1024))
        entries,skipped=backend.collect_support_files(self.profile,now=self.now,budget=32*1024)
        self.assertEqual(len(entries),1)
        self.assertTrue(entries[0][1].endswith(b'CRASH TAIL\r\n'))
        self.assertEqual(len(entries[0][1]),512*1024)
        self.assertEqual(skipped,[{'file':'Replays/settlers7_2026-12-06_16-30-00.rpl','reason':'size_budget'}])

    def test_bundle_is_written_to_state_with_manifest(self):
        self.write('Logfiles/'+LOG,b'log')
        self.write('Savegames/DESYNCSAVE.s7s',b'desync')
        desktop=backend.Desktop.__new__(backend.Desktop)
        desktop.state=self.root/'State';desktop.state.mkdir()
        with patch.object(backend.Desktop,'installed',return_value={'renderer_policy':'native'}), \
                patch.object(backend.Desktop,'game',return_value=self.root), \
                patch.object(backend.Desktop,'is_gold',return_value=False):
            result=desktop.support_bundle()
        self.assertEqual(result['files'],2);self.assertEqual(result['profile'],'ok')
        with zipfile.ZipFile(result['path']) as archive:
            names=archive.namelist()
            manifest=json.loads(archive.read('support-manifest.json'))
            self.assertEqual(archive.read('game/Savegames/DESYNCSAVE.s7s'),b'desync')
        self.assertEqual(names,['support-manifest.json','game/Logfiles/'+LOG,'game/Savegames/DESYNCSAVE.s7s'])
        self.assertEqual(manifest['format'],'s7-support-bundle-v1')
        self.assertEqual(list(desktop.state.iterdir()),[desktop.state/backend.SUPPORT_BUNDLE])

    def local(self,name,data):
        path=self.root/'LocalData'/name
        path.parent.mkdir(parents=True,exist_ok=True)
        path.write_bytes(data)
        return path

    def test_weplay_diagnostics_keep_codes_only(self):
        self.local('weplay-online.jsonl',
                   b'{"time":"2026-12-20T20:41:18.658+00:00","kind":"lobby","t":"launched","slot":2}\n'
                   b'{"time":"2026-12-20T20:41:19.000+00:00","kind":"session","state":"in_lobby","title":"Alice game","token":"secret"}\n'
                   b'{"kind":"note","code":"has space inside"}\nnot json\n')
        self.local('native-status.txt',b'local-network-startup-enabled\r\nC:\\Users\\Alice\\x\r\nlocal-command-offset-unknown-latency-default\r\n')
        self.local('graphics-choice.json',json.dumps({'format':'s7-graphics-choice-v1','choice':'Alice GPU 9000',
            'extended_detail':True,'detail_level':5,'ultra_shadows':True,'link_shadow_range':True,
            'display':{'device':'\\\\.\\DISPLAY3','width':2560,'height':1440,'mode':'borderless'},
            'native_graphics':{'render_scale':100,'improved_water':False},'on12':{'upscale':'native'}}).encode())
        self.local('graphics-quality.json',json.dumps({'ShaderQuality':2,'ObjectQuality':2,'SSAO':1}).encode())
        self.write('Options.ini',b'[Quality]\r\nObjectQuality = 2\r\nScreenWidth = 2560\r\n[Effects]\r\nSSAO = 1\r\n[Sound]\r\nVolume = 3\r\n')
        entries=dict((name,data) for name,data,_ in backend.collect_local_diagnostics(self.root,self.profile))
        self.assertEqual(sorted(entries),['weplay/graphics-summary.json','weplay/native-status.txt','weplay/weplay-online.jsonl'])
        online=entries['weplay/weplay-online.jsonl'].decode().splitlines()
        self.assertEqual(json.loads(online[0]),{'time':'2026-12-20T20:41:18.658+00:00','kind':'lobby','t':'launched','slot':2})
        self.assertEqual(json.loads(online[1]),{'time':'2026-12-20T20:41:19.000+00:00','kind':'session','state':'in_lobby'})
        self.assertEqual(json.loads(online[2]),{'kind':'note'})
        self.assertEqual(len(online),3)
        self.assertEqual(entries['weplay/native-status.txt'],b'local-network-startup-enabled\nlocal-command-offset-unknown-latency-default\n')
        summary=json.loads(entries['weplay/graphics-summary.json'])
        self.assertEqual(summary['choice']['detail_level'],5)
        self.assertTrue(summary['choice']['ultra_shadows']);self.assertTrue(summary['choice']['gpu_selected'])
        self.assertEqual(summary['choice']['display'],{'width':2560,'height':1440,'mode':'borderless'})
        self.assertEqual(summary['choice']['native_graphics'],{'render_scale':100,'improved_water':False})
        self.assertEqual(summary['quality'],{'ShaderQuality':2,'ObjectQuality':2,'SSAO':1})
        self.assertEqual(summary['options_ini'],{'quality':{'ObjectQuality':2,'ScreenWidth':2560},'effects':{'SSAO':1}})
        text=b''.join(entries.values())
        for private in (b'Alice',b'secret',b'DISPLAY3',b'Users'):self.assertNotIn(private,text)

    def test_bundle_carries_weplay_diagnostics_beside_game_files(self):
        self.write('Logfiles/'+LOG,b'log')
        self.local('native-status.txt',b'local-network-startup-enabled\n')
        desktop=backend.Desktop.__new__(backend.Desktop)
        desktop.state=self.root/'State';desktop.state.mkdir()
        with patch.object(backend.Desktop,'installed',return_value={'renderer_policy':'native'}), \
                patch.object(backend.Desktop,'game',return_value=self.root), \
                patch.object(backend.Desktop,'is_gold',return_value=False):
            result=desktop.support_bundle()
        with zipfile.ZipFile(result['path']) as archive:
            names=archive.namelist()
            manifest=json.loads(archive.read('support-manifest.json'))
        self.assertEqual(names,['support-manifest.json','game/Logfiles/'+LOG,'weplay/native-status.txt'])
        self.assertEqual(manifest['weplay_diagnostics'],'ok')

    def test_bundle_without_installation_still_contains_a_manifest(self):
        desktop=backend.Desktop.__new__(backend.Desktop)
        desktop.state=self.root/'State';desktop.state.mkdir()
        with patch.object(backend.Desktop,'installed',return_value=None):
            result=desktop.support_bundle()
        self.assertEqual((result['files'],result['profile']),(0,'not_available'))
        with zipfile.ZipFile(result['path']) as archive:
            self.assertEqual(archive.namelist(),['support-manifest.json'])

    CRASH=(b'Loading map: Maps\\Menu\\x using template (none)\r\n'
           b'[ 2026/12/06 16:18:33: 332 ]Player 1 initialized in state engine!\r\n'
           b'[ 2026/12/06 16:18:33: 332 ]Player 4 initialized in state engine!\r\n'
           b'Loading map: Maps\\Skirmish\\s05_m03_Throne_of_Tandria using template (none)\r\nOnFirstFrame\r\n'
           b'Disconnected from Ubi-Authentication-Client\r\n'
           b'[ 2026/12/06 16:19:32 ] ERROR: Exception 0xc0000005 at 0x00cb92c2!\r\n'
           b'  Unknown (time stamp 0x00000000) caused an access violation exception in\r\n'
           b'  module Settlers7R.exe (time stamp 0x5d1b15c1, base address 0x00400000) at 0023:00cb92c2.\r\n'
           b'  Read from location 0x00000004 caused an access violation.\r\n'
           b'    0023:00cb92c2  0x00EEF890 0x06180108 0x06180AD8 0x001AF394  Settlers7R+9147074  C:\\Users\\Alice\\S7\\Settlers7R.exe\r\n'
           b'    0023:00ca0222  0x001AF388 0x19D51A74 0x0000001E 0x00000000  Settlers7R+9044514  C:\\Users\\Alice\\S7\\Settlers7R.exe\r\n')

    def test_crash_session_is_summarised_without_paths(self):
        session=backend.game_session(self.CRASH,LOG)
        self.assertEqual(session['started_local'],'2026-12-06T16:16:02')
        self.assertEqual((session['map'],session['players'],session['end']),('s05_m03_Throne_of_Tandria',2,'crash'))
        self.assertTrue(session['network_disconnect']);self.assertTrue(session['reached_first_frame'])
        self.assertEqual(session['exception'],{'code':'0xc0000005','address':'0x00cb92c2','module':'Settlers7R.exe',
            'access':'read','target':'0x00000004','frames':['Settlers7R+9147074','Settlers7R+9044514']})
        self.assertNotIn('Alice',json.dumps(session))

    def test_clean_session_and_recent_desync_and_dumps(self):
        self.write('Logfiles/'+LOG,b'Loading map: Maps\\Skirmish\\m1\r\nShutDown Network Engine.\r\n')
        self.write('Savegames/DESYNCSAVE.s7s',b'x')
        self.write('Minidumps/a.dmp',b'x');self.write('Minidumps/old.dmp',b'x',age=30*86400)
        report=backend.recent_game_issues(self.profile,now=self.now)
        self.assertEqual(report['sessions'][0]['end'],'clean')
        self.assertEqual(report['sessions'][0]['map'],'m1')
        self.assertIsNotNone(report['desync_save_utc'])
        self.assertEqual(report['crash_dumps_7d'],1)

    def test_environment_probes_fail_independently(self):
        desktop=backend.Desktop.__new__(backend.Desktop)
        with patch.object(backend,'filter_service',return_value='stopped'), \
                patch.object(backend,'security_products',side_effect=backend.subprocess.TimeoutExpired('x',1)), \
                patch.object(backend,'install_location',return_value={'linked_folder':True}), \
                patch.object(backend,'isolation_check',return_value={'status':'failed','windows_code':13}):
            value=desktop.environment_report(self.root)
        self.assertEqual(value['filter_service'],'stopped')
        self.assertEqual(value['security_products'],'unreadable')
        self.assertEqual(value['install_location'],{'linked_folder':True})
        self.assertEqual(value['network_isolation'],{'status':'failed','windows_code':13})
        self.assertNotIn('install_location',desktop.environment_report(None))

    def test_read_only_dispatch_needs_no_game_lock(self):
        desktop=backend.Desktop.__new__(backend.Desktop)
        with patch.object(backend.Desktop,'support_bundle',return_value={'path':'x'}) as bundle:
            result=backend.dispatch(desktop,{'format':backend.REQUEST,'action':'support-bundle','data':{}})
        self.assertEqual(result,{'path':'x'});bundle.assert_called_once_with()


if __name__=='__main__':
    unittest.main()
