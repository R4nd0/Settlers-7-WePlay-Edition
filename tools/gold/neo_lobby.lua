-- Gold host choice. Native ownership and the final peer agreement are required.
local G, Panel, getState, mixed = ...
local Options = G.require("local.ui.optionsGroup")
local create, update, destroy = Panel.create, Panel.update, Panel.destroy
local group, item, syncing, defaultRequested
local teamsRequested, startReady, savedSource
local mode = G.UI.WriteToConsole("weplay-crossplay-v1:mode")
if mixed == nil then
    mixed = mode == "host" or mode == "guest" or mode == "room-host" or mode == "room-guest"
end
-- Room lock (docs/OPEN-ROOMS-PLAN.md): a room that opened with open seats stays open for everyone until the host presses START.
-- That START closes the room for the humans present (the launcher learns the host's map and its player count here) and starts the
-- game as soon as everyone is ready: one click. Back leaves the lobby; the host's Back cancels the room.
local roomLocked, startPending = false, false
local function lockRoom()
    local raw = G.UI.WriteToConsole("weplay-crossplay-v1:directory-read")
    local nonce = _G.type(raw) == "string" and raw:match("^weplay%-games%-ui%-v1|([0-9a-f]+)|") or nil
    if not nonce or #nonce ~= 32 then return false end
    local map, players = G.Network.GetMap(), G.Network.GetNbPlayerSlots()
    if _G.type(map) ~= "string" or #map < 1 or #map > 255 or _G.type(players) ~= "number" or players < 2 or players > 4 then return false end
    local mapHex = map:gsub(".", function(c) return ("%02x"):format(c:byte()) end)
    return G.UI.WriteToConsole("weplay-crossplay-v1:room-lock:" .. nonce .. ":" .. players .. ":" .. mapHex) == "1"
end
local lateRoom = mode == "room-host" and G.UI.WriteToConsole("weplay-crossplay-v1:late-bound") == "1"
local pendingClick
-- The host's START in an open room: close the room instead of starting (the original START refuses to go on without another human
-- in the session); the original click is replayed once everyone is ready.
local function startClicked(callback, ...)
    if lockRoom() then
        roomLocked, startPending = true, true
        pendingClick = {callback, {...}}
        G.ui.messageBox("WePlay", "Raum geschlossen. Das Spiel startet, sobald alle bereit sind. / Room closed. The game starts as soon as everyone is ready.")
    else
        G.ui.messageBox("WePlay", "Raum kann nicht geschlossen werden. / The room cannot be closed.")
    end
end
local function syncRoomStart()
    if mode ~= "room-host" then return end
    local state = getState()
    if not state or not state.startButton or not G.Network.IsHost() then return end
    local prefix = "weplay-crossplay-v1:"
    local saved = G.UI.WriteToConsole(prefix .. "room-saved-state")
    if saved == "selection-available" and savedSource then
        local source = savedSource
        savedSource = nil
        local result = G.Network.ChangeSavegame(source)
        if not result or result == "" then
            G.Network.SessionLeave()
            G.ui.messageBox("WePlay", "Der Mehrspieler-Spielstand konnte nicht geladen werden.")
        end
        return
    end
    local ready = saved == "ready-verified"
    if saved == "waiting" then
        if not teamsRequested and G.UI.WriteToConsole(prefix .. "room-all-ready") == "1" then
            teamsRequested = G.UI.WriteToConsole(prefix .. "room-sync-teams") == "1"
        end
        ready = G.UI.WriteToConsole(prefix .. "room-teams-confirmed") == "1"
    end
    if not ready then
        -- An open room has no roster before the closing START: that START must be clickable.
        G.ui.enable(state.startButton, lateRoom and not roomLocked)
    elseif not startReady then
        Panel.updatePlayerSlots()
    end
    startReady = ready
end
local function bridge(command)
    if mixed then
        local prefix="weplay-crossplay-neo-v1:"
        if command=="setup-capabilities" then return G.UI.WriteToConsole(prefix.."capabilities") end
        if command=="setup-state" then
            local value=G.UI.WriteToConsole(prefix.."selection")
            local selectable=G.UI.WriteToConsole(prefix.."selectable")=="1"
            if value~="0" and value~="1" and selectable and G.Network.IsHost() and not defaultRequested then
                defaultRequested=true
                G.UI.WriteToConsole(prefix.."stage:0")
                value=G.UI.WriteToConsole(prefix.."selection")
            end
            if value~="0" and value~="1" then return false end
            return (selectable and "selected:" or "locked:")..value
        end
        if command=="setup:0" or command=="setup:1" then
            return G.UI.WriteToConsole(prefix.."stage:"..command:sub(-1))
        end
        return false
    end
    return G.UI.WriteToConsole("weplay-neo-lab-v1:" .. command)
end
local function change(_, checked)
    if syncing or not G.Network.IsHost() or _G.type(checked) ~= "boolean" then return false end
    return bridge("setup:" .. (checked and "1" or "0")) == "1"
end
local function refresh()
    if not group then return end
    local state = bridge("setup-state")
    local kind, value
    if _G.type(state) == "string" then kind, value = state:match("^(%a+):([01])$") end
    local supported = bridge("setup-capabilities") == "NEO-FIFO-INTENT-1"
    syncing = true
    group.setSelectedItem(item, value == "1")
    syncing = false
    G.ui.enable(group.getWidget(item), supported and G.Network.IsHost() and kind == "selected")
end
function Panel.create(...)
    local createButton = G.button.create
    if lateRoom then
        G.button.create = function(frame, position, text, class, callback, ...)
            local id
            local wrapped = callback
            if _G.type(callback) == "function" then
                wrapped = function(...)
                    local state = getState()
                    if not roomLocked and state and id and state.startButton == id and G.Network.IsHost() then
                        return startClicked(callback, ...)
                    end
                    return callback(...)
                end
            end
            id = createButton(frame, position, text, class, wrapped, ...)
            return id
        end
    end
    local created, failure = _G.pcall(create, ...)
    G.button.create = createButton
    if not created then _G.error(failure, 0) end
    local State = getState()
    if not State.frame then return end
    local width, height = G.system.getScreenSize()
    local size=width<540 and width-40 or 500
    group = Options.create(State.frame, {x=width-size-20,y=height-155}, size, 60, nil, G.font.small,
        Options.groupType.checkBoxGroup, Options.arrangeOrder.heightFirst, 1,
        Options.buttonPlacement.toLeft, change)
    item = group.addItem("NEO-Logistik",
        "FIFO-Transport mit Einzelprioritaeten. Die Auswahl gilt fuer alle Spieler dieser Partie.")
    refresh()
end
function Panel.update(...)
    update(...)
    refresh()
    syncRoomStart()
    if startPending and G.Network.IsHost() then
        local state = getState()
        if state and state.startButton and G.ui.isEnabled(state.startButton) then
            startPending = false
            local click = pendingClick
            pendingClick = nil
            if click then click[1](_G.unpack(click[2])) end
        end
    end
end
-- Pair automation uses the same host action as the visible checkbox.
function Panel.weplaySelectNEO(value)
    if not group or not G.ui.isEnabled(group.getWidget(item)) or _G.type(value) ~= "boolean" then return false end
    local okay = change(item, value)
    refresh()
    return okay
end
function Panel.weplayPrepareSavedRoom(source)
    if mode ~= "room-host" or savedSource or _G.type(source) ~= "string" or source == "" then return false end
    savedSource = source
    return true
end
function Panel.destroy(...)
    group, item, syncing, defaultRequested = nil, nil, nil, nil
    teamsRequested, startReady, savedSource = nil, nil, nil
    return destroy(...)
end
