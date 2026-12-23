"""Compose mixed-room menus from the verified ordinary Gold and History UI."""
import hashlib
import importlib.util
from pathlib import Path
import sys

HERE=Path(__file__).resolve().parent
sys.path[:0]=[str(HERE),str(HERE.parent/'lan')]
from bba import Archive
from profile_interface import decoded_view as gold_decode

spec=importlib.util.spec_from_file_location('mixed_history_decoder',HERE.parent/'multiplayer-resume/interface_patch.py')
SOURCES={
 'gold':'9f8e4c7a4d26732dccff437df09028656c7dd198bc1ce065e243016fd560f928',
 'history':'a840132b8d5d5177ef8c38e68d10afe980b1a0fef7be7fd46519c05f3088ac53',
}
# Archive after the Mittsommer step; changes whenever the in-game list script (session_list.lua) does.
HISTORY_MIDSUMMER = 'e736f46241c1b7d31c08782cf6c24a69ba9cc98fac0cf357719b6ba6e278cd34'
MAIN='Script/local/menu/panel/menu/control/mainState.lua'
BROWSER='Script/local/menu/panel/menu/play/multiplayer/sessionList.lua'
GAME_MENU='Script/local/menu/panel/gameMenu.lua'
HUD='Script/local/menu/panel/hud.lua'
GAME='Script/local/menu/game.lua'
BOOT='Script/local/tools/boot.lua'
CARD='Script/local/menu/panel/menu/playerCard.lua'
MAIN_MENU='Script/local/menu/panel/menu/sectionMenus/mainMenu.lua'
HOST_LOBBY='Script/local/menu/panel/menu/play/multiplayer/hostLobby.lua'
JOIN_LOBBY='Script/local/menu/panel/menu/play/multiplayer/joinLobby.lua'
HISTORY_CREATE=('local function C()e["Network"]["SetPresence"]("MPLobby")local e=l["sessionsFilterList"]["getSelectedItemData"]()'
                'l["callbacks"]["toSessionCreation"]({["lanMode"]=e["lan"]})end')


def fragment(name):
    return (HERE/name).read_text(encoding='utf-8')


def insert(raw,decode,anchor,addition,*,after=False):
    source,body,offsets=decode(raw)
    if body.count(anchor)!=1:raise ValueError('Mixed UI anchor mismatch')
    at=body.index(anchor)+(len(anchor) if after else 0)
    return (source[:offsets[at]]+addition+source[offsets[at]:]).encode('utf-8')


# A multiplayer start leaves game.create early while no map is loaded; only the later game.update closes the
# loading screen. With the 3D main menu its menu world is still loaded at that moment, so the original goes on.
# With the simple menu (-noMapInMainMenu) a WePlay room's map arrives frames later: the HUD and the game's update
# functions were never created and the world ran behind a loading screen that never closed (field tests
# rc4.18-dev.18 to dev.21). The rest of game.create now runs once the map is loaded; with a map present at once.
WORLD_EARLY_RETURN='e["loadingScreen"]["close"]()if not e["Game"]["InMapMode"]()then\nreturn;end\n'
WORLD_CREATE_END='e["game"]["unpickle"]()e["game"]["lastSaveTime"]=e["Game"]["GetGameTime"]()e["game"]["startGame"]()end,'


def wait_for_room_world(raw,decode):
    raw=replace_once(raw,decode,WORLD_EARLY_RETURN,'e["loadingScreen"]["close"]()local weplayCreateWorld=function()\n')
    return replace_once(raw,decode,WORLD_CREATE_END,WORLD_CREATE_END[:-1]+'''
if e.Game.InMapMode() then
weplayCreateWorld()
elseif f==e.game.creationMode.multiplayer then
local weplayWaiting=true
e.system.setUpdateFunctions(function()
if weplayWaiting and e.Game.InMapMode() then weplayWaiting=false weplayCreateWorld() end
end,nil)
end
end,''')


# Every start and every return to the menu clears what the last one cached for the script restart. The original
# removes the names of the entries (saveGameSlot), but they are cached under other keys (boot_saveGameSlot), so
# nothing was ever cleared: the first new multiplayer match after a loaded one was started as a saved game again,
# without a save, and stayed on the loading screen for every player (lab run 9, 2026-12-23).
BOOT_CLEAR='for t,l in _G["pairs"](i["boot"])do\ne["Game"]["RemoveCachedValue"](t)end\n'


