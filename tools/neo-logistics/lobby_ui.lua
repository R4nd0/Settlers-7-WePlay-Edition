local G,Panel,getState=...
local M=G.require("local.tools.settings").weplayNeoLogistics
local create,update,destroy=Panel.create,Panel.update,Panel.destroy
local endLabel
local roomStatus -- the room status lines go into the lobby chat, not into a label under it
-- Open room (docs/OPEN-ROOMS-PLAN.md): a room that opened with open seats stays open for everyone until the host presses START.
-- As soon as the host sits here with its map, the game reports that map: only then is the lobby listed, so nobody joins a lobby
-- without a map. Every guest who joins takes its seat in the game's own lobby at once (slots, Ready, chat). START closes the room
-- for the humans present; once the launcher reports it closed (flag `c`), the game starts as soon as everyone is ready: one click.
-- Back leaves the lobby; the host's Back cancels it. No message boxes: every state is a line of text in this lobby.
local roomLocked,startPending,announced=false,false,false
local closingSince
local MAP_ANNOUNCE="weplay:map:" -- online_session.MAP_ANNOUNCE
local PLACES_ANNOUNCE="weplay:places:" -- online_session.PLACES_ANNOUNCE
local placesTold,placesAt,clickAgain
local CLOSE_WAIT=10000 -- the launcher closes the room within a moment; otherwise the room stays open and START works again
local function closed(raw)
    local flags=raw and raw:match("\n#s|[^|\n]*|[^|\n]*|([a-z%-]*)|")
    return flags~=nil and flags:find("c",1,true)~=nil
end
local function opened(raw) -- the launcher says so: a missing snapshot is no answer
    return raw~=nil and raw:match("\n#s|[^|\n]*|[^|\n]*|([a-z%-]*)|")~=nil and not closed(raw)
end
local function snapshot()
    local raw=G.UI.WriteToConsole("weplay-directory-read-v1")
    return _G.type(raw)=="string" and #raw<=32768 and raw or nil
end
local function english(raw)
    local flags=raw and raw:match("\n#s|[^|\n]*|[^|\n]*|([a-z%-]*)|")
    return flags~=nil and flags:find("e",1,true)~=nil
