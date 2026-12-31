"""Interface.bba for up to eight players: last step of the menu chain, the same for Gold and History.

The archive must already hold the WePlay menu. Every place is found by a pattern that must match an exact
number of times, because the two editions use different local names.
What changes: maps in WIPMaps/Skirmish count as skirmish maps, two more player colours with their icons,
places for eight players on the trade board, on the loading screen and in the three lobbies, and the map
filter for six and eight players. With up to five players nothing moves.
"""
import importlib.util
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'lan'))
from bba import Archive
_spec = importlib.util.spec_from_file_location('weplay_resume_patch', HERE.parent / 'multiplayer-resume/interface_patch.py')
_resume = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_resume)
decoded_view = _resume.decoded_view

MENU = 'Script/local/menu/panel/menu/'
LOBBIES = (MENU + 'play/multiplayer/hostLobby.lua', MENU + 'play/multiplayer/joinLobby.lua',
           MENU + 'play/singleplayer/mapSetup.lua')
# Colour index of the interface, ARGB, text colour. Index 7 and 8 of PlayerColors.xml follow in the same order.
COLOURS = ((7, 0xFFFF8000, (255, 128, 0)), (8, 0xFFFFFFFF, (255, 255, 255)))

MAPS = r'''
do -- WePlay: maps in WIPMaps/Skirmish are ordinary skirmish maps for every menu
    local setup=e.MapSetup
    if setup and not setup.weplayMaps then
        setup.weplayMaps=true
        local list,data=setup.GetSkirmishMaps,setup.GetMapDataByFilename
        function setup.GetSkirmishMaps(released)
            local maps=list(released)
            if released then
                for _,name in _G.ipairs(list(false)) do maps[#maps+1]=name end
            end
            return maps
        end
        function setup.GetMapDataByFilename(name)
            local map=data(name)
            if map and map.Type==e.MapType.SkirmishDev then map.Type=e.MapType.Skirmish end
            return map
        end
        -- The game gives six colours on its own; places seven and eight get the first free ones.
        local load=setup.Load
        function setup.Load(...)
            local result=load(...)
            local used={}
            for player=1,8 do used[setup.GetPlayerColorByPlayerID(player) or 0]=true end
            for player=1,setup.GetAvailableSlots() do
                if (setup.GetPlayerColorByPlayerID(player) or 0)==0 then
                    for colour=2,9 do
                        if not used[colour] then used[colour]=true;setup.SetPlayerColorByPlayerID(player,colour);break end
                    end
                end
            end
            return result
        end
    end
end
'''

ROWS = r'''
-- WePlay: from six places on the rows of a lobby share the height of five; height is one row up to five.
function e.weplayFitRow(slot,count,height)
    if count<6 or not slot or not slot.frame then return end
    local ui,whole,row=l.ui,_G["math"]["floor"],_G["math"]["floor"](450/count)-4
    local k=row/height
    local left,top=ui.getLocalPosition(slot.frame)
    ui.setPosition(slot.frame,left,top+whole((height-row)/2))
    slot.weplayListY=whole((row-35)/2)
    local full={[slot.kickButtonID or 0]=true}
    for _,id in _G.pairs(slot.slotDestinationButtonID or {}) do full[id]=true end
    local text={[slot.relationLabelID or 0]=whole(row/2)-24,[slot.nameLabelID or 0]=whole(row/2)-7}
    for id in _G.pairs(ui.getChildren(slot.frame)) do
        local x,y=ui.getLocalPosition(id)
        local w,h=ui.getSize(id)
        if text[id] then ui.setPosition(id,x,text[id])
        elseif id==slot.backgroundID then ui.setSize(id,w,row+10)
        elseif full[id] then ui.setSize(id,w,_G["math"]["min"](h,row-4));ui.setPosition(id,x,2)
        elseif h<=45 then ui.setPosition(id,x,whole(y*k+h*(k-1)/2))
        else ui.setSize(id,whole(w*k),whole(h*k));ui.setPosition(id,x+whole(w*(1-k)/2),whole(y*k)) end
    end
end
return e
'''


