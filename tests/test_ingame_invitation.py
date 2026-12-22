import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools/installer'),str(ROOT/'work/lua-test-runtime')]
import ingame_invitation as bridge
import json
from join_crypto import encoded
PUBLIC='weplay-directory1.'+encoded(json.dumps(dict(v=1,origin='https://weplay-multiplayer.weplay-community.workers.dev')).encode('ascii'))
try:
    from lupa.lua51 import LuaRuntime
except ImportError:LuaRuntime=None


class BridgeTests(unittest.TestCase):
    def test_game_modes_never_return_private_room_credentials(self):
        self.assertEqual(bridge.configuration(None,None,None),('unavailable',None))
        self.assertEqual(bridge.configuration({},None,None),('lan',None))
        self.assertEqual(bridge.configuration({},dict(invitation='weplay1.synthetic-secret'),None),('guest',None))
        self.assertEqual(bridge.configuration({},dict(invitation=None),None),('private',None))
        with patch.object(bridge.game_directory,'configured',return_value='https://weplay-multiplayer.weplay-community.workers.dev'):
            mode,code=bridge.configuration({},dict(invitation=None,public_lobby=True),None)
            self.assertEqual(mode,'public');self.assertEqual(bridge.game_directory.parse_code(code)[1],None)
        with self.assertRaises(ValueError):bridge.Bridge(ROOT/'work','public',lambda **value:None,public_code='weplay1.secret')
    def test_current_run_host_only_rate_limited_and_cleaned(self):
        base=Path(os.environ.get('S7_TEST_TEMP_ROOT',ROOT/'work/test-temp'));base.mkdir(parents=True,exist_ok=True)
        for mode in ('private','public','lan','guest','unavailable'):
            with self.subTest(mode=mode),tempfile.TemporaryDirectory(dir=base) as temporary:
                calls=[];now=[0]
                instance=bridge.Bridge(temporary,mode,lambda **value:calls.append(value),
                    public_code=PUBLIC if mode=='public' else None,clock=lambda:now[0]).start()
                # Deterministic polling, without the asynchronous dispatcher.
                instance.stop.set();instance.thread.join();instance.stop.clear()
                data=Path(temporary)/'LocalData'
                raw=(data/bridge.SNAPSHOT).read_text()
                self.assertEqual(raw,bridge.HEADER+instance.nonce+'|'+mode+'\n')
                for token in ('z'*32,'a'*500,instance.nonce,instance.nonce):
                    (data/bridge.REQUEST).write_text(token);instance.poll()
                expected=1 if mode in ('private','public') else 0
                self.assertEqual(len(calls),expected)
                if expected:
                    self.assertEqual(calls[0]['run'],instance.nonce)
                    self.assertEqual(set(calls[0]),{'run','mode'}|({'code'} if mode=='public' else set()))
                now[0]=3;(data/bridge.REQUEST).write_text(instance.nonce);instance.poll()
                self.assertEqual(len(calls),expected*2)
                instance.close();self.assertFalse((data/bridge.SNAPSHOT).exists());self.assertFalse((data/bridge.REQUEST).exists())
                # A request written after shutdown is never dispatched.
                (data/bridge.REQUEST).write_text(instance.nonce);instance.poll()
                self.assertEqual(len(calls),expected*2)

    def test_public_without_directory_never_emits_room_code(self):
        base=ROOT/'work/test-temp';base.mkdir(parents=True,exist_ok=True)
        with tempfile.TemporaryDirectory(dir=base) as temporary:
            calls=[];instance=bridge.Bridge(temporary,'public',lambda **value:calls.append(value)).start()
            (instance.data/bridge.REQUEST).write_text(instance.nonce);instance.poll()
            instance.close();self.assertEqual(calls,[])

    def test_invitation_click_survives_temporary_request_file_sharing(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get('S7_TEST_TEMP_ROOT')) as folder:
            notify = Mock()
            instance = bridge.Bridge(folder, 'private', notify)
            loops = []
            def thread(*, target, **_options):
                loops.append(target)
                return Mock()
            with patch.object(bridge.threading, 'Thread', side_effect=thread):
                instance.start()
            request = instance.data / bridge.REQUEST
            request.write_text(instance.nonce)
            instance.stop = Mock()
            instance.stop.is_set.return_value = False
            instance.stop.wait.side_effect = [False, False, True]
            original_open = Path.open
            tries = []
            def open_after_native_write(path, mode='r', *args, **kwargs):
                if path == request and mode == 'rb':
                    tries.append(path)
                    if len(tries) == 1:
                        raise PermissionError('native writer still holds request')
                return original_open(path, mode, *args, **kwargs)
            with patch.object(Path, 'open', open_after_native_write):
                loops[0]()
            self.assertEqual(tries, [request, request])
            notify.assert_called_once_with(run=instance.nonce, mode='private')
            self.assertFalse(request.exists())


