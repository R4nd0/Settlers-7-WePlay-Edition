-- The host and join page of a WePlay room, both editions (docs/OPEN-ROOMS-PLAN.md, "Lab run r3").
-- 1. The original draws its rows only on its own lobby events and stops at the first value that is missing. The room
--    writes some values without such an event (a CPU's profile and team arrive after "seat 2 is a CPU"), so a page drawn
--    in between stayed half built, without a Ready button. The rows are drawn again whenever the room differs from them.
-- 2. In a LAN lobby a seat is taken the moment a player joins. Here the host gives the seat first and the player appears
--    in it a moment later; until then the original page would still put a CPU on it. Such a seat cannot be changed.
local G,Panel,getState=...
local EVERY=250
local update,rows=Panel.update,Panel.updatePlayerSlots
local drawn,last
local function query(name) return G.UI.WriteToConsole("weplay-crossplay-v1:"..name) end
local function room()
    local mode=query("mode")
    return (mode=="room-host" or mode=="room-guest") and G.Network.SessionIsInSession()==true
end
-- "1": the host may change this seat, "0": it belongs to a player. Asking with room-seat-edit also keeps the next
-- player away from the seat for a moment, until the change is visible in the lobby.
local function free(slot,name)
    if _G.type(slot)~="number" or not G.Network.IsHost() or not room() then return true end
    return query(name..":".._G.string.format("%d",slot))~="0"
end
local function picture()
    local N,values=G.Network,{}
    for slot=1,N.GetNbPlayerSlots() do
        local state=N.GetPlayerSlotState(slot)
        values[#values+1]=_G.tostring(state)
        values[#values+1]=_G.tostring(N.GetPlayerNameForNetworkSlot(slot))
        for _,read in _G.ipairs({N.GetPlayerColor,N.GetTeamID,N.GetStartPosition,N.GetPlayerPortraitID,N.GetPlayerSlotReadyState}) do
            values[#values+1]=_G.tostring(read(slot))
        end
    end
    values[#values+1]=_G.tostring(N.GetLocalPlayerSlot())
    return _G.table.concat(values,"|")
end
if not G.Network.weplaySeats then
    G.Network.weplaySeats=true
    for _,name in _G.ipairs({"SetPlayerSlotState","SetAIPlayerProfileID"}) do
        local original=G.Network[name]
        G.Network[name]=function(slot,...)
            if free(slot,"room-seat-edit") then return original(slot,...) end
        end
    end
    -- A CPU whose profile is still on its way has no portrait number yet: the first portrait until it is there.
    local portrait=G.iconFactory.getPlayerPortraitIcon
    G.iconFactory.getPlayerPortraitIcon=function(index,key) return portrait(index or 1,key) end
end
-- The original only moves within the texture an image already has and stops when it is another one. The WePlay computer
-- players bring their own portrait texture; such a seat drawn while the page was being built left the page half built.
if not G.image.weplayTextures then
    G.image.weplayTextures=true
    local map=G.image.setMappingTexture
    G.image.setMappingTexture=function(id,texture)
        if not texture then return end -- no value yet: the picture stays until it is there
        local widget=G.ui.widgetList[id]
        if widget and widget.texture~=texture.name then
            G.image.setTexture(id,texture)
            widget.texture=texture.name
            return
        end
        return map(id,texture)
    end
end
function Panel.updatePlayerSlots(...)
    drawn=nil -- stays so when the original stops half way: the next look draws the rows again
    local now=room() and picture() or nil
    rows(...)
    drawn=now
end
function Panel.update(...)
    update(...)
    local time=G.Game.GetRunTime()
    if last and time>=last and time-last<EVERY then return end
    last=time
    local State=getState()
    if not State or not State.frame or State.supressUpdates==true or not State.slots or not room() then return end
    if State.aiChooserFrame and State.currentChoosenAISlot and not free(State.currentChoosenAISlot,"room-seat-taken") then
        G.ui.hide(State.aiChooserFrame,true)
        State.currentChoosenAISlot=nil
    end
    if picture()~=drawn then Panel.updatePlayerSlots() end
end
