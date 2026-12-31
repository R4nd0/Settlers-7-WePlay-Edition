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
        instance.wake = Mock()
        instance.wake.wait.side_effect = advance
        instance.look()  # the panel is open: every round asks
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

    def test_the_public_list_rests_while_the_game_sits_in_a_room(self):
        with tempfile.TemporaryDirectory() as folder:
            instance=bridge.Bridge(folder,'https://directory.example',{CONTENT})
            self.assertTrue(instance.due())
            instance.fetched=bridge.time.monotonic()
            self.assertFalse(instance.due())  # nobody looks at the list: once a minute
            with patch.object(bridge.time,'monotonic',return_value=instance.fetched+bridge.IDLE_REFRESH_SECONDS):
                self.assertTrue(instance.due())
            instance.look()
            self.assertTrue(instance.due())  # the panel is open: every round asks
            self.assertFalse(instance.wake.is_set())  # the list is new enough
            instance.fetched-=bridge.REFRESH_SECONDS;instance.look()
            self.assertTrue(instance.wake.is_set())
            instance.set_status('in_lobby')
            self.assertFalse(instance.due())
            with patch.object(bridge.time,'monotonic',return_value=instance.fetched+bridge.ROOM_REFRESH_SECONDS):
                self.assertTrue(instance.due())
            instance.set_status('idle')
            self.assertTrue(instance.due())

    def test_a_look_request_is_no_click(self):
        with tempfile.TemporaryDirectory() as folder:
            instance=bridge.Bridge(folder,'https://directory.example',{CONTENT},status=True,auto_open=True)
            data=Path(folder)/'LocalData';data.mkdir()
            (data/bridge.REQUEST).write_text(instance.nonce+':'+bridge.LOOK_ID)
            self.assertIsNone(instance.take_request())
            self.assertFalse((data/bridge.REQUEST).exists())
            self.assertEqual(instance.taken,0);self.assertIsNotNone(instance.auto_open);self.assertIsNotNone(instance.looked)

    def test_temporary_snapshot_write_error_does_not_end_live_refresh(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder:
            instance = bridge.Bridge(Path(folder), 'unused', {CONTENT})
            instance.write = Mock(side_effect=[None, PermissionError(), None])
            later = row(title='New match', expires_at=1100)
            self.run_refresh(instance, [[row()], [later]], [1000, 1010])
            instance.write.assert_called_with([bridge.with_kind(later,'public')])
            self.assertEqual(instance.write.call_count, 3)

    def test_a_row_the_snapshot_cannot_carry_does_not_end_the_refresh(self):
        # Dev.13 left the loop at any ValueError: the list then stayed "not fresh" until the game was restarted.
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder:
            instance = bridge.Bridge(Path(folder), 'unused', {CONTENT})
            later = row(title='Later match', expires_at=1100)
            instance.write = Mock(side_effect=[None, ValueError('bad row'), None, None])
            self.run_refresh(instance, [[row(expires_at=1100)], [later]], [1000, 1010])
            calls = [call.args[0] for call in instance.write.call_args_list]
            # The start, the refused rows, an empty list in their place (the launcher is alive), then the next round.
            self.assertEqual(calls, [[], [bridge.with_kind(row(expires_at=1100), 'public')], [],
                                     [bridge.with_kind(later, 'public')]])

    def test_snapshot_is_data_only_bounded_and_marks_incompatible_games(self):
        raw=bridge.snapshot('c'*32,1,[row(title='";os.execute()')],{CONTENT})
        self.assertNotIn(b'os.execute',raw);self.assertNotIn(b'weplay1.',raw)
        self.assertIn(b'|o|1|4|',raw);self.assertTrue(raw.rstrip(b'\n').endswith(b'|p'))
        self.assertIn(b'|i|1|4|',bridge.snapshot('c'*32,2,[row()],set()))
        good,fake=row(title='Good'),row(id='f'*32,title='A\ud800B')
        self.assertEqual(bridge.snapshot('c'*32,3,[fake,good],{CONTENT}),bridge.snapshot('c'*32,3,[good],{CONTENT}))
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

    def test_a_lan_lobby_stays_joinable_while_its_host_announces_it(self):
        old=row(id='c'*32,expires_at=int(bridge.time.time())+1);now=[dict(old,expires_at=old['expires_at']+60)]
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder:
            root=Path(folder);(root/'LocalData').mkdir()
            instance=bridge.Bridge(root,'unused',{CONTENT},lan_rows=lambda:now)
            instance.write([bridge.with_kind(old,'lan')])
            with patch.object(bridge.time,'time',return_value=old['expires_at']+5):
                self.assertTrue(instance.joinable('c'*32))   # the snapshot's row ran out, the host still announces it
                self.assertFalse(instance.joinable('e'*32))
                now[0]=dict(now[0],state='full',free_slots=0,players=now[0]['capacity'])
                self.assertFalse(instance.joinable('c'*32))
                now.clear()
                self.assertFalse(instance.joinable('c'*32))  # no announcement any more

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

def adapter_join(data,nonce,identifier):
    """The adapter's `directory-join` (native/crossplay_directory_commands.h): the snapshot must carry the
    request's nonce, and the request file is created with CREATE_NEW, so an existing file refuses the click."""
    try:raw=(data/bridge.SNAPSHOT).read_bytes()
    except OSError:return False
    header=bridge.HEADER.encode('ascii')
    if not 0<len(raw)<=32768 or b'\0' in raw or not raw.startswith(header) or raw[len(header):len(header)+32]!=nonce.encode('ascii'):return False
    try:
        with open(data/bridge.REQUEST,'xb') as stream:stream.write((nonce+':'+identifier).encode('ascii'))
    except FileExistsError:return False
    return True


class StatusTests(unittest.TestCase):
    def make(self,**options):
        folder=tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT'));self.addCleanup(folder.cleanup)
        root=Path(folder.name);(root/'LocalData').mkdir()
        return bridge.Bridge(root,'unused',{CONTENT},**options),root/'LocalData'

    def lines(self,data):return (data/bridge.SNAPSHOT).read_text('ascii').splitlines()

    def test_the_status_line_follows_the_header_and_a_change_rewrites_the_snapshot_at_once(self):
        instance,data=self.make(status=True)
        instance.write([row()])
        self.assertEqual(self.lines(data)[:2],[bridge.HEADER+instance.nonce+'|1','#s|idle|-|l|0'])
        self.assertTrue(self.lines(data)[2].startswith('b'*32+'|o|1|4|'))
        instance.set_status('connecting')
        # No waiting for the 10 s refresh: the file changed, with a new sequence and the same rows.
        self.assertEqual(self.lines(data)[:2],[bridge.HEADER+instance.nonce+'|2','#s|connecting|-|l|0'])
        self.assertEqual(len(self.lines(data)),3)
        instance.set_status('failed','lobby_gone')
        self.assertEqual(self.lines(data)[1],'#s|failed|lobby_gone|l|0')
        instance.set_status('failed','lobby_gone')
        self.assertTrue(self.lines(data)[0].endswith('|3'),'an unchanged status must not rewrite the file')

    def test_an_older_panel_gets_the_old_format_without_any_new_line_or_state(self):
        instance,data=self.make()
        instance.write([row()])
        instance.set_status('connecting')
        instance.block('b'*32)
        lines=self.lines(data)
        self.assertEqual(len(lines),2)
        self.assertFalse(any(line.startswith('#') for line in lines))
        # A lobby that cannot be joined now is "started" for a panel that knows no `n`.
        self.assertTrue(lines[1].startswith('b'*32+'|s|1|4|'))
        self.assertEqual(lines,bridge.snapshot(instance.nonce,instance.sequence,[row(state='started',free_slots=0)],{CONTENT}).decode().splitlines())

    def test_flags_carry_the_launcher_language_and_the_open_request_after_a_restart(self):
        instance,data=self.make(status=True,language='d',auto_open=True)
        instance.write([])
        self.assertEqual(self.lines(data)[1],'#s|idle|-|dal|0')
        # The first request shows the player uses the panel: it does not open by itself again.
        (data/bridge.REQUEST).write_text(instance.nonce+':'+'0'*32)
        self.assertEqual(instance.take_request(),'0'*32)
        self.assertEqual(self.lines(data)[1],'#s|idle|-|dl|1')
        expiring,data=self.make(status=True,language='e',auto_open=True)
        expiring.auto_open=bridge.time.monotonic()-1
        expiring.write([])
        self.assertEqual(self.lines(data)[1],'#s|idle|-|el|0')
        self.assertEqual(self.make(status=True,language='fr')[0].flags(),'l')

    def test_the_hosts_closed_room_is_a_flag_its_start_waits_for(self):
        instance,data=self.make(status=True,language='d')
        instance.write([])
        instance.set_closed(True)
        self.assertEqual(self.lines(data)[1],'#s|idle|-|dcl|0')
        sequence=self.lines(data)[0]
        instance.set_closed(True)
        self.assertEqual(self.lines(data)[0],sequence,'an unchanged flag must not rewrite the file')
        instance.set_closed(False)
        self.assertEqual(self.lines(data)[1],'#s|idle|-|dl|0')

    def test_the_panel_can_tell_loading_offline_and_the_reported_lobby_apart(self):
        instance,data=self.make(status=True)
        instance.write([])
        self.assertEqual(self.lines(data)[1],'#s|idle|-|l|0')
        instance.listing='x'
        instance.set_listed('p')
        self.assertEqual(self.lines(data)[1],'#s|idle|-|xp|0')
        instance.listing=''
        instance.set_listed('q')
        self.assertEqual(self.lines(data)[1],'#s|idle|-|q|0')
        instance.set_listed('')
        self.assertEqual(self.lines(data)[1],'#s|idle|-|-|0')
        with self.assertRaises(ValueError):instance.set_listed('z')

    def test_a_blocked_lobby_is_listed_as_not_joinable_and_cannot_be_requested(self):
        instance,data=self.make(status=True)
        instance.write([row(expires_at=4000000000)])
        self.assertTrue(instance.joinable('b'*32))
        instance.block('b'*32)
        self.assertTrue(self.lines(data)[2].startswith('b'*32+'|n|1|4|'))
        self.assertFalse(instance.joinable('b'*32))
        instance.blocked['b'*32]=bridge.time.time()-1
        instance.write(instance.rows)
        self.assertTrue(self.lines(data)[2].startswith('b'*32+'|o|1|4|'))
        self.assertTrue(instance.joinable('b'*32))

    def test_a_lobby_with_other_versions_is_listed_as_such_for_a_while(self):
        instance,data=self.make(status=True)
        instance.write([row(expires_at=4000000000)])
        instance.block('b'*32,version=True)
        self.assertTrue(self.lines(data)[2].startswith('b'*32+'|i|1|4|'))
        self.assertFalse(instance.joinable('b'*32))
        instance.blocked['b'*32]=bridge.time.time()-1
        instance.write(instance.rows)
        self.assertTrue(self.lines(data)[2].startswith('b'*32+'|o|1|4|'))
        instance.block('b'*32)
        self.assertTrue(self.lines(data)[2].startswith('b'*32+'|n|1|4|'))

    def test_the_hosts_game_gets_the_names_in_its_lobby_after_the_status_line(self):
        instance,data=self.make(status=True)
        instance.write([row()])
        instance.set_members(['Host','Gäst'])
        lines=self.lines(data)
        self.assertEqual(lines[1:3],['#s|idle|-|l|0','#m|'+'Host'.encode().hex()+','+'Gäst'.encode().hex()])
        self.assertTrue(lines[3].startswith('b'*32+'|o|1|4|'))
        sequence=lines[0]
        instance.set_members(['Host','Gäst'])
        self.assertEqual(self.lines(data)[0],sequence,'unchanged names must not rewrite the file')
        instance.set_members([])
        self.assertEqual(len(self.lines(data)),3)
        # Bounded: at most eight names of at most 32 characters; nothing without the status line (older panels).
        self.assertEqual(bridge.members_line(['a'*33,*'bcdefghij']),'#m|62,63,64,65,66,67,68,69\n')
        self.assertNotIn(b'#m|',bridge.snapshot('c'*32,1,[],{CONTENT},members=['Host']))

    def test_the_snapshot_with_a_status_line_stays_bounded_and_carries_no_free_text(self):
        raw=bridge.snapshot('c'*32,7,[row(title='x'*48)]*128,{CONTENT},status=('failed','overlay_failed','da',12))
        self.assertLessEqual(len(raw),32768)
        self.assertTrue(raw.startswith(b'weplay-games-ui-v1|'+b'c'*32+b'|7\n#s|failed|overlay_failed|da|12\n'))
        self.assertNotIn(b'\0',raw)
        for state,reason,flags,count in (('Connecting','','',0),('failed','no spaces','',0),('failed','x|y','',0),('','','',0),
                                         ('idle','','\n',0),('idle','','',-1),('idle','','','1'),('idle','','',10**9)):
            with self.assertRaises(bridge.game_directory.DirectoryError):bridge.status_line(state,reason,flags,count)

    def test_every_taken_request_raises_the_count_at_once_so_the_panel_sees_its_click_arrived(self):
        instance,data=self.make(status=True)
        instance.write([])
        (data/bridge.REQUEST).write_text(instance.nonce+':'+'0'*32)
        instance.take_request()
        self.assertEqual(self.lines(data)[1],'#s|idle|-|l|1')
        # A request of another run is removed without counting.
        (data/bridge.REQUEST).write_text('d'*32+':'+'0'*32)
        instance.take_request()
        self.assertEqual(self.lines(data)[1],'#s|idle|-|l|1')
        # The Gold host's restart request through the lock file counts as well; a real lock does not.
        (data/bridge.LOCK_REQUEST).write_text(instance.nonce+':2:'+bridge.RESTART_LOCK.encode().hex())
        instance.take_lock()
        self.assertEqual(self.lines(data)[1],'#s|idle|-|l|2')
        mapname='Maps\\Skirmish\\x'
        (data/bridge.LOCK_REQUEST).write_text(instance.nonce+':3:'+mapname.encode().hex())
        self.assertEqual(instance.take_lock(),(mapname,3))
        self.assertEqual(self.lines(data)[1],'#s|idle|-|l|2')

    def test_a_status_change_survives_a_locked_snapshot_and_the_next_write_carries_it(self):
        instance,data=self.make(status=True)
        instance.write([])
        with patch.object(bridge.os,'replace',side_effect=PermissionError()):
            instance.set_status('verifying')
        self.assertEqual(self.lines(data)[1],'#s|idle|-|l|0')
        instance.write([])
        self.assertEqual(self.lines(data)[1],'#s|verifying|-|l|0')


class RequestTests(unittest.TestCase):
    def make(self,start=False):
        folder=tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT'));self.addCleanup(folder.cleanup)
        root=Path(folder.name);(root/'LocalData').mkdir()
        instance=bridge.Bridge(root,None,{CONTENT},status=True)
        if start:
            instance.start();self.addCleanup(instance.close)
        else:instance.write([])
        return instance,root/'LocalData'

    def test_a_request_of_this_run_is_taken_once_and_the_file_is_gone(self):
        instance,data=self.make()
        self.assertTrue(adapter_join(data,instance.nonce,'0'*32))
        self.assertEqual(instance.take_request(),'0'*32)
        self.assertFalse((data/bridge.REQUEST).exists())
        self.assertIsNone(instance.take_request())
        # The next click of the game is accepted again.
        self.assertTrue(adapter_join(data,instance.nonce,'b'*32))

    def test_a_leftover_request_of_an_earlier_run_never_blocks_the_next_click(self):
        instance,data=self.make()
        # An earlier launcher run died between the game's click and its own poll: the file stayed.
        earlier='d'*32
        (data/bridge.REQUEST).write_text(earlier+':'+'0'*32)
        # This is the dead end of dev.12: the adapter creates the file with CREATE_NEW, so every click fails.
        self.assertFalse(adapter_join(data,instance.nonce,'0'*32))
        self.assertFalse(adapter_join(data,instance.nonce,'0'*32))
        # One poll of the running bridge removes it without acting on it ...
        self.assertIsNone(instance.take_request())
        self.assertFalse((data/bridge.REQUEST).exists())
        self.assertIsNone(instance.pending)
        # ... and the very next click goes through and is acted on.
        self.assertTrue(adapter_join(data,instance.nonce,'0'*32))
        self.assertEqual(instance.take_request(),'0'*32)

    def test_a_leftover_from_before_the_game_start_is_removed_by_the_start_whatever_it_holds(self):
        for content in (b'd'*32+b':'+b'0'*32,b'garbage',b'',b'x'*70000):
            with self.subTest(size=len(content)):
                folder=tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT'));self.addCleanup(folder.cleanup)
                root=Path(folder.name);data=root/'LocalData';data.mkdir()
                for name in (bridge.REQUEST,bridge.LOCK_REQUEST,bridge.SNAPSHOT):(data/name).write_bytes(content)
                instance=bridge.Bridge(root,None,{CONTENT},status=True).start();self.addCleanup(instance.close)
                self.assertFalse((data/bridge.REQUEST).exists())
                self.assertFalse((data/bridge.LOCK_REQUEST).exists())
                self.assertTrue(adapter_join(data,instance.nonce,'0'*32))

    def test_a_file_of_the_wrong_size_is_removed_but_a_write_in_progress_is_not_cut_off(self):
        instance,data=self.make()
        path=data/bridge.REQUEST
        path.write_bytes((instance.nonce+':').encode('ascii'))  # the adapter is between CreateFile and WriteFile
        self.assertIsNone(instance.take_request())
        self.assertTrue(path.exists())
        path.write_bytes((instance.nonce+':'+'b'*32).encode('ascii'))
        self.assertEqual(instance.take_request(),'b'*32)
        # A file that stays malformed is a leftover: gone after a second.
        for content in (b'short',b'x'*65,b'y'*900,(instance.nonce+':'+'B'*32).encode('ascii')):
            with self.subTest(content=content[:12]):
                path.write_bytes(content)
                self.assertIsNone(instance.take_request())
                self.assertTrue(path.exists())
                instance.malformed_since-=1.1
                self.assertIsNone(instance.take_request())
                self.assertFalse(path.exists())
                self.assertTrue(adapter_join(data,instance.nonce,'0'*32))
                self.assertEqual(instance.take_request(),'0'*32)

    def test_a_closed_bridge_only_takes_its_own_request(self):
        instance,data=self.make()
        (data/bridge.REQUEST).write_text('d'*32+':'+'0'*32)
        self.assertIsNone(instance.take_request(owner=False))
        self.assertTrue((data/bridge.REQUEST).exists())

    def test_restart_cancel_and_left_ids_are_requests_but_never_a_pending_lobby(self):
        from crossplay_late_join import CANCEL_ID,LEFT_ID,RESTART_ID
        instance,data=self.make()
        instance.write([row(id=RESTART_ID,expires_at=4000000000),row(id=LEFT_ID,expires_at=4000000000)])
        self.assertFalse(instance.joinable(RESTART_ID) or instance.joinable(LEFT_ID))
        for identifier in (RESTART_ID,CANCEL_ID,LEFT_ID):
            self.assertTrue(adapter_join(data,instance.nonce,identifier))
            self.assertIsNone(instance.check_request())
            self.assertFalse((data/bridge.REQUEST).exists())
            self.assertTrue(adapter_join(data,instance.nonce,identifier))
            self.assertEqual(instance.take_request(),identifier)

    def test_a_request_for_a_lobby_that_is_not_listed_as_open_is_consumed_and_not_pending(self):
        instance,data=self.make()
        instance.write([row(state='started',free_slots=0)])
        self.assertTrue(adapter_join(data,instance.nonce,'b'*32))
        self.assertIsNone(instance.check_request())
        self.assertFalse((data/bridge.REQUEST).exists())

    def test_an_oversized_or_foreign_lock_file_never_stays(self):
        instance,data=self.make()
        path=data/bridge.LOCK_REQUEST
        for content in ('x'*2000,'d'*32+':2:'+'ab'*4,''):
            path.write_text(content)
            self.assertIsNone(instance.take_lock())
            self.assertFalse(path.exists())
        path.write_text(instance.nonce+':2:'+bridge.RESTART_LOCK.encode().hex())
        self.assertEqual(instance.take_lock(),(bridge.RESTART_LOCK,2))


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
label={create=function()return 1 end,setContent=function(_,text)C.notice=text[1] end},image={create=function()return 1 end,setColor=function()end},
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
    def test_a_listed_game_has_up_to_eight_seats(self):
        for players,capacity in ((1,5),(4,6),(6,7),(7,8)):
            self.setUp();self.start([row(players=players,capacity=capacity,free_slots=capacity-players)])
            self.assertIn('%d/%d'%(players,capacity),str(self.context.rows[1].text))
        self.context.raw=self.context.raw.replace('|7|8|','|7|9|');self.context.time=1000;self.context.Panel.update()
        self.assertEqual(len(self.context.rows),0)
    def test_an_adapter_that_binds_a_room_late_keeps_the_game_open_and_says_so_in_its_title_line(self):
        self.start();self.context.selected=0;self.context.accept=True;self.context.late='0'
        self.context.buttons['Beitreten / Join']();self.context.confirm(self.lua.table(userData=True))
        self.assertEqual(self.context.exits,0)
        self.assertEqual(self.context.command,'weplay-directory-join-v1:'+'c'*32+':'+'b'*32)
        self.assertIn('WePlay is joining the lobby',self.context.notice)
        # No message box and no fixed timer that declares a failure after two minutes.
        self.context.time+=121000;self.context.Panel.update()
        self.assertEqual((self.context.exits,self.context.messages),(0,0))
        self.assertNotIn('Could not join',self.context.notice)
    def test_the_fallback_list_says_what_is_wrong_without_a_message_box(self):
        self.context.raw=False  # the adapter has the command, but there is no snapshot: the launcher is not running
        self.context.Panel.create(None);self.context.buttons['WePlay Online']()
        self.assertIn('The WePlay launcher is not running',self.context.notice)
        self.assertEqual(self.context.messages,0)
        self.setUp();self.context.late='0'
        self.start();self.context.selected=0;self.context.accept=False
        self.context.buttons['Lobby erstellen / Create lobby']()
        self.assertIn('The request was not accepted',self.context.notice)
        self.context.time=36000;self.context.Panel.update()
        self.assertIn('No fresh game list from the launcher',self.context.notice)
        self.assertEqual(self.context.messages,0)
        source=(ROOT/'tools/game-directory/session_list.lua').read_text(encoding='utf-8')
        for gone in ('messageBox','120000','Connect the directory in the launcher'):self.assertNotIn(gone,source)
    def test_the_status_line_of_the_launcher_and_unknown_marked_lines_are_not_lobbies(self):
        raw=bridge.snapshot('c'*32,1,[row(),row(id='d'*32,title='Sleepy')],{CONTENT},status=('connecting','','d',3),blocked={'d'*32}).decode('ascii')
        self.context.raw=raw.replace('\n','\n#x|later addition\n',1)
        self.context.Panel.create(None);self.context.buttons['WePlay Online']()
        self.assertEqual(len(self.context.rows),2)
        self.assertEqual(self.context.rows[1].id,'b'*32)
        self.assertIn('Not joinable right now',str(self.context.rows[2].text))
        self.assertFalse(self.context.rows[2].enabled)
    def test_with_the_main_menu_panel_present_the_button_opens_that_panel(self):
        def panel(offered):
            return self.lua.eval('function(C,offered) C.opened=0;return {offered=function()return offered end,open=function()C.opened=C.opened+1 end} end')(self.context,offered)
        self.context.G.weplayLobbyChoice=panel(True)
        self.context.raw=bridge.snapshot('c'*32,1,[row()],{CONTENT}).decode('ascii')
        self.context.Panel.create(None);self.context.buttons['WePlay Online']()
        self.assertEqual(self.context.opened,1)
        self.assertNotIn('Beitreten / Join',self.context.buttons)
        # A game the panel is not offered to (started in a room by the launcher) keeps the list of this script.
        self.setUp()
        self.context.G.weplayLobbyChoice=panel(False)
        self.start()
        self.assertEqual(self.context.opened,0);self.assertIn('Beitreten / Join',self.context.buttons)
    def test_a_lan_start_has_no_weplay_online_button_on_the_lan_page(self):
        self.context.G.weplayLobbyChoice=self.lua.eval('{lanStart=function()return true end}')
        self.context.raw=bridge.snapshot('c'*32,1,[],set(),status=('lan_start','','d',0)).decode('ascii')
        self.context.Panel.create(None)
        self.assertNotIn('WePlay Online',self.context.buttons)
    def test_a_late_bound_adapter_offers_a_new_lobby_and_asks_the_launcher_for_it(self):
        self.context.late='0'
        self.start()
        self.assertIn('Lobby erstellen / Create lobby',self.context.buttons)
        self.context.accept=True
        # A new lobby has no map: one press asks the launcher at once (the host picks any map in the game's browser).
        self.context.buttons['Lobby erstellen / Create lobby']()
        self.assertEqual(self.context.command,'weplay-directory-join-v1:'+'c'*32+':'+'0'*32)
        self.assertEqual((self.context.exits,self.context.messages),(0,0))
        self.assertIn('WePlay is joining the lobby',self.context.notice)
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
