"""The page of an open room draws itself again when it is behind the room, and a seat given to a player stays his
(tools/gold/mixed_lobby_page.lua). Lua 5.1 contracts with an authored page that stops like the original; no game."""
from pathlib import Path
import unittest

ROOT=Path(__file__).resolve().parents[1]
try:
    from lupa.lua51 import LuaRuntime
except ImportError:
    LuaRuntime=None

# Seats: {state, name, profile}. The original stops at a CPU without a portrait number and never looks again.
FIXTURE='''
C={mode="room-guest",host=false,me=3,taken={},asked={},set={},profiles={},clock=0,drawn={},draws=0,session=true,hidden=0,
 seats={{"H","Host",1},{"C","Queen Marry X"},{"H","Guest",2},{"o",""}}}
local G={UI={WriteToConsole=function(command)
  local name=command:match("^weplay%-crossplay%-v1:(.*)$")
  if name=="mode" then return C.mode end
  C.asked[#C.asked+1]=name
  return C.taken[tonumber(name:match("%d$"))] and "0" or "1" end},
 Game={GetRunTime=function() C.clock=C.clock+300;return C.clock end},
 ui={hide=function() C.hidden=C.hidden+1 end,widgetList={[7]={texture="heads"}}},
 image={setMappingTexture=function(id,t) assert(t.name==C.G.ui.widgetList[id].texture);C.shown="part "..t.name..t.u end,
  setTexture=function(id,t) C.shown="file "..t.name..t.u end},
 iconFactory={getPlayerPortraitIcon=function(index) assert(index) return "icon"..index end},
 Network={SessionIsInSession=function() return C.session end,IsHost=function() return C.host end,GetNbPlayerSlots=function() return 4 end,
  GetLocalPlayerSlot=function() return C.me end,GetPlayerSlotState=function(s) return C.seats[s][1] end,
  GetPlayerNameForNetworkSlot=function(s) return C.seats[s][2] end,GetPlayerPortraitID=function(s) return C.seats[s][3] end,
  GetPlayerColor=function(s) return s+1 end,GetTeamID=function(s) return C.seats[s][4] or s end,GetStartPosition=function(s) return s end,
  GetPlayerSlotReadyState=function() return false end,
  SetPlayerSlotState=function(s,v) C.set[#C.set+1]=s..v end,SetAIPlayerProfileID=function(s,v) C.profiles[#C.profiles+1]=s..":"..v end}}
C.G=G
C.State={frame=1,slots={{},{},{},{}}}
C.Panel={update=function() end,updatePlayerSlots=function()
 C.draws=C.draws+1
 for s=1,4 do
  if C.broken==s then error("the original stops here") end
  C.drawn[s]=C.seats[s][2]..":"..(C.seats[s][4] or s)..":"..G.iconFactory.getPlayerPortraitIcon(C.seats[s][3])
 end end}
assert(loadstring(source))(G,C.Panel,function() return C.State end)
'''