class Script:
    """One Lua file of the archive: patterns see the decoded text, changes go into the original bytes."""

    def __init__(self, raw):
        self.raw = raw
        self.view()

    def view(self):
        self.source, self.text, self.offsets = decoded_view(self.raw)

    def once(self, pattern, change, count=1):
        found = list(re.finditer(pattern, self.text))
        if len(found) != count:
            raise ValueError(f'{len(found)} instead of {count} matches: {pattern[:90]}')
        source = self.source
        for match in reversed(found):
            # The decoded view shows no space between a number and the next word; Lua needs one.
            text = re.sub(r'(?<![\w"])(\d+)(?=(?:local|then|else|elseif|end|for|do|or|and)\b)', r'\1 ', change(match))
            source = source[:self.offsets[match.start()]] + text + source[self.offsets[match.end()]:]
        self.raw = source.encode('utf-8')
        self.view()

    def append(self, code):
        self.raw = self.raw.rstrip() + b'\n' + code.encode('utf-8')


def player(script):
    for index, argb, rgb in COLOURS:
        after = index - 1
        script.once(r'e\["player"\]\["colorIndices"\]\[\d+\]=%d(?!\d)' % after,
                    lambda m: f'{m[0]} e["player"]["colorIndices"][{argb}]={index} ')
        script.once(r'e\["player"\]\["colorStrings"\]\[%d\]="[^"]*"' % after,
                    lambda m: f'{m[0]} e["player"]["colorStrings"][{index}]="{{color:#{bytes(rgb).hex()}ff}}"', 2)
        script.once(r'if e==%d ?then return [\d,]+ ?end' % after,
                    lambda m: f'{m[0]}\nif e=={index} then return {",".join(map(str, rgb))} end')


def icons(script, table):
    """table: {(colour, key name, size): (u, v, w, h)} in the texture wp_colours."""
    rows = ''.join(f'[{colour}]={{' + ','.join(
        f'{{"{key}",{size},{u},{v},{w},{h}}}' for (c, key, size), (u, v, w, h) in sorted(table.items()) if c == colour)
        + '},' for colour, _, _ in COLOURS)
    script.append('''
do -- WePlay: icons of player colour 7 and 8 from their own texture; anything else as for the first player
    local factory=l.iconFactory
    local original,ready=factory.getColorIndexIcon,{}
    local places={%s}
    function factory.getColorIndexIcon(colour,size,key)
        if places[colour] and not ready[colour] then
            ready[colour]=true
            original(1,size,key)
            local set={}
            for name,entry in _G.pairs(factory.playerIcons[1].set) do
                set[name]={texture={}}
                for s,texture in _G.pairs(entry.texture or {}) do set[name].texture[s]=texture end
            end
            for _,p in _G.ipairs(places[colour]) do
                local entry=set[factory.keys[p[1]]]
                if entry then entry.texture[p[2]]={name="wp_colours",u=p[3],v=p[4],w=p[5],h=p[6]} end
            end
            factory.playerIcons[colour]={set=set}
        end
        return original(colour,size,key)
    end
end
''' % rows)


def trade_board(script):
    # Three more places per kind of field, half a step to the side and one line up.
    script.once(r'do\nfor (\w+),(\w+) in _G\["pairs"\]\((\w+)\)do\nlocal (\w+)=#\2\n',
                lambda m: f'do\nfor {m[1]},{m[2]} in _G["pairs"]({m[3]})do\n'
                          f'for n=6,8 do local p={m[2]}[n-5] {m[2]}[n]={{["x"]=p["x"]+({m[2]}[2]["x"]-{m[2]}[1]["x"])/2,["y"]=p["y"]-18}} end\n'
                          f'local {m[4]}=#{m[2]}\n')


def loading_screen(script):
    # Two columns from five players on.
    script.once(r'(local (?P<x>\w)=\w/2-100 ?local (?P<y>\w)=200 ?local (?P<all>\w)=(?P<n>\w)\["MapSetup"\]\["GetPlayers"\]\(\) ?)'
                r'for (?P<i>\w),(?P<p>\w) in _G\["pairs"\]\((?P=all)\)do\n'
                r'(?P<card>(?P=n)\["loadingScreen"\]\["createPlayerProfile"\]\((?P=n)\["loadingScreen"\]\["frame"\],)(?P=x),(?P=y),(?P=p)\)(?P=y)=(?P=y)\+130 ?end',
                lambda m: '{0} local weplayCount,weplayAt=0,0 for _ in _G["pairs"]({all})do weplayCount=weplayCount+1 end\n'
                          'for {i},{p} in _G["pairs"]({all})do\n'
                          'if weplayCount>4 then {card}{x}+(weplayAt%2==0 and-260 or 260),{y}+_G["math"]["floor"](weplayAt/2)*130,{p})weplayAt=weplayAt+1 '
                          'else {card}{x},{y},{p}){y}={y}+130 end end'.format(m[1], **m.groupdict()))