end
local function joined(raw)
    local line=raw and raw:match("\n#m|([0-9a-f,]*)\n")
    local names={}
    if not line then return names end
    for value in line:gmatch("[0-9a-f]+") do
        if #value%2==0 and #names<4 then
            local name=value:gsub("..",function(pair) return _G.string.char(_G.tonumber(pair,16)) end)
            names[#names+1]=(name:gsub("[{}]",""))
        end
    end
    return names
end
-- The room-lock request with the host's map: as the lock itself, or with MAP_ANNOUNCE in front as the map report.
local function report(raw,prefix)
    local nonce=raw and raw:match("^weplay%-games%-ui%-v1|([0-9a-f]+)|") or nil
    if not nonce or #nonce~=32 then return false end
    local map,players=G.Network.GetMap(),G.Network.GetNbPlayerSlots()
    if _G.type(map)~="string" or #map<1 or #map+#prefix>255 or _G.type(players)~="number" or players<2 or players>4 then return false end
    local mapHex=(prefix..map):gsub(".",function(c) return ("%02x"):format(c:byte()) end)
    return G.UI.WriteToConsole("weplay-room-lock-v1:"..nonce..":"..players..":"..mapHex)==true
end
-- Seats for people now (taken or open; a computer player or a closed seat is none): the lobby list shows a room without one as full.
local function places()
    local saved = _G.tonumber(G.UI.WriteToConsole("weplay-crossplay-v1:room-saved-seats") or nil)
    if saved then return saved end -- a save is for the people who played it
    local states, count = G.Network.Services.SessionConfig.PlayerSlotState, 0
    for slot = 1, G.Network.GetNbPlayerSlots() do
        local state = G.Network.GetPlayerSlotState(slot)
        if state == states.Human or state == states.Open then count = count + 1 end
    end
    return count
end
local lateRoom=G.UI.WriteToConsole("weplay-crossplay-v1:mode")=="room-host" and (function() local late=G.UI.WriteToConsole("weplay-crossplay-v1:late-bound") return late~=nil and late~=false and late~="0" end)()
local pendingClick,note,noteUntil,shown,lastPump
-- A room that ended (adapter "room-end"): one line for host and guest, START and Ready stay off. No Windows dialog.
local ended,endShown,lastEnd
local END_TEXT={
    late={"WePlay: the room ended (connection or settings check failed). Leave the lobby, then join again or open a new lobby through WePlay Online.",
        "WePlay: Der Raum wurde beendet (Verbindung oder Abgleich der Einstellungen fehlgeschlagen). Lobby verlassen, dann ueber WePlay Online erneut beitreten oder eine neue Lobby oeffnen."},
    room={"WePlay: the room ended before the game started. Close the game and join the room again.",
        "WePlay: Der Raum wurde vor dem Spielstart beendet. Spiel schliessen und dem Raum erneut beitreten."},
    lobby={"WePlay: the connection ended while the lobby was set up. Close the game and join again.",
        "WePlay: Die Verbindung wurde beim Aufbau der Lobby beendet. Spiel schliessen und erneut beitreten."}}
local function now() return G.Game.GetRunTime() end
-- Status lines (room and NEO-Logistics): one local chat line for each distinct text, posted when it changes.
-- The lobby chat exists only once the game created its room; until then the text is tried again on the next frame.
local sentChat,neoDone={},nil
local function say(key,text)
    if _G.type(text)~="string" or text=="" then return true end
    if sentChat[key]==text then return true end
    local State=getState()
    local output=State and State.chatOutput
    if not output then return false end
    output["addChatMsg"](text)
    sentChat[key]=text
    return true
end
local function showRoom(raw)
    if not roomStatus then return end
    local en=english(raw)
    local names=joined(raw)
    local value
    if note then value=note
    elseif not announced then value=en and "WePlay: the lobby is being listed ..." or "WePlay: Die Lobby wird in die Liste gestellt ..."
    elseif #names<2 then value=en and "WePlay: listed. Waiting for players to join." or "WePlay: In der Liste. Warte auf Mitspieler."
    else
        local players=G.Network.GetNbPlayerSlots()
        value=(en and "WePlay: joined " or "WePlay: Beigetreten ").._G.table.concat(names,", ").." ("..#names.."/"..(_G.type(players)=="number" and players or "?")..")"
            ..(en and ". START starts the game." or ". START startet das Spiel.")
    end
    if value~=shown and say("room",value) then shown=value end
end
-- The host's START in an open room: close the room first, so nobody joins a game that is starting; the original click is
-- replayed once the launcher reports the room closed and everyone is ready.
local function startClicked(callback,...)
    local raw=snapshot()
    local en=english(raw)
    if #joined(raw)<2 then
        note=en and "WePlay: nobody has joined yet." or "WePlay: Noch ist niemand beigetreten."
    elseif report(raw,"") then
        roomLocked,startPending=true,true
        closingSince=now()
        pendingClick,clickAgain={callback,{...}},nil
        note=en and "WePlay: closing the room ..." or "WePlay: Der Raum wird geschlossen ..."
    elseif placesAt and now()-placesAt<3000 and now()>=placesAt then
        clickAgain={callback,{...}} -- the launcher still reads the last report: the click counts a moment later
        return
    else
        clickAgain=nil
        note=en and "WePlay: the room cannot be closed. Leave the lobby and create a new one." or "WePlay: Der Raum kann nicht geschlossen werden. Lobby verlassen und neu erstellen."
    end
    noteUntil=not roomLocked and now()+4000 or nil -- a refusal stays for a moment, the closed room for good
    showRoom(raw)
end
local function roomEnd()
    local time=G.Game.GetRunTime()
    if lastEnd and time-lastEnd<500 and time>=lastEnd then return ended end
    lastEnd=time
    local kind=G.UI.WriteToConsole("weplay-crossplay-v1:room-end")
    local text=_G.type(kind)=="string" and END_TEXT[kind] or nil
    ended=text and (english(snapshot()) and text[1] or text[2]) or nil
    if endLabel and (ended or "")~=endShown then endShown=ended or "";G.label.setContent(endLabel,{endShown,true}) end
    return ended
end
local function refresh()
    local State=getState()
    if roomEnd() then
        if State.startButton then G.ui.enable(State.startButton,false) end
        for _,slot in _G.ipairs(State.slots or {}) do
            if slot.readyButtonID then G.ui.enable(slot.readyButtonID,false) end
        end
        return
    end
    local value=M.networkState()
    -- Every join, Ready and START compares the settings again for a moment: tell that once, later only a real change.
    local settled=value=="0" or value=="1"
    if value~=neoDone and (settled or neoDone==nil) then
        local en=english(snapshot())
        local text=value=="1" and (en and "NEO-Logistics: ON" or "NEO-Logistics: AN")
            or value=="0" and (en and "NEO-Logistics: OFF" or "NEO-Logistics: AUS")
            or (en and "NEO-Logistics: settings are being compared" or "NEO-Logistics: Einstellungen werden abgeglichen")
        if say("neo",text) then neoDone=settled and value or "" end
    end
    if value~="0" and value~="1" then
        if State.startButton then G.ui.enable(State.startButton,false) end
        for _,slot in _G.ipairs(State.slots or {}) do
            if slot.readyButtonID then G.ui.enable(slot.readyButtonID,false) end
        end
    else
        for _,slot in _G.ipairs(State.slots or {}) do
            if slot.readyButtonID then G.ui.enable(slot.readyButtonID,true) end
        end
    end
end
-- Twice a second: report the map once (repeated until the launcher took it) and show who joined.
local function pumpRoom()
    if not lateRoom or not G.Network.IsHost() then return end
    local time=now()
    if lastPump and time-lastPump<500 and time>=lastPump then return end
    lastPump=time
    local raw=snapshot()
    if clickAgain and not roomLocked then startClicked(clickAgain[1],_G.unpack(clickAgain[2])) return end
    if not announced and not roomLocked then announced=report(raw,MAP_ANNOUNCE)
    elseif announced and not roomLocked and places()~=placesTold then
        local count=places()
        if report(raw,PLACES_ANNOUNCE..count..":") then placesTold,placesAt=count,time end
    end
    if roomLocked and not closingSince and not ended and opened(raw) then
        -- A guest left between START and the match: the room is open for everyone again, START starts anew.
        roomLocked,startPending,pendingClick=false,false,nil
        note=english(raw) and "WePlay: a player left before the match began. The room is open again." or "WePlay: Ein Mitspieler ist vor dem Spielstart gegangen. Der Raum ist wieder offen."
        noteUntil=time+6000
    end
    if noteUntil and time>=noteUntil then note,noteUntil=nil,nil end
    showRoom(raw)
end
function Panel.create(...)
    local createButton=G.button.create
    if lateRoom then
        G.button.create=function(frame,position,text,class,callback,...)
            local id
            local wrapped=callback
            if _G.type(callback)=="function" then
                wrapped=function(...)
                    local state=getState()
                    if not roomLocked and state and id and state.startButton==id and G.Network.IsHost() then return startClicked(callback,...) end
                    return callback(...)
                end
            end
            id=createButton(frame,position,text,class,wrapped,...)
            return id
        end
    end
    create(...)
    G.button.create=createButton
    local State=getState()
    if State.frame then
        local _,height=G.system.getScreenSize()
        sentChat,neoDone,shown={},nil,nil
        endLabel=G.label.create(State.frame,{x=620,y=height-215},{"",true},
            G.font.small,G.UI.Anchor.Top,G.UI.Anchor.Left,900)
        endShown,lastEnd=nil,nil
        if lateRoom and G.Network.IsHost() then
            roomStatus=true
            shown,lastPump,announced,placesAt,clickAgain=nil,nil,false,nil,nil -- a repeated report is ignored by the launcher
            placesTold=placesTold and -1 or G.Network.GetNbPlayerSlots() -- a new room starts with every seat for people
            pumpRoom()
        end
        refresh()
    end
end
function Panel.update(...)
    update(...);refresh()
    if lateRoom and not roomLocked and not ended and G.Network.IsHost() then
        local State=getState()
        if State and State.startButton then G.ui.enable(State.startButton,true) end -- the closing START must be clickable
    end
    pumpRoom()
    if startPending and G.Network.IsHost() then
        local raw=snapshot()
        local en=english(raw)
        if closingSince then
            if closed(raw) then
                closingSince=nil
                note=en and "WePlay: room closed. The game starts as soon as everyone is ready." or "WePlay: Raum geschlossen. Das Spiel startet, sobald alle bereit sind."
                showRoom(raw)
            elseif now()-closingSince>CLOSE_WAIT or now()<closingSince then
                -- Not closed: the room stays open and START can be pressed again.
                roomLocked,startPending,closingSince,pendingClick=false,false,nil,nil
                note=en and "WePlay: the room could not be closed. Press START again." or "WePlay: Der Raum konnte nicht geschlossen werden. START erneut druecken."
                noteUntil=now()+4000
                showRoom(raw)
            end
        end
        local State=getState()
        if not closingSince and startPending and State and State.startButton and G.ui.isEnabled(State.startButton) then
            startPending=false;local click=pendingClick;pendingClick=nil;if click then click[1](_G.unpack(click[2])) end
        end
    end
end
function Panel.destroy(...) roomStatus=nil;endLabel=nil;shown=nil;endShown=nil;sentChat,neoDone={},nil;return destroy(...) end
