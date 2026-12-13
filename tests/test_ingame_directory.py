import importlib.util
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools/installer'),str(ROOT/'work/lua-test-runtime')]
import ingame_directory as bridge
try:
    from lupa.lua51 import LuaRuntime
except ImportError:LuaRuntime=None

CONTENT='a'*64
def row(**change):
    return dict(dict(id='b'*32,title='Test {title}',state='open',players=1,capacity=4,free_slots=3,
        content_id=CONTENT,network_revision=7,version='2.0.0-rc3.12',expires_at=2000000000),**change)

class BridgeTests(unittest.TestCase):
    def run_refresh(self, instance, responses, times):
        current = [0]
        instance.stop = Mock()
        instance.stop.is_set.side_effect = lambda: current[0] >= len(times)
        def advance(_seconds):
            current[0] += 1
        instance.stop.wait.side_effect = advance
        def thread(*, target, **_options):
            return Mock(start=Mock(side_effect=target))
        with patch.object(bridge.threading, 'Thread', side_effect=thread), \
                patch.object(bridge.game_directory, 'listing', side_effect=responses), \
                patch('time.time', side_effect=lambda: times[current[0]]):
            instance.start()

    def test_the_room_lock_request_reports_the_hosts_map_and_players_for_this_nonce_only(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder:
            instance = bridge.Bridge(Path(folder), 'unused', {CONTENT})
            data = Path(folder) / 'LocalData'
            data.mkdir()
            path = data / bridge.LOCK_REQUEST
            self.assertIsNone(instance.take_lock())
            mapname = 'Maps\\Skirmish\\s00_m04_Amber_Coast'
            for text in (instance.nonce + ':3:' + mapname.encode().hex(), 'c' * 32 + ':3:' + mapname.encode().hex(),
                         instance.nonce + ':33:' + mapname.encode().hex(), instance.nonce + ':3:zz', instance.nonce + ':3:'):
                path.write_text(text)
                result = instance.take_lock()
                self.assertFalse(path.exists())
                self.assertEqual(result, (mapname, 3) if text == instance.nonce + ':3:' + mapname.encode().hex() else None)
            path.write_text('x' * 2000)
            self.assertIsNone(instance.take_lock())

    def test_one_catalogue_fetch_error_keeps_unexpired_rows_visible(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder:
            instance = bridge.Bridge(Path(folder), 'unused', {CONTENT})
            instance.write = Mock()
            current = row(expires_at=1005)
            self.run_refresh(instance, [[current], OSError(), OSError()], [1000, 1001, 1010])
            self.assertEqual([call.args[0] for call in instance.write.call_args_list], [[], [bridge.with_kind(current,'public')], [bridge.with_kind(current,'public')], []])

    def test_temporary_snapshot_write_error_does_not_end_live_refresh(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder:
            instance = bridge.Bridge(Path(folder), 'unused', {CONTENT})
            instance.write = Mock(side_effect=[None, PermissionError(), None])
            later = row(title='New match', expires_at=1100)
            self.run_refresh(instance, [[row()], [later]], [1000, 1010])
            instance.write.assert_called_with([bridge.with_kind(later,'public')])
            self.assertEqual(instance.write.call_count, 3)

    def test_snapshot_is_data_only_bounded_and_marks_incompatible_games(self):
        raw=bridge.snapshot('c'*32,1,[row(title='";os.execute()')],{CONTENT})
        self.assertNotIn(b'os.execute',raw);self.assertNotIn(b'weplay1.',raw)
        self.assertIn(b'|o|1|4|',raw);self.assertTrue(raw.rstrip(b'\n').endswith(b'|p'))
        self.assertIn(b'|i|1|4|',bridge.snapshot('c'*32,2,[row()],set()))
        self.assertLessEqual(len(bridge.snapshot('c'*32,2,[row(title='x'*48)]*128,{CONTENT})),32768)

    def test_lan_rows_join_the_one_list_with_their_kind_even_without_internet(self):
        lan=row(id='c'*32,title='LAN game')
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder:
            instance=bridge.Bridge(Path(folder),'unused',{CONTENT},lan_rows=lambda:[lan,dict(lan,id='bad')])
            instance.write=Mock()
            self.run_refresh(instance,[OSError()],[1000])
            self.assertEqual(instance.write.call_args_list[-1].args[0],[bridge.with_kind(lan,'lan')])
        raw=bridge.snapshot('c'*32,1,[bridge.with_kind(lan,'lan'),bridge.with_kind(row(),'public')],{CONTENT}).decode()
        self.assertEqual([line.rsplit('|',1)[1] for line in raw.splitlines()[1:]],['l','p'])
        with self.assertRaises(bridge.game_directory.DirectoryError):bridge.with_kind(row(),'other')

    def test_lan_rows_show_without_a_directory_url(self):
        lan=row(id='c'*32)
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder:
            instance=bridge.Bridge(Path(folder),None,{CONTENT},lan_rows=lambda:[lan])
            instance.write=Mock()
            with patch.object(bridge.game_directory,'listing',side_effect=AssertionError('no directory without a url')):
                self.run_refresh(instance,[],[1000])
            self.assertEqual(instance.write.call_args_list[-1].args[0],[bridge.with_kind(lan,'lan')])

    def test_a_request_for_a_lan_row_records_its_kind_and_a_lan_source_error_is_ignored(self):
        lan=row(id='c'*32,expires_at=4000000000)
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder:
            root=Path(folder);(root/'LocalData').mkdir()
            instance=bridge.Bridge(root,'unused',{CONTENT},lan_rows=lambda:[lan])
            instance.write([bridge.with_kind(lan,'lan')])
            (root/'LocalData'/bridge.REQUEST).write_text(instance.nonce+':'+'c'*32)
            self.assertEqual((instance.check_request(),instance.pending_kind),('c'*32,'lan'))
            def fail():raise OSError()
            self.assertEqual(bridge.Bridge(root,'unused',{CONTENT},lan_rows=fail).lan(),[])

    def test_only_current_run_displayed_open_game_can_request_switch(self):
        base=Path(os.environ.get('S7_TEST_TEMP_ROOT',ROOT/'work/test-temp'));base.mkdir(exist_ok=True,parents=True)
        for token,state in [('current','open'),('wrong','open'),('current','started')]:
            with tempfile.TemporaryDirectory(dir=base) as temporary:
                root=Path(temporary);(root/'LocalData').mkdir();instance=bridge.Bridge(root,'unused',{CONTENT})
                instance.write([row(state=state,free_slots=3 if state=='open' else 0)])
                (root/'LocalData'/bridge.REQUEST).write_text((instance.nonce if token=='current' else 'd'*32)+':'+'b'*32)
                instance.close()
                self.assertEqual(instance.pending,'b'*32 if token=='current' and state=='open' else None)
                self.assertFalse((root/'LocalData'/bridge.SNAPSHOT).exists())

    def test_previously_displayed_game_expiry_prevents_a_pending_switch(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder, \
                patch.object(bridge.time, 'time', return_value=1000) as clock:
            root = Path(folder)
            data = root / 'LocalData'
            data.mkdir()
            instance = bridge.Bridge(root, 'unused', {CONTENT})
            instance.write([row(expires_at=1005)])
            request = data / bridge.REQUEST
            request.write_text(instance.nonce + ':' + 'b' * 32)
            clock.return_value = 1005
            instance.close()
            self.assertIsNone(instance.pending)
            self.assertFalse(request.exists())

    def test_repeated_close_does_not_delete_successor_display_or_join_request(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder:
            root = Path(folder)
            data = root / 'LocalData'
            data.mkdir()
            dismissed = bridge.Bridge(root, 'unused', {CONTENT})
            dismissed.write([row()])
            dismissed.close()
            successor = bridge.Bridge(root, 'unused', {CONTENT})
            successor.write([row()])
            request = data / bridge.REQUEST
            request.write_text(successor.nonce + ':' + 'b'*32)
            dismissed.close()
            self.assertTrue((data / bridge.SNAPSHOT).is_file())
            self.assertEqual(request.read_text(), successor.nonce + ':' + 'b'*32)
            successor.close()
            self.assertEqual(successor.pending, 'b'*32)

class InterfaceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        spec=importlib.util.spec_from_file_location('weplay_global_interface_test',ROOT/'tools/game-directory/interface_patch.py')
        cls.module=importlib.util.module_from_spec(spec);spec.loader.exec_module(cls.module)
    def test_unknown_archive_is_rejected_before_parsing(self):
        with self.assertRaisesRegex(ValueError,'verified multiplayer interface'):self.module.build(b'unknown')
    @unittest.skipUnless((ROOT/'work/mp-resume-20261102/fixture-backup/B-Interface.bba').is_file() and LuaRuntime is not None,
                         'Private verified interface and Lua5.1 runtime required')
    def test_exact_interface_only_changes_browser_and_matches_package_pin(self):
        import build_package
        fixture=ROOT/'work/mp-resume-20261102/fixture-backup/B-Interface.bba';source=fixture.read_bytes()
        # Build today's checkpoint stage from its pinned input. A retained
        # output from an older checkpoint implementation is not today's input.
        raw=self.module.module.build(source)
        result=self.module.build(raw)
        self.assertEqual(hashlib.sha256(result).hexdigest(),build_package.DIRECTORY_ARCHIVE_SHA256)
        before,after=self.module.Archive(raw),self.module.Archive(result)
        changed=[name for name,entry in before.entries.items() if entry.values[4]!=256 and before.read(name)!=after.read(name)]
        self.assertEqual(set(changed),{self.module.MEMBER,self.module.HOST})
        self.assertTrue(LuaRuntime().eval('function(s) local f,e=loadstring(s);assert(f,e);return true end')(after.read(self.module.HOST).decode('utf-8-sig')))
        _,host,_=self.module.decoded_view(after.read(self.module.HOST))
        self.assertNotIn('["ShowInviteOverlay"]()',host)
        self.assertNotIn('["InvitePlayerToSession"](',host)
        self.assertTrue(LuaRuntime().eval('function(s) local f,e=loadstring(s);assert(f,e);return true end')(after.read(self.module.MEMBER).decode('utf-8-sig')))
        self.assertEqual(source,fixture.read_bytes())

@unittest.skipIf(LuaRuntime is None,'Optional private Lua5.1 test runtime')
class LuaTests(unittest.TestCase):
    def setUp(self):
        self.lua=LuaRuntime(unpack_returned_tuples=True)
        self.context=self.lua.execute('''
local C={time=0,session=false,buttons={},reads=0,exits=0,messages=0,rows={}}
local list={removeAll=function()C.rows={}end,addItem=function(row)C.rows[#C.rows+1]=row end,
getSelectedItemData=function()return C.selected and C.rows[C.selected+1]end,setSelectedIndex=function(index)C.selected=index end}
local controls={templates={genericListWithBackground=1},itemTemplates={singleTextItemTemplate=1},create=function()return list end}
local confirm={types={confirmYesNo=1},create=function(...)C.confirm=select(7,...);return {destroy=function()end}end}
local G={UI={Anchor={Top=1,Left=1},WriteToConsole=function(command)
if command=="weplay-directory-read-v1" then C.reads=C.reads+1;return C.raw end
if command=="weplay-crossplay-v1:late-bound" then return C.late end
C.command=command;return C.accept end},
Game={GetRunTime=function()return C.time end},Network={SessionIsInSession=function()return C.session end},
system={getScreenSize=function()return 1280,720 end,exitApi=function()C.exits=C.exits+1 end},
defaultPriorities={todoHint=1},font={small=1},frame={create=function()return 1 end,destroy=function()end},
label={create=function()return 1 end},image={create=function()return 1 end,setColor=function()end},
ui={setSize=function()end,enable=function()end,disable=function()end,messageBox=function()C.messages=C.messages+1 end},
button={class={optionsButton=1},create=function(parent,position,text,kind,callback)
local key=type(text)=="table" and text[1] or text;C.buttons[key]=callback;return 1 end}}
function G.require(name)if name=="local.ui.listControl" then return {listControl=controls} else return confirm end end
local Panel={create=function()end,update=function()end,destroy=function()end}
C.G,C.Panel=G,Panel
return C
''')
        source=(ROOT/'tools/game-directory/session_list.lua').read_text(encoding='utf-8')
        self.lua.execute(source,self.context.G,self.context.Panel,self.lua.table(browserFrame=1))
    def start(self,rows=None):
        self.context.raw=bridge.snapshot('c'*32,1,rows or [row()],{CONTENT}).decode('ascii')
        self.context.Panel.create(None);self.context.buttons['WePlay Online']()
    def test_public_list_parsing_and_confirmed_menu_only_restart(self):
        self.start();self.assertEqual(self.context.rows[1].id,'b'*32)
        self.context.selected=0;self.context.accept=True
        self.context.buttons['Beitreten / Join']();self.context.confirm(self.lua.table(userData=True))
        self.assertEqual(self.context.exits,1)
        self.assertEqual(self.context.command,'weplay-directory-join-v1:'+'c'*32+':'+'b'*32)
    def test_an_adapter_that_binds_a_room_late_keeps_the_game_open_and_reports_a_timeout(self):
        self.start();self.context.selected=0;self.context.accept=True;self.context.late='0'
        before=self.context.messages
        self.context.buttons['Beitreten / Join']();self.context.confirm(self.lua.table(userData=True))
        self.assertEqual(self.context.exits,0)
        self.assertEqual(self.context.command,'weplay-directory-join-v1:'+'c'*32+':'+'b'*32)
        self.assertEqual(self.context.messages,before+1)
        self.context.time+=121000;self.context.Panel.update()
        self.assertEqual((self.context.exits,self.context.messages),(0,before+2))
    def test_a_late_bound_adapter_offers_a_new_lobby_and_asks_the_launcher_for_it(self):
        self.context.late='0'
        self.start()
        self.assertIn('Lobby erstellen / Create lobby',self.context.buttons)
        self.context.accept=True;before=self.context.messages
        # A new lobby has no map: one press asks the launcher at once (the host picks any map in the game's browser).
        self.context.buttons['Lobby erstellen / Create lobby']()
        self.assertEqual(self.context.command,'weplay-directory-join-v1:'+'c'*32+':'+'0'*32)
        self.assertEqual((self.context.exits,self.context.messages),(0,before+1))
        # An adapter without bind-room has no such button.
        self.setUp();self.start()
        self.assertNotIn('Lobby erstellen / Create lobby',self.context.buttons)
    def test_history_list_labels_lan_and_public_rows_in_the_one_list(self):
        self.start([bridge.with_kind(row(title='Nearby',id='c'*32),'lan'),bridge.with_kind(row(),'public')])
        self.assertEqual(len(self.context.rows),2)
        self.assertTrue(str(self.context.rows[1].text).startswith('[LAN]   Nearby'))
        self.assertTrue(str(self.context.rows[2].text).startswith('[Oeffentlich / Public]   '))
        self.context.selected=0;self.context.accept=True
        self.context.buttons['Beitreten / Join']();self.context.confirm(self.lua.table(userData=True))
        self.assertEqual(self.context.command,'weplay-directory-join-v1:'+'c'*32+':'+'c'*32)
    def test_session_and_stale_data_guard_prevent_exit(self):
        for guard in ('session','stale'):
            self.setUp();self.start();self.context.selected=0
            if guard=='session':self.context.session=True
            else:self.context.time=36000
            self.context.buttons['Beitreten / Join']()
            self.assertEqual(self.context.exits,0);self.assertIsNone(self.context.confirm)
    def test_network_data_is_not_executed_and_unavailable_or_incompatible_cannot_join(self):
        self.start([row(content_id='d'*64)]);self.context.selected=0
        self.context.buttons['Beitreten / Join']();self.assertIsNone(self.context.confirm)
        self.context.raw='return os.execute("never")';self.context.time=1000;self.context.Panel.update()
        self.assertEqual(len(self.context.rows),0);self.assertEqual(self.context.exits,0)

if __name__=='__main__':unittest.main()
