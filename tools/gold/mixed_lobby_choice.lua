-- WePlay lobby choice for a plain Gold start (Gold has no WePlay list and no Multiplayer entry): the same
-- list as the History global browser, drawn over the main menu. Public data is parsed as data, never loaded
-- as a script. The running game takes the chosen lobby without a restart (bind-room, mixed_main.lua).
local G = ...
if not G.UI or _G.type(G.UI.WriteToConsole)~="function" then return end
local Strings={title="WePlay Online",refresh="Refresh",join="Join",create="Create lobby",back="Back",
    empty="No open games",unavailable="Connect the game directory in the launcher.",
    joining="WePlay is joining the lobby. The game stays open.",joiningFailed="Could not join the lobby.",
    confirm="WePlay will join the crossplay lobby. Continue?",
    chooseMap="Choose the map of the new lobby (its player count sets the seats), then press Create lobby again.",players="players"}
-- Same order as crossplay_lobby.ROOM_MAPS; the lobby gets the seats of the chosen map (id 0..0NN = map index).
local MAPS={{"Monhaim Valley",4},{"Grassland Mesa",4},{"Twin Peaks",4},{"Glacier Vale",4},{"Tower Island",4},{"Boiling Point",2},{"Battle of Tanholm",2},{"Amber Coast",3},{"Fiery Chasm",3}}
local mapMode=false
local frame,list,joinButton,confirmation,nonce,revision,lastChange,lastRead,joiningUntil
local rows={}
local function bridge(command) return G.UI.WriteToConsole("weplay-crossplay-v1:"..command) end
local function plain() return bridge("mode")=="solo" end
local function hex(value)
    if #value%2~=0 or value:find("[^0-9a-f]") then return nil end
    return (value:gsub("..",function(pair) return _G.string.char(_G.tonumber(pair,16)) end))
end
local function validID(value) return _G.type(value)=="string" and #value==32 and not value:find("[^0-9a-f]") end
local function fresh() return lastChange and G.Game.GetRunTime()-lastChange<=35000 end
local function read()
    if mapMode then return true end
    local raw=bridge("directory-read")
    -- History's own directory bridge answers on its original console command.
    if _G.type(raw)~="string" then raw=G.UI.WriteToConsole("weplay-directory-read-v1") end
    if _G.type(raw)~="string" or #raw>32768 then return false end
    local current,serial,body=raw:match("^weplay%-games%-ui%-v1|([0-9a-f]+)|(%d+)\n(.*)$")
    if not validID(current) or not serial or #serial>10 then return false end
    if current~=nonce or serial~=revision then nonce,revision,lastChange=current,serial,G.Game.GetRunTime() end
    if not fresh() then return false end
    local parsed={}
    for line in body:gmatch("[^\n]+") do
        -- The sixth field is the lobby kind (l = LAN, p = public); a snapshot without it lists public games only.
        local id,state,players,capacity,title,kind=line:match("^([0-9a-f]+)|([ofsi])|([1-4])|([1-4])|([0-9a-f]+)|([lp])$")
        if not id then id,state,players,capacity,title=line:match("^([0-9a-f]+)|([ofsi])|([1-4])|([1-4])|([0-9a-f]+)$") end
        if not validID(id) or not title or #title>384 or #parsed>=128 then return false end
        title=hex(title);players,capacity=_G.tonumber(players),_G.tonumber(capacity)
        if not title or players>capacity then return false end
        local labels={o="Open",f="Full",s="Started",i="Different WePlay version"}
        parsed[#parsed+1]={id=id,enabled=state=="o" and players<capacity,
            text=(kind=="l" and "[LAN]   " or kind=="p" and "[Public]   " or "")..title:gsub("[{}]","").."   "..players.."/"..capacity.."   "..labels[state]}
    end
    if list then list.removeAll();for _,row in _G.ipairs(parsed) do list.addItem(row) end end
    rows=parsed
    return true
end
local function close()
    mapMode=false
    if confirmation then confirmation.destroy();confirmation=nil end
    if frame then G.frame.destroy(frame);frame=nil end
    list,joinButton=nil,nil;rows={}
end
local function requestJoin(token,id)
    if bridge("directory-join:"..token..":"..id)=="1" then return true end
    return G.UI.WriteToConsole("weplay-directory-join-v1:"..token..":"..id)==true