@unittest.skipUnless(LuaRuntime,'Lua 5.1 test runtime is required')
class LobbyPageTests(unittest.TestCase):
    def setUp(self):
        self.lua=LuaRuntime(unpack_returned_tuples=True)
        self.lua.globals().source=(ROOT/'tools/gold/mixed_lobby_page.lua').read_text(encoding='utf-8')
        self.lua.execute(FIXTURE)
        self.c=self.lua.globals().C

    def test_a_cpu_whose_profile_comes_later_is_shown_and_drawn_again(self):
        self.c.Panel.updatePlayerSlots()
        self.assertEqual(self.c.drawn[2],'Queen Marry X:2:icon1')
        self.assertEqual(self.c.drawn[3],'Guest:3:icon2')  # the rows behind it are there, too
        self.lua.execute('C.seats[2][3]=23 C.seats[2][4]=4')
        self.c.Panel.update()  # no lobby event says so
        self.assertEqual(self.c.drawn[2],'Queen Marry X:4:icon23')
        draws=self.c.draws
        for _ in range(5):self.c.Panel.update()
        self.assertEqual(self.c.draws,draws)  # nothing changed, nothing drawn

    def test_a_page_that_stopped_half_way_is_drawn_again(self):
        self.c.broken=3
        with self.assertRaises(Exception):self.c.Panel.updatePlayerSlots()
        self.assertIsNone(self.c.drawn[3])
        self.c.broken=None
        self.c.Panel.update()
        self.assertEqual(self.c.drawn[4],':4:icon1')

    def test_a_portrait_from_its_own_texture_does_not_stop_the_page(self):
        show=self.lua.eval('function(name,u) C.G.image.setMappingTexture(7,name and {name=name,u=u}) return C.shown end')
        self.assertEqual([show('heads',1),show('marry',2),show('marry',3),show('heads',4)],
            ['part heads1','file marry2','part marry3','file heads4'])
        self.assertEqual(show(None,None),'file heads4')  # a value that is not there yet

    def test_only_a_room_looks_and_not_while_the_page_is_built(self):
        self.c.mode='solo'
        self.c.Panel.update();self.assertEqual(self.c.draws,0)
        self.c.mode='room-guest';self.c.State.supressUpdates=True
        self.c.Panel.update();self.assertEqual(self.c.draws,0)
        self.c.State.supressUpdates=False;self.c.session=False
        self.c.Panel.update();self.assertEqual(self.c.draws,0)
        self.c.session=True;self.c.Panel.update();self.assertEqual(self.c.draws,1)

    def test_a_seat_that_belongs_to_a_player_cannot_be_changed_by_the_host(self):
        self.c.mode,self.c.host='room-host',True
        self.lua.execute('C.taken[3]=true')
        network=self.c.G.Network
        network.SetPlayerSlotState(3,'C');network.SetAIPlayerProfileID(3,24)
        self.assertEqual((len(self.c.set),len(self.c.profiles)),(0,0))
        network.SetPlayerSlotState(4,'C');network.SetAIPlayerProfileID(4,24)
        self.assertEqual((self.c.set[1],self.c.profiles[1]),('4C','4:24'))
        self.assertEqual(list(self.c.asked.values())[-1],'room-seat-edit:4')
        # A plain LAN lobby is the original's own business.
        self.c.mode='solo';network.SetPlayerSlotState(3,'C');self.assertEqual(self.c.set[2],'3C')

    def test_the_computer_dialog_closes_when_its_seat_goes_to_a_player(self):
        self.c.mode,self.c.host='room-host',True
        self.c.State.aiChooserFrame,self.c.State.currentChoosenAISlot=7,3
        self.c.Panel.update();self.assertEqual(self.c.hidden,0)
        self.assertEqual(self.c.asked[1],'room-seat-taken:3')
        self.lua.execute('C.taken[3]=true')
        self.c.Panel.update();self.c.Panel.update()
        self.assertEqual((self.c.hidden,self.c.State.currentChoosenAISlot),(1,None))

    def test_both_pages_of_both_editions_carry_it_outermost(self):
        import sys
        sys.path.insert(0,str(ROOT/'tools/gold'))
        import mixed_interface
        class Pages:
            def read(self,member):return b'x\nreturn d\n' if member==mixed_interface.HOST_LOBBY else b'y\nreturn c\n'
        changes={mixed_interface.HOST_LOBBY:b'earlier\nreturn d\n'}
        decode=lambda raw:(raw.decode(),raw.decode(),list(range(len(raw)+1)))
        mixed_interface.lobby_pages(Pages(),changes,decode)
        host,join=(changes[m].decode() for m in (mixed_interface.HOST_LOBBY,mixed_interface.JOIN_LOBBY))
        self.assertTrue(host.startswith('earlier\n') and host.endswith('end)(n,d,function() return e end)\nreturn d\n'))
        self.assertTrue(join.endswith('end)(l,c,function() return o end)\nreturn c\n'))


if __name__=='__main__':unittest.main()
