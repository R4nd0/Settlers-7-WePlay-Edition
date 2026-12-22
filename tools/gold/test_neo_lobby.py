"""Host authority, native rejection and lifecycle checks for the Gold option."""
from pathlib import Path
import sys
import unittest

try:
    from lupa.lua51 import LuaRuntime
except ImportError:
    LuaRuntime = None


@unittest.skipIf(LuaRuntime is None, 'Lua 5.1 runtime unavailable')
class NeoLobbyTests(unittest.TestCase):
    def setUp(self):
        self.lua = LuaRuntime()
        self.c = self.lua.execute('''
local C={host=true,state="selected:0",capabilities="NEO-FIFO-INTENT-1",commands={},enabled=false,selected=false,accept=true,width=1920}
local O={groupType={checkBoxGroup=1},arrangeOrder={heightFirst=1},buttonPlacement={toLeft=1}}
O.create=function(frame,pos,width,height,a,font,kind,order,columns,placement,callback)
 C.position=pos;C.optionWidth=width
 C.callback=callback;return {addItem=function(label,tooltip) C.label=label;return 1 end,
 setSelectedItem=function(id,value) C.selected=value;callback(id,value) end,getWidget=function()return 17 end}
end
C.G={require=function(name) assert(name=="local.ui.optionsGroup");return O end,
 UI={Anchor={}},font={small=1},system={getScreenSize=function()return C.width,1080 end},
 button={create=function()return 1 end},
 label={create=function()C.labels=(C.labels or 40)+1;return C.labels end,setContent=function(id,content)C.labelText=C.labelText or {};C.labelText[id]=content[1] end},
 Network={IsHost=function()return C.host end},ui={enable=function(widget,value)assert(widget==17);C.enabled=value end,isEnabled=function()return C.enabled end}}
C.G.UI.WriteToConsole=function(command)
 if command=="weplay-crossplay-v1:mode" then return C.roomMode end
 if command:sub(1,20)=="weplay-crossplay-v1:" then return false end -- room commands: an early-bound room (no lock)
 if C.mixed then
  assert(command:sub(1,24)=="weplay-crossplay-neo-v1:")
  command=command:sub(25)
  if command=="capabilities" then return C.capabilities end
  if command=="selection" then return type(C.state)=="string" and C.state:match("^%a+:([01])$") or false end
  if command=="selectable" then
   if C.selectable~=nil then return C.selectable and "1" or "0" end
   return C.host and type(C.state)=="string" and C.state:match("^selected:[01]$") and "1" or "0"
  end
  C.commands[#C.commands+1]=command
  if not C.accept then return false end
  if command=="stage:1" then C.state="selected:1" elseif command=="stage:0" then C.state="selected:0" else error(command) end
  return "1"
 end
 assert(command:sub(1,18)=="weplay-neo-lab-v1:")
 command=command:sub(19)
 if command=="setup-capabilities" then return C.capabilities end
 if command=="setup-state" then return C.state end
 C.commands[#C.commands+1]=command
 if not C.accept then return false end
 if command=="setup:1" then C.state="selected:1" elseif command=="setup:0" then C.state="selected:0" else error(command) end
 return "1"
end
C.Panel={create=function()C.created=true end,update=function()C.updated=true end,destroy=function()C.destroyed=true end}
C.State={frame=7}
return C
''')
        self.c.mixed = getattr(self, 'mixed', False)
        self.lua.execute(Path(__file__).with_name('neo_lobby.lua').read_text(encoding='utf-8'),
                         self.c.G, self.c.Panel, self.lua.eval('function(c)return function()return c.State end end')(self.c), self.c.mixed)
        self.c.Panel.create()

    def test_host_can_enable_and_disable_through_same_visible_action(self):
        self.assertTrue(self.c.enabled)
        self.assertFalse(self.c.selected)
        self.assertEqual(len(self.c.commands), 0)  # programmatic refresh is not a new host action
        self.assertTrue(self.c.Panel.weplaySelectNEO(True))
        self.assertTrue(self.c.selected)
        self.assertTrue(self.c.Panel.weplaySelectNEO(False))
        self.assertFalse(self.c.selected)
        prefix = 'stage:' if self.c.mixed else 'setup:'
        self.assertEqual([self.c.commands[i] for i in (1, 2)], [prefix+'1', prefix+'0'])

    def test_guest_and_locked_match_cannot_change_choice(self):
        self.c.host = False
        self.c.Panel.update()
        self.assertFalse(self.c.Panel.weplaySelectNEO(True))
        self.c.host, self.c.state = True, 'locked:1'
        self.c.Panel.update()
        self.assertTrue(self.c.selected)
        self.assertFalse(self.c.enabled)
        self.assertFalse(self.c.Panel.weplaySelectNEO(False))
        self.assertEqual(len(self.c.commands), 0)

    def test_native_rejection_restores_authoritative_checkbox_state(self):
        self.c.accept = False
        self.assertFalse(self.c.Panel.weplaySelectNEO(True))
        self.assertFalse(self.c.selected)
        self.assertEqual(self.c.state, 'selected:0')

    def test_unknown_state_or_unsupported_adapter_disables_option(self):
        for value in (False, 'selected:2', '1', 'locked:0garbage'):
            self.c.state = value
            self.c.Panel.update()
            self.assertFalse(self.c.enabled)
        self.c.state, self.c.capabilities = 'selected:0', False
        self.c.Panel.update()
        self.assertFalse(self.c.enabled)

    def test_destroy_forgets_old_widgets(self):
        self.c.Panel.destroy()
        self.assertTrue(self.c.destroyed)
        self.assertFalse(self.c.Panel.weplaySelectNEO(True))

    def test_checkbox_fits_small_and_normal_original_render_sizes(self):
        for width in (480, 1024, 1920):
            self.c.Panel.destroy()
            self.c.width = width
            self.c.Panel.create()
            self.assertGreaterEqual(self.c.position.x, 0)
            self.assertLessEqual(self.c.position.x+self.c.optionWidth, width)


