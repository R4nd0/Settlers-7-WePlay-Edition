"""Read-only Windows API/validation tests; never change machine security policy."""
import ctypes
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
import winreg
from unittest.mock import Mock,patch

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/installer'))
import windows_system
from lan_interfaces import parse_interfaces

HELPER=os.environ.get('S7_WINDOWS_HELPER','')

def policies():
    result=[]
    for hive in (winreg.HKEY_CURRENT_USER,winreg.HKEY_LOCAL_MACHINE):
        for key,names in [('SOFTWARE\\Microsoft\\PowerShell\\1\\ShellIds\\Microsoft.PowerShell',('ExecutionPolicy',)),
                          ('SOFTWARE\\Policies\\Microsoft\\Windows\\PowerShell',('ExecutionPolicy','EnableScripts'))]:
            for name in names:
                try:
                    with winreg.OpenKey(hive,key) as handle:value=winreg.QueryValueEx(handle,name)
                except FileNotFoundError:value=None
                result.append(value)
    return result

@unittest.skipUnless(os.name=='nt' and HELPER,'opt-in compiled Windows API helper')
class WindowsHelperTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory(dir=ROOT/'work/test-temp',prefix='Windows helper paths ')
        self.addCleanup(self.temp.cleanup);self.root=Path(self.temp.name)
        for name in ('Base/Bin/Settlers7R.exe','Runtime/dotnet/dotnet.exe','Runtime/python/python.exe','Runtime/easytier/easytier-core.exe'):
            path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(b'MZ benign unexecuted fixture')
        (self.root/'compatibility.json').write_text('{"format":"s7-content-v1"}',encoding='utf-8')
        self.environment=dict(os.environ,PSExecutionPolicyPreference='Restricted')
        self.before=policies();self.addCleanup(lambda:self.assertEqual(policies(),self.before))

    def run_helper(self,*args,success=True):
        result=subprocess.run([HELPER,*map(str,args)],env=self.environment,capture_output=True,timeout=15)
        if success:self.assertEqual(result.returncode,0,result.stderr)
        else:self.assertNotEqual(result.returncode,0)
        return result

    def test_interfaces_use_windows_api_with_inherited_restricted_script_policy(self):
        result=self.run_helper('interfaces');rows=json.loads(result.stdout)
        self.assertIsInstance(rows,list)
        for row in rows:self.assertEqual(set(row),{'address','prefix_length','name','default_route'})
        self.assertTrue(parse_interfaces(result.stdout))

    def test_processes_are_structured_and_do_not_return_command_lines(self):
        result=self.run_helper('processes');rows=json.loads(result.stdout)
        self.assertTrue(any(row['pid']==os.getpid() for row in rows),'read-only helper sees its Python caller')
        for row in rows:
            self.assertEqual(set(row),{'pid','name','path','s7_service'})
            self.assertIsInstance(row['pid'],int);self.assertIsInstance(row['s7_service'],bool)

    def test_lan_plan_has_only_six_owned_local_subnet_rules_for_every_profile_and_any_port(self):
        rows=json.loads(self.run_helper('plan-lan',self.root,'apply').stdout)
        self.assertEqual(len(rows),6)
        for row in rows:
            self.assertTrue(row['Name'].startswith('S7LAN-'))
            # Every network profile (many home networks are "public" to Windows) and no port: a listener of the
            # program on any port finds its rule. The remote scope stays the local subnet.
            self.assertEqual(row['Profiles'],0x7fffffff);self.assertEqual(row['Remote'],'LocalSubnet')
            self.assertIsNone(row['Port']);self.assertEqual(row['Local'],'*');self.assertIsNone(row['Interface'])
            self.assertIn(row['Protocol'],(6,17));self.assertTrue(Path(row['Program']).is_relative_to(self.root))
        self.assertFalse((self.root/'LocalData').exists())

    def test_the_launchers_own_python_gets_a_standing_rule_only_when_it_is_this_copys_interpreter(self):
        # The launcher's backend searches the LAN and accepts LAN lobbies in its own process: it is the Python of
        # the app package, another file than the copy's Python that rule 2 names.
        own=self.root/'Runtime/python/python.exe'
        app=self.root.parent/(self.root.name+' app')/'Package/Runtime/python/python.exe'
        app.parent.mkdir(parents=True);self.addCleanup(shutil.rmtree,app.parents[3],True)
        shutil.copyfile(own,app)
        rows=json.loads(self.run_helper('plan-lan',self.root,'apply','listener',app).stdout)
        self.assertEqual(len(rows),8)
        launcher=[row for row in rows if '-3-' in row['Name']]
        self.assertEqual(sorted(row['Protocol'] for row in launcher),[6,17])
        for row in launcher:
            self.assertEqual((Path(row['Program']),row['Profiles'],row['Remote'],row['Port'],row['Install']),
                             (app,0x7fffffff,'LocalSubnet',None,True))
        # The copy's own interpreter needs no second rule; removal takes the rule by its name, without a program.
        self.assertEqual(len(json.loads(self.run_helper('plan-lan',self.root,'apply','listener',own).stdout)),6)
        rows=json.loads(self.run_helper('plan-lan',self.root,'remove').stdout)
        self.assertEqual([(row['Program'],row['Install']) for row in rows if '-3-' in row['Name']],[('',False)]*2)
        # Never another program: other bytes, another name, a missing file, a stray argument.
        app.write_bytes(own.read_bytes()+b'x')
        self.run_helper('plan-lan',self.root,'apply','listener',app,success=False)
        renamed=app.with_name('pythonw.exe');shutil.copyfile(own,renamed)
        self.run_helper('plan-lan',self.root,'apply','listener',renamed,success=False)
        self.run_helper('plan-lan',self.root,'apply','listener',app.with_name('missing')/'python.exe',success=False)
        self.run_helper('plan-lan',self.root,'apply','program',own,success=False)
        self.run_helper('plan-lan',self.root,'apply','listener',success=False)

    def test_internet_removal_uses_only_exact_owned_rule_names(self):
        key='a'*32;rows=json.loads(self.run_helper('plan-internet',self.root,key,'remove').stdout)
        self.assertEqual(len(rows),8)
        self.assertTrue(all(row['Name'].startswith('S7ET-'+key+'-') for row in rows))

    def test_crossplay_plan_only_opens_python_broker_and_owned_easytier_core(self):
        key='a'*32;rows=json.loads(self.run_helper('plan-internet',self.root,key,'remove','crossplay').stdout)
        # Eight rules as before and the removal-only name of the lobby listener's own rule.
        self.assertEqual(len(rows),9)
        self.assertEqual([row['Name'] for row in rows if 'listener' in row['Name']],['S7ET-'+key+'-listener-TCP'])
        admitted=[row for row in rows if row['Install'] and '-core-' not in row['Name']]
        self.assertEqual(len(admitted),1)
        self.assertEqual(admitted[0]['Name'],'S7ET-'+key+'-2-TCP')
        self.assertEqual(admitted[0]['Port'],'9113')
        self.assertEqual(Path(admitted[0]['Program']),self.root/'Runtime/python/python.exe')
        capabilities=json.loads(self.run_helper('capabilities').stdout)
        self.assertEqual(capabilities['crossplay_firewall'],1)
        self.assertEqual(capabilities['internet_firewall'],3)
        self.assertEqual(capabilities['network_rules'],3)

    def test_the_sweep_plan_names_only_own_rules_and_reads_without_changing_anything(self):
        rows=json.loads(self.run_helper('plan-sweep').stdout)
        self.assertIsInstance(rows,list)
        for name in rows:
            self.assertRegex(name,r'\A(S7LAN-[0-9A-F]{16}-[0-3]-(TCP|UDP)|S7ET-[0-9a-f]{32}-([0-2]|core|listener)-(TCP|UDP))\Z')
        self.assertEqual(json.loads(self.run_helper('plan-sweep').stdout),rows)
        for wrong in (('plan-sweep','all'),('firewall-sweep','S7LAN-'),('plan-sweep',self.root)):
            self.run_helper(*wrong,success=False)

    def test_prepare_plans_only_the_two_rules_of_easytier_core_and_needs_no_adapter(self):
        key='a'*32
        for scope in ((),('crossplay',)):
            rows=json.loads(self.run_helper('plan-internet',self.root,key,'prepare',*scope).stdout)
            self.assertEqual([(row['Name'],row['Protocol'],row['Port'],row['Install']) for row in rows],
                             [('S7ET-'+key+'-core-TCP',6,'11010',True),('S7ET-'+key+'-core-UDP',17,None,True)])
            for row in rows:
                self.assertEqual(Path(row['Program']),self.root/'Runtime/easytier/easytier-core.exe')
                self.assertIsNone(row['Interface'])
        # The same names are in the removal plan, so the room's normal cleanup takes them away again.
        removal={row['Name'] for row in json.loads(self.run_helper('plan-internet',self.root,key,'remove').stdout)}
        self.assertTrue({'S7ET-'+key+'-core-TCP','S7ET-'+key+'-core-UDP'}<=removal)
        for wrong in (('prepare','10.203.77.1','WePlay-12345678'),('prepare','listener',self.root/'Runtime/python/python.exe','crossplay'),
                      ('prepared',),('prepare','crossplay','crossplay')):
            self.run_helper('plan-internet',self.root,key,*wrong,success=False)

    def test_the_lobby_listener_gets_a_rule_only_when_it_is_this_copys_interpreter_byte_for_byte(self):
        key='a'*32
        own=self.root/'Runtime/python/python.exe'
        app=self.root.parent/(self.root.name+' app')/'Package/Runtime/python/python.exe'
        app.parent.mkdir(parents=True);self.addCleanup(shutil.rmtree,app.parents[3],True)
        shutil.copyfile(own,app)
        rows=json.loads(self.run_helper('plan-internet',self.root,key,'remove','listener',app,'crossplay').stdout)
        listener=[row for row in rows if row['Name']=='S7ET-'+key+'-listener-TCP']
        self.assertEqual(len(listener),1)
        self.assertEqual((Path(listener[0]['Program']),listener[0]['Protocol'],listener[0]['Port']),(app,6,'9113'))
        # The copy's own python.exe is rule 2 already: no second rule for it.
        rows=json.loads(self.run_helper('plan-internet',self.root,key,'remove','listener',own,'crossplay').stdout)
        self.assertEqual([row['Name'] for row in rows if 'listener' in row['Name']],[])
        # Another program, other bytes, a missing file, or a room that is not a crossplay room: refused.
        app.write_bytes(b'MZ another program')
        self.run_helper('plan-internet',self.root,key,'remove','listener',app,'crossplay',success=False)
        shutil.copyfile(own,app)
        renamed=app.with_name('pythonw.exe');shutil.copyfile(own,renamed)
        self.run_helper('plan-internet',self.root,key,'remove','listener',renamed,'crossplay',success=False)
        self.run_helper('plan-internet',self.root,key,'remove','listener',app.with_name('missing')/'python.exe','crossplay',success=False)
        self.run_helper('plan-internet',self.root,key,'remove','listener',app,success=False)
        self.run_helper('plan-internet',self.root,key,'remove','listener','crossplay',success=False)

    def test_crossplay_gold_root_requires_real_pinned_executable_and_portable_descriptor(self):
        exe=self.root/'Data/Base/_Dbg/Bin/Release/Settlers7R.exe';exe.parent.mkdir(parents=True)
        exe.write_bytes(b'MZ benign unexecuted fixture')
        (self.root/'gold-install.json').write_text('{"format":"weplay-gold-install-v1","platform_independent":true}')
        descriptor=self.root/'Launcher/platform-standalone.json';descriptor.parent.mkdir()
        descriptor.write_text('{"format":"weplay-platform-independent-v1","edition":"gold"}')
        self.run_helper('plan-internet',self.root,'a'*32,'remove','crossplay',success=False)
        # The standing rules are refused for it as well: a Gold copy is its pinned game or nothing.
        self.run_helper('plan-lan',self.root,'apply',success=False)
        original=os.environ.get('S7_GOLD_PREPARED_EXE')
        if original:
            shutil.copyfile(original,exe)
            rows=json.loads(self.run_helper('plan-internet',self.root,'a'*32,'remove','crossplay').stdout)
            self.assertTrue(all(Path(row['Program'])==exe for row in rows if '-0-' in row['Name']))
            self.assertTrue(all(not row['Install'] for row in rows if '-0-' in row['Name']))
            # The standing rules of a Gold copy: only its game listens, neither a LAN service nor a LAN hub.
            rows=json.loads(self.run_helper('plan-lan',self.root,'apply').stdout)
            self.assertEqual([(row['Name'][23],row['Install']) for row in rows],
                             [('0',True),('0',True),('1',False),('1',False),('2',False),('2',False)])
            self.assertTrue(all(Path(row['Program'])==exe for row in rows if row['Install']))
            descriptor.write_text('{"format":"weplay-platform-independent-v1","edition":"history"}')
            self.run_helper('plan-internet',self.root,'a'*32,'remove','crossplay',success=False)

    def test_crossplay_scope_accepts_no_arbitrary_port_or_unknown_flag(self):
        for suffix in ('9114','crossplay=true','Crossplay'):
            self.run_helper('plan-internet',self.root,'a'*32,'remove',suffix,success=False)

    def test_bad_network_parameters_and_nonexistent_overlay_fail_before_elevation(self):
        for key,address,name in [('not-a-key','10.203.77.1','WePlay-12345678'),
                                 ('a'*32,'8.8.8.8','WePlay-12345678'),
                                 ('a'*32,'10.203.77.1','Ethernet'),
                                 ('a'*32,'10.203.77.1','WePlay-12345678')]:
            with self.subTest(key=key,address=address,name=name):
                self.run_helper('plan-internet',self.root,key,'apply',address,name,success=False)

    def test_no_generic_command_or_arbitrary_firewall_prefix_is_accepted(self):
        for args in [('execute','cmd.exe'),('inspect-firewall','*'),('plan-lan',str(self.root),'shell'),
                     ('plan-lan',str(self.root)+':stream','apply')]:
            self.run_helper(*args,success=False)

    def test_direct_process_name_guard_works_without_any_helper_or_shell(self):
        self.assertIn('python.exe',windows_system.process_names())

    def test_python_helper_launch_rejects_external_clr_hooks_without_mutating_parent_environment(self):
        with patch.dict(os.environ,{'DOTNET_STARTUP_HOOKS':'untrusted','CORECLR_ENABLE_PROFILING':'1','COMPlus_test':'untrusted',
                                    'PATH':'untrusted','PSExecutionPolicyPreference':'Restricted'}), \
                patch.object(windows_system.subprocess,'run',return_value=Mock(returncode=0,stdout=b'[]')) as run:
            windows_system.command('interfaces')
            environment=run.call_args.kwargs['env']
            self.assertFalse(any(key.upper().startswith(('DOTNET_','CORECLR_','COR_','COMPLUS_')) for key in environment))
            self.assertNotIn('untrusted',environment['PATH'])
            self.assertEqual({key.upper():value for key,value in environment.items()}['PSEXECUTIONPOLICYPREFERENCE'],'Restricted')
            self.assertEqual(os.environ['DOTNET_STARTUP_HOOKS'],'untrusted')

if __name__=='__main__':unittest.main()