end
local function join()
    if mapMode then return end
    local row=list and list.getSelectedItemData()
    if not row or not row.enabled or not validID(nonce) or G.Network.SessionIsInSession() or not fresh() or confirmation then return end
    local selected,token=row.id,nonce
    local Confirm=G.require("local.ui.confirmDialog")
    confirmation=Confirm.create(Confirm.types.confirmYesNo,Strings.confirm,true,false,nil,nil,function(action)
        local accepted=action.userData
        confirmation.destroy();confirmation=nil
        if not accepted or G.Network.SessionIsInSession() or token~=nonce or not fresh() then return end
        if requestJoin(token,selected) then
            joiningUntil=G.Game.GetRunTime()+120000
            G.ui.messageBox("WePlay",Strings.joining)
        else G.ui.messageBox("WePlay",Strings.unavailable) end
    end,"WePlay")
end
local function showMaps()
    mapMode=true;rows={}
    list.removeAll()
    for index,map in _G.ipairs(MAPS) do
        list.addItem({id="map"..index,mapIndex=index-1,enabled=true,text=map[1].."   "..map[2].." "..Strings.players})
    end
    G.ui.messageBox("WePlay",Strings.chooseMap)
end
local function createLobby()
    if not validID(nonce) or G.Network.SessionIsInSession() or not fresh() then return end
    if not mapMode then showMaps();return end
    local row=list.getSelectedItemData()
    if not row or not row.mapIndex then return end
    if requestJoin(nonce,("0"):rep(30)..("%02x"):format(row.mapIndex)) then
        joiningUntil=G.Game.GetRunTime()+120000
        G.ui.messageBox("WePlay",Strings.joining)
    else G.ui.messageBox("WePlay",Strings.unavailable) end
end
local function open()
    if frame or not plain() or G.Network.SessionIsInSession() then return end
    local List=G.require("local.ui.listControl").listControl
    local width,height=G.system.getScreenSize()
    frame=G.frame.create("WePlay lobby choice",G.desktop.frame,45,205,width-90,height-340,G.defaultPriorities.confirmDialog+10)
    local bg=G.image.create(frame,{x=0,y=0},{name="whitepixel",u=0,v=0,w=1,h=1},G.UI.Anchor.Top,G.UI.Anchor.Left,true)
    G.image.setColor(bg,25,22,18,255);G.ui.setSize(bg,width-90,height-340)
    G.label.create(frame,{x=20,y=10},{Strings.title,true},G.font.small,G.UI.Anchor.Top,G.UI.Anchor.Left,width-140)
    list=List.create(frame,{x=20,y=55},width-130,height-470,List.templates.genericListWithBackground,List.itemTemplates.singleTextItemTemplate,function()end)
    local y=height-405
    local refresh=G.button.create(frame,{x=20,y=y},{Strings.refresh,true},G.button.class.optionsButton,function()read()end,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
    G.ui.setSize(refresh,250,45)
    joinButton=G.button.create(frame,{x=285,y=y},{Strings.join,true},G.button.class.optionsButton,join,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
    G.ui.setSize(joinButton,220,45)
    local create=G.button.create(frame,{x=520,y=y},{Strings.create,true},G.button.class.optionsButton,createLobby,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
    G.ui.setSize(create,260,45)
    local back=G.button.create(frame,{x=795,y=y},{Strings.back,true},G.button.class.optionsButton,close,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
    G.ui.setSize(back,180,45)
    if not read() then G.ui.messageBox("WePlay",Strings.unavailable) end
end
-- Called from the main-menu tick of the plain kernel (mixed_main.lua).
local function tick()
    if joiningUntil and G.Game.GetRunTime()>joiningUntil then
        joiningUntil=nil
        G.ui.messageBox("WePlay",Strings.joiningFailed)
    end
    if not frame then return end
    if G.Network.SessionIsInSession() or not plain() then close();return end
    local now=G.Game.GetRunTime()
    if not lastRead or now-lastRead>=1000 then
        lastRead=now
        local selected=list.getSelectedItemData();local id=selected and selected.id
        if not read() then list.removeAll();rows={} end
        if id then for index,row in _G.ipairs(rows) do if row.id==id then list.setSelectedIndex(index-1) end end end
    end
    local selected=list.getSelectedItemData()
    if not mapMode and selected and selected.enabled then G.ui.enable(joinButton) else G.ui.disable(joinButton) end
end
G.weplayLobbyChoice={open=open,tick=tick,available=plain}
