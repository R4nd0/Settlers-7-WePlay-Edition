"""Lua 5.1 routing/yield contracts with authored pages and engine callbacks."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/gold'))
sys.path.append(str(ROOT/'tools/installer'))
import mixed_interface
try:
    from lupa.lua51 import LuaRuntime
except ImportError:
    LuaRuntime=None


@unittest.skipUnless(LuaRuntime,'Lua 5.1 test runtime is required')
class MixedMenuTests(unittest.TestCase):
    def setUp(self):
        self.lua=LuaRuntime(unpack_returned_tuples=True)
        self.lua.globals().source=(ROOT/'tools/gold/mixed_menu.lua').read_text(encoding='utf-8')
        self.lua.globals().prepare_source=(ROOT/'tools/gold/mixed_guest_prepare.lua').read_text(encoding='utf-8')
        self.lua.execute('''
function fixture(mode)
 local state={mode=mode,phase="pending",map=false,flags="0",template="",login=true,inSession=false,
  isHost=false,slot=0,opened=0,prepared=0,guest=0,browser=0,queries={},discovery=mode=="guest"}
 local pages={Main={},Browser={},Creation={}}
 for _,page in pairs(pages)do page.isCreated=function()return true end end
 local ui={currentPageModule=mode=="guest" and pages.Browser or pages.Main}
 local game={UI={WriteToConsole=function(command)
  state.queries[#state.queries+1]=command
  if command=="weplay-crossplay-v1:mode" then return state.mode end
  if command=="weplay-crossplay-v1:phase" then return state.phase end
  if command=="weplay-crossplay-v1:bootstrap-map" then return state.map end
  if command=="weplay-crossplay-v1:bootstrap-flags" then return state.flags end
  if command=="weplay-crossplay-v1:bootstrap-template" then return state.template end
 end},Network={IsLoggedIn=function()return state.login end,
  SessionIsInSession=function()return state.inSession end,
  IsHost=function()return state.isHost end,GetLocalPlayerSlot=function()return state.slot end}}
 local actions={open_browser=function()state.browser=state.browser+1 end,
  can_open_host_creation=function()return state.discovery==true end,
  can_prepare_guest=function()return state.discovery==true end,
  open_host_creation=function()state.opened=state.opened+1 end,
  prepare_guest_map=function(map,choices)state.prepared=state.prepared+1;state.actualMap=map;state.choices=choices;return true end,
  open_guest_lobby=function(...)assert(select('#',...)==0);state.guest=state.guest+1;return true end}
 local driver=assert(loadstring(source))(game,ui,pages,actions)
 return state,ui,pages,actions,driver,game
end
''')

    def test_ordinary_or_legacy_mode_does_not_route_or_query_phase(self):
        self.lua.execute('''
for _,mode in ipairs({"solo","unknown",false})do
 local s,u,p,a,d=fixture(mode)
 for i=1,10 do d.tick()end
 assert(not d.active() and d.state()=="inactive" and #s.queries==1)
 assert(s.browser==0 and s.opened==0 and s.prepared==0 and s.guest==0)
end
local s,u,p,a,d=fixture(nil);d.tick();assert(not d.active() and #s.queries==1)
''')

    def test_host_waits_for_login_and_original_browser_before_one_dialog_request(self):
        self.lua.execute('''
local s,u,p,a,d=fixture("host")
s.login=false;d.tick();assert(s.browser==0)
s.login=true;d.tick();d.tick();assert(s.browser==1)
u.currentPageModule=p.Browser;d.tick();assert(s.opened==0 and d.state()~="host-creation-open")
s.discovery=true;d.tick();d.tick();assert(s.opened==1 and d.state()=="host-creation-open")
assert(s.prepared==0 and s.guest==0)
''')

    def test_guest_uses_only_authenticated_map_and_waits_for_native_roster_role(self):
        self.lua.execute('''
local s,u,p,a,d=fixture("guest")
d.tick();assert(s.prepared==0 and d.state()=="waiting-host-context")
s.map="maps/original-host-choice.map";d.tick();d.tick()
assert(s.prepared==1 and s.actualMap==s.map and s.guest==0)
s.phase="roster-bound";s.inSession=true;s.slot=2;s.isHost=true;d.tick();assert(s.guest==0)
s.isHost=false;s.slot=1;d.tick();assert(s.guest==0)
s.slot=2;d.tick();assert(s.guest==0)
s.phase="setup-bound";d.tick();d.tick();assert(s.guest==1 and s.prepared==1)
assert(s.browser==0 and s.opened==0)
''')

    def test_guest_waits_for_original_profile_and_main_menu_before_preparation(self):
        self.lua.execute('''
local s,u,p,a,d=fixture("guest");s.map="maps/actual.map"
u.currentPageModule={isCreated=function()return true end}
d.tick();assert(s.prepared==0 and d.state()=="waiting-menu")
u.currentPageModule=p.Main;d.tick();d.tick();assert(s.prepared==0 and s.browser==1)
u.currentPageModule=p.Browser;s.discovery=false;d.tick();assert(s.prepared==0 and d.state()=="waiting-discovery")
s.discovery=true;d.tick();assert(s.prepared==1)
''')

    def test_native_preparation_can_yield_and_reenter_without_duplicate_calls(self):
        self.lua.execute('''
local s,u,p,a,d=fixture("guest");s.map="maps/authenticated.map"
a.prepare_guest_map=function(map)
 s.prepared=s.prepared+1;d.tick();assert(s.prepared==1)
 coroutine.yield("original-job")
 d.tick();return true
end
local job=coroutine.create(d.tick)
local okay,value=coroutine.resume(job);assert(okay and value=="original-job")
d.tick();assert(s.prepared==1 and coroutine.status(job)=="suspended")
assert(coroutine.resume(job));assert(d.state()=="guest-prepared" and s.prepared==1)
''')

    def test_guest_browser_callback_and_discovery_can_yield_without_duplicate_preparation(self):
        self.lua.execute('''
local s,u,p,a,d=fixture('guest');s.map='maps/authenticated.map'
u.currentPageModule=p.Main
a.open_browser=function()
 s.browser=s.browser+1;d.tick();coroutine.yield('original-browser');u.currentPageModule=p.Browser
end
local job=coroutine.create(d.tick)
local okay,value=coroutine.resume(job);assert(okay and value=='original-browser')
d.tick();assert(s.browser==1 and s.prepared==0)
assert(coroutine.resume(job));assert(coroutine.status(job)=='dead')
local checks=0
a.can_prepare_guest=function()
 checks=checks+1;d.tick();coroutine.yield('original-discovery-query');return true
end
job=coroutine.create(d.tick)
okay,value=coroutine.resume(job);assert(okay and value=='original-discovery-query')
d.tick();assert(checks==1 and s.browser==1 and s.prepared==0)
assert(coroutine.resume(job));assert(s.prepared==1 and d.state()=='guest-prepared')
for i=1,10 do d.tick()end
assert(s.browser==1 and checks==1 and s.prepared==1)
''')

    def test_original_history_prepare_jobs_keep_exact_arity_flags_and_yielding(self):
        self.lua.execute('''
local s,u,p,a,d,g=fixture("guest");s.map="maps/actual.map";s.flags="7";s.template="Host Template"
local loads,creates=0,0
g.map={loadSetupMapConfig=function(map,template)
 assert(map==s.map and template==s.template);loads=loads+1;d.tick();coroutine.yield("load")
end}
g.MapSetup={IsValid=function()return true end,SetCoopMode=function(value)assert(value==1 and creates==1);s.coop=value end}
g.Network.SessionCreate=function(...)
 local args={n=select("#",...),...};creates=creates+1
 assert(args.n==8 and args[1]==s.map and args[2]==false and args[3]==false and args[4]==2)
 assert(args[5]==true and args[6]==true and args[7]==s.template and args[8]==true)
 d.tick();coroutine.yield("create");return true
end
a.prepare_guest_map=assert(loadstring(prepare_source))(g)
local job=coroutine.create(d.tick)
local okay,value=coroutine.resume(job);assert(okay and value=="load")
d.tick();assert(loads==1 and creates==0)
okay,value=coroutine.resume(job);assert(okay and value=="create")
d.tick();assert(loads==1 and creates==1)
assert(coroutine.resume(job));assert(d.state()=="guest-prepared" and s.coop==1)
''')

    def test_original_history_prepare_rejects_invalid_loaded_map_without_create(self):
        self.lua.execute('''
local s,u,p,a,d,g=fixture("guest");s.map="maps/actual.map"
local loads,creates=0,0
g.map={loadSetupMapConfig=function()loads=loads+1 end}
g.MapSetup={IsValid=function()return false end}
g.Network.SessionCreate=function()creates=creates+1;return true end
a.prepare_guest_map=assert(loadstring(prepare_source))(g)
d.tick();assert(loads==1 and creates==0 and d.state()=="failed")
''')

    def test_original_coop_setter_follows_successful_create_and_never_runs_after_failure(self):
        self.lua.execute('''
for _,coop in ipairs({false,true})do
 for _,success in ipairs({false,true})do
  local events={}
  local g={map={loadSetupMapConfig=function()events[#events+1]='map' end},MapSetup={
   IsValid=function()return true end,
   SetCoopMode=function(...)assert(select('#',...)==1);local value=...;
    assert(value==(coop and 1 or 0));events[#events+1]='coop';coroutine.yield('coop-setter')end},
   Network={SessionCreate=function()events[#events+1]='create';return success end}}
  local prepare=assert(loadstring(prepare_source))(g)
  local job=coroutine.create(function()return prepare('maps/actual.map',{coop=coop})end)
  local okay,value=coroutine.resume(job);assert(okay)
  assert(events[1]=='map' and events[2]=='create')
  if success then
   assert(value=='coop-setter' and events[3]=='coop')
   okay,value=coroutine.resume(job);assert(okay and value==true)
  else assert(value==false and #events==2)end
  assert(coroutine.status(job)=='dead')
 end
end
''')

    def test_guest_preserves_all_actual_host_flags_and_template_until_setup_bound(self):
        self.lua.execute('''
for bits=0,7 do
 local s,u,p,a,d=fixture("guest");s.map="maps/actual.map";s.flags=tostring(bits)
 s.template=bits==0 and "" or "Actual Host Template"
 d.tick();assert(s.prepared==1)
 assert(s.choices.fixedPositions==(bits%2==1))
 assert(s.choices.fixedTeams==(math.floor(bits/2)%2==1))
 assert(s.choices.coop==(math.floor(bits/4)%2==1))
 if bits==0 then assert(s.choices.template==nil)else assert(s.choices.template==s.template)end
 s.phase="roster-bound";s.inSession=true;s.slot=2;d.tick();assert(s.guest==0)
 s.phase="setup-bound";d.tick();assert(s.guest==1)
end
''')

    def test_missing_flags_or_template_waits_and_invalid_values_fail_before_preparation(self):
        self.lua.execute('''
for _,field in ipairs({"flags","template"})do
 local s,u,p,a,d=fixture("guest");s.map="maps/actual.map";s[field]=false
 d.tick();assert(s.prepared==0 and d.state()=="waiting-host-context")
end
for _,flags in ipairs({"", "8", "00", "-1", "7extra", 7, true})do
 local s,u,p,a,d=fixture("guest");s.map="maps/actual.map";s.flags=flags
 d.tick();assert(s.prepared==0 and d.state()=="failed")
end
for _,template in ipairs({19, true, string.rep("a",256), "line\\nfeed", "nul\\0byte"})do
 local s,u,p,a,d=fixture("guest");s.map="maps/actual.map";s.template=template
 d.tick();assert(s.prepared==0 and d.state()=="failed")
end
''')

    def test_guest_kernel_waits_for_boolean_presentation_success_then_latches_once(self):
        self.lua.execute('''
local s,u,p,a,d=fixture('guest');s.map='maps/authenticated.map';d.tick()
s.phase='setup-bound';s.inSession=true;s.slot=2
local result,calls=false,0
a.open_guest_lobby=function(...)assert(select('#',...)==0);calls=calls+1;return result end
for _,value in ipairs({false,1,'true'})do
 result=value;d.tick();assert(d.state()=='waiting-applied-setup')
end
result=true;d.tick();assert(d.state()=='guest-lobby-requested' and calls==4)
for i=1,10 do d.tick()end;assert(calls==4)
''')

    def test_guest_presentation_yield_reentry_does_not_finish_or_repeat_early(self):
        self.lua.execute('''
local s,u,p,a,d=fixture('guest');s.map='maps/authenticated.map';d.tick()
s.phase='setup-bound';s.inSession=true;s.slot=2
local calls=0
a.open_guest_lobby=function()
 calls=calls+1;d.tick();coroutine.yield('original-guest-page');d.tick();return true
end
local job=coroutine.create(d.tick)
local okay,value=coroutine.resume(job);assert(okay and value=='original-guest-page')
d.tick();assert(calls==1 and d.state()=='waiting-applied-setup')
assert(coroutine.resume(job));assert(d.state()=='guest-lobby-requested')
d.tick();assert(calls==1)
''')

    def test_failed_closed_unknown_state_or_invalid_map_never_opens_lobby(self):
        self.lua.execute('''
for _,phase in ipairs({"closed","failed","unknown",false})do
 local s,u,p,a,d=fixture("guest");s.phase=phase;s.map="maps/test.map"
 d.tick();d.tick();assert(s.prepared==0 and s.guest==0)
end
for _,map in ipairs({"/absolute","C:/file","maps/../file","maps/./file","maps//file",
 "\\\\absolute","maps/\\\\file","maps\\\\..\\\\file","maps/file/","maps/line\\nfile",string.rep("a",256),19})do
 local s,u,p,a,d=fixture("guest");s.map=map;d.tick();d.tick()
 assert(s.prepared==0 and s.guest==0 and d.state()=="failed")
end
local s,u,p,a,d=fixture("guest");s.map="maps/test.map"
a.prepare_guest_map=function()s.prepared=s.prepared+1;return false end
d.tick();d.tick();assert(s.prepared==1 and s.guest==0 and d.state()=="failed")
''')

    def test_original_relative_resource_separators_are_preserved_without_normalizing_the_engine_input(self):
        self.lua.execute('''
for _,map in ipairs({'maps/actual.map','maps\\\\actual.map','maps/folder\\\\actual.map'})do
 local s,u,p,a,d=fixture('guest');s.map=map
 d.tick();assert(s.prepared==1 and s.actualMap==map and d.state()=='guest-prepared')
end
''')

    def test_query_jobs_can_yield_and_reenter_without_repeating_the_tick(self):
        self.lua.execute('''
_G.pcall=function()error('protected engine console calls are forbidden')end
local s,u,p,a,d,g=fixture('guest');s.map='Maps\\\\Skirmish\\\\actual.map'
local original=g.UI.WriteToConsole
local phases,maps=0,0
g.UI.WriteToConsole=function(command)
 if command=='weplay-crossplay-v1:phase' then
  phases=phases+1;d.tick();coroutine.yield('phase-query');return s.phase
 elseif command=='weplay-crossplay-v1:bootstrap-map' then
  maps=maps+1;d.tick();coroutine.yield('map-query');return s.map
 end
 return original(command)
end
local job=coroutine.create(d.tick)
local okay,value=coroutine.resume(job);assert(okay and value=='phase-query')
d.tick();assert(phases==1 and maps==0)
okay,value=coroutine.resume(job);assert(okay and value=='map-query')
d.tick();assert(phases==1 and maps==1 and s.prepared==0)
assert(coroutine.resume(job));assert(coroutine.status(job)=='dead')
assert(s.prepared==1 and s.actualMap==s.map and d.state()=='guest-prepared')
''')


@unittest.skipUnless(LuaRuntime,'Lua 5.1 test runtime is required')
class MixedWrapperTests(unittest.TestCase):
    def setUp(self):
        self.lua=LuaRuntime(unpack_returned_tuples=True)

    def test_history_guest_requires_the_original_completed_browser_discovery(self):
        self.lua.globals().source=mixed_interface.fragment('mixed_guest_browser.lua')
        self.lua.execute('''
_G.pcall=function()error('engine calls must remain yieldable')end
local mode,login,session,discovery='guest',true,false,{State=2}
local G={UI={WriteToConsole=function()return mode end},Network={
 IsLoggedIn=function()return login end,SessionIsInSession=function()return session end,
 SessionGetDiscovery=function(lan)assert(lan==false);return discovery end}}
local S={frame={},lastDiscoveryFinished=true,sessionListState=7}
local P={};assert(loadstring(source))(G,P,S,{idle=7})
assert(P.weplayCanPrepareMixedGuest())
for _,bad in ipairs({'solo','host',false})do mode=bad;assert(not P.weplayCanPrepareMixedGuest())end
mode='guest';S.lastDiscoveryFinished=false;assert(not P.weplayCanPrepareMixedGuest());S.lastDiscoveryFinished=true
S.sessionListState=8;assert(not P.weplayCanPrepareMixedGuest());S.sessionListState=7
S.frame=nil;assert(not P.weplayCanPrepareMixedGuest());S.frame={}
login=false;assert(not P.weplayCanPrepareMixedGuest());login=true
session=true;assert(not P.weplayCanPrepareMixedGuest());session=false
for _,bad in ipairs({false,1,{}, {State=1},{State=true}})do
 discovery=bad;assert(not P.weplayCanPrepareMixedGuest())
end
discovery={State=2};assert(P.weplayCanPrepareMixedGuest())
''')

    def test_history_browser_exports_its_own_creation_callback_for_a_room_host_only(self):
        self.lua.globals().source=mixed_interface.fragment('mixed_guest_browser.lua')
        self.lua.execute('''
local mode,login,session,discovery,selected='room-host',true,false,{State=2},{lan=false}
local created=0
local G={UI={WriteToConsole=function()return mode end},Network={
 IsLoggedIn=function()return login end,SessionIsInSession=function()return session end,
 SessionGetDiscovery=function(lan)assert(lan==false);return discovery end}}
local S={frame={},lastDiscoveryFinished=true,sessionListState=7,sessionsFilterList={getSelectedItemData=function()return selected end}}
local P={};assert(loadstring(source))(G,P,S,{idle=7},function()created=created+1 end)
assert(P.weplayCanOpenMixedCreation() and P.weplayOpenMixedCreation()==true and created==1)
-- Only the host of a room; never a guest, a plain game or the launcher-driven host mode of Gold.
for _,bad in ipairs({'room-guest','guest','host','solo',false})do
 mode=bad;assert(not P.weplayCanOpenMixedCreation() and P.weplayOpenMixedCreation()==false)
end
mode='room-host';assert(created==1)
S.lastDiscoveryFinished=false;assert(not P.weplayCanOpenMixedCreation());S.lastDiscoveryFinished=true
S.sessionListState=8;assert(not P.weplayCanOpenMixedCreation());S.sessionListState=7
S.frame=nil;assert(not P.weplayCanOpenMixedCreation());S.frame={}
login=false;assert(not P.weplayCanOpenMixedCreation());login=true
session=true;assert(not P.weplayCanOpenMixedCreation());session=false
selected=nil;assert(not P.weplayCanOpenMixedCreation());selected={lan='x'};assert(not P.weplayCanOpenMixedCreation());selected={lan=true}
discovery={State=1};assert(not P.weplayCanOpenMixedCreation());discovery={State=2}
assert(P.weplayOpenMixedCreation()==true and created==2)
-- The guest export is unchanged by the callback.
mode='room-guest';assert(P.weplayCanPrepareMixedGuest())
-- Without a callback (the Gold menu, which has its own export) nothing is exported here.
local Q={};assert(loadstring(source))(G,Q,S,{idle=7})
assert(Q.weplayCanOpenMixedCreation==nil and Q.weplayOpenMixedCreation==nil and Q.weplayCanPrepareMixedGuest)
''')
        composer=Path(mixed_interface.__file__).read_text(encoding='utf-8')
        self.assertIn("end)(e,a,l,r,C)",composer)
        self.assertIn("if browser_body.count(HISTORY_CREATE)!=1:raise ValueError('Mixed UI anchor mismatch')",composer)
        # The Gold browser keeps its four arguments: its export stays the one of mixed_browser.lua.
        self.assertIn("fragment('mixed_guest_browser.lua')+'\\nend)(e,f,l,h)\\n')",composer)

    def test_a_gold_host_of_a_room_without_a_map_loads_a_save_with_the_map_of_the_save(self):
        self.lua.globals().source=mixed_interface.fragment('mixed_browser.lua')
        self.lua.execute('''
local roomMap,messages,opened,used,created,prepared='',0,nil,nil,nil,nil
local rules,loaded,passed
local action
local G
G={UI={Anchor={},WriteToConsole=function(command)if command=='weplay-crossplay-v1:mode'then return'room-host'end return roomMap end},
 system={getScreenSize=function()return 1024,768 end},font={small=1},ui={setSize=function()end,messageBox=function()messages=messages+1 end},
 button={class={},create=function(_,_,text,_,callback)opened=callback;return 1 end},
 map={loadSetupMapConfig=function(map,name)used,loaded=map,name end},MapForge={GetTemplateNames=function()return{'Elf Punkte'}end},Game={GetSaveGameFileName=function(slot)return'save'..slot end},
 MapSetup={IsValid=function()return true end,SetCoopMode=function()end,GetMapDataBySavegame=function()return{MapPath='Maps\\\\Skirmish\\\\b'}end},
 Network={IsLoggedIn=function()return true end,SessionIsInSession=function()return false end,SessionGetDiscovery=function()return{State=2}end,
  SessionCreate=function(map,_,_,_,_,name)created,passed=map,name;return true end}}
G.require=function(name)
 if name:find('loadSaveDialogFactory')then return{createLoadMultiplayerGameDialog=function()return{setPosition=function()end,destroy=function()end,fetchActions=function()return action or{}end}end}end
 if name:find('loadSaveListDialog')then return{actionTypes={confirm=1,cancel=2}}end
 if name:find('settings')then return{weplayNeoLogistics={text=function(d)return d end,selectSaved=function()return true end,savedRules=function()return rules end}}end
 return{weplayPrepareSavedRoom=function(value)prepared=value;return true end}
end
local lobbies=0
local S={frame={},browserFrame=1,lastDiscoveryFinished=true,sessionListState=0,sessionsFilterList={getSelectedItemData=function()return{lan=false}end},
 callbacks={toHostLobby=function()lobbies=lobbies+1 end}}
local P={create=function()end,update=function()end,destroy=function()end}
assert(loadstring(source))(G,P,S,{idle=0},function()end)
P.create();opened()
action={{actionType=1,data={itemData={data={slot=7}}}}}
P.update()
assert(messages==0 and lobbies==1 and prepared=='save7' and used=='Maps\\\\Skirmish\\\\b' and created==used and loaded==nil and passed==nil)
-- The Map Forge variant of the save goes with it; without the file nothing opens.
rules='Elf Punkte';opened();P.update();assert(lobbies==2 and loaded=='Elf Punkte' and passed=='Elf Punkte')
rules='Weg';opened();P.update();assert(lobbies==2 and messages==1)
messages,lobbies,rules=0,1,nil
-- A room that has its map takes only a save of that map.
roomMap='Maps\\\\Skirmish\\\\c';opened();P.update()
assert(messages==1 and lobbies==1)
''')

    def test_gold_browser_uses_only_original_completed_discovery_and_selected_filter(self):
        self.lua.globals().source=mixed_interface.fragment('mixed_browser.lua')
        self.lua.execute('''
_G.pcall=nil
local mode,login,session,discovery="host",true,false,{State=2}
local selected={lan=false}
local G={UI={WriteToConsole=function()return mode end},Network={
 IsLoggedIn=function()return login end,SessionIsInSession=function()return session end,
 SessionGetDiscovery=function(lan)assert(lan==false);return discovery end}}
local S={frame={},lastDiscoveryFinished=true,sessionListState=0,
 sessionsFilterList={getSelectedItemData=function()return selected end}}
local P,count,actual={},0,nil
local original=function()count=count+1;actual=selected.lan end
assert(loadstring(source))(G,P,S,{idle=0},original)
for _,lan in ipairs({false,true})do
 selected.lan=lan;assert(P.weplayCanOpenMixedCreation())
 assert(P.weplayOpenMixedCreation());assert(actual==lan)
end
assert(count==2)
for _,bad in ipairs({"solo","guest",false})do mode=bad;assert(not P.weplayOpenMixedCreation())end
mode="host";login=false;assert(not P.weplayOpenMixedCreation());login=true
session=true;assert(not P.weplayOpenMixedCreation());session=false
S.lastDiscoveryFinished=false;assert(not P.weplayOpenMixedCreation());S.lastDiscoveryFinished=true
S.sessionListState=1;assert(not P.weplayOpenMixedCreation());S.sessionListState=0
discovery={State=1};assert(not P.weplayOpenMixedCreation());discovery={State=2}
selected={};assert(not P.weplayOpenMixedCreation());selected={lan=false}
S.frame=nil;assert(not P.weplayOpenMixedCreation());assert(count==2)
''')

    def test_composed_main_fragment_routes_host_once_through_original_action_manager(self):
        self.lua.globals().source=mixed_interface.main_fragment('gold')
        self.lua.execute('''
_G.pcall=nil
local mode="host"
local main,browser,creation={},{},{}
for _,p in ipairs({main,browser,creation})do p.isCreated=function()return true end end
local opened,requests,discovery=0,0,false
browser.weplayCanOpenMixedCreation=function()return discovery end
browser.weplayOpenMixedCreation=function()opened=opened+1 end
local pages={['sectionMenus.mainMenu']=main,['play.multiplayer.sessionList']=browser,
 ['play.multiplayer.sessionCreation']=creation}
local e={UI={WriteToConsole=function(command)
 if command=='weplay-crossplay-v1:mode' then return mode end
 if command=='weplay-crossplay-v1:phase' then return 'pending' end end},
 require=function(path)return assert(pages[path:sub(#'local.menu.panel.menu.'+1)])end,
 Network={IsLoggedIn=function()return true end,SessionIsInSession=function()return false end}}
local l={currentPageModule=main}
l.actionManager={createCallbacks=function(owner)
 assert(owner==l.currentPageModule)
 return {toSessionList=function()requests=requests+1 end}
end}
local tick=assert(loadstring('return function(e,l) '..source..' end'))()
tick(e,l);tick(e,l);assert(requests==1 and opened==0)
local lifetime=l.weplayMixedMenu
l.currentPageModule=browser;tick(e,l);assert(opened==0)
discovery=true;tick(e,l);tick(e,l);assert(opened==1 and l.weplayMixedMenu==lifetime)
tick(e,nil)
-- Wrong edition role and ordinary launches do not resolve or operate pages.
for _,value in ipairs({'solo','guest',false})do
 mode=value;e.require=function()error('inactive UI must not resolve mixed pages')end
 local clean={};tick(e,clean);tick(e,clean)
end
''')

    def test_room_host_creation_always_uses_the_rooms_map(self):
        self.lua.globals().source=mixed_interface.main_fragment('history')
        self.lua.execute('''
local main,browser,creation={},{},{}
for _,p in ipairs({main,browser,creation})do p.isCreated=function()return true end end
local pages={['sectionMenus.mainMenu']=main,['play.multiplayer.sessionList']=browser,
 ['play.multiplayer.sessionCreation']=creation}
local created,loaded={},{}
local e={UI={WriteToConsole=function(command)
 if command=='weplay-crossplay-v1:mode' then return 'room-host' end
 if command=='weplay-crossplay-v1:room-map' then return 'Maps\\Skirmish\\room' end
 if command=='weplay-crossplay-v1:phase' then return 'pending' end end},
 require=function(path)return assert(pages[path:sub(#'local.menu.panel.menu.'+1)])end,
 map={loadSetupMapConfig=function(map)loaded[#loaded+1]=map end},
 Network={IsLoggedIn=function()return false end,SessionIsInSession=function()return false end,
  SessionCreate=function(map)created[#created+1]=map;return true end}}
local l={currentPageModule=main,actionManager={createCallbacks=function()return {toSessionList=function()end}end}}
local tick=assert(loadstring('return function(e,l) '..source..' end'))()
tick(e,l)
e.map.loadSetupMapConfig('Maps\\Skirmish\\other');e.Network.SessionCreate('Maps\\Skirmish\\other',false)
assert(loaded[1]=='Maps\\Skirmish\\room' and created[1]=='Maps\\Skirmish\\room')
''')

    def test_plain_history_start_polls_for_a_late_room_and_returns_to_the_menu_once_bound(self):
        self.lua.globals().source=mixed_interface.main_fragment('history')
        self.lua.execute('''
local queries,returned,bound,session,clock=0,0,false,false,0
local e={UI={WriteToConsole=function(command)
 if command=='weplay-crossplay-v1:mode' then return 'solo' end
 if command=='weplay-crossplay-v1:bind-room' then queries=queries+1;return bound and '1' or '0' end end},
 require=function()error('a plain start must not resolve mixed pages')end,
 Game={GetRunTime=function()return clock end},
 state={returnToMainMenu=function()returned=returned+1 end},
 Network={IsLoggedIn=function()return true end,SessionIsInSession=function()return session end}}
local l={}
local tick=assert(loadstring('return function(e,l) '..source..' end'))()
tick(e,l);assert(queries==1 and returned==0)
tick(e,l);tick(e,l);assert(queries==1)
clock=500;tick(e,l);assert(queries==1)
clock=1000;tick(e,l);assert(queries==2 and returned==0)
bound=true;session=true;clock=2000;tick(e,l);assert(queries==2 and returned==0)
session=false;tick(e,l);assert(queries==3 and returned==1)
''')

    def test_plain_gold_start_polls_for_a_late_room_and_returns_to_the_menu_once_bound(self):
        self.lua.globals().source=mixed_interface.main_fragment('gold')
        self.lua.execute('''
local queries,returned,bound,session,clock=0,0,false,false,0
local e={UI={WriteToConsole=function(command)
 if command=='weplay-crossplay-v1:mode' then return 'solo' end
 if command=='weplay-crossplay-v1:bind-room' then queries=queries+1;return bound and '1' or '0' end end},
 require=function()error('a plain start must not resolve mixed pages')end,
 Game={GetRunTime=function()return clock end},
 state={returnToMainMenu=function()returned=returned+1 end},
 Network={IsLoggedIn=function()return true end,SessionIsInSession=function()return session end}}
local l={}
local tick=assert(loadstring('return function(e,l) '..source..' end'))()
tick(e,l);assert(queries==1 and returned==0)
tick(e,l);tick(e,l);assert(queries==1)
clock=500;tick(e,l);assert(queries==1)
clock=1000;tick(e,l);assert(queries==2 and returned==0)
bound=true;session=true;clock=2000;tick(e,l);assert(queries==2 and returned==0)
session=false;tick(e,l);assert(queries==3 and returned==1)
''')

    def test_an_online_start_leaves_only_the_session_browser_its_menu_began_with(self):
        for edition in ('gold','history'):
            self.lua.globals().source=mixed_interface.main_fragment(edition)
            self.lua.execute('''
local main,browser={},{}
local back,online,clock,created=0,true,0,false
browser.isCreated=function()return created end
local function menu(page)
 local l={currentPageModule=page}
 l.actionManager={createCallbacks=function(from)assert(from==browser)
  return {toMainMenu=function()back=back+1;l.currentPageModule=main end}end}
 return l
end
local e={UI={WriteToConsole=function(command)
 if command=='weplay-crossplay-v1:mode' then return 'solo' end
 if command=='weplay-crossplay-v1:bind-room' then return '0' end end},
 require=function(name)return name:find('sessionList',1,true) and browser or main end,
 Game={GetRunTime=function()clock=clock+1000;return clock end},
 weplayLobbyChoice={tick=function()end,onlineStart=function()return online end},
 state={returnToMainMenu=function()error('this would build the menu again, with the same page')end},
 Network={IsLoggedIn=function()return true end,SessionIsInSession=function()return false end}}
local tick=assert(loadstring('return function(e,l) '..source..' end'))()
-- after a room: the restored browser, first still without its widgets
local l=menu(browser)
tick(e,l);assert(back==0)
created=true;tick(e,l);assert(back==1 and l.currentPageModule==main)
-- the player opens it: it stays
l.currentPageModule=browser
for _=1,5 do tick(e,l) end;assert(back==1)
-- a menu that began elsewhere
l=menu(main);tick(e,l);l.currentPageModule=browser
for _=1,5 do tick(e,l) end;assert(back==1)
-- a room that failed: its lobby is still there for a moment, then the browser comes
l=menu({});tick(e,l);tick(e,l);assert(back==1)
l.currentPageModule=browser;tick(e,l);assert(back==2 and l.currentPageModule==main)
-- a LAN start keeps its browser
online=false;l=menu(browser)
for _=1,5 do tick(e,l) end;assert(back==2)
''')

    def test_composed_history_fragment_presents_only_applied_setup_after_boolean_success(self):
        self.lua.globals().source=mixed_interface.main_fragment('history')
        self.lua.execute('''
local main,browser,creation={},{},{}
for _,p in ipairs({main,browser,creation})do p.isCreated=function()return true end end
local pages={['sectionMenus.mainMenu']=main,['play.multiplayer.sessionList']=browser,
 ['play.multiplayer.sessionCreation']=creation}
local phase,session,loads,creates,callbacks='pending',false,0,0,0
local applied,opened=false,0
local discovery=false
browser.weplayCanPrepareMixedGuest=function()return discovery end
local e={UI={WriteToConsole=function(command)
 local values={mode='guest',phase=phase,['bootstrap-map']='maps/original.map',
 ['bootstrap-flags']='5',['bootstrap-template']='',['applied-flags']=applied,['applied-template']=''}
 return values[command:sub(#'weplay-crossplay-v1:'+1)] end},
 require=function(path)return assert(pages[path:sub(#'local.menu.panel.menu.'+1)])end,
 map={loadSetupMapConfig=function(map,template)assert(map=='maps/original.map' and template==nil);loads=loads+1 end},
 MapSetup={IsValid=function()return true end,SetCoopMode=function(value)assert(value==1 and creates==1)end},Network={
 IsLoggedIn=function()return true end,SessionIsInSession=function()return session end,
 IsHost=function()return false end,GetLocalPlayerSlot=function()return 2 end,
 SessionCreate=function(map,private,lan,two,positions,teams,template,coop)
 assert(map=='maps/original.map' and private==false and lan==false and two==2)
 assert(positions==true and teams==false and template==nil and coop==true)
 creates=creates+1;session=true;return true end}}
local l={currentPageModule=main,actionManager={createCallbacks=function()
 callbacks=callbacks+1;return {toSessionList=function()end,toJoinLobby=function(settings)
  assert(settings.fixedPositions and settings.fixedTeams);opened=opened+1
 end}
end}}
local tick=assert(loadstring('return function(e,l) '..source..' end'))()
tick(e,l);tick(e,l);assert(callbacks==1 and loads==0 and creates==0)
l.currentPageModule=browser;tick(e,l);assert(loads==0 and creates==0)
discovery=true;tick(e,l);phase='roster-bound';tick(e,l);assert(opened==0)
phase='setup-bound';tick(e,l);tick(e,l)
assert(opened==0 and l.weplayMixedMenu.state()=='waiting-applied-setup')
applied='7';tick(e,l);tick(e,l)
assert(loads==1 and creates==1 and callbacks==2 and opened==1)
assert(l.weplayMixedMenu.state()=='guest-lobby-requested')
''')

    def test_main_construction_is_latched_before_direct_yieldable_mode_queries(self):
        self.lua.globals().source=mixed_interface.main_fragment('history')
        self.lua.execute('''
_G.pcall=nil
local main,browser,creation={},{},{}
for _,p in ipairs({main,browser,creation})do p.isCreated=function()return true end end
local pages={['sectionMenus.mainMenu']=main,['play.multiplayer.sessionList']=browser,
 ['play.multiplayer.sessionCreation']=creation}
local calls,requires=0,0
local e={UI={WriteToConsole=function(command)
 if command=='weplay-crossplay-v1:mode' then calls=calls+1;coroutine.yield('mode-query');return 'guest' end
 if command=='weplay-crossplay-v1:phase' then return 'pending' end
 if command=='weplay-crossplay-v1:bootstrap-map' then return false end
end},require=function(path)requires=requires+1;return assert(pages[path:sub(#'local.menu.panel.menu.'+1)])end,
 Network={IsLoggedIn=function()return true end,SessionIsInSession=function()return false end}}
browser.weplayCanPrepareMixedGuest=function()return true end
local l={currentPageModule=browser}
local tick=assert(loadstring('return function(e,l) '..source..' end'))()
local job=coroutine.create(function()tick(e,l)end)
local okay,value=coroutine.resume(job);assert(okay and value=='mode-query')
tick(e,l);assert(calls==1 and requires==0 and l.weplayMixedMenuBuilding)
okay,value=coroutine.resume(job);assert(okay and value=='mode-query')
tick(e,l);assert(calls==2 and requires==3 and l.weplayMixedMenuBuilding)
assert(coroutine.resume(job));assert(coroutine.status(job)=='dead')
assert(l.weplayMixedMenuBuilding==false and l.weplayMixedMenu.state()=='waiting-host-context')
tick(e,l);assert(calls==2 and requires==3)
''')


class MixedArchiveGuardTests(unittest.TestCase):
    def test_room_start_without_menu_map_creates_the_world_once_its_map_is_loaded(self):
        # The simple main menu (-noMapInMainMenu) has no world loaded when a room starts: the original create
        # returned early and the loading screen stayed forever. A stand-in create with the original anchors.
        original=('local t={["create"]=function(f,o,l)e.created=e.created+1 '+mixed_interface.WORLD_EARLY_RETURN
                  +'e.system.setUpdateFunctions("game.update",nil)'+mixed_interface.WORLD_CREATE_END+'}\nreturn t.create')
        plain=lambda raw:(raw.decode('utf-8'),raw.decode('utf-8'),list(range(len(raw)+1)))
        patched=mixed_interface.wait_for_room_world(original.encode(),plain).decode()
        if LuaRuntime is None:self.skipTest('Lua 5.1 test runtime is required')
        lua=LuaRuntime(unpack_returned_tuples=True)
        lua.globals().patched=patched
        lua.execute('''
local function run(mode,map)
 local s={map=map,update=nil,sets=0,starts=0}
 local e={created=0,loadingScreen={close=function()end},
  Game={InMapMode=function()return s.map end,GetGameTime=function()return 0 end},
  system={setUpdateFunctions=function(u)s.update=u;s.sets=s.sets+1 end},
  game={creationMode={singleplayer=1,multiplayer=2,restartUI=3},unpickle=function()end,
   startGame=function()s.starts=s.starts+1 end}}
 local f=assert(loadstring(patched));setfenv(f,{e=e});f()(mode)
 return s
end
local s=run(2,false)
assert(s.starts==0 and s.sets==1 and type(s.update)=="function")
local waiter=s.update
waiter();assert(s.starts==0)
s.map=true;waiter();assert(s.starts==1 and s.update=="game.update")
waiter();assert(s.starts==1)
s=run(2,true);assert(s.starts==1 and s.sets==1 and s.update=="game.update")
for _,mode in ipairs({1,3})do s=run(mode,false);assert(s.starts==0 and s.sets==0)end
''')

    def test_a_new_match_after_a_loaded_one_does_not_keep_the_old_save_slot(self):
        # Lab run 9: the original clears the cached start by the entry names, not by the keys it cached them under.
        original=('local i,l={["boot"]={["mode"]="boot_mode",["saveGameSlot"]="boot_saveGameSlot"}},...\n'
                  'local function d()'+mixed_interface.BOOT_CLEAR+'end\n'
                  'return function(t)d()e["Game"]["CacheValue"](i["boot"]["mode"],"5")'
                  'if t then e["Game"]["CacheValue"](i["boot"]["saveGameSlot"],t)end end')
        plain=lambda raw:(raw.decode('utf-8'),raw.decode('utf-8'),list(range(len(raw)+1)))
        patched=mixed_interface.clear_last_start(original.encode(),plain).decode()
        if LuaRuntime is None:self.skipTest('Lua 5.1 test runtime is required')
        lua=LuaRuntime(unpack_returned_tuples=True)
        lua.globals().original=original;lua.globals().patched=patched
        lua.execute('''
local function run(source)
 local cache={}
 local e={Game={CacheValue=function(k,v)cache[k]=v end,RemoveCachedValue=function(k)cache[k]=nil end}}
 local f=assert(loadstring(source));setfenv(f,{e=e,_G={pairs=pairs}});local start=f()
 start(1000);assert(cache.boot_saveGameSlot==1000 and cache.boot_mode=="5")
 start(nil);assert(cache.boot_mode=="5");return cache.boot_saveGameSlot
end
assert(run(original)==1000,"the fixture shows the original fault")
assert(run(patched)==nil)
''')

    def test_builder_rejects_unknown_edition_and_unpinned_archive(self):
        for edition in ('gold','history','steam','unknown',None):
            with self.assertRaises(ValueError):mixed_interface.build(b'not a game archive',edition)

    @unittest.skipUnless(LuaRuntime,'Lua 5.1 test runtime is required')
    def test_gold_save_menu_uses_native_action_for_owned_running_room_host(self):
        normal=b'''return function(mode,host,role,world)
local items={}
local f,l,i,u=0,0,0,false
local t={actions={save=7,load=8}}
local function o(_,position,label,action)
 items[#items+1]=label..":"..action
 return 0,position
end
local e={Network={GetGameMode=function()return mode end,IsHost=function()return host end},
 UI={WriteToConsole=function(command)
 if command=="weplay-crossplay-v1:mode" then return role end
 if command=="weplay-crossplay-v1:room-world-state" then return world end
end}}
if e["Network"]["GetGameMode"]()==1 then
f,l=o(i,l,"SAVE GAME",t["actions"]["save"])f,l=o(i,l,"LOAD GAME",t["actions"]["load"])u=true
end
return table.concat(items,",")
end
'''
        def decoded(raw):
            source=raw.decode()
            space=source.index('==1 then')+3
            return source,source[:space]+source[space+1:],[i for i in range(len(source)+1) if i!=space]
        with patch.object(mixed_interface,'gold_decode',side_effect=decoded):
            configured=mixed_interface.gold_game_menu(normal)
        menu=LuaRuntime().execute(configured.decode())
        self.assertEqual(menu(1,False,'solo','waiting'),'SAVE GAME:7,LOAD GAME:8')
        self.assertEqual(menu(0,True,'room-host','turn-events'),'SAVE GAME:7')
        self.assertEqual(menu(0,False,'room-guest','turn-events'),'')
        self.assertEqual(menu(0,True,'room-host','waiting'),'')
        self.assertEqual(menu(0,True,'solo','turn-events'),'')


class RoomMenuTests(unittest.TestCase):
    @unittest.skipIf(LuaRuntime is None, 'Lua5.1 runtime required')
    def test_original_room_guest_preparation_waits_for_native_ownership(self):
        lua=LuaRuntime()
        lua.globals().source=mixed_interface.fragment('mixed_room_menu.lua')
        lua.execute('''
local function test(gold,saved,seats,rules,hex)
    local boxes=0
    local main,browser={},{}
    local values={phase="connecting",["room-map"]="maps/original",["room-players"]=seats}
    -- The launcher stored the host's Map Forge variant and names it in its snapshot.
    if hex then values["directory-read"]="weplay-games-ui-v1|"..("c"):rep(32).."|3\\n#s|binding|-|e|0\\n#v|"..hex.."\\n" end
    local discover,inSession,host,slot = false,false,true,1
    local loads,creates,shown = 0,0,0
    local State={currentPageModule=main}
    browser.weplayCanPrepareMixedGuest=function() return discover and not inSession end
    local G={
      UI={WriteToConsole=function(command) return values[command:sub(#"weplay-crossplay-v1:"+1)] end},
      require=function(path)
        if path=="local.tools.settings" then return {weplayNeoLogistics={text=function(_,english) return english end}} end
        return path:match("mainMenu$") and main or browser end,
      map={loadSetupMapConfig=function(map,template)
        assert(map=="maps/original" and template==rules); loads=loads+1
      end},
      MapSetup={GetCurrentMapData=function() return {FilePath="maps/original"} end,
        IsValid=function() return true end, SetCoopMode=function(mode) assert(mode==0) end},
      MapForge={GetTemplateNames=function(map) assert(map=="maps/original"); return {"Other","Elf"} end},
      ui={messageBox=function() boxes=boxes+1 end},
      Network={IsLoggedIn=function() return true end, SessionIsInSession=function() return inSession end,
        IsHost=function() return host end, GetLocalPlayerSlot=function() return slot end,
        SetIsPrivate=function(value) assert(value==false) end,
        SessionCreate=function(...)
          local args={...}
          assert(args[1]=="maps/original" and args[2]==false)
          if gold then assert(args[3]==2 and args[4]==false)
          -- 2 is the original multiplayer argument for every map size, never the seat count (field dev.23).
          else assert(args[3]==false and args[4]==2) end
          assert(args[gold and 6 or 7]==rules)
          creates=creates+1; inSession=true; return true
        end}
    }
    State.actionManager={createCallbacks=function() return {
      toSessionList=function() State.currentPageModule=browser end,
      toHostLobby=function() assert(inSession and host) end,
      toJoinLobby=function(choices)
        assert(inSession and not host and slot==3)
        assert(choices.fixedPositions==saved and choices.fixedTeams==saved)
        shown=shown+1
      end
    } end}
    local tick=assert(loadstring(source))(G,State,"room-guest",gold)
    tick();tick();assert(loads==0)
    discover=true;tick();tick()
    if rules==false then assert(boxes==1 and loads==0 and creates==0);return end
    assert(boxes==0 and loads==1 and creates==1 and shown==0)
    if saved then values["room-saved-state"]="stream-verified"
    else values["room-ready-action"]="1" end
    tick();assert(shown==0)
    host=false;slot=3;tick();tick()
    assert(shown==1)
end
for _,gold in ipairs({true,false}) do
    for _,saved in ipairs({true,false}) do for _,seats in ipairs({"3","4","8"}) do test(gold,saved,seats) end end
    test(gold,false,"4","Elf","456c66");test(gold,false,"4",false,"4e6f6e65")
end
''')


    HOST_SETUP='''
function room(mode,map)
    local main,browser,creation={},{},{}
    local R={values={phase="connecting",["room-map"]=map},ready=false,opened=0,listed=0,main=main,browser=browser,creation=creation}
    R.State={currentPageModule=main}
    browser.weplayCanOpenMixedCreation=function() return R.ready end
    browser.weplayOpenMixedCreation=function() R.opened=R.opened+1;R.State.currentPageModule=creation;return true end
    browser.weplayCanPrepareMixedGuest=function() return false end
    local G={UI={WriteToConsole=function(command) return R.values[command:sub(#"weplay-crossplay-v1:"+1)] end},
      require=function(path) return path:match("mainMenu$") and main or browser end,
      Network={IsLoggedIn=function() return true end,SessionIsInSession=function() return false end,
        IsHost=function() return true end,GetLocalPlayerSlot=function() return 1 end},map={}}
    R.State.actionManager={createCallbacks=function() return {toSessionList=function() R.listed=R.listed+1;R.State.currentPageModule=browser end} end}
    R.tick=assert(loadstring(source))(G,R.State,mode,true)
    return R
end
'''

    @unittest.skipIf(LuaRuntime is None, 'Lua5.1 runtime required')
    def test_the_host_of_a_room_without_a_map_lands_on_the_map_screen_once(self):
        lua=LuaRuntime()
        lua.globals().source=mixed_interface.fragment('mixed_room_menu.lua')
        lua.execute(self.HOST_SETUP+'''
for _,map in ipairs({"","Maps\\\\Skirmish\\\\weplay_host_choice"}) do
    local R=room("room-host",map)
    R.tick();assert(R.listed==1 and R.State.currentPageModule==R.browser and R.opened==0)
    -- Not before the original browser finished its discovery and allows the creation.
    R.tick();R.tick();assert(R.opened==0)
    R.ready=true;R.tick();assert(R.opened==1 and R.State.currentPageModule==R.creation,map)
    R.tick();R.tick();assert(R.opened==1)
    -- Back from the map screen: the browser stays (LOAD GAME for a saved room), the creation is not opened again.
    R.State.currentPageModule=R.browser
    for i=1,5 do R.tick() end
    assert(R.opened==1 and R.listed==1 and R.State.currentPageModule==R.browser,map)
end
''')

    @unittest.skipIf(LuaRuntime is None, 'Lua5.1 runtime required')
    def test_a_room_with_a_map_a_guest_and_a_failed_room_are_not_routed_to_the_map_screen(self):
        lua=LuaRuntime()
        lua.globals().source=mixed_interface.fragment('mixed_room_menu.lua')
        lua.execute(self.HOST_SETUP+'''
-- The room already has its map: the host stays in the browser as before.
local R=room("room-host","Maps\\\\Skirmish\\\\s02_m05_Twin_Peaks");R.ready=true
for i=1,5 do R.tick() end
assert(R.listed==1 and R.opened==0 and R.State.currentPageModule==R.browser)
-- A guest is never sent to a creation page.
R=room("room-guest","");R.ready=true
for i=1,5 do R.tick() end
assert(R.opened==0)
-- A failed room routes nothing at all.
R=room("room-host","");R.ready=true;R.values.phase="failed"
for i=1,5 do R.tick() end
assert(R.listed==0 and R.opened==0)
-- The failure arrives after the browser opened: still no creation page.
R=room("room-host","");R.tick();R.values.phase="failed";R.ready=true
for i=1,5 do R.tick() end
assert(R.listed==1 and R.opened==0)
-- A browser without the creation export (an edition that has none) is left alone.
R=room("room-host","");R.browser.weplayOpenMixedCreation=nil;R.ready=true
for i=1,5 do R.tick() end
assert(R.opened==0 and R.State.currentPageModule==R.browser)
''')


@unittest.skipUnless(LuaRuntime,'Lua 5.1 test runtime is required')
class LobbyChoiceTests(unittest.TestCase):
    """The WePlay Online panel: one status line from the launcher, no message box, exact console commands."""
    def setUp(self):
        self.lua=LuaRuntime(unpack_returned_tuples=True)
        self.lua.globals().source=mixed_interface.fragment('mixed_lobby_choice.lua')
        self.lua.execute('''
nonce=("a"):rep(32);lobby=("b"):rep(32)
CREATE=("0"):rep(32);RESTART=("0"):rep(31).."1";CANCEL=("0"):rep(31).."2";LOOK=("0"):rep(31).."4"
function hx(t)return (t:gsub(".",function(ch)return ("%02x"):format(ch:byte())end)) end
state={mode="solo",late="0",clock=0,session=false,joined={},raw=nil,boxes=0,confirms=0,buttons={},items={},selected=nil,
 frames=0,status=nil,on={},reads=0,exits=0,looks=0,accept=true,history=false,historyJoined={},locks={},lockAccept=false,serial=0}
-- snapshot of the launcher: status line (or none for an older launcher) and rows
function snap(status,rows)
 state.serial=state.serial+1
 state.raw="weplay-games-ui-v1|"..nonce.."|"..state.serial.."\\n"..(status and (status.."\\n") or "")..(rows or (lobby.."|o|1|2|"..hx("Host").."|p\\n"))
end
snap("#s|idle|-|e|0")
local list={removeAll=function()state.items={};state.selected=nil end,addItem=function(row)state.items[#state.items+1]=row end,
 getSelectedItemData=function()return state.items[state.selected] end,setSelectedIndex=function(i)state.selected=i end}
G={GUI={EventType={OnActionConfirm="confirm",OnActionCancel="cancel"}},UI={WriteToConsole=function(command)
  if command=="weplay-crossplay-v1:mode" then return state.mode end
  if command=="weplay-crossplay-v1:late-bound" then return state.late end
  if command=="weplay-crossplay-v1:directory-read" then
   if state.history or state.noRead then return false end
   state.reads=state.reads+1;return state.raw or false end
  if command=="weplay-directory-read-v1" then
   if not state.history then return nil end
   state.reads=state.reads+1;return state.raw or false end
  local token,id=command:match("^weplay%-crossplay%-v1:directory%-join:([0-9a-f]+):([0-9a-f]+)$")
  if token then
   if state.history or not state.accept then return "0" end
   if id==LOOK then state.looks=state.looks+1;return "1" end
   state.joined[#state.joined+1]={token,id};return "1" end
  token,id=command:match("^weplay%-directory%-join%-v1:([0-9a-f]+):([0-9a-f]+)$")
  if token then
   if not state.history or not state.accept then return false end
   if id==LOOK then state.looks=state.looks+1;return true end
   state.historyJoined[#state.historyJoined+1]={token,id};return true end
  local lock=command:match("^weplay%-crossplay%-v1:room%-lock:(.+)$")
  if lock then if not state.lockAccept then return "0" end;state.locks[#state.locks+1]=lock;return "1" end
  error("unexpected console command "..command) end,Anchor={Top=1,Left=2}},
 Game={GetRunTime=function()return state.clock end},Network={SessionIsInSession=function()return state.session end},
 system={getScreenSize=function()return 1024,768 end,exitApi=function()state.exits=state.exits+1 end},
 font={small=1},defaultPriorities={confirmDialog=100},desktop={frame=0},
 frame={create=function()state.frames=state.frames+1;return {} end,destroy=function()state.frames=state.frames-1 end},
 image={create=function()return {} end,setColor=function()end},
 label={create=function(_,_,text)return {text=text[1]} end,setContent=function(label,text)label.text=text[1];state.status=text[1] end},
 ui={setSize=function()end,enable=function(c)state.on[c.name]=true end,disable=function(c)state.on[c.name]=false end,
  messageBox=function()state.boxes=state.boxes+1 end},
 -- A label in both languages ("Beitreten / Join") is also reachable by its English part.
 button={class={optionsButton=1},create=function(_,_,text,_,callback)
  local english=text[1]:match(" / (.+)$") or text[1]
  state.buttons[text[1]]=callback;state.buttons[english]=callback;return {name=english} end},
 require=function(name)
  if name=="local.ui.listControl" then return {listControl={create=function(_,_,_,_,_,_,callback)state.pick=callback;return list end,templates={genericListWithBackground=1},itemTemplates={singleTextItemTemplate=1}}} end
  if name=="local.tools.settings" then return {weplayNeoLogistics={language=function() return state.game end}} end
  if name=="local.ui.formManager" then return {priorities={confirmDialog=100},create=function(_,keys) state.keys=keys;state.forms=(state.forms or 0)+1;return {destroy=function() state.forms=state.forms-1;state.keys=nil end} end} end
  state.confirms=state.confirms+1
  return {types={confirmYesNo=1},create=function()state.confirms=state.confirms+1;return {destroy=function()end} end} end}
function load_panel() assert(loadstring(source))(G);return G.weplayLobbyChoice end
function advance(c,ms) state.clock=state.clock+ms;c.tick() end
''')

    def test_the_panel_says_when_a_room_may_come_any_moment(self):
        self.lua.execute('''local c=load_panel()
snap("#s|binding|-|e|1");assert(not c.expecting())
c.open();c.tick();assert(c.expecting())
snap("#s|idle|-|e|1");advance(c,1000);assert(not c.expecting())
''')

    def test_the_open_panel_keeps_the_list_fresh_and_never_costs_a_click(self):
        self.lua.execute('''local c=load_panel()
advance(c,1000);assert(state.looks==0)       -- closed: nobody looks at the list
c.open();c.tick();assert(state.looks==1)
advance(c,44000);snap("#s|idle|-|e|0");advance(c,900);assert(state.looks==1)
snap("#s|idle|-|e|0");advance(c,1100);assert(state.looks==2)
-- One request file: a click while the launcher has not taken the look yet waits for it.
state.accept=false;state.selected=1;state.buttons["Join"]()
assert(#state.joined==0 and state.status~="The request was not accepted. Try again in a moment.")
advance(c,250);assert(#state.joined==0)
state.accept=true;advance(c,250);assert(#state.joined==1 and state.joined[1][2]==lobby)
advance(c,250);assert(#state.joined==1)      -- sent once
''')

    def test_join_is_two_clicks_without_any_box_and_the_status_line_follows_the_launcher(self):
        self.lua.execute('''local c=load_panel();assert(c.available() and c.offered())
c.open();assert(state.frames==1 and #state.items==1 and state.items[1].enabled and state.items[1].text:find("Host"))
assert(state.status=="Pick a game and press Join, or create a lobby.",state.status)
assert(state.on["Create lobby"]==true and state.on["Join"]==false and state.on["Cancel"]==false)
state.selected=1;c.tick();assert(state.on["Join"]==true)
state.buttons["Join"]()
-- Sent at once: no confirmation, no message box. Until the launcher took it, both buttons are off.
assert(#state.joined==1 and state.joined[1][1]==nonce and state.joined[1][2]==lobby)
c.tick();assert(state.status=="Asking the launcher ...",state.status)
assert(state.on["Join"]==false and state.on["Create lobby"]==false and state.on["Cancel"]==true)
state.buttons["Join"]();state.buttons["Create lobby"]();assert(#state.joined==1)
snap("#s|verifying|-|e|1");advance(c,250);assert(state.status=="Checking the game files ...",state.status)
snap("#s|connecting|-|e|1");advance(c,250);assert(state.status=="Looking for a direct connection ...",state.status)
snap("#s|asking|-|e|1");advance(c,250);assert(state.status=="Asking the host ...",state.status)
assert(state.on["Join"]==false and state.on["Create lobby"]==false)
snap("#s|waiting|-|e|1");advance(c,250);assert(state.status=="Joined. The lobby is being prepared ...")
snap("#s|binding|-|e|1");advance(c,250);assert(state.status=="Room ready. Opening the lobby ...")
-- The game took the room: its mode changes and the panel is done.
state.mode="room-guest";c.tick();assert(state.frames==0)
assert(state.boxes==0 and state.confirms==0)''')

    def test_create_is_one_click_and_asks_for_a_new_lobby(self):
        self.lua.execute('''local c=load_panel();c.open()
state.buttons["Create lobby"]();assert(#state.joined==1 and state.joined[1][2]==CREATE)
c.tick();assert(state.on["Create lobby"]==false and state.boxes==0 and state.confirms==0)''')

    def test_a_failure_shows_its_reason_as_text_and_enables_the_buttons_again(self):
        self.lua.execute('''local c=load_panel();c.open();state.selected=1
local reasons={consent_missing="The Internet connection is not allowed yet. Quit the game, allow it in the launcher (Settings, Network) and start again.",
 name_invalid="The player name has special characters. Quit the game and change the name in the launcher.",
 files_changed="The game files do not match this WePlay version. Repair the game in the launcher.",
 directory_down="The game list is not reachable. Check the Internet connection and try again.",
 lobby_gone="This lobby is no longer available. Pick another game.",started="This match has already started. Pick another game.",
 no_answer="The host does not answer. Try again in a minute or pick another game.",host_left="The host closed the lobby.",
 kicked="The host removed you from the lobby.",connection_lost="The connection to the lobby was lost. Join again.",lobby_full="This lobby is full.",
 overlay_failed="The connection could not be established. Try again.",
 game_not_bound="The game did not take the room. Try again.",
 internal="That did not work. Try again. If it happens again, save a support package in the launcher (Help).",
 something_later="That did not work. Try again. If it happens again, save a support package in the launcher (Help)."}
local count=0
for reason,shown in pairs(reasons) do
 state.joined={};state.buttons["Create lobby"]();assert(#state.joined==1,reason)
 count=count+1
 snap("#s|connecting|-|e|"..count);advance(c,250);assert(state.on["Create lobby"]==false)
 snap("#s|failed|"..reason.."|e|"..count);advance(c,250)
 assert(state.status==shown,reason..": "..state.status)
 -- The retry needs nothing but another click.
 assert(state.on["Create lobby"]==true and state.on["Cancel"]==false,reason)
 state.selected=1;c.tick();assert(state.on["Join"]==true,reason)
end
assert(state.boxes==0 and state.frames==1)''')

    def test_a_retry_that_fails_with_the_same_reason_is_still_seen_as_answered(self):
        self.lua.execute('''local c=load_panel();c.open()
state.buttons["Create lobby"]();snap("#s|failed|lobby_gone|e|1");advance(c,250);advance(c,600)
assert(state.status=="This lobby is no longer available. Pick another game." and state.on["Create lobby"]==true)
state.buttons["Create lobby"]();c.tick();assert(state.status=="Asking the launcher ...")
-- The launcher took the click and failed again within one poll: the same state, a new count.
snap("#s|failed|lobby_gone|e|2");advance(c,250);assert(state.status=="Asking the launcher ...")
advance(c,600);assert(state.status=="This lobby is no longer available. Pick another game." and state.on["Create lobby"]==true,state.status)''')

    def test_there_is_no_fixed_timer_while_the_launcher_reports_progress(self):
        self.lua.execute('''local c=load_panel();c.open();state.selected=1;state.buttons["Join"]()
snap("#s|waiting|-|e|1");advance(c,250)
-- The host takes five minutes to choose a map: the panel keeps saying what it waits for.
for i=1,300 do snap("#s|waiting|-|e|1");advance(c,1000) end
assert(state.status:find("^Joined. The lobby is being prepared ... %d+ s$"),state.status)
assert(state.boxes==0 and state.frames==1 and state.on["Cancel"]==true and state.on["Join"]==false)''')

    def test_the_panel_says_what_is_actually_wrong_instead_of_one_catch_all(self):
        self.lua.execute('''local c=load_panel()
-- No snapshot at all: the launcher is not running. No language is known yet, so both in one short line.
state.raw=nil;c.open();assert(state.frames==1)
assert(state.status=="Der WePlay-Launcher läuft nicht. Starte das Spiel über den Launcher. / The WePlay launcher is not running. Start the game with the launcher.",state.status)
assert(state.on["Create lobby"]==false and state.on["Join"]==false)
state.buttons["Create lobby"]();assert(#state.joined==0)
-- The launcher appears: the list and the buttons come by themselves.
snap("#s|idle|-|e|0");advance(c,1000);assert(#state.items==1 and state.on["Create lobby"]==true)
-- A list that is not rewritten for 35 s is not fresh.
for i=1,36 do advance(c,1000) end
assert(state.status=="No fresh game list from the launcher. Is the launcher still running?",state.status)
assert(#state.items==0 and state.on["Create lobby"]==false)
snap("#s|idle|-|e|0");advance(c,1000);assert(state.on["Create lobby"]==true)
-- The adapter refused the request (for example a request file that is still there).
state.accept=false;state.buttons["Create lobby"]();c.tick()
assert(state.status=="The request was not accepted. Try again in a moment.",state.status)
assert(state.on["Create lobby"]==true)
-- Accepted by the adapter, but nobody takes it: after ten seconds the panel says so and can be used again.
state.accept=true;state.buttons["Create lobby"]();assert(#state.joined==1)
for i=1,9 do snap("#s|idle|-|e|0");advance(c,1000) end
assert(state.status=="Asking the launcher ...")
for i=1,2 do snap("#s|idle|-|e|0");advance(c,1000) end
assert(state.status=="The launcher does not answer. Is it still running?",state.status)
assert(state.on["Create lobby"]==true and state.boxes==0)
assert(not source:find("Connect the game directory",1,true) and not source:find("messageBox",1,true) and not source:find("120000",1,true))''')

    def test_texts_follow_the_launcher_language_flag(self):
        self.lua.execute('''local c=load_panel()
snap("#s|idle|-|d|0");c.open()
assert(state.buttons["Beitreten"] and state.buttons["Lobby erstellen"] and state.buttons["Abbrechen"] and state.buttons["Zurück"])
assert(state.status=="Partie wählen und Beitreten drücken, oder eine Lobby erstellen.",state.status)
assert(state.items[1].text=="[Öffentlich]   Host   1/2   Offen",state.items[1].text)
snap("#s|failed|overlay_failed|d|0");advance(c,1000);assert(state.status=="Die Verbindung kam nicht zustande. Erneut versuchen.")
state.buttons["Zurück"]();assert(state.frames==0)''')
        self.setUp()
        self.lua.execute('''local c=load_panel()
snap(nil);c.open()  -- an older launcher writes no status line: short lines in both languages
assert(state.buttons["Beitreten / Join"] and state.buttons["Lobby erstellen / Create lobby"],"bilingual buttons")
assert(state.items[1].text=="[Öffentlich]   / [Public]   Host   1/2   Offen / Open" or state.items[1].text:find("Offen / Open"),state.items[1].text)''')

    def test_the_language_of_the_game_wins_over_the_launchers(self):
        self.lua.execute('''local c=load_panel();state.game="d";c.open()
assert(state.status=="Partie wählen und Beitreten drücken, oder eine Lobby erstellen.",state.status)
assert(c.entryHint():find("Über das Internet",1,true))''')

    def test_an_empty_list_says_whether_it_is_loading_or_unreachable(self):
        self.lua.execute('''local c=load_panel();snap("#s|idle|-|el|0","");c.open()
assert(state.status=="Loading the game list ...",state.status)
snap("#s|idle|-|ex|0","");advance(c,1000);assert(state.status=="The game list is not reachable. It is tried again.",state.status)
snap("#s|idle|-|e|0","");advance(c,1000);assert(state.status=="No open games. Create a lobby and friends can join.",state.status)''')

    def test_the_selected_row_says_why_it_cannot_be_joined_and_stays_selected(self):
        self.lua.execute('''local c=load_panel()
local function rows(extra) return ("c"):rep(32).."|i|1|2|"..hx("A").."|p\\n"..("d"):rep(32).."|f|2|2|"..hx("B").."|p\\n"..("e"):rep(32).."|s|1|2|"..hx(extra or "C").."|p\\n" end
snap("#s|idle|-|e|0",rows());c.open()
for index,part in ipairs({"Different WePlay version","This game is full","already started"}) do
 state.selected=index;c.tick();assert(state.status:find(part,1,true),state.status);assert(state.on["Join"]==false)
end
state.selected=2;snap("#s|idle|-|e|0",rows("Changed"));advance(c,1000);assert(state.selected==2,"the same game stays selected")''')

    def test_a_double_click_and_the_keys_work_like_the_games_own_lists(self):
        self.lua.execute('''local c=load_panel();c.open();state.selected=1
local row=state.items[1]
state.pick(1,row,nil,1,2);state.pick(1,row,nil,1,2);assert(#state.joined==0,"arrow keys only select")
state.pick(1,row,nil,-1,1);state.clock=state.clock+900;state.pick(1,row,nil,1,1);assert(#state.joined==0,"two single clicks")
state.clock=state.clock+200;state.pick(1,row,nil,1,1);assert(#state.joined==1 and state.joined[1][2]==lobby)
state.buttons["Back"]();assert(state.forms==0)
c.open();state.selected=1;state.keys.confirm.func();assert(#state.joined==3 or #state.joined==2)
state.keys.cancel.func();assert(state.frames==0 and state.forms==0)''')

    def test_a_long_step_counts_the_seconds(self):
        self.lua.execute('''local c=load_panel();c.open();state.selected=1;state.buttons["Join"]()
snap("#s|asking|-|e|1");advance(c,250);assert(state.status=="Asking the host ...",state.status)
for i=1,12 do snap("#s|asking|-|e|1");advance(c,1000) end
assert(state.status=="Asking the host ... 12 s",state.status)
snap("#s|connecting|-|e|1");advance(c,250);assert(state.status=="Looking for a direct connection ...",state.status)''')

    def test_the_title_uses_the_games_own_map_name_and_says_what_kind_of_game_it_is(self):
        self.lua.execute('''local c=load_panel();state.game="d"
G.UI.GetTextFromLoca=function(name) return ({["Twin Peaks"]="Zwillingsgipfel"})[name] or name end
G.MapSetup={GetSkirmishMaps=function() return {"Maps\\\\Skirmish\\\\s01_m02_Twin_Peaks"} end,GetMapDataByFilename=function() state.maps=(state.maps or 0)+1;return {Name="Twin Peaks"} end}
local function shown(title) snap("#s|idle|-|e|0",lobby.."|o|1|2|"..hx(title).."|p\\n");advance(c,1000);return state.items[1].text end
snap("#s|idle|-|e|0");c.open()
assert(shown("4E4E - Host - Twin Peaks (save, NEO, 2 AI)"):find("4E4E - Host - Zwillingsgipfel (Spielstand, NEO, 2 KI)",1,true),state.items[1].text)
assert(shown("4E4E - Host - Twin Peaks (7 AI)"):find("Zwillingsgipfel (7 KI)",1,true),state.items[1].text)
assert(shown("4E4E - Host - WP Example (4vs4) (5 AI)"):find("WP Example (4vs4) (5 KI)",1,true),state.items[1].text)
assert(shown("4E4E - Host - WP Example (4vs4)"):find("WP Example (4vs4)",1,true),state.items[1].text)
assert(shown("4E4E - Host - Unknown"):find("4E4E - Host - Unknown",1,true))
assert(shown("My round (friends)"):find("My round (friends)",1,true),"a typed title stays")
assert(shown("4E4E - Host - Twin Peaks"):find("Zwillingsgipfel",1,true) and state.maps==1)''')

    def test_a_lobby_has_up_to_eight_seats(self):
        self.lua.execute('''local c=load_panel()
local function show(row) snap("#s|idle|-|e|0",lobby.."|"..row.."|"..hx("Host").."|p\\n");advance(c,1000);return state.items[1] end
snap("#s|idle|-|e|0");c.open()
for capacity=2,8 do
 local item=show("o|1|"..capacity);assert(item and item.enabled and item.text:find("1/"..capacity,1,true),capacity)
 item=show("f|"..capacity.."|"..capacity);assert(item and not item.enabled)
end
assert(not show("o|1|9"));assert(not show("o|7|6"));assert(not show("f|9|9"))''')

    def test_unknown_marked_lines_are_skipped_and_a_lobby_that_cannot_be_joined_now_is_not_open(self):
        self.lua.execute('''local c=load_panel()
snap("#s|idle|-|e|0\\n#x|something from a later launcher|1",("c"):rep(32).."|o|1|2|"..hx("Lan").."|l\\n"..("d"):rep(32).."|n|1|2|"..hx("Sleepy").."|p\\n"..("b"):rep(32).."|o|1|2|"..hx("Old").."\\n")
c.open();assert(#state.items==3)
assert(state.items[1].text:find("^%[LAN%]   Lan") and state.items[3].text:find("^Old"))
assert(state.items[2].text=="[Public]   Sleepy   1/2   Not joinable right now",state.items[2].text)
assert(state.items[1].enabled and not state.items[2].enabled)
state.selected=2;c.tick();assert(state.on["Join"]==false);state.buttons["Join"]();assert(#state.joined==0)''')

    def test_the_list_is_read_once_per_second_and_four_times_per_second_while_busy(self):
        self.lua.execute('''local c=load_panel();c.open()
local before=state.reads
for i=1,40 do advance(c,100) end
assert(state.reads-before==4,state.reads-before)
state.buttons["Create lobby"]();snap("#s|connecting|-|e|1");advance(c,250)
before=state.reads
for i=1,40 do advance(c,100) end
assert(state.reads-before>=13,state.reads-before)''')

    def test_cancel_and_back_end_an_attempt_in_progress(self):
        self.lua.execute('''local c=load_panel();c.open();state.selected=1;state.buttons["Join"]()
snap("#s|waiting|-|e|1");advance(c,250);assert(state.on["Cancel"]==true)
state.buttons["Cancel"]();assert(#state.joined==2 and state.joined[2][2]==CANCEL)
c.tick();assert(state.status=="Cancelling ...",state.status)
snap("#s|idle|-|e|2");advance(c,250);assert(state.on["Create lobby"]==true and state.on["Cancel"]==false)
assert(state.status=="Pick a game and press Join, or create a lobby.",state.status)
-- Nothing in progress: Cancel does nothing, Back only closes.
state.buttons["Cancel"]();assert(#state.joined==2)
state.buttons["Back"]();assert(state.frames==0 and #state.joined==2)
-- Back during an attempt cancels it: the game is not bound later behind the player's back.
snap("#s|idle|-|e|2");c.open();state.buttons["Create lobby"]();snap("#s|connecting|-|e|3");advance(c,250)
state.buttons["Back"]();assert(state.frames==0 and state.joined[#state.joined][2]==CANCEL)''')

    def test_only_a_plain_game_outside_a_session_offers_the_list_and_a_session_closes_it(self):
        self.lua.execute('''local c=load_panel()
state.mode="room-guest";assert(not c.available() and not c.offered());c.open();assert(state.frames==0)
state.mode="solo";state.session=true;c.open();assert(state.frames==0);state.session=false
c.open();assert(state.frames==1 and c.active());state.session=true;c.tick();assert(state.frames==0 and not c.active());state.session=false
c.open();state.mode="room-host";c.tick();assert(state.frames==0)''')

    def test_malformed_snapshots_are_rejected(self):
        self.lua.execute('''local c=load_panel()
for _,raw in ipairs({"x",("weplay-games-ui-v1|zz|1\\n"),("weplay-games-ui-v1|"..nonce.."|1\\n"..lobby.."|o|3|2|41\\n"),
  ("weplay-games-ui-v1|"..nonce.."|1\\n"..("b"):rep(31).."|o|1|2|41\\n"),
  ("weplay-games-ui-v1|"..nonce.."|1\\n"..lobby.."|x|1|2|41\\n"),("weplay-games-ui-v1|"..nonce.."|1\\nreturn os.execute()\\n")})do
 state.raw=raw;c.open();assert(#state.items==0,raw);c.tick()
 assert(state.on["Create lobby"]==false and state.on["Join"]==false,raw)
 state.buttons["Create lobby"]();assert(#state.joined==0,raw)
 state.buttons["Back"]();assert(state.frames==0)
end
assert(state.boxes==0)''')

    def test_history_console_commands_are_the_fallback_for_the_directory_bridge(self):
        self.lua.execute('''state.history=true
local c=load_panel();c.open()
assert(#state.items==1);state.selected=1;state.buttons["Join"]()
assert(#state.historyJoined==1 and state.historyJoined[1][1]==nonce and state.historyJoined[1][2]==lobby and state.boxes==0)''')

    def test_a_game_that_left_its_room_and_was_unbound_is_a_plain_game_again(self):
        self.lua.execute('''local c=load_panel()
-- Bound to a room: the panel is the restart offer, nothing is listed.
state.mode="room-guest";state.late="1";state.history=true;snap("#s|in_lobby|-|e|1")
assert(not c.available() and c.offered())
-- The player left, unbind-room answered 1: mode solo, late-bound 0. The launcher freed the room (idle).
state.mode="solo";state.late="0";state.history=false;snap("#s|idle|-|e|2")
assert(c.available() and c.offered())
c.open();assert(state.frames==1 and #state.items==1 and state.on["Create lobby"]==true)
-- A second lobby in the same game process: Create goes out like the first time, no restart is asked for.
state.buttons["Create lobby"]();assert(#state.joined==1 and state.joined[1][2]==CREATE)
snap("#s|connecting|-|e|3");advance(c,250);assert(state.status=="Looking for a direct connection ...")
assert(state.exits==0 and #state.historyJoined==0 and #state.locks==0)''')

    def test_opening_the_panel_in_a_bound_game_never_restarts_it_only_its_restart_button_does(self):
        self.lua.execute('''state.history=true;state.mode="room-guest";state.late="1"
-- The game has just taken its room (Gold waits for its login before it routes): the player clicks WePlay Online again.
snap("#s|in_lobby|-|e|4")
local c=load_panel();assert(not c.available() and c.offered())
c.open();assert(state.frames==1 and c.active())
for i=1,40 do advance(c,250) end
-- Dev.13 sent the restart request with the first tick and closed the fresh room. Now: a status line, nothing sent.
assert(#state.historyJoined==0 and #state.joined==0 and #state.locks==0 and state.exits==0)
assert(state.status=="This game is connected to a lobby; it opens in a moment. Restart only if nothing happens.",state.status)
assert(state.on["Join"]==false and state.on["Cancel"]==false and state.on["Restart game"]==true)
assert(state.buttons["Create lobby"]==nil,"a bound game offers no Create")
-- Even a launcher that says "restarting" does not end a game whose player did not press the button.
snap("#s|restarting|-|e|4");advance(c,1000);assert(state.exits==0)
snap("#s|in_lobby|-|e|4");advance(c,1000)
-- The explicit click: the request goes out through History's own console command, once.
state.buttons["Restart game"]()
assert(#state.historyJoined==1 and state.historyJoined[1][2]==RESTART)
c.tick();assert(state.status=="The game restarts for a new lobby ...",state.status)
assert(state.on["Restart game"]==false and state.exits==0)
state.buttons["Restart game"]();assert(#state.historyJoined==1)
-- Only the launcher's answer ends the game: without a launcher the player is not dropped to the desktop.
advance(c,250);advance(c,250);assert(state.exits==0)
snap("#s|restarting|-|e|5");advance(c,250);assert(state.exits==1,state.exits)
advance(c,250);assert(state.exits==1)''')

    def test_after_a_room_ended_the_bound_game_says_so_and_a_refused_or_unanswered_restart_can_be_asked_again(self):
        self.lua.execute('''state.history=true;state.mode="room-guest";state.late="1"
snap("#s|idle|-|e|4")
local c=load_panel();c.open();c.tick()
assert(state.status=="This game is still tied to its last lobby. A new lobby needs a restart of the game.",state.status)
assert(#state.historyJoined==0 and state.on["Restart game"]==true)
-- The launcher could not remember the restart (its answer is a failure): the reason is shown, the button works again.
state.buttons["Restart game"]();assert(#state.historyJoined==1)
snap("#s|failed|internal|e|5");advance(c,250);advance(c,700)
assert(state.status=="That did not work. Try again. If it happens again, save a support package in the launcher (Help).",state.status)
assert(state.on["Restart game"]==true and state.exits==0)
-- The launcher agreed, the game did not exit (the launcher gives up after its time): no stale flag keeps a
-- later restart from working. Dev.13 never reset it.
state.buttons["Restart game"]();assert(#state.historyJoined==2)
snap("#s|restarting|-|e|6");advance(c,250);assert(state.exits==1)
snap("#s|idle|-|e|6");advance(c,1000);assert(state.on["Restart game"]==true)
state.buttons["Restart game"]();assert(#state.historyJoined==3)
snap("#s|restarting|-|e|7");advance(c,250);assert(state.exits==2,state.exits)''')

    def test_a_bound_gold_host_asks_through_its_lock_command_and_a_gold_guest_is_told_to_restart_by_hand(self):
        self.lua.execute('''state.mode="room-host";state.late="1";state.accept=false;state.lockAccept=true
snap("#s|idle|-|e|4")
local c=load_panel();c.open();c.tick();assert(#state.locks==0)
state.buttons["Restart game"]()
assert(#state.locks==1 and state.locks[1]==nonce..":2:"..hx("weplay:restart"),state.locks[1])
snap("#s|restarting|-|e|5");advance(c,250);assert(state.exits==1)''')
        self.setUp()
        self.lua.execute('''state.mode="room-guest";state.late="1";state.noRead=true;state.accept=false
local c=load_panel();assert(c.offered());c.open();c.tick()
-- No channel to the launcher from a bound Gold guest: the panel says what to do and never exits by itself.
assert(state.status:find("quit the game and start it again with the launcher",1,true),state.status)
assert(state.on["Restart game"]==false)
state.buttons["Restart game"]()
for i=1,20 do advance(c,1000) end
assert(state.exits==0 and #state.joined==0 and #state.locks==0 and state.boxes==0)''')
        self.setUp()
        self.lua.execute('''state.history=true;state.mode="room-guest";state.late="1";state.accept=false
snap("#s|idle|-|e|4")
local c=load_panel();c.open();c.tick()
state.buttons["Restart game"]();c.tick()
assert(state.status=="For another lobby quit the game and start it again with the launcher.",state.status)
advance(c,250);assert(state.exits==0)''')

    def test_the_panel_is_closed_even_when_the_engine_refuses_to_destroy_its_frame(self):
        self.lua.execute('''local c=load_panel();c.open();assert(c.active())
G.frame.destroy=function()error("frame already destroyed by the menu rebuild")end
local ok=pcall(c.close);assert(not ok)
-- Closed all the same: it does not tick, does not read, and the same error cannot come again.
assert(not c.active())
local reads=state.reads
state.mode="room-guest";for i=1,5 do advance(c,1000) end
assert(state.reads==reads)
assert(pcall(c.close))''')

    def test_the_two_short_launcher_states_have_their_own_line_and_offer_nothing(self):
        self.lua.execute('''local c=load_panel();c.open()
state.buttons["Create lobby"]();snap("#s|connecting|-|e|1");advance(c,250)
state.buttons["Cancel"]();snap("#s|cancelling|-|e|2");advance(c,250);advance(c,700)
assert(state.status=="Cancelling ...",state.status)
assert(state.on["Create lobby"]==false and state.on["Join"]==false and state.on["Cancel"]==false)
snap("#s|idle|-|e|2");advance(c,1000);assert(state.on["Create lobby"]==true)
snap("#s|closing|-|e|2");advance(c,1000)
assert(state.status=="The room is being closed ...",state.status)
assert(state.on["Create lobby"]==false and state.on["Cancel"]==false)
snap("#s|failed|restart_needed|e|2");advance(c,1000)
assert(state.status=="This game cannot take another lobby. Quit the game and start it again with the launcher.",state.status)''')

    def test_a_game_that_was_started_in_a_room_by_the_launcher_does_not_offer_the_entry(self):
        self.lua.execute('''state.mode="room-host";state.late="0"
local c=load_panel();assert(not c.offered());c.open();assert(state.frames==0)''')

    def test_after_a_restart_the_panel_opens_by_itself_once_on_the_main_menu(self):
        self.lua.execute('''local c=load_panel()
snap("#s|idle|-|ea|0")
local main=false
c.tick(function()return main end);assert(state.frames==0)
-- Not before the original main menu is the current page.
state.clock=state.clock+1000;c.tick(function()return main end);assert(state.frames==0)
main=true
state.clock=state.clock+1000;c.tick(function()return main end);assert(state.frames==1 and #state.items==1)
state.buttons["Back"]();assert(state.frames==0)
-- Once: closing it does not bring it back.
for i=1,5 do state.clock=state.clock+1000;c.tick(function()return main end) end
assert(state.frames==0)''')
        self.setUp()
        self.lua.execute('''local c=load_panel()
snap("#s|idle|-|e|0")
for i=1,5 do state.clock=state.clock+1000;c.tick(function()return true end) end
assert(state.frames==0)
local before=state.reads
for i=1,5 do state.clock=state.clock+1000;c.tick(function()return true end) end
assert(state.reads==before,"after the answer the closed panel reads nothing")''')
        self.setUp()
        self.lua.execute('''local c=load_panel()
state.mode="room-guest";snap("#s|idle|-|ea|0")
for i=1,5 do state.clock=state.clock+1000;c.tick(function()return true end) end
assert(state.frames==0 and state.reads==0)''')

    MENU='''
hints={};calls=0
local states={}
G.fancyDialog={[1]={buttons={Multiplayer={id=11},["WePlay Online"]={id=12}}},mouseInCB=1,
 setButtonState=function(dialog,name,on) assert(dialog==1);calls=calls+1;states[name]=on end}
G.ui.callback={mouseIn=function(id,_,_,text) hints[id]=text end}
function entries(c,online) state.clock=state.clock+1000;c.menuEntries(online);return states.Multiplayer,states["WePlay Online"] end
'''
    def test_each_launcher_start_offers_only_its_own_multiplayer_entry(self):
        self.lua.execute(self.MENU+'''local c=load_panel()
-- Nothing from the launcher yet: neither entry is taken away.
state.raw=nil;local lan,online=entries(c,true);assert(lan and online and not next(hints) and not c.lanStart())
-- The normal start: WePlay Online on, the LAN page off, with the reason as its hint.
snap("#s|idle|-|e|0");lan,online=entries(c,true);assert(not lan and online)
assert(hints[11]:find("Play on LAN",1,true) and not hints[12])
-- It stays that way while a lobby is being joined and when the snapshot is briefly missing.
snap("#s|connecting|-|e|1");lan,online=entries(c,true);assert(not lan and online)
state.raw=nil;lan,online=entries(c,true);assert(not lan and online)''')
        self.setUp()
        self.lua.execute(self.MENU+'''local c=load_panel()
snap("#s|lan_start|-|d|0","");local lan,online=entries(c,true);assert(lan and not online and c.lanStart())
assert(hints[12]:find("S7 starten",1,true) and not hints[11])
-- The original's own condition still counts: not logged in, no LAN page.
lan,online=entries(c,false);assert(not lan and not online)
-- Opened anyway, the panel says why nothing works here and asks for nothing.
c.open();assert(state.status:find("LAN",1,true) and state.on["Lobby erstellen"]==false,state.status)
state.buttons["Lobby erstellen"]();assert(#state.joined==0)''')

    def test_the_menu_refresh_reads_the_launcher_state_once_per_second(self):
        self.lua.execute(self.MENU+'''local c=load_panel()
for i=1,100 do state.clock=state.clock+20;c.menuEntries(true) end
assert(state.reads<=3,state.reads)''')

    def test_the_history_menu_asks_the_panel_at_the_original_place(self):
        raw=b'x()'+mixed_interface.HISTORY_ENTRY_STATE.encode()+b'y()'
        plain=lambda data:(data.decode(),data.decode(),list(range(len(data)+1)))
        changed=mixed_interface.history_start_kind(raw,plain).decode()
        self.assertEqual(changed,'x()if e["weplayLobbyChoice"] then e["weplayLobbyChoice"]["menuEntries"](l)else '
                         +mixed_interface.HISTORY_ENTRY_STATE+'end\ny()')

    def test_main_menu_entry_stays_for_plain_and_late_bound_games(self):
        source=Path(mixed_interface.__file__).read_text(encoding='utf-8')
        gold_play_button=('e["fancyDialog"]["addRedButton"](1,100,350+o,l,"Load",')
        self.assertEqual(mixed_interface.gold_lobby_choice.__name__,'gold_lobby_choice')
        self.assertEqual(mixed_interface.history_lobby_choice.__name__,'history_lobby_choice')
        self.assertEqual(source.count('if e["weplayLobbyChoice"] and e["weplayLobbyChoice"]["offered"]() then'),2)
        self.assertNotIn('weplay-crossplay-v1:mode")=="solo" and e["weplayLobbyChoice"]',source)
        self.assertIn(gold_play_button,source)

    def test_a_failing_panel_never_keeps_a_bound_game_from_its_routing(self):
        lua=LuaRuntime(unpack_returned_tuples=True)
        lua.globals().source=mixed_interface.fragment('mixed_main.lua')
        lua.execute('''
calls={room=0,panel=0}
local G={UI={WriteToConsole=function(command) if command=="weplay-crossplay-v1:mode" then return "room-host" end end},
 weplayLobbyChoice={active=function()return true end,tick=function()calls.panel=calls.panel+1;error("stale frame")end}}
local kernel=assert(loadstring(source))(G,{},"host",nil,nil,nil,function()return function()calls.room=calls.room+1 end end)
-- The interface scripts have no pcall: an error in the panel ends the tick. The routing has run before it, every time.
for i=1,3 do assert(not pcall(kernel.tick)) end
assert(calls.room==3 and calls.panel==3)''')

    def test_the_panel_is_closed_before_the_menus_are_rebuilt_and_a_failing_close_does_not_stop_the_rebuild(self):
        for failing in (False,True):
            lua=LuaRuntime(unpack_returned_tuples=True)
            lua.globals().source=mixed_interface.fragment('mixed_main.lua')
            lua.globals().failing=failing
            lua.execute('''
order={};bound=false;clock=0
local G={UI={WriteToConsole=function(command)
  if command=="weplay-crossplay-v1:mode" then return "solo" end
  if command=="weplay-crossplay-v1:bind-room" then order[#order+1]="bind";return bound and "1" or "0" end end},
 Game={GetRunTime=function()return clock end},Network={SessionIsInSession=function()return false end},
 state={returnToMainMenu=function()order[#order+1]="rebuild" end},
 weplayLobbyChoice={tick=function()order[#order+1]="panel-tick" end,
  close=function()order[#order+1]="panel-close";if failing then error("frame is gone") end end}}
local kernel=assert(loadstring(source))(G,{},"guest",nil,nil,nil,nil)
kernel.tick();assert(table.concat(order,",")=="bind,panel-tick",table.concat(order,","))
order={};bound=true;clock=1000
local ok=pcall(kernel.tick)
if failing then
 -- Closing failed and ended this tick; the next one rebuilds the menus without trying the panel again.
 assert(not ok and table.concat(order,",")=="bind,panel-close",table.concat(order,","))
 kernel.tick()
 assert(table.concat(order,",")=="bind,panel-close,rebuild",table.concat(order,","))
else
 -- The game is bound: the panel closes first, then the menus are rebuilt; the panel does not tick in between.
 assert(ok and table.concat(order,",")=="bind,panel-close,rebuild",table.concat(order,","))
end
-- Bound once: no second bind poll, no second rebuild, no panel tick from this old kernel.
order={};clock=5000;kernel.tick();kernel.tick()
assert(#order==0,table.concat(order,","))''')

    def test_the_room_mode_tick_runs_the_panel_only_while_it_is_open(self):
        lua=LuaRuntime(unpack_returned_tuples=True)
        lua.globals().source=mixed_interface.fragment('mixed_main.lua')
        lua.execute('''
calls={panel=0,room=0};open=false
local G={UI={WriteToConsole=function(command) if command=="weplay-crossplay-v1:mode" then return "room-guest" end end},
 weplayLobbyChoice={active=function()return open end,tick=function()calls.panel=calls.panel+1 end}}
local kernel=assert(loadstring(source))(G,{},"guest",nil,nil,nil,function()return function()calls.room=calls.room+1 end end)
kernel.tick();assert(calls.room==1 and calls.panel==0)
open=true;kernel.tick();assert(calls.room==2 and calls.panel==1)''')

    def test_reserved_request_ids_and_the_restart_lock_match_the_launcher(self):
        import crossplay_late_join
        source=mixed_interface.fragment('mixed_lobby_choice.lua')
        self.assertIn('local CREATE,RESTART,CANCEL=("0"):rep(32),("0"):rep(31).."1",("0"):rep(31).."2"',source)
        self.assertEqual((crossplay_late_join.CREATE_ID,crossplay_late_join.RESTART_ID,crossplay_late_join.CANCEL_ID),
                         ('0'*32,'0'*31+'1','0'*31+'2'))
        self.assertIn('RESTART_LOCK="'+crossplay_late_join.RESTART_LOCK.encode().hex()+'"',source)

    def test_every_reason_and_state_of_the_launcher_has_a_text_in_both_languages(self):
        import online_session
        source=mixed_interface.fragment('mixed_lobby_choice.lua')
        english,german=source[source.index('\ne={'):source.index('\nd={')],source[source.index('\nd={'):source.index('local BUSY=')]
        for table in (english,german):
            for reason in online_session.REASONS:self.assertIn(' r_'+reason+'=',table.replace(',r_',', r_').replace('\n',' '))
            for name in online_session.STATES:
                if name not in ('idle','failed'):self.assertIn('s_'+name+'=',table)
            for key in ('restart=','roomAlive=','stillBound=','restartManual='):self.assertIn(key,table)
            self.assertIn('stillBound=',table)
        # No personal data and no player name in any text.
        self.assertNotRegex(source,'(?i)GetPlayerName|player_name|%USERNAME%')
        # German with real umlauts (UTF-8 in the script, like the game's own menu scripts); nothing else beyond ASCII,
        # and no transliteration left in the German texts.
        self.assertEqual({c for c in source if ord(c)>127}-set('äöüÄÖÜß'),set())
        self.assertTrue(set('äöüÖ')<=set(german))
        self.assertNotRegex(german,r'(?<![aeiouq])ue(?!l)|ae|oe')
        self.assertTrue(all(ord(c)<128 for c in english))
        self.assertEqual(mixed_interface.fragment('mixed_lobby_choice.lua').encode('utf-8').decode('utf-8'),source)


if __name__=='__main__':unittest.main()