@unittest.skipIf(LuaRuntime is None, 'Lua 5.1 runtime unavailable')
class GoldRoomHostLobbyTests(unittest.TestCase):
    """The Gold host of a room without a map: map report, joined players, one START (no message boxes)."""
    def test_the_host_reports_its_map_shows_who_joined_and_one_start_closes_the_room(self):
        lua = LuaRuntime()
        c = lua.execute('''
local C={sent={},started=0,time=0,members="",text={},chat={},messages=0,flags="e"}
local O={groupType={checkBoxGroup=1},arrangeOrder={heightFirst=1},buttonPlacement={toLeft=1}}
O.create=function()return {addItem=function()return 1 end,setSelectedItem=function()end,getWidget=function()return 17 end} end
C.G={require=function()return O end,UI={Anchor={}},font={small=1},system={getScreenSize=function()return 1920,1080 end},
 Game={GetRunTime=function()C.time=C.time+600;return C.time end},
 Network={Services={SessionConfig={PlayerSlotState={Open=0,Closed=1,Human=2,CPU=3}}},GetPlayerSlotState=function(slot) return (C.seats or {})[slot] or 0 end,IsHost=function()return true end,GetMap=function()return "Maps\\\\Skirmish\\\\a" end,GetNbPlayerSlots=function()return 2 end},
 ui={enable=function()end,isEnabled=function(id)return id~=5 or C.ready end,messageBox=function()C.messages=C.messages+1 end},
 label={create=function()C.labels=(C.labels or 8)+1;return C.labels end,setContent=function(id,content)C.text[id]=content[1] end},
 button={create=function(frame,position,text,class,callback)C.click=callback;return 5 end}}
C.G.UI.WriteToConsole=function(command)
 if command=="weplay-crossplay-v1:mode" then return "room-host" end
 if command=="weplay-crossplay-v1:late-bound" then return "1" end
 if command=="weplay-crossplay-v1:directory-read" then return "weplay-games-ui-v1|"..string.rep("c",32).."|3\\n#s|in_lobby|-|"..C.flags.."|0\\n"..C.members end
 if command:sub(1,30)=="weplay-crossplay-v1:room-lock:" then if C.busy then return "0" end C.sent[#C.sent+1]=command;return "1" end
 return false
end
C.Panel={create=function()C.G.button.create(nil,nil,"START",nil,function()C.started=C.started+1 end)end,update=function()end,destroy=function()end}
C.State={frame=7,startButton=5,chatOutput={addChatMsg=function(text)C.chat[#C.chat+1]=text end}}
return C
''')
        lua.execute(Path(__file__).with_name('neo_lobby.lua').read_text(encoding='utf-8'),
                    c.G, c.Panel, lua.eval('function(c)return function()return c.State end end')(c), True)
        c.Panel.create()
        self.lua = lua
        self.c = c
        map_hex = 'Maps\\Skirmish\\a'.encode().hex()
        self.assertEqual(list(c.sent.values()), ['weplay-crossplay-v1:room-lock:' + 'c'*32 + ':2:' + 'weplay:map:'.encode().hex() + map_hex])
        self.assertEqual(list(c.chat.values())[-1], 'WePlay: listed. Waiting for players to join.')
        c.click()
        self.assertEqual((c.started, len(c.sent), list(c.chat.values())[-1]), (0, 1, 'WePlay: nobody has joined yet.'))
        c.members = '#m|' + 'Host'.encode().hex() + ',' + 'Guest'.encode().hex() + '\n'
        for _ in range(8):
            c.Panel.update()
        self.assertEqual(list(c.chat.values())[-1], 'WePlay: joined Host, Guest (2/2). START starts the game.')
        c.click()
        self.assertEqual(list(c.sent.values())[1], 'weplay-crossplay-v1:room-lock:' + 'c'*32 + ':2:' + map_hex)
        self.assertEqual((c.started, list(c.chat.values())[-1]), (0, 'WePlay: closing the room ...'))
        c.ready = True
        c.Panel.update()
        self.assertEqual(c.started, 0)  # not before the launcher reports the room closed (flag c)
        c.flags = 'ec'
        c.Panel.update()
        self.assertEqual((c.started, c.messages, len(c.sent)), (1, 0, 2))
        # A guest leaves before the match: the launcher reports the room open again, START closes it anew.
        c.flags = 'e'
        for _ in range(3):
            c.Panel.update()
        self.assertIn('WePlay: a player left before the match began. The room is open again.', list(c.chat.values()))
        c.click()
        self.assertEqual((c.started, len(c.sent)), (1, 3))
        c.flags = 'ec'
        c.Panel.update()
        self.assertEqual((c.started, c.messages), (2, 0))

    def test_seats_taken_by_computer_players_are_reported_and_a_busy_launcher_does_not_eat_the_start(self):
        self.test_the_host_reports_its_map_shows_who_joined_and_one_start_closes_the_room()
        lua, c = self.lua, self.c
        c.Panel.destroy()
        c.flags, c.started, c.sent = 'e', 0, lua.table()
        lua.execute('local C=... C.G.Network.GetNbPlayerSlots=function() return 4 end C.seats={2,2,3,1}', c)
        c.Panel.create()
        for _ in range(3):
            c.Panel.update()
        places = 'weplay-crossplay-v1:room-lock:' + 'c'*32 + ':4:' + 'weplay:places:2:'.encode().hex()
        self.assertEqual([line.startswith(places) for line in c.sent.values()][-1:], [True])
        count = len(c.sent)
        for _ in range(3):
            c.Panel.update()
        self.assertEqual(len(c.sent), count)  # told once
        lua.execute('local C=... C.seats={2,2,0,1}', c)
        c.Panel.update()
        c.busy = True  # the launcher has not read that report yet
        c.click()
        self.assertNotIn('cannot be closed', list(c.chat.values())[-1])
        c.busy = False
        c.Panel.update()
        self.assertEqual(list(c.sent.values())[-1], 'weplay-crossplay-v1:room-lock:' + 'c'*32 + ':4:' + 'Maps\\Skirmish\\a'.encode().hex())


