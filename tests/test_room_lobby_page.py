"""What a WePlay room adds to the lobby pages of both editions (tools/gold/mixed_lobby_page.lua): the list entry, who joined
and who is not ready, the START that closes the room first, NEO-Logistics, the end of the room, the page of a joining guest.
Lua 5.1 contracts with authored pages; no game."""
from pathlib import Path
import sys
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools/gold'),str(ROOT/'tools/installer')]
try:
    from lupa.lua51 import LuaRuntime
except ImportError:
    LuaRuntime=None

FIXTURE='''
C={mode="room-host",late="1",history=false,host=true,me=1,clock=0,flags="dp",members={},locks={},chat={},on={},shows={},
 started=0,ended="",neo="0",selectable="1",capabilities="NEO-FIFO-INTENT-1",boxes=0,texts={},titles={},opened=0,accept=true,players=4,stages={}}
C.seats={{2,"Host",true},{0,""},{0,""},{0,""}}
local function hx(t) return (t:gsub(".",function(c) return ("%02x"):format(c:byte()) end)) end
local function snapshot()
 if C.gone then return false end
 local names={} for i,name in ipairs(C.members) do names[i]=hx(name) end
 return "weplay-games-ui-v1|"..("c"):rep(32).."|3\\n#s|in_lobby|-|"..C.flags.."|0\\n"..(#names>0 and "#m|"..table.concat(names,",").."\\n" or "")
end
local function lock(request)
 if C.busy then return false end
 local nonce,players,path=request:match("^(%x+):(%d):(%x+)$")
 assert(nonce==("c"):rep(32) and tonumber(players)==C.players)
 C.locks[#C.locks+1]=(path:gsub("..",function(p) return string.char(tonumber(p,16)) end));return true
end
local en=function() return C.english end
local O={groupType={},arrangeOrder={},buttonPlacement={}}
O.create=function(frame,pos,width,height,a,font,kind,order,columns,placement,callback)
 C.box=pos;C.toggle=callback
 return {addItem=function(label,tip) C.neoLabel=label;return 1 end,setSelectedItem=function(_,v) C.selected=v;callback(1,v) end,getWidget=function() return 17 end}
end
G={UI={Anchor={Top=1,Left=1},WriteToConsole=function(command)
  local neo=command:match("^weplay%-crossplay%-neo%-v1:(.*)$")
  if neo then
   if neo:find("^stage:") then C.stages[#C.stages+1]=neo;C.neo=neo:sub(-1);return "1" end
   return ({selection=C.neo,selectable=C.selectable,capabilities=C.capabilities})[neo] end
  local name=command:match("^weplay%-crossplay%-v1:(.*)$")
  if name=="mode" then return C.mode elseif name=="late-bound" then return C.late elseif name=="room-end" then return C.ended end
  if name=="room-saved-state" then return C.savedState or "waiting" end
  if name=="room-saved-seats" then return C.savedSeats or "" elseif name=="room-saved-roster" then return C.roster or "" end
  if name=="directory-read" then return not C.history and snapshot() end
  if command=="weplay-directory-read-v1" then return C.history and snapshot() end
  local request=name and name:match("^room%-lock:(.*)$")
  if request then return not C.history and lock(request) and "1" or "0" end
  request=command:match("^weplay%-room%-lock%-v1:(.*)$")
  if request then return C.history and lock(request) end
  return "" end},
 Game={GetRunTime=function() return C.clock end},
 require=function(name) if name=="local.ui.optionsGroup" then return O end
  return {weplayNeoLogistics={networkState=function() return C.network or C.neo end,text=function(d,e) return en() and e or d end}} end,
 ui={enable=function(id,v) C.on[id]=v end,isEnabled=function(id) return C.on[id]==true end,show=function(id,v) C.shows[id]=v end,hide=function() end,
  widgetList={},messageBox=function() C.boxes=C.boxes+1 end},
 image={setMappingTexture=function() end,setTexture=function() end},iconFactory={getPlayerPortraitIcon=function(i) return i end},
 font={small=1,default=2,buttonSmall=3},label={setContent=function(id,t) C.texts[id]=t[1];if id=="title" then C.titles[#C.titles+1]=t[1] end end,create=function() return "progress" end},
 button={create=function(_,_,text,_,callback) C.click=callback;return "start" end,setContent=function(id,t) C.label=type(t)=="table" and t[1] or t end},
 system={getScreenSize=function() return C.width or 1600,1200 end},
 misc={shortenTranslatedText=function(_,t) return t end},player={getPlayerNameForNetworkSlot=function(s) return {C.seats[s][2]} end},
 Network={Services={SessionConfig={PlayerSlotState={Open=0,Closed=1,Human=2,CPU=3}}},SessionIsInSession=function() return true end,
  IsHost=function() return C.host end,GetMap=function() return "Maps\\\\Skirmish\\\\a" end,GetMapForgeTemplateName=function() return C.rules end,GetNbPlayerSlots=function() return C.players end,
  GetLocalPlayerSlot=function() return C.me end,GetPlayerSlotState=function(s) return C.seats[s][1] end,
  GetPlayerNameForNetworkSlot=function(s) return C.seats[s][2] end,GetPlayerColor=function(s) return s end,GetTeamID=function(s) return s end,
  GetStartPosition=function(s) return s end,GetPlayerPortraitID=function() return 1 end,GetPlayerSlotReadyState=function(s) return C.seats[s][3]==true end}}
C.State={}
C.Panel={create=function()
  C.State={frame=7,titleLabelID="title",chatOutput={addChatMsg=function(t) C.chat[#C.chat+1]=t end},
   slots={{frame="slot1"},{frame="slot2",readyButtonID="ready2"},{frame="slot3"},{frame="slot4"}}}
  if C.hostPage~=false then
   C.State.startButton=G.button.create(7,nil,"START",nil,function(...) C.started=C.started+1 end);C.State.startButtonOrnamentID="ornament" end
  end,
 update=function() if C.State.startButton and C.blocked then C.on.start=false end end,destroy=function() C.State={} end,
 -- The original lights START when every other person is ready; it looks only when the lobby changes.
 updatePlayerSlots=function() local ready=true
  for s=2,C.players do if C.seats[s][1]==2 and C.seats[s][2]~="" and not C.seats[s][3] then ready=false end end
  if C.State.startButton then C.on.start=ready end end,
 weplayRoomReopened=function() C.opened=C.opened+1 end}
function load() assert(loadstring(source))(G,C.Panel,function() return C.State end);C.Panel.create() end
function step(n,ms) for i=1,n or 1 do C.clock=C.clock+(ms or 600);C.Panel.update() end end
function join(slot,name,ready) C.seats[slot]={2,name,ready};C.members={"Host",name} end
function last() for i=#C.chat,1,-1 do if C.chat[i]:find("^WePlay") then return C.chat[i] end end end
function told(t) local n=0 for _,line in ipairs(C.chat) do if line:find(t,1,true) then n=n+1 end end return n end
MAP="Maps\\\\Skirmish\\\\a"
'''