def ranking(script):
    # From six players on the portraits start below the small map and stand closer, so that all stay in the picture.
    script.once(r'(?P<at>local (?P<y>\w)=(?P<o>\w)\["topMostTeamOffset"\]\["y"\])(?P<loop>for \w+,(?P<p>\w) in _G\["ipairs"\]\((?P<e>\w)\["teamPanels"\]\)do\n'
                r'(?P=p)\["updateLayout"\]\(\{\["x"\]=\w,\["y"\]=(?P=y)\}\)local \w,(?P<h>\w)=(?P=p)\["getSize"\]\(\)(?P=h)=(?P=h)\+)(?P=o)\["teamsGap"\]',
                lambda m: '{at} local weplayGap,weplayHigh={o}["teamsGap"],0 '
                          'for _,panel in _G["ipairs"]({e}["teamPanels"])do local _,high=panel["getSize"]()weplayHigh=weplayHigh+high end\n'
                          'if weplayMany()then {y}=-110 '
                          'weplayGap=_G["math"]["min"](weplayGap,_G["math"]["floor"]((888-weplayHigh)/_G["math"]["max"](1,#{e}["teamPanels"]-1)))end\n'
                          '{loop}weplayGap '.format(**m.groupdict()))
    script.once(r'local \w=function\((\w)\)l\["table"\]\["sort"\]\(\1\["teamPanels"\]',
                lambda m: f'local weplayMany=function()return #l["player"]["getActivePlayers"]()>5 end\n{m[0]}')
    script.once(r'local (\w),(\w)=l\["ui"\]\["getSize"\]\((\w)\)l\["ui"\]\["setSize"\]\((\w)\["frame"\],\1,\2\)',
                lambda m: f'local weplayPole={m[3]} {m[0]}if weplayMany()then '
                          f'l["ui"]["setSize"](weplayPole,{m[1]},{m[2]}+170)l["ui"]["setPosition"](weplayPole,0,-170)end ')


def victory_points(script):
    # The podium has five steps, and there is no room for more between the buttons: from six players on all stand in one
    # row, the first one left, with the flag below the portrait instead of the step. The game still asks for every step.
    script.once(r'\["rankPositionValues"\]=\{(\[0\]=\{.*?\}\},)(?=\[1\]=)', lambda m: (
        '["rankPositionValues"]={' + ''.join(m[1].replace('[0]=', f'[{rank}]=', 1) for rank in (5, 6, 7)) + m[1]))
    script.once(r'(?<=\["criteriaNrLabel"\]=nil,\})(?=local \w=function\(\)local \w=\w\["colorText"\])',
                lambda m: 'local weplayRow=#l["player"]["getActivePlayers"]() weplayRow=weplayRow>5 and weplayRow ')
    script.once(r'(l\["ui"\]\["setPosition"\]\(o\["frame"\],\w\["x"\],\w\["y"\],l\["UI"\]\["Anchor"\]\["Top"\],'
                r'l\["UI"\]\["Anchor"\]\["Center"\]\))(?=end)', lambda m: (
        m[1] + 'if weplayRow then l["ui"]["show"](o["back"],false)l["ui"]["show"](o["rankNr"],false)'
        'l["ui"]["setPosition"](o["frame"],13+76*(o["playerElement"]["rank"]-(weplayRow-1)/2),-65,'
        'l["UI"]["Anchor"]["Top"],l["UI"]["Anchor"]["Center"])end '))
    script.once(r'\{\["x"\]=50,\["y"\]=12\}', lambda m: '{["x"]=weplayRow and 8 or 50,["y"]=weplayRow and 62 or 12}')
    script.once(r'\{\["x"\]=70,\["y"\]=-20\}', lambda m: '{["x"]=weplayRow and 28 or 70,["y"]=weplayRow and 30 or -20}')


def statistics(script):
    script.once(r'local (\w)=(\w)\+(\w)\*100(?=local)',
                lambda m: f'local {m[1]}={m[2]}+{m[3]}*(#l["player"]["getActivePlayers"]()>6 and 84 or 100)')


