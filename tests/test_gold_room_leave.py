"""Leaving a late-bound room without a restart (docs/CROSSPLAY-USABILITY-PLAN.md, stage 3): the room menu script
asks the adapter (room-departed, unbind-room), reports to the launcher with the reserved lobby id and returns to
the main menu. Lua 5.1 contracts with authored pages and console answers; no game."""
from pathlib import Path
import sys
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/gold'))
import mixed_interface
try:
    from lupa.lua51 import LuaRuntime
except ImportError:
    LuaRuntime=None

FIXTURE='''
-- The game locks its global table once its scripts are loaded (Script/Shared/ProtectGlobal.lua): reading or
-- writing a name that was never declared raises an error. Every G of these fixtures is locked the same way.
function lock(t)
 return setmetatable(t,{__index=function(_,key) error('Attempt to read "'..tostring(key)..'" from the global table.') end,
  __newindex=function(_,key) error('Attempt to write "'..tostring(key)..'" to the global table; the global table is locked.') end})
end
-- One authored game: console answers in C, pages, a clock, counters in N.
function fixture(mode,gold)
 local main,browser={},{}
 local C={late="1",departed="0",unbind="0",phase="connecting",snapshot="weplay-games-ui-v1|"..("c"):rep(32).."|7\\n",
  crossplay=true,history=false,session=false,clock=0,login=true,discover=false,map="",players="3",ready=false,
  host=mode=="room-host",slot=1}
 local N={unbind=0,departed=0,returned=0,browser=0,joins={},creates=0,shown=0}
 local State={currentPageModule=main}
 browser.weplayCanPrepareMixedGuest=function() return C.discover and not C.session end
 local G=lock({
  UI={WriteToConsole=function(command)
   local name=command:match("^weplay%-crossplay%-v1:(.*)$")
   if name=="late-bound" then return C.late end
   if name=="room-departed" then N.departed=N.departed+1;return C.departed end
   if name=="unbind-room" then N.unbind=N.unbind+1;return C.unbind end
   if name=="phase" then return C.phase end
   if name=="room-map" then return C.map end
   if name=="room-players" then return C.players end
   if name=="room-ready-action" then return C.ready and "1" or "0" end
   if name=="directory-read" then if C.crossplay then return C.snapshot end return false end
   if name and name:match("^directory%-join:") then
    if not C.crossplay then return false end
    N.joins[#N.joins+1]=name;return "1"
   end
   if command=="weplay-directory-read-v1" then if C.history then return C.snapshot end return false end
   if command:match("^weplay%-directory%-join%-v1:") then
    if not C.history then return false end
    N.joins[#N.joins+1]=command;return true
   end
  end},
  require=function(path) return path:match("mainMenu$") and main or browser end,
  Game={GetRunTime=function() return C.clock end},
  state={returnToMainMenu=function() N.returned=N.returned+1 end},
  map={loadSetupMapConfig=function() end},
  MapSetup={GetCurrentMapData=function() return {FilePath=C.map} end,IsValid=function() return true end,SetCoopMode=function() end},
  Network={IsLoggedIn=function() return C.login end,SessionIsInSession=function() return C.session end,
   IsHost=function() return C.host end,GetLocalPlayerSlot=function() return C.slot end,SetIsPrivate=function() end,
   SessionCreate=function() N.creates=N.creates+1;C.session=true;return true end},
 })
 State.actionManager={createCallbacks=function() return {
  toSessionList=function() N.browser=N.browser+1 end,toHostLobby=function() end,
  toJoinLobby=function() N.shown=N.shown+1 end} end}
 local tick=assert(loadstring(source))(G,State,mode,gold)
 return tick,C,N,State,main,browser,G
end
RESERVED=("c"):rep(32)..":"..("0"):rep(31).."3"
'''