def clear_last_start(raw,decode):
    return replace_once(raw,decode,BOOT_CLEAR,BOOT_CLEAR.replace('(t)','(l)'))


def main_fragment(edition):
    if edition not in SOURCES:raise ValueError('Unknown mixed UI edition')
    mode='host' if edition=='gold' else 'guest'
    prepare=('function()return false end' if edition=='gold' else
             '(function(...)\n'+fragment('mixed_guest_prepare.lua')+'\nend)(e)')
    present=('function()return false end' if edition=='gold' else
             '(function(...)\n'+fragment('mixed_guest_lobby.lua')+'\nend)(e,l)')
    room='function(g,state,mode)\n return (function(...)\n'+fragment('mixed_room_menu.lua')+(
        '\nend)(g,state,mode,'+('true' if edition=='gold' else 'false')+')\nend')
    gold_room_ai = ('\nif l and e.UI.WriteToConsole("weplay-crossplay-v1:mode")=="room-guest" then\n'
                    ' if not l.weplayGoldRoomAI then\n'
                    '  l.weplayGoldRoomAI=(function(...)\n' + fragment('room_ai_guest.lua') +
                    '\nend)(e)\n end\n l.weplayGoldRoomAI()\nend\n') if edition=='gold' else ''
    return '''
if l and not l.weplayMixedMenuBuilding then
 if not l.weplayMixedMenu then
  l.weplayMixedMenuBuilding=true
  l.weplayMixedMenu=(function(...)
'''+fragment('mixed_main.lua')+'''
end)(e,l,"'''+mode+'''",function(...)
'''+fragment('mixed_menu.lua')+'''
end,'''+prepare+''','''+present+''','''+room+''')
  l.weplayMixedMenuBuilding=false
 end
 l.weplayMixedMenu.tick()
end
'''+gold_room_ai


def saved_start_fragment():
    return '\nl=(function(...)\n'+fragment('mixed_saved_start.lua')+'\nend)(e,l)\n'


def gold_game_menu(raw):
    solo=('if e["Network"]["GetGameMode"]()==1then\n'
          'f,l=o(i,l,"SAVE GAME",t["actions"]["save"])f,l=o(i,l,"LOAD GAME",t["actions"]["load"])u=true\n')
    return insert(raw,gold_decode,solo,
        'elseif e.Network.IsHost() and e.UI.WriteToConsole("weplay-crossplay-v1:mode")=="room-host"\n'
        ' and e.UI.WriteToConsole("weplay-crossplay-v1:room-world-state")=="turn-events" then\n'
        ' f,l=o(i,l,"SAVE GAME",t["actions"]["save"])u=true\n',after=True)


def gold_lobby_choice(raw):
    """The plain-start lobby list module and its entry in the Play dialog of the main menu (Gold has no Multiplayer entry).

    The entry is offered to a plain game and to a game that was bound late (`offered` in mixed_lobby_choice.lua):
    after a lobby ended a click asks the launcher for a restart instead of leaving a dead end."""
    raw=insert(raw,gold_decode,'e["superMenu"]={["frame"]=nil,',
        '\n;(function(...)\n'+fragment('mixed_lobby_choice.lua')+'\nend)(e)\n')
    return insert(raw,gold_decode,'e["fancyDialog"]["addRedButton"](1,100,350+o,l,"Load",',
        'if e["weplayLobbyChoice"] and e["weplayLobbyChoice"]["offered"]() then '
        'e["fancyDialog"]["addButton"](1,25,300+o,l+l,"WePlay Online",function()e["weplayLobbyChoice"]["open"]()end,'
        '"Join a WePlay crossplay lobby or open one with this running game.")end\n')


