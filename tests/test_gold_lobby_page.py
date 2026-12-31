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
 shows={},labels={},chat={},
 seats={{"H","Host",1},{"C","Queen Marry X"},{"H","Guest",2},{"o",""}}}
local G={require=function() return {weplayNeoLogistics={networkState=function() return '0' end,text=function(d,e) return C.english and e or d end}} end,
 UI={WriteToConsole=function(command)
  local name=command:match("^weplay%-crossplay%-v1:(.*)$")
  if command:find('^weplay%-crossplay%-neo%-v1:') or command=="weplay-directory-read-v1" then return nil end
  if name=="mode" then return C.mode end
  if name=="room-saved-roster" then return C.roster or "" end
  if name=="room-saved-progress" then return C.percent or "" end
  if name=="room-notice" then return C.notice or "" end
  if name=="directory-read" or name=="late-bound" or name=="room-end" then return nil end
  C.asked[#C.asked+1]=name
  return C.taken[tonumber(name:match("%d$"))] and "0" or "1" end},
 Game={GetRunTime=function() C.clock=C.clock+300;return C.clock end},
 ui={hide=function() C.hidden=C.hidden+1 end,show=function(id,v) C.shows[id]=v end,widgetList={[7]={texture="heads"}}},
 image={setMappingTexture=function(id,t) assert(t.name==C.G.ui.widgetList[id].texture);C.shown="part "..t.name..t.u end,
  setTexture=function(id,t) C.shown="file "..t.name..t.u end},
 MapSetup={GetAINamesListSorted=function() return C.computers or {} end},
 iconFactory={textureKeys={large="large"},getPlayerPortraitIcon=function(index) assert(index) return "icon"..index end},
 font={default="big",buttonSmall="small",small="small"},
 label={setContent=function(id,t) C.labels[id]=t[1] end,create=function(f,p,t) C.made=(C.made or 0)+1;return "progress" end},
 misc={shortenTranslatedText=function(font,t) return t end},
 player={getPlayerNameForNetworkSlot=function(s) return {C.seats[s][2]} end},
 Network={Services={SessionConfig={PlayerSlotState={Human="H",CPU="C",Open="o",Closed="x"}}},SessionIsInSession=function() return C.session end,IsHost=function() return C.host end,GetNbPlayerSlots=function() return #C.State.slots end,
  GetLocalPlayerSlot=function() return C.me end,GetPlayerSlotState=function(s) return C.seats[s][1] end,
  GetPlayerNameForNetworkSlot=function(s) return C.seats[s][2] end,GetPlayerPortraitID=function(s) return C.seats[s][3] end,
  GetPlayerColor=function(s) return s+1 end,GetTeamID=function(s) return C.seats[s][4] or s end,GetStartPosition=function(s) return s end,
  GetPlayerSlotReadyState=function() return false end,
  SetPlayerSlotState=function(s,v) C.set[#C.set+1]=s..v end,SetAIPlayerProfileID=function(s,v) C.profiles[#C.profiles+1]=s..":"..v end}}
C.G=G
G.UI.Anchor={Top=1,Left=1}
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

    def saved_page(self,roster=None,seats=4,**values):
        self.lua.globals().seats=seats
        self.lua.execute('''
        for s=1,seats or 4 do
         local slot={nameLabelSize=100}
         for _,n in ipairs({"nameLabelID","relationLabelID","teamImageID","teamBracketImageID","startPositionImageID","colorImageID","readyImageID","playerPortraitID"}) do
          slot[n]=n..s;C.G.ui.widgetList[slot[n]]={texture="gui_icons_02"} end
         slot.teamListID={getMainFrame=function() return "teamList"..s end}
         slot.slotDestinationButtonID={"open"..s,"friends"..s,"computer"..s}
         C.State.slots[s]=slot
        end
        C.G.image.setMappingTexture=function(id,t) C.labels[id]=t.u/48+1 end
        C.State.chatOutput={addChatMsg=function(t) C.chat[#C.chat+1]=t end}
        C.seats={{"H","Host",1},{"o",""},{"o",""},{"x",""},{"o",""},{"o",""},{"x",""},{"o",""}}''')
        self.c.roster=roster or '1:H:1:486f7374|2:C:2:4d61726965|3:H:3:4a6f7b7d|4:N:2:'
        for name,value in values.items():setattr(self.c,name,value)
        self.c.Panel.updatePlayerSlots()

    def test_the_lobby_of_a_save_shows_the_seats_and_teams_of_the_save(self):
        self.saved_page(mode='room-host',host=True,me=1)
        labels,shows=self.c.labels,self.c.shows
        self.assertIsNone(labels['nameLabelID1'])  # the host is there: the original's own row
        self.assertEqual((labels['nameLabelID2'],labels['relationLabelID2']),('Marie','Computerspieler aus dem Spielstand'))
        self.assertEqual((labels['nameLabelID3'],labels['relationLabelID3']),('Jo','Platz aus dem Spielstand, wartet auf einen Spieler'))
        self.assertEqual((labels['nameLabelID4'],labels['relationLabelID4']),('Leerer Platz','Im Spielstand nicht besetzt'))
        self.assertEqual([labels['teamImageID%d'%s] for s in (1,2,3)],[1,2,3])
        self.assertEqual([shows['teamImageID%d'%s] for s in (1,2,3,4)],[True,True,True,False])
        self.assertEqual([shows[n] for n in ('teamList1','computer3','open3','startPositionImageID1')],[False]*4)

    def test_a_save_with_eight_seats_shows_every_row(self):
        roster='1:H:1:486f7374|2:C:2:4d61726965|3:H:3:4a6f|4:N:4:|5:H:5:416e6e|6:C:6:426f|7:N:7:|8:H:8:457661'
        self.saved_page(roster=roster,seats=8,mode='room-host',host=True,me=1)
        labels,shows=self.c.labels,self.c.shows
        self.assertEqual([labels['nameLabelID%d'%s] for s in range(2,9)],['Marie','Jo','Leerer Platz','Ann','Bo','Leerer Platz','Eva'])
        self.assertEqual([labels['teamImageID%d'%s] for s in (1,2,3,5,6,8)],[1,2,3,5,6,8])
        self.assertEqual([shows['teamImageID%d'%s] for s in (4,7)],[False,False])

    def test_a_computer_player_of_the_save_has_its_picture(self):
        self.saved_page(mode='room-host',host=True,me=1)
        shows=self.c.shows
        self.assertEqual((shows['playerPortraitID2'],shows['playerPortraitID3']),(False,False))  # not in the list here: no wrong picture
        self.lua.execute('''C.computers={{name="Raspun",portraitIndex=5},{name="Marie",portraitIndex=23}}
        C.G.iconFactory.getPlayerPortraitIcon=function(index,key) return key and {name=key..index,u=0} or "icon" end
        C.G.image.setMappingTexture=function(id,t) C.labels[id]=t.name end
        C.Panel.updatePlayerSlots()''')
        self.assertEqual((self.c.labels['playerPortraitID2'],shows['playerPortraitID2']),('large23',True))
        self.assertEqual(self.c.State.slots[2].currentPortraitID,23)  # the original draws a later player anew
        self.assertEqual([shows['playerPortraitID%d'%s] for s in (3,4)],[False,False])  # an absent player, an empty seat
        self.assertIsNone(shows['playerPortraitID1'])

    def test_a_player_who_takes_the_seat_of_the_save_replaces_its_line(self):
        self.saved_page(mode='room-host',host=True,me=1)
        self.lua.execute('C.labels={} C.seats[3]={"H","Guest",2}')
        self.c.Panel.update()
        self.assertIsNone(self.c.labels['nameLabelID3']);self.assertEqual(self.c.labels['teamImageID3'],3)

    def test_a_guest_in_its_own_lobby_sees_the_progress_but_no_seats(self):
        self.saved_page(me=1,percent='0')
        self.assertIsNone(self.c.labels['nameLabelID2'])
        self.c.Panel.update();self.assertEqual(self.c.labels.progress,'Spielstand wird übertragen: 0 %')
        self.c.percent='57';self.c.english=True
        self.c.Panel.update();self.assertEqual(self.c.labels.progress,'Transferring the saved game: 57 %')
        self.c.percent=''
        self.c.Panel.update();self.assertEqual((self.c.labels.progress,self.c.made),('',1))

    def test_a_start_that_did_not_begin_is_told_once(self):
        self.saved_page(roster='',notice='1:left')
        for _ in range(3):self.c.Panel.update()
        lines=lambda:[line for line in self.c.chat.values() if line.startswith('WePlay: ')]
        self.assertEqual(lines(),['WePlay: Ein Mitspieler ist vor dem Spielstart gegangen.'])
        self.c.notice='2:again';self.c.Panel.update()
        self.c.notice='3:unknown';self.c.Panel.update()
        self.assertEqual(len(lines()),2);self.assertIn('neu abgeglichen',lines()[1])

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