class MixedNeoLobbyTests(NeoLobbyTests):
    mixed = True

    def test_room_host_uses_network_checkbox_without_explicit_flag(self):
        self.c.roomMode = 'room-host'
        panel = self.lua.eval('{create=function() end, update=function() end, destroy=function() end}')
        self.lua.execute(Path(__file__).with_name('neo_lobby.lua').read_text(encoding='utf-8'),
                         self.c.G, panel, self.lua.eval('function(c)return function()return c.State end end')(self.c))
        panel.create()
        self.assertTrue(panel.weplaySelectNEO(True))
        self.assertTrue(self.c.selected)
        self.assertEqual(self.c.commands[1], 'stage:1')

    def test_only_selectable_native_host_initializes_default_once(self):
        self.c.Panel.destroy()
        self.c.state, self.c.selectable = False, True
        self.c.Panel.create()
        self.assertEqual(self.c.commands[1], 'stage:0')
        self.assertFalse(self.c.selected)
        self.assertTrue(self.c.enabled)
        self.c.Panel.update()
        self.assertEqual(len(self.c.commands), 1)

    def test_native_default_rejection_is_not_retried_during_updates(self):
        self.c.Panel.destroy()
        self.c.state, self.c.selectable, self.c.accept = False, True, False
        self.c.Panel.create()
        self.c.Panel.update()
        self.assertFalse(self.c.enabled)
        self.assertEqual(len(self.c.commands), 1)

    def test_unavailable_native_selection_cannot_change_a_locked_or_guest_match(self):
        for host in (False, True):
            self.c.Panel.destroy()
            self.c.state, self.c.selectable, self.c.host = False, False, host
            self.c.Panel.create()
            self.assertFalse(self.c.enabled)
            self.assertFalse(self.c.Panel.weplaySelectNEO(True))
        self.assertEqual(len(self.c.commands), 0)


if __name__ == '__main__':
    unittest.main()
