"""Updater trust/lifecycle checks; invented executables are never executed."""
import base64
import ctypes
from ctypes import wintypes
import hashlib
import json
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import Mock,patch

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/installer'))
import update_client as client


def other_signature(value):
    """Always a different one: a real signature starts with A itself for about one fixture key in fifty."""
    return ('B' if value[0]=='A' else 'A')+value[1:]


@unittest.skipUnless(os.name=='nt','CNG signing/DPAPI and Windows update handoff')
class UpdateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        base=ROOT/'work/test-temp';base.mkdir(parents=True,exist_ok=True)
        cls.shared=tempfile.TemporaryDirectory(prefix='update-sign-fixture-',dir=base)
        cls.shared_path=Path(cls.shared.name);cls.private=cls.shared_path/'fixture.dpapi';cls.public=cls.shared_path/'key.json'
        created=subprocess.run(['powershell.exe','-NoProfile','-NonInteractive','-File',str(ROOT/'tools/updates/sign_manifest.ps1'),
            '-Action','CreateKey','-KeyPath',str(cls.private),'-PublicPath',str(cls.public)],capture_output=True,text=True)
        if created.returncode:raise AssertionError('Temporary fixture signing key could not be created.')
        cls.pin=client.public_key(cls.public)

    @classmethod
    def tearDownClass(cls):cls.shared.cleanup()

    def setUp(self):
        self.temporary=tempfile.TemporaryDirectory(prefix='update-case-',dir=ROOT/'work/test-temp');self.addCleanup(self.temporary.cleanup)
        self.root=Path(self.temporary.name);self.app=self.root/'App';self.app.mkdir()
        (self.app/'desktop-release.json').write_bytes(client.canonical({'version':'2.0.0-rc3.4','update_sequence':1,'update_channel':'preview'}))
        (self.app/'State').mkdir();(self.app/'State/keep.json').write_bytes(b'private preferences fixture')
        (self.app/'Instances').mkdir();(self.app/'Instances/keep.s7local').write_bytes(b'opaque save fixture')
        self.setup=b'MZ invented setup fixture - must never be executed'
        self.patch=patch.object(client,'public_key',return_value=self.pin);self.patch.start();self.addCleanup(self.patch.stop)
        # A WePlay window open on the test PC is not part of the fixture.
        self.others=patch.object(client,'running_processes',return_value=[]).start();self.addCleanup(patch.stopall)

    def value(self,sequence=2):
        return {'format':'weplay-update-v1','repository':client.REPOSITORY,'channel':'preview','sequence':sequence,
                'version':'2.0.0-rc3.'+str(sequence+3),'tag':'weplay-test-'+str(sequence),'notes':'A useful update.',
                'setup':{'name':'Setup.exe','url':'https://github.com/'+client.REPOSITORY+'/releases/download/weplay-test-'+str(sequence)+'/Setup.exe',
                         'size':len(self.setup),'sha256':hashlib.sha256(self.setup).hexdigest()}}

    def signed(self,value=None,payload=None):
        payload=payload if payload is not None else client.canonical(value or self.value())
        path=self.root/'payload.json';path.write_bytes(payload)
        result=subprocess.run(['powershell.exe','-NoProfile','-NonInteractive','-File',str(ROOT/'tools/updates/sign_manifest.ps1'),
            '-Action','Sign','-KeyPath',str(self.private),'-PayloadPath',str(path)],capture_output=True,text=True)
        self.assertEqual(result.returncode,0,'fixture signing must succeed')
        return client.canonical({'format':'weplay-signed-update-v1','key_id':self.pin['key_id'],
               'payload':base64.urlsafe_b64encode(payload).decode().rstrip('='),'signature':result.stdout.strip()})

    def fetcher(self,envelope):
        value=client.verify(envelope)
        def fetch(url,limit,**kwargs):
            if url==client.RELEASES:
                return json.dumps([{'draft':False,'prerelease':True,'tag_name':value['tag'],'assets':[
                    {'name':client.MANIFEST,'browser_download_url':'https://github.com/'+client.REPOSITORY+'/releases/download/'+value['tag']+'/'+client.MANIFEST}]}]).encode()
            if url.endswith('/'+client.MANIFEST):return envelope
            self.assertEqual(url,value['setup']['url']);Path(kwargs['destination']).write_bytes(self.setup)
            return len(self.setup),hashlib.sha256(self.setup).hexdigest()
        return fetch

    def processes(self,pid):
        return {'pid':pid,'path':str(self.app/('Package/Runtime/python/python.exe' if pid==os.getpid() else 'S7Launcher.exe')),'started_ticks':111}

    def prepare(self,envelope):
        fetch=self.fetcher(envelope);client.check(self.app,fetch=fetch)
        return client.prepare(self.app,os.getppid(),111,fetch=fetch,process_reader=self.processes)

    def test_cng_signature_and_standard_library_verifier_agree(self):
        raw=self.signed();self.assertEqual(client.verify(raw),self.value())
        envelope=json.loads(raw);envelope['signature']=other_signature(envelope['signature'])
        with self.assertRaisesRegex(client.UpdateError,'signature'):client.verify(client.canonical(envelope))

    def test_maintainer_tool_signs_only_and_returns_reviewable_publish_arguments(self):
        spec=importlib.util.spec_from_file_location('weplay_release_fixture',ROOT/'tools/updates/build_release.py')
        module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
        setup=self.root/'Setup.exe';setup.write_bytes(self.setup);output=self.root/'weplay-update.json'
        import release_policy
        with self.assertRaisesRegex(ValueError,'matching build receipt'):
            module.build(setup,output,version='2.0.0-'+self.value()['tag'],sequence=2,tag=self.value()['tag'],key_path=self.private)
        setup.with_suffix('.release.json').write_text(json.dumps({'format':'weplay-main-package-release-v1',
            'platform_isolation':release_policy.CONTRACT,'setup_sha256':hashlib.sha256(self.setup).hexdigest(),'setup_bytes':len(self.setup),
            'version':self.value()['tag'],'update_sequence':2,'update_channel':'preview'}))
        # The installed launcher reports what is in the receipt; other numbers would be offered again and again.
        for changed in (dict(sequence=3),dict(tag='weplay-test-3'),dict(channel='stable'),dict(version='2.0.0-rc9.9')):
            target=output if changed.get('channel')!='stable' else self.root/client.STABLE_MANIFEST
            with self.subTest(changed=changed),self.assertRaises(ValueError):
                module.build(setup,target,**{**dict(version='2.0.0-'+self.value()['tag'],sequence=2,tag=self.value()['tag'],key_path=self.private),**changed})
            self.assertFalse(target.exists())
        result=module.build(setup,output,version='2.0.0-'+self.value()['tag'],sequence=2,tag=self.value()['tag'],notes='Fixture notes',key_path=self.private)
        self.assertEqual(client.verify(output.read_bytes())['setup']['sha256'],hashlib.sha256(self.setup).hexdigest())
        legacy=client.verify(output.read_bytes())
        isolated=client.verify(Path(result['isolated_manifest']).read_bytes())
        self.assertEqual(set(legacy),{'format','repository','channel','sequence','version','tag','notes','setup'})
        self.assertEqual(isolated['platform_isolation'],release_policy.CONTRACT)
        self.assertEqual(legacy['setup'],isolated['setup'])
        self.assertEqual(result['publish_command'][:3],['gh','release','create'])
        self.assertIn(client.REPOSITORY,result['publish_command'])
        self.assertEqual((self.app/'State/keep.json').read_bytes(),b'private preferences fixture')

    def test_isolation_loss_is_refused_before_offer_cache_or_download(self):
        import release_policy
        (self.app/'State'/release_policy.FLOOR).write_text(json.dumps(release_policy.CONTRACT))
        with self.assertRaisesRegex(client.UpdateError,'update_isolation_required'):
            client.check(self.app,fetch=self.fetcher(self.signed()))
        self.assertFalse((self.app/'State/Updates/verified-envelope.json').exists())
        value=self.value();value['platform_isolation']=release_policy.CONTRACT
        envelope=self.signed(value)
        self.assertTrue(client.check(self.app,fetch=self.fetcher(envelope))['available'])
        # Removing the signed capability cannot be hidden by a locally modified
        # cache/high-water record: prepare re-verifies the contract itself.
        (self.app/'State/Updates/verified-envelope.json').write_bytes(self.signed())
        fetch=Mock(side_effect=AssertionError('Setup must not be downloaded'))
        with self.assertRaisesRegex(client.UpdateError,'update_isolation_required'):
            client.prepare(self.app,os.getppid(),111,fetch=fetch,process_reader=self.processes)
        fetch.assert_not_called()

    def test_new_client_prefers_isolated_asset_and_never_reads_weaker_offer(self):
        import release_policy
        (self.app/'State'/release_policy.FLOOR).write_text(json.dumps(release_policy.CONTRACT))
        value=self.value();value['platform_isolation']=release_policy.CONTRACT
        strong=self.signed(value)
        base='https://github.com/'+client.REPOSITORY+'/releases/download/'+value['tag']+'/'
        def fetch(url,limit,**kwargs):
            if url==client.RELEASES:
                return json.dumps([dict(draft=False,tag_name=value['tag'],assets=[
                    dict(name=name,browser_download_url=base+name) for name in (client.MANIFEST,client.ISOLATED_MANIFEST)])]).encode()
            self.assertEqual(url,base+client.ISOLATED_MANIFEST)
            return strong
        self.assertTrue(client.check(self.app,fetch=fetch)['available'])
        self.assertEqual(client.verify((self.app/'State/Updates/verified-envelope.json').read_bytes())['platform_isolation'],release_policy.CONTRACT)

    def test_signed_payload_is_canonical_and_duplicate_fields_are_refused(self):
        with self.assertRaisesRegex(client.UpdateError,'invalid'):
            client.verify(self.signed(payload=b'{"format":"weplay-update-v1","format":"duplicate"}'))

    def test_wrong_repository_external_setup_and_path_traversal_are_refused(self):
        for change in ({'repository':'attacker/other'},{'tag':'../escape'}, {'channel':'nightly'},{'sequence':True}):
            with self.subTest(change=change),self.assertRaises(client.UpdateError):client.validate(dict(self.value(),**change))
        value=self.value();value['setup']['url']='https://attacker.invalid/Setup.exe'
        with self.assertRaises(client.UpdateError):client.validate(value)

    def test_unsigned_existing_prereleases_do_not_show_a_false_update(self):
        fetch=Mock(return_value=json.dumps([{'draft':False,'prerelease':True,'tag_name':'weplay-rc2.1','assets':[]}]).encode())
        result=client.check(self.app,fetch=fetch)
        self.assertFalse(result['available']);self.assertEqual(result['reason'],'no_signed_release');fetch.assert_called_once()

    def test_preview_release_list_announces_a_signed_update(self):
        result=client.check(self.app,fetch=self.fetcher(self.signed()))
        self.assertTrue(result['available']);self.assertEqual(result['sequence'],2)
        self.assertEqual(result['current_version'],'2.0.0-rc3.4');self.assertEqual(result['reason'],'available')

    def test_launcher_with_a_bare_release_label_still_finds_legacy_signed_updates(self):
        # Since rc4.17-dev.2 desktop-release.json carries the bare tag; signed manifests
        # keep 2.0.0-rcX so launchers up to rc4.17-dev.1 can still read them.
        for label in ('rc4.17-dev.2','rc4.18'):
            (self.app/'desktop-release.json').write_bytes(client.canonical({'version':label,'update_sequence':1,'update_channel':'preview'}))
            result=client.check(self.app,fetch=self.fetcher(self.signed()))
            self.assertTrue(result['available']);self.assertEqual(result['current_version'],label)
        for bad in ('rc4.17-dev','rc4.17 ','4.17'):
            (self.app/'desktop-release.json').write_bytes(client.canonical({'version':bad,'update_sequence':1,'update_channel':'preview'}))
            with self.subTest(version=bad),self.assertRaises(client.UpdateError):client.current(self.app)

    def test_switching_channels_keeps_separate_signed_update_cache(self):
        preview=self.signed(self.value(9))
        self.assertEqual(client.check(self.app,fetch=self.fetcher(preview))['sequence'],9)
        self.assertEqual(client.set_channel(self.app,'stable'),{'channel':'stable'})
        stable={**self.value(3),'channel':'stable'}
        raw=self.signed(stable)
        url=f"https://github.com/{client.REPOSITORY}/releases/download/{stable['tag']}/{client.STABLE_ISOLATED_MANIFEST}"
        latest={'draft':False,'prerelease':False,'tag_name':stable['tag'],'assets':[
            {'name':client.STABLE_ISOLATED_MANIFEST,'browser_download_url':url}]}

        def fetch(target,limit,**kwargs):
            if target==client.STABLE_RELEASE:return json.dumps(latest).encode()
            self.assertEqual(target,url)
            return raw

        self.assertEqual(client.check(self.app,fetch=fetch)['sequence'],3)
        _,updates=client.paths(self.app)
        self.assertEqual(client.highwater(updates,'stable')['sequence'],3)
        self.assertEqual(client.highwater(updates,'preview')['sequence'],9)
        client.set_channel(self.app,'preview')
        self.assertEqual(client.check(self.app,fetch=self.fetcher(preview))['sequence'],9)
        client.set_channel(self.app,'stable')
        latest['prerelease']=True
        self.assertEqual(client.check(self.app,fetch=fetch)['reason'],'no_signed_release')
        latest['prerelease']=False
        raw=self.signed({**stable,'channel':'preview'})
        with self.assertRaisesRegex(client.UpdateError,'update_invalid'):
            client.check(self.app,fetch=fetch)
        raw=self.signed(stable)
        installed={**client.current(self.app),'update_sequence':4}
        (self.app/'desktop-release.json').write_bytes(client.canonical(installed))
        self.assertEqual(client.check(self.app,fetch=fetch)['reason'],'installed_newer')
        self.assertTrue((self.app/'State/Updates/verified-envelope.json').is_file())

    def test_replay_cannot_lower_highest_seen_sequence_or_replace_cached_offer(self):
        newest=self.signed(self.value(3));client.check(self.app,fetch=self.fetcher(newest))
        before=(self.app/'State/Updates/verified-envelope.json').read_bytes()
        result=client.check(self.app,fetch=self.fetcher(self.signed(self.value(2))))
        self.assertEqual((result['available'],result['reason']),(False,'release_withdrawn'))
        self.assertEqual((self.app/'State/Updates/verified-envelope.json').read_bytes(),before)
        self.assertEqual(client.highwater(client.paths(self.app)[1])['sequence'],3)
        # Other contents under a known number stay an error.
        with self.assertRaisesRegex(client.UpdateError,'downgrade'):
            client.check(self.app,fetch=self.fetcher(self.signed({**self.value(3),'notes':'Changed later.'})))

    def test_withdrawn_newest_release_is_no_error_for_the_installed_one(self):
        client.check(self.app,fetch=self.fetcher(self.signed(self.value(3))))
        (self.app/'desktop-release.json').write_bytes(client.canonical({**client.current(self.app),'update_sequence':2}))
        self.assertEqual(client.check(self.app,fetch=self.fetcher(self.signed(self.value(2))))['reason'],'current')
        (self.app/'desktop-release.json').write_bytes(client.canonical({**client.current(self.app),'update_sequence':3}))
        self.assertEqual(client.check(self.app,fetch=self.fetcher(self.signed(self.value(2))))['reason'],'installed_newer')

    def test_reading_the_version_list_does_not_break_the_offer_already_shown(self):
        shown=self.signed(self.value(2));newer=self.signed(self.value(3))
        client.check(self.app,fetch=self.fetcher(shown))
        fetch=self.version_fetcher([shown,newer]);client.list_versions(self.app,fetch=fetch)
        # The button still names 2: it is outdated, not a downgrade attack.
        with self.assertRaisesRegex(client.UpdateError,'update_changed'):
            client.prepare(self.app,os.getppid(),111,fetch=fetch,process_reader=self.processes,expected_sequence=2)
        self.assertEqual(client.prepare(self.app,os.getppid(),111,fetch=fetch,process_reader=self.processes,
                                        expected_sequence=3)['sequence'],3)

    def test_damaged_highwater_file_is_rebuilt_from_signed_releases(self):
        client.check(self.app,fetch=self.fetcher(self.signed(self.value(3))))
        updates=client.paths(self.app)[1];path=updates/'highest.json';good=path.read_bytes()
        for damage in (b'',b'\0'*64,b'{"sequence":'):
            path.write_bytes(damage)
            self.assertEqual(client.highwater(updates)['sequence'],3)
            self.assertEqual(path.read_bytes(),good)
        path.write_bytes(b'')
        self.assertFalse(client.check(self.app,fetch=self.fetcher(self.signed(self.value(2))))['available'])
        # An envelope without a valid signature raises nothing.
        path.write_bytes(b'');envelope=json.loads((updates/'verified-envelope.json').read_bytes())
        envelope['signature']=other_signature(envelope['signature'])
        (updates/'verified-envelope.json').write_bytes(client.canonical(envelope))
        self.assertEqual(client.highwater(updates),{'sequence':0,'payload_sha256':None})
        with patch.object(client,'read_bounded',side_effect=PermissionError()),self.assertRaises(PermissionError):
            path.write_bytes(good);client.highwater(updates)

    def test_other_launcher_or_leftover_game_is_reported_before_the_download(self):
        envelope=self.signed();client.check(self.app,fetch=self.fetcher(envelope))
        copy=self.root/'copy';(copy/'Server').mkdir(parents=True);(copy/'Server/S7Patcher.dll').write_bytes(b'')
        def reader(pid):
            return {'path':str(copy/'Runtime/dotnet/dotnet.exe')} if pid==9 else self.processes(pid)
        fetch=Mock(side_effect=AssertionError('no download'))
        for rows,code in (([(7,'s7launcher.exe',True)],'update_other_launcher'),([(8,'settlers7r.exe',True)],'update_game_running'),
                          ([(9,'dotnet.exe',True)],'update_game_running')):
            self.others.return_value=rows
            with self.subTest(rows=rows),self.assertRaisesRegex(client.UpdateError,code):
                client.prepare(self.app,os.getppid(),111,fetch=fetch,process_reader=reader)
        fetch.assert_not_called()
        # This launcher itself, another user's launcher and foreign .NET programs are fine.
        self.others.return_value=[(os.getppid(),'s7launcher.exe',True),(7,'s7launcher.exe',False),(10,'dotnet.exe',True)]
        client.ensure_alone(os.getppid(),process_reader=lambda pid:{'path':'C:/Program Files/dotnet/dotnet.exe'})
        # Opened during the download: seen again before the launcher closes.
        self.others.return_value=[];job=Path(self.prepare(envelope)['job'])
        self.others.return_value=[(7,'s7launcher.exe',True)]
        with patch.object(client.subprocess,'Popen') as start,self.assertRaisesRegex(client.UpdateError,'update_other_launcher'):
            client.start_handoff(self.app,job)
        start.assert_not_called()

    def test_release_without_on12_is_refused_while_on12_is_selected(self):
        (self.app/'State/installation.json').write_bytes(client.canonical({'renderer_policy':'on12'}))
        with self.assertRaisesRegex(client.UpdateError,'update_graphics_unsupported'):client.check_selected_graphics(self.app,48)
        client.check_selected_graphics(self.app,49)
        with self.assertRaisesRegex(client.UpdateError,'update_graphics_unsupported'):
            client.prepare(self.app,os.getppid(),111,process_reader=self.processes,expected_sequence=2,selected=True)
        (self.app/'State/installation.json').write_bytes(client.canonical({'renderer_policy':'dxvk'}))
        client.check_selected_graphics(self.app,48)

    def version_fetcher(self,envelopes):
        values={client.verify(raw)['tag']:raw for raw in envelopes}
        base='https://github.com/'+client.REPOSITORY+'/releases/download/'
        def fetch(url,limit,**kwargs):
            if url==client.VERSION_LIST:
                return json.dumps([{'draft':False,'prerelease':True,'tag_name':tag,'assets':[
                    {'name':client.MANIFEST,'browser_download_url':base+tag+'/'+client.MANIFEST}]} for tag in reversed(values)]).encode()
            for tag,raw in values.items():
                if url==base+tag+'/'+client.MANIFEST:return raw
                if url==base+tag+'/Setup.exe':
                    Path(kwargs['destination']).write_bytes(self.setup)
                    return len(self.setup),hashlib.sha256(self.setup).hexdigest()
            raise AssertionError(url)
        return fetch

    def test_version_list_allows_an_explicit_switch_back_and_keeps_newer_offers(self):
        envelopes=[self.signed(self.value(n)) for n in (2,3,4)]
        installed={**client.current(self.app),'update_sequence':4}
        (self.app/'desktop-release.json').write_bytes(client.canonical(installed))
        fetch=self.version_fetcher(envelopes)
        listed=client.list_versions(self.app,fetch=fetch)
        self.assertEqual([row['sequence'] for row in listed['versions']],[4,3,2])
        self.assertEqual([row['installed'] for row in listed['versions']],[True,False,False])
        self.assertEqual(listed['versions'][2]['tag'],'weplay-test-2')
        _,updates=client.paths(self.app)
        self.assertEqual(client.highwater(updates)['sequence'],4)
        with self.assertRaisesRegex(client.UpdateError,'update_current'):
            client.prepare(self.app,os.getppid(),111,fetch=fetch,process_reader=self.processes,expected_sequence=4,selected=True)
        with self.assertRaisesRegex(client.UpdateError,'update_changed'):
            client.prepare(self.app,os.getppid(),111,fetch=fetch,process_reader=self.processes,expected_sequence=7,selected=True)
        # Without the explicit choice an older release stays a refused downgrade.
        with self.assertRaisesRegex(client.UpdateError,'update_changed|update_downgrade'):
            client.prepare(self.app,os.getppid(),111,fetch=fetch,process_reader=self.processes,expected_sequence=2)
        result=client.prepare(self.app,os.getppid(),111,fetch=fetch,process_reader=self.processes,expected_sequence=2,selected=True)
        job=Path(result['job']);self.assertEqual(result['sequence'],2)
        record=json.loads((job/'handoff.json').read_bytes())
        self.assertIs(record['selected'],True);self.assertEqual(record['sequence'],2)
        self.assertEqual(client.verify((job/'weplay-update.json').read_bytes())['sequence'],2)
        self.assertEqual((job/'Setup.exe').read_bytes(),self.setup)
        # The high-water mark is untouched: after switching back, 4 is offered again.
        self.assertEqual(client.highwater(updates)['sequence'],4)
        (self.app/'desktop-release.json').write_bytes(client.canonical({**installed,'update_sequence':2}))
        offered=client.check(self.app,fetch=self.fetcher(envelopes[2]))
        self.assertTrue(offered['available']);self.assertEqual(offered['sequence'],4)

    def test_version_list_cache_is_reverified_before_a_selected_install(self):
        envelopes=[self.signed(self.value(n)) for n in (2,3)]
        installed={**client.current(self.app),'update_sequence':3}
        (self.app/'desktop-release.json').write_bytes(client.canonical(installed))
        fetch=self.version_fetcher(envelopes);client.list_versions(self.app,fetch=fetch)
        path=self.app/'State/Updates/versions.json';cache=json.loads(path.read_bytes())
        forged=json.loads(envelopes[0]);forged['signature']=other_signature(forged['signature'])
        cache['envelopes'][1]=forged;path.write_bytes(client.canonical(cache))
        with self.assertRaisesRegex(client.UpdateError,'signature'):
            client.prepare(self.app,os.getppid(),111,fetch=fetch,process_reader=self.processes,expected_sequence=2,selected=True)
        # A listed sequence above the verified high-water mark is refused.
        client.atomic(self.app/'State/Updates/highest.json',{'sequence':1,'payload_sha256':'0'*64})
        client.list_versions(self.app,fetch=fetch)
        self.assertEqual(client.highwater(client.paths(self.app)[1])['sequence'],3)

    def test_prepare_verifies_download_without_touching_saves_preferences_or_active_app(self):
        result=self.prepare(self.signed());job=Path(result['job'])
        self.assertEqual((job/'Setup.exe').read_bytes(),self.setup)
        self.assertEqual((self.app/'State/keep.json').read_bytes(),b'private preferences fixture')
        self.assertEqual((self.app/'Instances/keep.s7local').read_bytes(),b'opaque save fixture')
        self.assertFalse((job/'ready.json').exists())

    def test_compiled_package_copies_and_launches_only_verified_exe_handoff(self):
        helper=self.app/'Package/Payload/Helpers/WePlay.UpdateHelper.exe';helper.parent.mkdir(parents=True)
        helper.write_bytes(b'MZ unexecuted helper fixture')
        (self.app/'Package/package.json').write_bytes(client.canonical({'windows_helpers':True,
            'files':{'payload/helpers/weplay.updatehelper.exe':hashlib.sha256(helper.read_bytes()).hexdigest()}}))
        job=Path(self.prepare(self.signed())['job'])
        self.assertEqual((job/helper.name).read_bytes(),helper.read_bytes())
        self.assertFalse((job/'update_handoff.ps1').exists())
        child=Mock();child.poll.return_value=2
        with patch.object(client.subprocess,'Popen',return_value=child) as start, \
                self.assertRaisesRegex(client.UpdateError,'handoff_failed'):
            client.start_handoff(self.app,job)
        self.assertEqual(start.call_args.args[0],[str(job/helper.name),'--job',str(job/'handoff.json')])
        self.assertFalse((job/'ready.json').exists())
        helper.write_bytes(b'modified')
        with self.assertRaisesRegex(client.UpdateError,'invalid'):client.handoff_source(self.app)

    def test_changed_download_never_becomes_an_executable_and_keeps_existing_state(self):
        envelope=self.signed();fetch=self.fetcher(envelope);client.check(self.app,fetch=fetch)
        def corrupt(url,limit,**kwargs):
            kwargs['before_write'](0,hashlib.sha256(b'').hexdigest(),b'changed')
            Path(kwargs['destination']).write_bytes(b'changed');return 7,hashlib.sha256(b'changed').hexdigest()
        with self.assertRaisesRegex(client.UpdateError,'hash_invalid'):
            client.prepare(self.app,os.getppid(),111,fetch=corrupt,process_reader=self.processes)
        self.assertEqual(list((self.app/'State/Updates').rglob('Setup.exe')),[])
        self.assertEqual(list((self.app/'State/Updates').rglob('Setup.partial')),[])
        self.assertEqual((self.app/'State/keep.json').read_bytes(),b'private preferences fixture')

    def test_cancelled_download_reclaims_only_its_partial_and_preserves_game(self):
        envelope=self.signed();client.check(self.app,fetch=self.fetcher(envelope))
        def interrupted(url,limit,**kwargs):
            kwargs['before_write'](0,hashlib.sha256(b'').hexdigest(),b'partial download')
            Path(kwargs['destination']).write_bytes(b'partial download');raise RuntimeError('cancelled')
        with self.assertRaisesRegex(RuntimeError,'cancelled'):
            client.prepare(self.app,os.getppid(),111,fetch=interrupted,process_reader=self.processes)
        self.assertEqual(list((self.app/'State/Updates').rglob('Setup.partial')),[])
        self.assertEqual((self.app/'Instances/keep.s7local').read_bytes(),b'opaque save fixture')

    def test_wrong_parent_path_or_creation_time_blocks_before_download(self):
        envelope=self.signed();client.check(self.app,fetch=self.fetcher(envelope));fetch=Mock()
        with self.assertRaisesRegex(client.UpdateError,'parent_invalid'):
            client.prepare(self.app,os.getppid(),112,fetch=fetch,process_reader=self.processes)
        fetch.assert_not_called()

    def test_cache_lock_prevents_overlapping_commit(self):
        app,updates=client.paths(self.app)
        envelope=self.signed()
        with client.cache_lock(updates),self.assertRaisesRegex(client.UpdateError,'busy'):
            client.check(self.app,fetch=self.fetcher(envelope))

    def test_real_windows_process_identity_reports_exact_interpreter_and_start_token(self):
        identity=client.process_info(os.getpid())
        self.assertEqual(Path(identity['path']),Path(sys.executable).resolve())
        self.assertGreater(identity['started_ticks'],500000000000000000)

    def test_powershell_handoff_rechecks_signature_and_hash_without_executing_fixture(self):
        result=self.prepare(self.signed());job=Path(result['job'])
        trusted=self.app/'Package/Tools/installer';trusted.mkdir(parents=True)
        for target in (trusted/'update-key.json',job/'update-key.json'):shutil.copyfile(self.public,target)
        shutil.copyfile(ROOT/'tools/installer/update_handoff.ps1',trusted/'update_handoff.ps1')
        args=['powershell.exe','-NoProfile','-NonInteractive','-File',str(job/'update_handoff.ps1'),'-Job',str(job/'handoff.json'),'-ValidateOnly']
        valid=subprocess.run(args,capture_output=True,text=True,timeout=30)
        self.assertEqual(valid.returncode,0,valid.stdout+valid.stderr)
        (job/'Setup.exe').write_bytes(b'tampered')
        rejected=subprocess.run(args,capture_output=True,text=True,timeout=30)
        self.assertEqual(rejected.returncode,2);self.assertIn('update_hash_invalid',rejected.stdout)
        self.assertFalse((job/'ready.json').exists());self.assertFalse((self.app/'State/Updates/status.json').exists())

    def test_real_handoff_validates_process_handles_and_holds_mutex_before_app_exit(self):
        result=self.prepare(self.signed());job=Path(result['job'])
        trusted=self.app/'Package/Tools/installer';trusted.mkdir(parents=True)
        for target in (trusted/'update-key.json',job/'update-key.json'):shutil.copyfile(self.public,target)
        shutil.copyfile(ROOT/'tools/installer/update_handoff.ps1',trusted/'update_handoff.ps1')
        system=Path(os.environ['SystemRoot'])/'System32/cmd.exe'
        executables=[self.app/'S7Launcher.exe',self.app/'Package/Runtime/python/python.exe']
        children=[];helper=None
        try:
            for target in executables:
                target.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(system,target)
                children.append(subprocess.Popen([str(target),'/d','/q','/k'],stdin=subprocess.PIPE,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,creationflags=subprocess.CREATE_NO_WINDOW))
            record=json.loads((job/'handoff.json').read_bytes());record['parent']=client.process_info(children[0].pid);record['backend']=client.process_info(children[1].pid)
            client.atomic(job/'handoff.json',record)
            helper=subprocess.Popen(['powershell.exe','-NoProfile','-NonInteractive','-File',str(job/'update_handoff.ps1'),'-Job',str(job/'handoff.json')],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,creationflags=subprocess.CREATE_NO_WINDOW)
            deadline=time.monotonic()+15
            while time.monotonic()<deadline and not (job/'ready.json').exists() and helper.poll() is None:time.sleep(.05)
            self.assertIsNone(helper.poll(),'handoff must remain waiting for both verified parents')
            self.assertEqual(json.loads((job/'ready.json').read_bytes())['helper_pid'],helper.pid)
            self.assertEqual(json.loads((self.app/'State/Updates/status.json').read_bytes())['phase'],'waiting')
            kernel=ctypes.WinDLL('kernel32',use_last_error=True)
            kernel.OpenMutexW.argtypes=[wintypes.DWORD,wintypes.BOOL,wintypes.LPCWSTR];kernel.OpenMutexW.restype=wintypes.HANDLE
            kernel.CloseHandle.argtypes=[wintypes.HANDLE];kernel.CloseHandle.restype=wintypes.BOOL
            mutex='Local\\S7Launcher-Update-'+hashlib.sha256(str(self.app).lower().encode()).hexdigest().upper()[:24]
            handle=kernel.OpenMutexW(0x100000,False,mutex)
            self.assertTrue(handle,'real helper must hold the exact launcher update mutex')
            if handle:kernel.CloseHandle(handle)
            self.assertTrue(all(child.poll() is None for child in children),'no fixture process is killed by the updater')
            self.assertEqual((job/'Setup.exe').read_bytes(),self.setup,'invented Setup remains unexecuted')
        finally:
            # Stop the waiting helper first; the fake installer must never run.
            if helper and helper.poll() is None:helper.terminate();helper.wait(timeout=5)
            for child in children:
                if child.poll() is None:child.terminate();child.wait(timeout=5)
                if child.stdin:child.stdin.close()