@unittest.skipIf(LuaRuntime is None,'Optional private Lua 5.1 runtime')
class LuaTests(unittest.TestCase):
    def test_all_modes_and_malformed_fallback_never_call_legacy_overlay(self):
        source=(ROOT/'tools/game-directory/host_invitation.lua').read_text(encoding='utf-8')
        for mode in ('private','public','lan','guest','unknown','missing','malformed'):
            with self.subTest(mode=mode):
                lua=LuaRuntime(unpack_returned_tuples=True)
                context=lua.execute('''
local C={messages=0,requests=0,accept=true}
C.G={UI={WriteToConsole=function(command)
if command=="weplay-invitation-read-v1" then return C.raw end if command=="weplay-crossplay-v1:mode" then return "solo" end C.command=command;C.requests=C.requests+1;return C.accept end},
Network={ShowInviteOverlay=function()error("Legacy overlay must never be called")end},
ui={messageBox=function(title,text)C.messages=C.messages+1;C.text=text end}}
return C
''')
                context.raw=None if mode=='missing' else ('return os.execute("never")' if mode=='malformed' else bridge.HEADER+'a'*32+'|'+mode+'\n')
                action=lua.execute(source,context.G);action()
                self.assertEqual(context.requests,1 if mode in ('private','public') else 0)
                self.assertEqual(context.messages,0 if mode in ('private','public') else 1)
                if context.requests:
                    self.assertEqual(context.command,'weplay-invitation-open-v1:'+'a'*32)
                    context.accept=False;action();self.assertEqual(context.messages,1)

    HISTORY_HOST='''
local C={messages=0,sent={},started=0,time=0,members="",text={},chat={},flags="d",ended=""}
C.G={UI={WriteToConsole=function(command)
if command=="weplay-crossplay-v1:mode" then return "room-host" end
if command=="weplay-crossplay-v1:late-bound" then return "1" end
if command=="weplay-crossplay-v1:room-end" then return C.ended end
if command=="weplay-crossplay-v1:room-saved-seats" then return C.savedSeats or "" end
if command=="weplay-directory-read-v1" then return "weplay-games-ui-v1|"..string.rep("b",32).."|7\\n#s|in_lobby|-|"..C.flags.."|0\\n"..C.members end
if C.busy then return false end C.sent[#C.sent+1]=command;return true end},
Game={GetRunTime=function()C.time=C.time+600;return C.time end},
Network={Services={SessionConfig={PlayerSlotState={Open=0,Closed=1,Human=2,CPU=3}}},GetPlayerSlotState=function(slot) return (C.seats or {})[slot] or 0 end,GetMap=function()return "Maps\\\\Skirmish\\\\a" end,GetNbPlayerSlots=function()return 3 end,IsHost=function()return true end},
require=function()return {weplayNeoLogistics={networkState=function()return C.neo or "1" end}} end,
ui={messageBox=function(title,text)C.messages=C.messages+1 end,enable=function(id,on)C.enabled=on end,isEnabled=function()return C.ready end},
button={create=function(frame,position,text,class,callback)C.click=callback;return 1 end},
label={create=function()C.labels=(C.labels or 0)+1;return C.labels end,setContent=function(id,content)C.text[id]=content[1] end},
system={getScreenSize=function()return 1024,768 end},font={small=1}}
C.G.UI.Anchor={Top=1,Left=1}
C.Panel={create=function()C.G.button.create(nil,nil,"START",nil,function()C.started=C.started+1 end)end,update=function()end,destroy=function()end}
return C
'''

    def history_host(self,neo=None):
        lua=self.lua=LuaRuntime(unpack_returned_tuples=True)
        context=lua.execute(self.HISTORY_HOST)
        context.neo=neo
        lua.execute((ROOT/'tools/neo-logistics/lobby_ui.lua').read_text(encoding='utf-8'),context.G,context.Panel,
                    lua.eval('function(c) return function() return {startButton=1,frame=1,chatOutput={addChatMsg=function(text) c.chat[#c.chat+1]=text end}} end end')(context))
        context.Panel.create()
        return context

    def test_one_start_of_a_late_bound_room_host_closes_the_room_and_starts_when_everyone_is_ready(self):
        context=self.history_host()
        room=lambda:[line for line in context.chat.values() if line.startswith('WePlay:')][-1]  # the status lines are local lobby chat lines
        mapHex='Maps\\Skirmish\\a'.encode().hex()
        # In its lobby the host's game reports its map at once: only then is the lobby listed.
        self.assertEqual(list(context.sent.values()),['weplay-room-lock-v1:'+'b'*32+':3:'+('weplay:map:'.encode().hex()+mapHex)])
        self.assertEqual(room(),'WePlay: In der Liste. Warte auf Mitspieler.')
        context.click()  # nobody joined: no lock, no message box, the line says why
        self.assertEqual((context.started,len(context.sent),context.messages),(0,1,0))
        self.assertEqual(room(),'WePlay: Noch ist niemand beigetreten.')
        context.members='#m|'+'Host'.encode().hex()+','+'Gast'.encode().hex()+'\n'
        for _ in range(8):context.Panel.update()  # the refusal goes after a few seconds, the names show
        self.assertEqual(room(),'WePlay: Beigetreten Host, Gast (2/3). START startet das Spiel.')
        context.ready=True
        context.click()
        self.assertEqual(context.started,0)  # the click asks the launcher to close the room first
        self.assertEqual(list(context.sent.values())[1],'weplay-room-lock-v1:'+'b'*32+':3:'+mapHex)
        self.assertEqual(room(),'WePlay: Der Raum wird geschlossen ...')
        context.Panel.update();self.assertEqual(context.started,0)  # everyone is ready, but the room is not closed yet
        context.flags='dc';context.ready=False;context.Panel.update()
        self.assertEqual(room(),'WePlay: Raum geschlossen. Das Spiel startet, sobald alle bereit sind.')
        self.assertEqual(context.started,0)  # nobody is ready now
        context.ready=True;context.Panel.update()
        self.assertEqual(context.started,1)  # one click started the game once the room was closed and everyone was ready
        context.Panel.update();self.assertEqual(context.started,1)
        self.assertEqual((context.messages,len(context.sent)),(0,2))  # no message boxes, no further report or lock
        lines=list(context.chat.values())
        self.assertEqual(lines.count('NEO-Logistics: AN'),1)  # every distinct status text is posted once, not every frame
        self.assertEqual(len(lines),len(set(lines)))
        self.assertFalse(context.text[3] if 3 in context.text else '')  # no separate status labels any more

    def test_seats_taken_by_computer_players_are_reported_and_a_busy_launcher_does_not_eat_the_start(self):
        context=self.history_host()
        context.members='#m|'+'Host'.encode().hex()+','+'Gast'.encode().hex()+'\n'
        for _ in range(3):context.Panel.update()
        self.assertEqual(len(context.sent),1)  # every seat is for people: nothing to tell beyond the map
        table=context.seats=self.lua.table(2,2,3)
        for _ in range(3):context.Panel.update()
        place=lambda n:'weplay-room-lock-v1:'+'b'*32+':3:'+('weplay:places:%d:'%n).encode().hex()+'Maps\\Skirmish\\a'.encode().hex()
        self.assertEqual(list(context.sent.values())[1:],[place(2)])
        table[3]=0;context.Panel.update()
        self.assertEqual(list(context.sent.values())[2:],[place(3)])
        context.busy=True;context.click()  # the launcher has not read that report yet
        self.assertNotIn('kann nicht geschlossen',list(context.chat.values())[-1])
        context.busy=False;context.Panel.update()
        self.assertEqual(list(context.sent.values())[3:],['weplay-room-lock-v1:'+'b'*32+':3:'+'Maps\\Skirmish\\a'.encode().hex()])
        context=self.history_host()
        context.savedSeats='2'  # the host loaded a save of two people: the third seat is not for a guest
        context.Panel.update()
        self.assertEqual(list(context.sent.values())[1:],[place(2)])

    def test_the_neo_comparison_is_told_once_and_later_only_a_real_change(self):
        context=self.history_host('unavailable')
        neo=lambda:[line for line in context.chat.values() if line.startswith('NEO-Logistics:')]
        # Every join, Ready and START compares the settings again for a moment (owner report 2026-12-22: the lines repeated).
        for value in ('unavailable','0','unavailable','0','unavailable','0'):
            context.neo=value;context.Panel.update()
        self.assertEqual(neo(),['NEO-Logistics: Einstellungen werden abgeglichen','NEO-Logistics: AUS'])
        context.neo='unavailable';context.Panel.update()
        context.neo='1';context.Panel.update()
        self.assertEqual(neo()[2:],['NEO-Logistics: AN'])

    def test_a_room_the_launcher_does_not_close_stays_open_and_start_works_again(self):
        context=self.history_host()
        context.members='#m|'+'Host'.encode().hex()+','+'Gast'.encode().hex()+'\n'
        context.ready=True;context.click()
        seen=set()
        for _ in range(20):context.Panel.update();seen.update(context.chat.values())  # no flag c within the wait
        self.assertIn('WePlay: Der Raum konnte nicht geschlossen werden. START erneut druecken.',seen)
        self.assertEqual(context.started,0)
        context.click();self.assertEqual(len(context.sent),3)  # START closes again

    def test_a_room_that_ended_is_a_line_in_the_lobby_and_start_stays_off(self):
        for kind,text in (('late','Lobby verlassen, dann ueber WePlay Online erneut beitreten'),('room','vor dem Spielstart beendet'),
                          ('lobby','beim Aufbau der Lobby beendet')):
            with self.subTest(kind=kind):
                context=self.history_host()
                context.ended=kind
                for _ in range(2):context.Panel.update()
                self.assertIn(text,context.text[1])
                self.assertIs(context.enabled,False)  # START (and Ready) stay disabled in a lobby without a room
                self.assertEqual(context.messages,0)
        context=self.history_host()
        for _ in range(2):context.Panel.update()
        self.assertFalse(context.text[1])  # nothing ended: no line

    def test_a_gold_room_that_ended_is_a_line_in_the_lobby_and_start_stays_off(self):
        lua=LuaRuntime(unpack_returned_tuples=True)
        context=lua.execute('''
local C={messages=0,time=0,text={},ended="",enables={}}
C.G={UI={WriteToConsole=function(command)
if command=="weplay-crossplay-v1:mode" then return "room-guest" end
if command=="weplay-crossplay-v1:room-end" then return C.ended end
return false end,Anchor={Top=1,Left=1}},
Game={GetRunTime=function()C.time=C.time+600;return C.time end},
Network={IsHost=function()return false end},
require=function()return {create=function()return {addItem=function()return 1 end,setSelectedItem=function()end,getWidget=function()return 9 end} end,
  groupType={},arrangeOrder={},buttonPlacement={}} end,
ui={messageBox=function()C.messages=C.messages+1 end,enable=function(id,on)C.enables[id]=on end,isEnabled=function()return true end},
button={create=function()return 1 end},
label={create=function()C.labels=(C.labels or 0)+1;return C.labels end,setContent=function(id,content)C.text[id]=content[1] end},
system={getScreenSize=function()return 1024,768 end},font={small=1}}
C.Panel={create=function()end,update=function()end,destroy=function()end,updatePlayerSlots=function()end}
return C
''')
        lua.execute((ROOT/'tools/gold/neo_lobby.lua').read_text(encoding='utf-8'),context.G,context.Panel,
                    lua.eval('function() return {startButton=1,frame=1,slots={{readyButtonID=5}}} end'),True)
        context.Panel.create()
        self.assertFalse(context.text[1])
        context.ended='late';context.Panel.update();context.Panel.update()
        self.assertIn('Lobby verlassen, dann ueber WePlay Online erneut beitreten',context.text[1])
        self.assertEqual((context.enables[1],context.enables[5],context.messages),(False,False,0))

if __name__=='__main__':unittest.main()