def game_end(script):
    script.once(r'\["showReport"\]=function\(\)n\["gameEnd"\]\["destroyReport"\]\(\)',
                lambda m: m[0] + 'if #n["gameEnd"]["ranking"]>5 then n["gameEnd"]["report"]["h"]=100+77*#n["gameEnd"]["ranking"]end ')
    # Five winners in one row need narrower places.
    script.once(r'local (\w),(\w)=(\w)\["getSize"\]\(\)\+55(?=local)',
                lambda m: f'{m[0]} if #u>4 then {m[1]}=_G["math"]["floor"](430/#u)end ')


def lobby(script):
    text = script.text
    common = re.search(r'local (\w+)=\w\["require"\]\("local\.menu\.panel\.menu\.commonStatics"\)', text)[1]
    height = re.search(r'local (\w+)=450 ?local (\w+)=85', text)[2]
    page = re.search(r'(\w)\["slots"\]=\{\}', text)[1]
    script.once(r'\["min"\]\(5,', lambda m: '["min"](8,')
    script.once(r'\n\w+\((\w+),\w+,\w+-155,\1>(\w+\["\w+"\]\["\w+"\]\(\))\)',
                lambda m: f'{m[0]}{common}["weplayFitRow"]({page}["slots"][{m[1]}],{m[2]},{height})')
    script.once(r'\["create"\]\((\w)\["frame"\],\{\["x"\]=(\w),\["y"\]=25\},100,300',
                lambda m: f'["create"]({m[1]}["frame"],{{["x"]={m[2]},["y"]={m[1]}["weplayListY"]or 25}},100,300', 3)


def common_statics(script):
    raw = script.raw.rstrip()
    if not raw.endswith(b'return e'):
        raise ValueError('commonStatics.lua ends differently')
    script.raw = raw[:-len(b'return e')]
    script.append(ROWS)


def map_browser(script):
    script.once(r'\["fivePlayers"\]=14,', lambda m: '["fivePlayers"]=14,["sixPlayers"]=15,["eightPlayers"]=16,')
    script.once(r'(o=l\["MapSetup"\]\["GetSkirmishMaps"\]\(\w\)l\["mapBrowser"\]\["filterPlayers"\]=)5elseif ',
                lambda m: f'{m[1]}5 ' + ''.join(
                    f'elseif l["mapBrowser"]["selectedFilter"]==l["mapBrowser"]["filterTypes"]["{kind}Players"]then\n{m[1]}{n} '
                    for kind, n in (('six', 6), ('eight', 8))) + 'elseif ')
    script.once(r'l\["mapBrowser"\]\["filter"\]\["addItem"\]\(\{\["text"\]="Four Players",\["data"\]=l\["mapBrowser"\]\["filterTypes"\]\["fourPlayers"\]\}\)',
                lambda m: m[0] + ''.join(f'l["mapBrowser"]["filter"]["addItem"]({{["text"]="{kind} Players",["data"]=l["mapBrowser"]["filterTypes"]["{kind.lower()}Players"]}})'
                                         for kind in ('Five', 'Six', 'Eight')))


def build(raw, table):
    archive = Archive(raw)
    names = {name.casefold(): name for name in archive.entries}
    changes = {}

    def change(path, function):
        name = names[path.casefold()]
        script = Script(archive.read(name))
        function(script)
        changes[name] = script.raw

    change('Script/local/file/map.lua', lambda script: script.append(MAPS))
    change('Script/local/stage/player.lua', player)
    change('Script/local/ui/iconFactory.lua', lambda script: icons(script, table))
    change('Script/local/menu/panel/tradeBoard.lua', trade_board)
    change('Script/local/menu/panel/loadingScreen.lua', loading_screen)
    change('Script/local/menu/panel/game/ranking.lua', ranking)
    change('Script/local/menu/panel/victoryPoints.lua', victory_points)
    change('Script/local/menu/panel/game/statisticsTemplate.lua', statistics)
    change('Script/local/menu/panel/gameEnd.lua', game_end)
    change(MENU + 'commonStatics.lua', common_statics)
    change('Script/local/menu/tools/misc.lua', map_browser)
    for path in LOBBIES:
        change(path, lobby)
    return archive.replace(changes)