@unittest.skipUnless(LuaRuntime,'Lua 5.1 test runtime is required')
class RoomLobbyPageTests(unittest.TestCase):
    def setUp(self):
        self.lua=LuaRuntime(unpack_returned_tuples=True)
        self.lua.globals().source=(ROOT/'tools/gold/mixed_lobby_page.lua').read_text(encoding='utf-8')
        self.lua.execute(FIXTURE)

    def run_lua(self,code):self.lua.execute(code)

    def both(self,code):
        for history in ('false','true'):
            with self.subTest(history=history):
                self.setUp();self.run_lua('C.history='+history+'\n'+code)

    def test_a_map_forge_variant_is_reported_before_the_map(self):
        self.both('''C.rules="Elf Punkte";C.busy=true;load();step(2);assert(#C.locks==0)
C.busy=false;step(1);assert(#C.locks==1 and C.locks[1]=="weplay:rules:456c662050756e6b7465:"..MAP,C.locks[1])
step(1);assert(#C.locks==2 and C.locks[2]=="weplay:map:"..MAP,C.locks[2])
C.rules="";C.locks={};C.Panel.destroy();C.Panel.create();step(1);assert(C.locks[1]=="weplay:map:"..MAP,C.locks[1])''')

    def test_one_start_closes_the_room_and_begins_once_everyone_is_ready(self):
        self.both('''load()
assert(#C.locks==1 and C.locks[1]=="weplay:map:"..MAP)
step(2);assert(last()=="WePlay: In der Liste. Warte auf Mitspieler.",last())
C.click();assert(#C.locks==1 and C.started==0 and last()=="WePlay: Noch ist niemand beigetreten.")
join(2,"Gast",false);local seat=C.seats[2];C.seats[2]={0,""};step(10) -- accepted, not in its seat yet
assert(last()=="WePlay: Beigetreten Host, Gast (2/4). Die Lobby öffnet sich gerade beim neuen Mitspieler.",last())
C.seats[2]=seat;step(10)
assert(last()=="WePlay: Beigetreten Host, Gast (2/4). Noch nicht bereit: Gast. START schließt den Raum und wartet dann.",last())
C.seats[2][3]=true;step(3)
assert(last()=="WePlay: Beigetreten Host, Gast (2/4). Alle sind bereit, START startet das Spiel.",last())
C.click();assert(#C.locks==2 and C.locks[2]==MAP and C.started==0 and last()=="WePlay: Der Raum wird geschlossen ...")
C.click();step(3);assert(C.started==0 and #C.locks==2,C.started.." "..table.concat(C.locks,";")) -- ready, but the launcher has not closed the room yet
C.flags="dpc";step(3);assert(C.started==1,C.started)
step(5);assert(C.started==1 and C.boxes==0 and #C.locks==2)
-- The match did not begin: the room is closed, START is the original's again.
C.click();assert(C.started==2)''')

    def test_the_lobby_of_a_save_tells_the_state_of_the_save_and_not_of_the_seats(self):
        self.both('''C.roster="1:H:1:486f7374|2:H:1:47617374|3:H:2:457661|4:N:0:";C.savedSeats="3";load();step(2)
C.members={"Host","Gast"};step(10)
assert(last()=="WePlay: Beigetreten Host, Gast (2/4). Es fehlen noch Mitspieler aus dem Spielstand.",last())
C.members={"Host","Gast","Eva"};C.savedState="offered";step(4)
assert(last()=="WePlay: Beigetreten Host, Gast, Eva (3/4). Der Spielstand wird übertragen.",last())
C.savedState="streams-verified";step(4)
assert(last()=="WePlay: Beigetreten Host, Gast, Eva (3/4). Der Spielstand ist bei allen, es sind noch nicht alle bereit.",last())
C.savedState="ready-verified";step(4)
assert(last()=="WePlay: Beigetreten Host, Gast, Eva (3/4). Alle sind bereit, START startet das Spiel.",last())''')

    def test_a_closed_room_names_who_is_missing_and_can_be_opened_again(self):
        self.both('''load();join(3,"Eva",false);step(4);C.click();C.flags="dpc";step(3)
assert(last()=="WePlay: Raum geschlossen. Das Spiel startet, sobald alle bereit sind. Es fehlt noch: Eva. Der Knopf öffnet den Raum wieder.",last())
assert(C.label:find("RAUM ÖFFNEN") and C.on.start==true and C.started==0)
C.click();assert(C.locks[#C.locks]=="weplay:open:"..MAP and C.started==0,C.locks[#C.locks])
step(1);assert(C.on.start==false) -- asked once
C.seats[3][3]=true;step(2);assert(C.started==0) -- ready now, but the room is being opened
C.flags="dp";step(2);assert(told("wieder offen")==1 and C.opened==1 and C.label:find("START") and C.on.start==true)
C.click();C.flags="dpc";step(3);assert(C.started==1)''')

    def test_the_missing_player_gets_ready_and_the_match_begins(self):
        self.run_lua('''load();join(3,"Eva",false);step(4);C.click();C.flags="dpc";step(3);assert(C.started==0)
C.seats[3][3]=true;C.blocked=true;step(3);assert(C.started==0) -- the edition's own page still holds START back
C.blocked=false;step(3);assert(C.started==1 and C.label:find("START"))''')

    def test_a_room_the_launcher_does_not_close_stays_open_and_start_works_again(self):
        self.both('''load();join(2,"Gast",true);step(4);C.click();local count=#C.locks;step(20)
assert(told("konnte nicht geschlossen werden. START erneut drücken.")==1 and C.started==0)
C.click();assert(#C.locks==count+1)''')

    def test_a_guest_who_leaves_after_start_opens_the_room_for_everyone(self):
        self.run_lua('''load();join(2,"Gast",true);step(4);C.click();C.flags="dpc";step(3);assert(C.started==1)
C.flags="dp";step(2);assert(told("wieder offen")==1);C.click();C.flags="dpc";step(3);assert(C.started==2)''')

    def test_the_list_line_says_only_what_the_launcher_confirmed(self):
        self.run_lua('''C.flags="d";load();step(3)
assert(last()=="WePlay: Die Lobby wird in die Liste gestellt ...",last())
C.flags="dq";step(3);assert(last():find("nicht erreichbar oder voll",1,true),last())
C.flags="dp";step(3);assert(last()=="WePlay: In der Liste. Warte auf Mitspieler.")
C.english=true;step(3);assert(last()=="WePlay: listed. Waiting for players to join.")''')

    def test_seats_and_the_kind_of_game_are_reported_once_and_a_busy_launcher_does_not_eat_the_start(self):
        self.both('''load();step(4);assert(#C.locks==1)
C.seats[4]={3,"Marie"};step(4)
assert(#C.locks==3 and C.locks[2]=="weplay:places:3:"..MAP and C.locks[3]=="weplay:info::1:"..MAP,C.locks[3])
C.neo="1";C.roster="1:H:1:48";C.savedSeats="2";step(4)
assert(#C.locks==5 and C.locks[4]=="weplay:places:2:"..MAP and C.locks[5]=="weplay:info:sn:1:"..MAP,C.locks[5])
join(2,"Gast",true);step(4);C.savedSeats="3";step(1)
C.busy=true;C.click();assert(last()=="WePlay: Der Raum wird geschlossen ...") -- the last report is still there
C.busy=false;step(1);assert(C.locks[#C.locks]==MAP)
C.flags="dpc";step(3);assert(C.started==1)''')

    def test_a_map_with_up_to_eight_castles_reports_its_seats_and_names_everyone(self):
        for players in (5,6,7,8):self.both('local players=%d'%players+'''
 C.players=players;C.seats={{2,"Host",true}};for s=2,players do C.seats[s]={0,""} end
 C.seats[3]={3,"Marie"};C.seats[4]={1,""} -- a computer player and a closed seat between the people
 load();step(6)
 assert(C.locks[1]=="weplay:map:"..MAP and C.locks[2]=="weplay:places:"..(players-2)..":"..MAP and C.locks[3]=="weplay:info::1:"..MAP,C.locks[2])
 C.members={"Host"};for s=5,players do C.seats[s]={2,"G"..s,s~=players};C.members[#C.members+1]="G"..s end
 C.seats[2]={2,"G2",true};C.members[#C.members+1]="G2";step(3)
 assert(last():find("G"..players,1,true) and last():find("("..(players-2).."/"..players..")",1,true),last())
 C.seats[players][3]=true;step(3)
 C.click();step(1);assert(C.locks[#C.locks]==MAP);C.flags="dpc";step(3);assert(C.started==1)''')

    def test_a_lobby_of_computer_players_says_what_is_missing(self):
        self.run_lua('''load();for s=2,4 do C.seats[s]={3,"KI"} end;step(2);C.click()
assert(last():find("mindestens einen Mitspieler",1,true) and C.started==0,last())''')

    def test_neo_logistics_is_chosen_in_the_lobby_of_both_editions(self):
        self.both('''C.neo=false;load()
assert(C.neoLabel=="NEO-Logistik" and C.stages[1]=="stage:0" and #C.stages==1 and C.on[17]==true)
assert(C.box.x>=1220 and C.box.y+60<960) -- beside the chat, above START
assert(C.Panel.weplaySelectNEO(true)==true and C.selected==true and C.neo=="1")
step(3);assert(told("NEO-Logistik: AN")==1)
C.selectable="0";step(2);assert(C.on[17]==false and C.Panel.weplaySelectNEO(false)==false)''')

    def test_the_neo_comparison_is_told_once_and_later_only_a_real_change(self):
        self.run_lua('''C.mode="room-guest";C.host=false;C.me=2;C.hostPage=false;C.network="unavailable";load();step(2)
for _,value in ipairs({"0","unavailable","0","unavailable","0"}) do C.network=value;step(1) end
assert(told("NEO-Logistik")==2 and C.chat[#C.chat]=="NEO-Logistik: AUS")
C.network="1";step(1);assert(C.chat[#C.chat]=="NEO-Logistik: AN" and C.box==nil)''')

    def test_the_end_of_a_room_is_the_title_and_one_line_on_every_page(self):
        for setup in ('C.hostPage=true','C.mode="room-guest";C.host=false;C.me=2;C.hostPage=false','C.mode="room-guest";C.host=false'):
            with self.subTest(setup=setup):
                self.setUp()
                self.run_lua(setup+'''
load();step(3);C.ended="late";step(3)
assert(C.texts.title=="Raum beendet. Zurück drücken." and #C.texts.title<=45,C.texts.title)
assert(told("Der Raum wurde beendet")==1 and C.on.ready2==false and (not C.State.startButton or C.on.start==false))
local locks=#C.locks;if C.mode=="room-host" then C.click() end;step(3);assert(#C.locks==locks and C.started==0 and C.boxes==0)''')
        self.setUp();self.run_lua('load();step(5);assert(C.texts.title==nil)')

    def test_a_joining_guest_does_not_sit_on_a_page_that_looks_like_its_own_lobby(self):
        self.run_lua('''C.mode="room-guest";C.host=false;load()
assert(C.texts.title=="Beitritt zur Lobby ..." and C.shows.start==false and C.shows.ornament==false)
for s=1,4 do assert(C.shows["slot"..s]==false) end
C.shows={};C.Panel.updatePlayerSlots();assert(C.shows.slot1==false) -- the original shows its rows on every event
step(3);assert(told("Du trittst der Lobby bei")==1 and #C.locks==0)''')

    def test_a_lan_lobby_is_left_alone(self):
        self.run_lua('''C.mode="solo";load();step(5)
assert(#C.locks==0 and #C.chat==0 and C.box==nil and C.texts.title==nil and C.on.start==nil);C.click();assert(C.started==1)''')

    def test_the_next_lobby_starts_from_the_beginning(self):
        self.run_lua('''load();join(2,"Gast",true);step(4);C.click();C.flags="dpc";step(3);assert(C.started==1)
C.Panel.destroy();C.flags="dp";C.members={};C.seats[2]={0,""};C.locks={};C.chat={};C.Panel.create();step(4)
assert(C.locks[1]=="weplay:map:"..MAP and C.locks[2]=="weplay:places:4:"..MAP and told("In der Liste")==1)''')

    def test_the_prefixes_are_the_launchers(self):
        import online_session as session
        source=self.lua.globals().source
        self.assertIn('"%s","%s","%s","%s"'%(session.MAP_ANNOUNCE,session.PLACES_ANNOUNCE,session.OPEN_ANNOUNCE,session.INFO_ANNOUNCE),source)