class RunningProcessTests(unittest.TestCase):
    @unittest.skipUnless(os.name=='nt','Windows process list')
    def test_real_list_contains_this_process_in_its_own_session(self):
        self.assertIn((os.getpid(),True),[(pid,own) for pid,_,own in client.running_processes()])


class ResumeTests(unittest.TestCase):
    DATA=bytes(range(256))*40

    def setUp(self):
        temporary=tempfile.TemporaryDirectory(prefix='resume-',dir=ROOT/'work');self.addCleanup(temporary.cleanup)
        self.target=Path(temporary.name)/'Setup.exe';self.requests=[];self.blocks=[];self.now=0

    def pause(self,seconds):self.now+=seconds

    def run_transfer(self,answers,**options):
        answers=list(answers)
        def connection(*_args,**_options):
            status,headers,parts=answers.pop(0);parts=list(parts)
            def read1(size):
                if not parts:return b''
                part=parts.pop(0)
                if isinstance(part,Exception):raise part
                if len(part)>size:parts.insert(0,part[size:]);part=part[:size]
                return part
            response=Mock(status=status,read1=read1);response.getheader.side_effect=lambda name,default=None:headers.get(name,default)
            result=Mock();result.getresponse.return_value=response
            result.request.side_effect=lambda method,path,headers:self.requests.append(headers.get('Range'))
            return result
        return client.transfer('https://github.com/'+client.REPOSITORY+'/releases/download/test/Setup.exe',len(self.DATA),
            destination=self.target,expected_size=len(self.DATA),connection_factory=connection,clock=lambda:self.now,pause=self.pause,
            before_write=lambda offset,digest,block:self.blocks.append((offset,digest,block)),**options)

    def rest(self,start,**changes):
        size=len(self.DATA)
        return (206,{'Content-Length':str(size-start),'Content-Range':f'bytes {start}-{size-1}/{size}',**changes},[self.DATA[start:]])

    def test_broken_connection_continues_where_it_stopped(self):
        progress=Mock()
        received,digest=self.run_transfer([(200,{'Content-Length':str(len(self.DATA))},[self.DATA[:1000],ConnectionResetError()]),
            (206,self.rest(1000)[1],[self.DATA[1000:5000]]),(503,{},[]),self.rest(5000)],progress=progress)
        self.assertEqual((received,digest),(len(self.DATA),hashlib.sha256(self.DATA).hexdigest()))
        self.assertEqual(self.target.read_bytes(),self.DATA)
        self.assertEqual(self.requests,[None,'bytes=1000-','bytes=5000-','bytes=5000-'])
        self.assertEqual(b''.join(block for *_,block in self.blocks),self.DATA)
        self.assertEqual(progress.call_args.args,('update_download',len(self.DATA),len(self.DATA)))

    def test_answer_that_is_not_exactly_the_rest_is_refused(self):
        start=(200,{},[self.DATA[:1000],ConnectionResetError()]);size=len(self.DATA)
        for answer in ((200,{},[self.DATA]),self.rest(1000,**{'Content-Range':f'bytes 999-{size-1}/{size}'}),
                       self.rest(1000,**{'Content-Range':f'bytes 1000-{size-1}/{size+1}'}),self.rest(1000,**{'Content-Length':'5'}),(404,{},[])):
            self.target.unlink(missing_ok=True)
            with self.subTest(answer=answer[:2]),self.assertRaisesRegex(client.UpdateError,'update_download_failed'):
                self.run_transfer([start,answer])

    def test_giving_up_and_cancelling_and_disk_errors(self):
        dead=(200,{},[self.DATA[:1000],ConnectionResetError()]);nothing=(206,self.rest(1000)[1],[ConnectionResetError()])
        with self.assertRaisesRegex(client.UpdateError,'update_download_failed'):self.run_transfer([dead]+[nothing]*20)
        self.assertEqual(len(self.requests),2+client.MAX_STALLED_RECONNECTS)
        self.target.unlink();self.requests.clear()
        # Nothing received yet: report at once as before.
        with self.assertRaisesRegex(client.UpdateError,'update_download_failed'):self.run_transfer([(200,{},[ConnectionResetError()])]+[dead])
        self.assertEqual(self.requests,[None])
        self.target.unlink(missing_ok=True);self.requests.clear();stop=[]
        with self.assertRaisesRegex(client.UpdateError,'cancelled'):
            self.run_transfer([dead,self.rest(1000)],cancelled=lambda:bool(stop),progress=lambda *_:stop.append(1) if self.requests else None)
        self.assertEqual(self.requests,[None])
        self.target.unlink(missing_ok=True);self.requests.clear()
        with patch.object(client.os,'fsync',side_effect=OSError(28,'full')),self.assertRaisesRegex(client.UpdateError,'update_disk_full'):
            self.run_transfer([(200,{},[self.DATA]),self.rest(1000)])
        self.assertEqual(self.requests,[None])


class TransferTests(unittest.TestCase):
    def test_redirect_never_reaches_an_unapproved_host(self):
        response=Mock(status=302);response.getheader.return_value='https://attacker.invalid/payload'
        connection=Mock(getresponse=Mock(return_value=response));factory=Mock(return_value=connection)
        with self.assertRaises(client.UpdateError):client.transfer('https://github.com/'+client.REPOSITORY+'/releases/download/test/Setup.exe',100,connection_factory=factory)
        factory.assert_called_once();connection.close.assert_called_once()

    def test_https_only_no_userinfo_or_nonstandard_ports(self):
        for url in ('http://github.com/x','https://user@github.com/x','https://github.com:444/x','https://github.com:bad/x','https://github.com.attacker.invalid/x'):
            with self.subTest(url=url),self.assertRaises(client.UpdateError):client.allowed_url(url)

    def test_oversized_response_is_rejected_before_writing(self):
        response=Mock(status=200);response.getheader.return_value='101'
        connection=Mock(getresponse=Mock(return_value=response))
        with self.assertRaises(client.UpdateError):client.transfer('https://api.github.com/repos/x',100,connection_factory=Mock(return_value=connection))
        response.read.assert_not_called()


if __name__=='__main__':unittest.main()
