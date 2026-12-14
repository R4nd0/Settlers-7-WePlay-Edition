local G,Panel,getState=...
local M=G.require("local.tools.settings").weplayNeoLogistics
local create,update,destroy=Panel.create,Panel.update,Panel.destroy
local label
-- Room lock (docs/OPEN-ROOMS-PLAN.md): a room that opened with open seats stays open for everyone until the host presses START.
-- That START closes it for the humans present (the launcher learns the host's map and its player count here) and starts the game as
-- soon as everyone is ready: one click. Back leaves the lobby; the host's Back cancels the room.
local roomLocked,startPending=false,false
local function lockRoom()
    local raw=G.UI.WriteToConsole("weplay-directory-read-v1")
    local nonce=_G.type(raw)=="string" and raw:match("^weplay%-games%-ui%-v1|([0-9a-f]+)|") or nil
    if not nonce or #nonce~=32 then return false end
    local map,players=G.Network.GetMap(),G.Network.GetNbPlayerSlots()
    if _G.type(map)~="string" or #map<1 or #map>255 or _G.type(players)~="number" or players<2 or players>4 then return false end
    local mapHex=map:gsub(".",function(c) return ("%02x"):format(c:byte()) end)
    return G.UI.WriteToConsole("weplay-room-lock-v1:"..nonce..":"..players..":"..mapHex)==true
end
local lateRoom=G.UI.WriteToConsole("weplay-crossplay-v1:mode")=="room-host" and (function() local late=G.UI.WriteToConsole("weplay-crossplay-v1:late-bound") return late~=nil and late~=false and late~="0" end)()
local pendingClick
-- The host's START in an open room: close the room instead of starting (the original START refuses to go on without another human
-- in the session); the original click is replayed once everyone is ready.
local function startClicked(callback,...)
    if lockRoom() then
        roomLocked,startPending=true,true
        pendingClick={callback,{...}}
        G.ui.messageBox("WePlay","Raum geschlossen. Das Spiel startet, sobald alle bereit sind. / Room closed. The game starts as soon as everyone is ready.")
    else
        G.ui.messageBox("WePlay","Raum kann nicht geschlossen werden. / The room cannot be closed.")
    end
end
local function refresh()
    local State=getState()
    local value=M.networkState()
    if label then G.label.setContent(label,{value=="1" and "NEO-Logistics: AN"
        or value=="0" and "NEO-Logistics: AUS" or "NEO-Logistics: Einstellungen werden abgeglichen",true}) end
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
    local created,failure=_G.pcall(create,...)
    G.button.create=createButton
    if not created then _G.error(failure,0) end
    local State=getState()
    if State.frame then
        local _,height=G.system.getScreenSize()
        label=G.label.create(State.frame,{x=620,y=height-155},{"",true},
            G.font.small,G.UI.Anchor.Top,G.UI.Anchor.Left,900)
        refresh()
    end
end
function Panel.update(...)
    update(...);refresh()
    if lateRoom and not roomLocked and G.Network.IsHost() then
        local State=getState()
        if State and State.startButton then G.ui.enable(State.startButton,true) end -- the closing START must be clickable
    end
    if startPending and G.Network.IsHost() then
        local State=getState()
        if State and State.startButton and G.ui.isEnabled(State.startButton) then startPending=false;local click=pendingClick;pendingClick=nil;if click then click[1](_G.unpack(click[2])) end end
    end
end
function Panel.destroy(...) label=nil;return destroy(...) end