@unittest.skipUnless(LuaRuntime,'Lua 5.1 test runtime is required')
class RoomLeaveTests(unittest.TestCase):
    def setUp(self):
        self.lua=LuaRuntime(unpack_returned_tuples=True)
        self.lua.globals().source=mixed_interface.fragment('mixed_room_menu.lua')
        self.lua.execute(FIXTURE)

    def test_a_freshly_bound_room_sends_the_player_to_the_browser_and_is_not_left(self):
        self.lua.execute('''
for _,mode in ipairs({"room-host","room-guest"}) do for _,gold in ipairs({true,false}) do
 local tick,C,N,State,main,browser=fixture(mode,gold)
 tick();tick();tick()
 assert(N.browser==1 and N.unbind==0 and N.returned==0 and #N.joins==0)
 -- On the way to the browser and inside it the room is kept.
 State.currentPageModule=browser;C.clock=5000;tick();tick()
 assert(N.unbind==0 and N.returned==0)
 -- Inside a session nothing is asked at all.
 local asked=N.departed;C.session=true;C.departed="1";tick();tick()
 assert(N.departed==asked and N.unbind==0)
end end
''')

    def test_a_host_sent_to_the_map_screen_keeps_its_room_until_it_is_back_at_the_main_menu(self):
        # Stage 2 routes the host of a room without a map from the browser to the creation page once; the leave
        # logic of this file must not take that page, or the way back through the browser, for leaving.
        self.lua.execute('''
for _,gold in ipairs({true,false}) do
 local tick,C,N,State,main,browser=fixture("room-host",gold)
 local creation,opened,allowed={},0,false
 browser.weplayCanOpenMixedCreation=function() return allowed end
 browser.weplayOpenMixedCreation=function() opened=opened+1;State.currentPageModule=creation;return true end
 tick();assert(N.browser==1)
 State.currentPageModule=browser;tick();assert(opened==0 and N.unbind==0)
 allowed=true;C.clock=1000;tick();assert(opened==1 and State.currentPageModule==creation)
 -- On the map and seat screen, and in the lobby that follows, the room is alive and kept.
 for i=1,5 do C.clock=C.clock+1000;tick() end
 assert(opened==1 and N.unbind==0 and N.returned==0)
 -- Back to the browser: still the room; the creation page is not opened a second time.
 State.currentPageModule=browser
 for i=1,5 do C.clock=C.clock+1000;tick() end
 assert(opened==1 and N.unbind==0 and N.returned==0 and N.browser==1)
 -- Back to the main menu without a lobby: the room is left, reported, and the menu rebuilt.
 State.currentPageModule=main;C.unbind="1";C.clock=C.clock+1000;tick()
 assert(N.unbind==1 and N.returned==1 and #N.joins==1 and N.joins[1]=="directory-join:"..RESERVED)
 assert(opened==1 and N.browser==1)
end
''')

    def test_the_map_page_of_a_new_lobby_offers_load_game_and_leads_to_the_list_of_saves(self):
        self.lua.execute('''
for _,gold in ipairs({true,false}) do
 local tick,C,N,State,main,browser,G=fixture("room-host",gold)
 local creation,opened,saves,frames,click={},0,0,0,nil
 local require=G.require
 rawset(G,"require",function(name) if name:find("sessionCreation") then return creation end return require(name) end)
 rawset(G,"desktop",{frame=1});rawset(G,"defaultPriorities",{confirmDialog=100});G.UI.Anchor={}
 rawset(G,"frame",{create=function(_,_,x) assert(x==1565,"inside the centred page");frames=frames+1;return 9 end,destroy=function(id) assert(id==9);frames=frames-1 end})
 rawset(G,"button",{class={},create=function(_,_,text,_,callback) assert(text=="LOAD GAME");click=callback;return 3 end})
 rawset(G,"ui",{setSize=function() end})
 rawset(G,"system",{getScreenSize=function() return 3200,1200 end})
 browser.weplayCanOpenMixedCreation=function() return true end
 browser.weplayOpenMixedCreation=function() opened=opened+1;State.currentPageModule=creation;return true end
 browser.weplayOpenSaved=function() saves=saves+1 end
 tick();State.currentPageModule=browser;tick();assert(opened==1 and frames==0)
 tick();tick();assert(frames==1 and saves==0)
 click();State.currentPageModule=browser;C.clock=C.clock+1000;tick();tick()
 assert(frames==0 and saves==1 and opened==1 and N.unbind==0)
end
''')

    def test_a_room_that_died_under_the_host_on_the_map_screen_is_left_and_not_routed_again(self):
        self.lua.execute('''
local tick,C,N,State,main,browser=fixture("room-host",true)
local creation,opened={},0
browser.weplayCanOpenMixedCreation=function() return true end
browser.weplayOpenMixedCreation=function() opened=opened+1;State.currentPageModule=creation;return true end
tick();State.currentPageModule=browser;tick();assert(opened==1)
-- The room ends while the host still looks at the creation page (no session yet).
C.departed="1";C.phase="failed";C.unbind="1";C.clock=3000;tick()
assert(N.unbind==1 and N.returned==1 and #N.joins==1 and opened==1)
''')

    def test_a_departed_room_is_unbound_reported_and_the_menu_rebuilt_once(self):
        self.lua.execute('''
for _,mode in ipairs({"room-host","room-guest"}) do for _,gold in ipairs({true,false}) do
 -- A new menu kernel after a match: the script remembers nothing, the adapter says the room is over.
 local tick,C,N=fixture(mode,gold)
 C.departed="1";C.phase="failed"
 tick();assert(N.unbind==1 and N.returned==0 and N.browser==0 and #N.joins==0)
 -- Refused (for example a hook check): asked again once a second, the player is not sent to a dead room.
 tick();tick();assert(N.unbind==1)
 C.clock=999;tick();assert(N.unbind==1)
 C.clock=1000;tick();assert(N.unbind==2 and N.returned==0 and N.browser==0)
 C.unbind="1";C.clock=2000;tick()
 assert(N.unbind==3 and N.returned==1 and #N.joins==1 and N.joins[1]=="directory-join:"..RESERVED)
 -- Done: this kernel does nothing more until the menus are rebuilt.
 C.clock=9000;tick();tick()
 assert(N.unbind==3 and N.returned==1 and #N.joins==1 and N.browser==0)
end end
''')

    def test_the_history_directory_bridge_carries_the_report_when_the_crossplay_bridge_has_no_data_root(self):
        self.lua.execute('''
local tick,C,N=fixture("room-guest",false)
C.departed="1";C.unbind="1";C.crossplay=false;C.history=true
tick()
assert(N.returned==1 and #N.joins==1 and N.joins[1]=="weplay-directory-join-v1:"..RESERVED)
''')

    def test_without_a_listening_launcher_the_report_is_retried_briefly_and_the_menu_returns_anyway(self):
        self.lua.execute('''
local tick,C,N=fixture("room-host",true)
C.departed="1";C.unbind="1";C.crossplay=false;C.history=false;C.clock=100
tick();assert(N.unbind==1 and N.returned==0 and #N.joins==0)
C.clock=3000;tick();assert(N.unbind==1 and N.returned==0)
-- The launcher's snapshot appears: reported, then back to the menu.
C.crossplay=true;C.clock=3500;tick()
assert(N.returned==1 and #N.joins==1 and N.joins[1]=="directory-join:"..RESERVED and N.unbind==1)
-- Never there: after five seconds the menu returns without a report.
tick,C,N=fixture("room-host",true)
C.departed="1";C.unbind="1";C.crossplay=false;C.clock=100
tick();C.clock=5000;tick();assert(N.returned==0)
C.clock=5100;tick();assert(N.returned==1 and #N.joins==0)
C.clock=9000;tick();assert(N.returned==1)
-- A malformed snapshot carries no nonce: nothing is requested.
tick,C,N=fixture("room-host",true)
C.departed="1";C.unbind="1";C.snapshot="weplay-games-ui-v1|zz|1\\n";C.clock=0
tick();assert(#N.joins==0 and N.returned==0)
''')

    def test_coming_back_to_the_main_menu_without_a_lobby_leaves_an_alive_room(self):
        self.lua.execute('''
local tick,C,N,State,main,browser=fixture("room-host",false)
tick();assert(N.browser==1)
-- Still on the main menu right after the request: that is not coming back.
C.clock=3000;tick();tick();assert(N.unbind==0)
State.currentPageModule=browser;tick()
State.currentPageModule=main;C.clock=4000;tick()
assert(N.unbind==1 and N.returned==0)
C.unbind="1";C.clock=5000;tick()
assert(N.unbind==2 and N.returned==1 and N.joins[1]=="directory-join:"..RESERVED and N.browser==1)
''')

    def test_a_presented_guest_still_leaves_when_its_room_ends(self):
        self.lua.execute('''
for _,gold in ipairs({true,false}) do
 local tick,C,N,State,main,browser=fixture("room-guest",gold)
 C.map="maps/original";C.host=true
 tick();State.currentPageModule=browser;C.discover=true;tick()
 assert(N.creates==1 and C.session)
 -- Admitted: the guest is shown the join lobby once and the script has nothing more to route.
 C.host=false;C.slot=3;C.ready=true;C.clock=3000;tick();tick()
 assert(N.shown==1 and N.unbind==0 and N.returned==0)
 -- The match is over or the lobby was left: the same kernel still unbinds.
 C.session=false;C.departed="1";C.phase="failed";C.unbind="1";C.clock=7000
 tick();assert(N.unbind==1 and N.returned==1 and #N.joins==1 and N.shown==1)
end
''')

    def test_a_room_started_with_the_game_is_never_unbound(self):
        self.lua.execute('''
-- late-bound is read when the kernel is built; an adapter without the command answers nothing.
for _,late in ipairs({"0",false}) do
 local _,C,N,State,main,browser,G=fixture("room-host",true)
 C.late=late;C.departed="1";C.unbind="1"
 local tick=assert(loadstring(source))(G,State,"room-host",true)
 local asked=N.departed
 tick();tick();State.currentPageModule=browser;tick();State.currentPageModule=main
 C.clock=9000;tick();tick()
 assert(N.browser==1 and N.returned==0 and N.unbind==0 and N.departed==asked and #N.joins==0)
end
''')

    def test_leaving_a_host_room_with_a_map_restores_the_original_creation_calls(self):
        self.lua.execute('''
local _,C,N,State,main,browser,G=fixture("room-host",false)
C.map="Maps\\\\Skirmish\\\\room"
local created,loaded={},{}
local create=function(map) created[#created+1]=map;return true end
local load=function(map) loaded[#loaded+1]=map end
G.Network.SessionCreate,G.map.loadSetupMapConfig=create,load
-- Two menu kernels of the same room (a rebuild): both force the room's map onto the same originals.
local first=assert(loadstring(source))(G,State,"room-host",false)
local tick=assert(loadstring(source))(G,State,"room-host",false)
G.Network.SessionCreate("Maps\\\\Skirmish\\\\other");G.map.loadSetupMapConfig("Maps\\\\Skirmish\\\\other")
assert(created[1]=="Maps\\\\Skirmish\\\\room" and loaded[1]=="Maps\\\\Skirmish\\\\room" and #created==1)
assert(G.Network.SessionCreate~=create and rawget(G,"weplayRoomMapOriginals").create==create)
C.departed="1";C.unbind="1";tick()
assert(N.returned==1 and G.Network.SessionCreate==create and G.map.loadSetupMapConfig==load and rawget(G,"weplayRoomMapOriginals")==nil)
G.Network.SessionCreate("Maps\\\\Skirmish\\\\other");assert(created[2]=="Maps\\\\Skirmish\\\\other")
''')

    def test_the_composed_main_menu_kernel_leaves_and_the_rebuilt_kernel_is_plain_again(self):
        for edition in ('gold','history'):
            self.lua.globals().source=mixed_interface.main_fragment(edition)
            self.lua.execute('''
local main,browser={},{}
local bound,returned,joins,binds,unbinds=true,0,{},0,0
local e=lock({UI={WriteToConsole=function(command)
 local name=command:match("^weplay%-crossplay%-v1:(.*)$")
 if name=="mode" then return bound and "room-guest" or "solo" end
 if name=="late-bound" then return bound and "1" or "0" end
 if name=="room-departed" then return bound and "1" or "0" end
 if name=="unbind-room" then unbinds=unbinds+1;if bound then bound=false;return "1" end return "0" end
 if name=="bind-room" then binds=binds+1;return "0" end
 if name=="phase" then return "failed" end
 if name=="directory-read" then return "weplay-games-ui-v1|"..("a"):rep(32).."|3\\n" end
 if name and name:match("^directory%-join:") then joins[#joins+1]=name;return "1" end
end},
 require=function(path) return path:match("mainMenu$") and main or browser end,
 Game={GetRunTime=function() return 0 end},
 state={returnToMainMenu=function() returned=returned+1 end},
 Network={IsLoggedIn=function() return true end,SessionIsInSession=function() return false end},
 -- Declared while the game loads its scripts (mixed_lobby_choice.lua), before the table is locked.
 weplayLobbyChoice={active=function() return false end,tick=function() end,close=function() end}})
local tick=assert(loadstring('return function(e,l) '..source..' end'))()
-- The menu kernel built after the match: room mode, the room is over.
local l={currentPageModule=main,actionManager={createCallbacks=function() error("a departed room is not routed") end}}
tick(e,l)
assert(unbinds==1 and returned==1 and #joins==1 and joins[1]=="directory-join:"..("a"):rep(32)..":"..("0"):rep(31).."3")
-- The room kernel dropped itself: the same menu state (the game did not rebuild it, chain lab 2026-12-17) builds
-- the plain kernel on its next tick, and that one asks for the next room's handoff.
assert(l.weplayMixedMenu==nil and l.weplayMixedMenuBuilding==false)
tick(e,l);assert(unbinds==1 and returned==1 and binds==1 and l.weplayMixedMenu~=nil)
-- A game that did rebuild its menus gets the plain kernel there as well.
local rebuilt={currentPageModule=main}
tick(e,rebuilt);assert(binds==2 and unbinds==1 and returned==1 and #joins==1)
''')

    def test_a_host_who_picked_the_map_leaves_at_the_main_menu_and_the_rebuilt_kernel_takes_the_next_room(self):
        # Lab run dev13d-batch-2 (History host, stage b1eac0a): the room had no map of its own (the host picked it on the
        # map screen), the host went back twice to the main menu, unbind-room answered 1, and then nothing: no report
        # to the launcher, no menu rebuild, no bind-room for the next room. The kernel read an undeclared name of the
        # game's locked global table right after the unbind, and its own busy flag kept it stopped from then on.
        for edition in ('gold','history'):
            self.lua.globals().source=mixed_interface.main_fragment(edition)
            self.lua.execute('''
local main,browser,creation={},{},{}
local bound,rooms,returned,joins,binds,unbinds,opened=false,0,0,{},0,0,0
local function snapshot() return "weplay-games-ui-v1|"..("b"):rep(32).."|5\\n" end
local e=lock({UI={WriteToConsole=function(command)
 local name=command:match("^weplay%-crossplay%-v1:(.*)$")
 if name=="mode" then return bound and "room-host" or "solo" end
 if name=="late-bound" then return bound and "1" or "0" end
 if name=="room-departed" then return "0" end
 if name=="room-map" then return "" end
 if name=="phase" then return bound and "connecting" or "pending" end
 if name=="unbind-room" then unbinds=unbinds+1;if bound then bound=false;return "1" end return "0" end
 if name=="bind-room" then binds=binds+1;if not bound and rooms<2 then bound=true;rooms=rooms+1;return "1" end return "0" end
 if name=="directory-read" or (name and name:match("^directory%-join:")) then return false end
 if command=="weplay-directory-read-v1" then return snapshot() end
 if command:match("^weplay%-directory%-join%-v1:") then joins[#joins+1]=command;return true end
end},
 require=function(path) if path:match("mainMenu$") then return main end if path:match("sessionList$") then return browser end return creation end,
 Game={GetRunTime=function() return 0 end},
 state={returnToMainMenu=function() returned=returned+1 end},
 map={loadSetupMapConfig=function() end},
 Network={IsLoggedIn=function() return true end,SessionIsInSession=function() return false end,SessionCreate=function() end},
 weplayLobbyChoice={active=function() return false end,tick=function() end,close=function() end}})
browser.weplayCanOpenMixedCreation=function() return true end
local l
browser.weplayOpenMixedCreation=function() opened=opened+1;l.currentPageModule=creation;return true end
local function menu()
 l={currentPageModule=main,actionManager={createCallbacks=function() return {toSessionList=function() l.currentPageModule=browser end} end}}
 return l
end
local kernel=assert(loadstring('return function(e,l) '..source..' end'))()
-- A plain game takes the first room and rebuilds its menus.
local plain=menu();kernel(e,plain);assert(binds==1 and bound and returned==1)
-- The room kernel sends the host to the browser and on to the map screen (no map of its own).
local room=menu();kernel(e,room);assert(room.currentPageModule==browser)
kernel(e,room);assert(opened==1 and room.currentPageModule==creation)
-- Back, back: the main menu without a lobby. The room is left, reported and the menus are rebuilt.
room.currentPageModule=browser;kernel(e,room);room.currentPageModule=main;kernel(e,room)
assert(unbinds==1 and not bound and #joins==1 and joins[1]=="weplay-directory-join-v1:"..("b"):rep(32)..":"..("0"):rep(31).."3")
assert(returned==2)
-- The rebuilt kernel is the plain one: it asks for the next room and takes it.
local again=menu();kernel(e,again);assert(binds==2 and bound and rooms==2 and returned==3)
''')

    def test_both_composed_menus_carry_the_leave_path(self):
        for edition in ('gold','history'):
            fragment=mixed_interface.main_fragment(edition)
            self.assertEqual(fragment.count('weplay-crossplay-v1:" .. name'),1)
            for needle in ('"unbind-room"','"room-departed"','returnToMainMenu','("0"):rep(31) .. "3"'):
                self.assertIn(needle,fragment)


if __name__=='__main__':
    unittest.main()