@unittest.skipUnless(LuaRuntime,'Lua 5.1 test runtime is required')
class HistoryLobbyTests(unittest.TestCase):
    """tools/neo-logistics/lobby_ui.lua: History's own lobby waits for the same NEO-Logistics setting in every game."""
    def test_ready_and_start_wait_for_the_setting_and_lan_tells_it(self):
        for mode,lines in (('solo',2),('room-host',0)):
            with self.subTest(mode=mode):
                lua=LuaRuntime(unpack_returned_tuples=True)
                lua.globals().source=(ROOT/'tools/neo-logistics/lobby_ui.lua').read_text(encoding='utf-8')
                lua.globals().mode,lua.globals().lines=mode,lines
                lua.execute('''local value,on,chat="x",{},{}
local G={UI={WriteToConsole=function() return mode end},ui={enable=function(id,v) on[id]=v end},
 require=function() return {weplayNeoLogistics={networkState=function() return value end,text=function(d) return d end}} end}
local Panel={create=function() end,update=function() end,destroy=function() end}
local State={frame=1,startButton=1,slots={{readyButtonID=2}},chatOutput={addChatMsg=function(t) chat[#chat+1]=t end}}
assert(loadstring(source))(G,Panel,function() return State end)
Panel.create();assert(on[1]==false and on[2]==false)
for _,v in ipairs({"0","x","0"}) do value=v;on[1]=nil;Panel.update() end
assert(on[2]==true and on[1]==nil and #chat==lines,#chat)''')


if __name__=='__main__':unittest.main()