def history_lobby_choice(raw,decode):
    """History: the Multiplayer button (native LAN browser) shares its Play-dialog row with a one-click WePlay Online button.

    Only one of the two is enabled: the launcher starts S7 for WePlay Online or for LAN (menuEntries in
    mixed_lobby_choice.lua). The original already greys Multiplayer out in setOnlineStatus; the choice is made there."""
    raw=insert(raw,decode,'e["superMenu"]={["frame"]=nil,',
        '\n;(function(...)\n'+fragment('mixed_lobby_choice.lua')+'\nend)(e)\n')
    # Same row, half width each: Multiplayer (LAN, native browser) and WePlay Online (public lobbies).
    source,body,offsets=decode(raw)
    anchor='e["fancyDialog"]["addButton"](1,25,300+o,l+l,"Multiplayer",'
    if body.count(anchor)!=1:raise ValueError('Mixed UI anchor mismatch')
    at=body.index(anchor)+len(anchor)-len('l+l,"Multiplayer",')
    raw=(source[:offsets[at]]+'l,"Multiplayer",'+source[offsets[at+len('l+l,"Multiplayer",')]:]).encode('utf-8')
    return insert(raw,decode,'"Play against other Players. Create your own session or enter an already existing one.")',
        'if e["weplayLobbyChoice"] and e["weplayLobbyChoice"]["offered"]() then '
        'e["fancyDialog"]["addButton"](1,25+l,300+o,l,"WePlay Online",function()e["weplayLobbyChoice"]["open"]()end,'
        '"Join a WePlay crossplay lobby or open one with this running game.")end\n',after=True)


HISTORY_ENTRY_STATE='e["fancyDialog"]["setButtonState"](1,"Multiplayer",l)'


def history_start_kind(raw,decode):
    return replace_once(raw,decode,HISTORY_ENTRY_STATE,
        'if e["weplayLobbyChoice"] then e["weplayLobbyChoice"]["menuEntries"](l)else '+HISTORY_ENTRY_STATE+'end\n')


def replace_once(raw,decode,before,after):
    source,body,offsets=decode(raw)
    if body.count(before)!=1:raise ValueError('Mixed UI anchor mismatch')
    at=body.index(before)
    return (source[:offsets[at]]+after+source[offsets[at+len(before)]:]).encode('utf-8')


# Gold's menu (tools/gold/menu_interface.py) already has no profile icons, coin counter, Quickstart button or INVITE button.
# History: the same clean-up by widget ids and names, not by position. The banner with the player name stays.
CARD_QUIET=('local function weplayQuietCard()\n'
            'for _,key in _G.ipairs({"leaderBoards","contacts","achievements","playerCash","cashButton","cashImage"})do\n'
            'if e[key]then l["ui"]["hide"](e[key])end\nend\nend\n')


def history_card(raw,decode):
    """Hide the three icons (leaderboards, contacts, achievements) and the coin counter of the profile banner."""
    raw=replace_once(raw,decode,'local l={}function l.create',CARD_QUIET+'local l={}function l.create')
    raw=replace_once(raw,decode,'e["callbacks"]=o\nM()end','e["callbacks"]=o\nM()weplayQuietCard()end')
    raw=replace_once(raw,decode,'function l.update()c()end','function l.update()c()weplayQuietCard()end')
    # The icons made the banner wide; without them it is as wide as Gold's.
    return replace_once(raw,decode,'local c,d=550,80','local c,d=340,80 ')


QUICKSTART_BUTTON=('local t=e["button"]["create"](l["quickStartPanel"],{["x"]=0,["y"]=0},"",e["button"]["class"]["custom"],'
                   'l["callbacks"]["toQuickStartSetup"],nil,e["UI"]["Anchor"]["Bottom"],e["UI"]["Anchor"]["Center"],'
                   '{["name"]="Desktop_icons",["u"]=0,["v"]=0,["w"]=64,["h"]=73})'
                   'e["ui"]["setToolTipData"](t,r["createDataPlainTextWidget"]("Start Singleplayer Session immediately.",nil,t))'
                   'local t=e["UI"]["GetTextFromLoca"]("Quickstart",nil,a)'
                   'local n=e["label"]["create"](l["quickStartPanel"],{["x"]=-2,["y"]=-10},'
                   '{e["color"]["white"].."{outline}{center}"..t,true},e["font"]["tinyBold"],'
                   'e["UI"]["Anchor"]["Top"],e["UI"]["Anchor"]["Center"])')


def history_main_menu(raw,decode):
    """No round Quickstart button: only its empty QuickStartPanel frame stays, which the menu creates and destroys."""
    return replace_once(raw,decode,QUICKSTART_BUTTON,'')


def history_host_lobby(raw,decode):
    """The INVITE button and its ornament stay hidden, as in Gold (the invite overlay does nothing in WePlay)."""
    raw=replace_once(raw,decode,'n["ui"]["show"](e["inviteButtonID"],e["InvitePossible"])',
                     'n["ui"]["hide"](e["inviteButtonID"])')
    return replace_once(raw,decode,'n["ui"]["show"](e["inviteButtonOrnamentID"],e["InvitePossible"])',
                        'n["ui"]["hide"](e["inviteButtonOrnamentID"])')


def lobby_pages(archive,changes,decode):
    """The pages of the lobby keep up with an open room (mixed_lobby_page.lua); it is the outermost wrapper of each."""
    for member,names in ((HOST_LOBBY,('n','d','e')),(JOIN_LOBBY,('l','c','o'))):
        raw=changes.get(member,archive.read(member))
        end='return '+names[1]+'\n'
        if not decode(raw)[1].endswith(end):raise ValueError('Mixed UI lobby page mismatch')
        source,body,offsets=decode(raw)
        at=offsets[len(body)-len(end)]
        changes[member]=(source[:at]+'\n;(function(...)\n'+fragment('mixed_lobby_page.lua')+
            '\nend)('+names[0]+','+names[1]+',function() return '+names[2]+' end)\n'+source[at:]).encode('utf-8')


def build(raw,edition,*,history_decoder=None):
    expected=(SOURCES['history'],HISTORY_MIDSUMMER) if edition=='history' else (SOURCES.get(edition),)
    if hashlib.sha256(raw).hexdigest() not in expected:
        raise ValueError('Mixed UI requires the exact normal production input')
    if edition=='gold':
        decode=gold_decode
    else:
        if history_decoder is None:
            history_decoder=importlib.util.module_from_spec(spec);spec.loader.exec_module(history_decoder)
        decode=history_decoder.decoded_view
    archive=Archive(raw)
    changes={MAIN:insert(archive.read(MAIN),decode,'l["moduleManager"]["update"]()',
                         main_fragment(edition),after=True)}
    changes[MAIN]=insert(changes[MAIN],decode,'i["restartWithMultiplayer"](l)',saved_start_fragment())
    if edition=='gold':
        import neo_runtime_interface
        changes.update(neo_runtime_interface.replacements(archive))
        changes[MAIN]=insert(changes[MAIN],decode,'i["restartWithMultiplayer"](l)',
            '\nlocal weplayMode=e.UI.WriteToConsole("weplay-crossplay-v1:mode")\n'
            'if weplayMode=="host" or weplayMode=="guest" or weplayMode=="room-host" or weplayMode=="room-guest" then\n'
            ' _G.assert(e.require("local.tools.settings").weplayNeoLogistics.acceptNetworkStart(),'
            '"NEO-Logistics native start event rejected")\nend\n')
        changes[BROWSER]=insert(archive.read(BROWSER),decode,'return f\n',
            '\n;(function(...)\n'+fragment('mixed_browser.lua')+'\nend)(e,f,l,h,D)\n'
            '\n;(function(...)\n'+fragment('mixed_guest_browser.lua')+'\nend)(e,f,l,h)\n')
        changes[GAME_MENU]=gold_game_menu(archive.read(GAME_MENU))
        changes[HUD]=gold_lobby_choice(archive.read(HUD))
        changes[GAME]=wait_for_room_world(changes[GAME],decode)
    else:
        changes[HUD]=history_start_kind(history_lobby_choice(archive.read(HUD),decode),decode)
        changes[GAME]=wait_for_room_world(archive.read(GAME),decode)
        changes[CARD]=history_card(archive.read(CARD),decode)
        changes[MAIN_MENU]=history_main_menu(archive.read(MAIN_MENU),decode)
        changes[HOST_LOBBY]=history_host_lobby(archive.read(HOST_LOBBY),decode)
        # C is the original browser's "Create session" callback (one definition, checked here): the host of a
        # late-bound room is taken to the creation page through it (mixed_room_menu.lua).
        _,browser_body,_=decode(archive.read(BROWSER))
        if browser_body.count(HISTORY_CREATE)!=1:raise ValueError('Mixed UI anchor mismatch')
        changes[BROWSER]=insert(archive.read(BROWSER),decode,'return a\n',
            '\n;(function(...)\n'+fragment('mixed_guest_browser.lua')+'\nend)(e,a,l,r,C)\n')
    changes[BOOT]=clear_last_start(archive.read(BOOT),decode)
    lobby_pages(archive,changes,decode)
    result=archive.replace(changes)
    verified=Archive(result)
    if archive.entries.keys()!=verified.entries.keys():raise ValueError('Mixed UI member set changed')
    for name,entry in archive.entries.items():
        if entry.values[4]!=256 and verified.read(name)!=changes.get(name,archive.read(name)):
            raise ValueError('Mixed UI changed an unrelated member')
    return result
