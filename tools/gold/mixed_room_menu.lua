-- Open the original browser and prepare the native local side of a room guest.
-- Host choices, Ready, and Start stay in the original lobby controls.
local G, State, mode, gold = ...
local function query(name) return G.UI.WriteToConsole("weplay-crossplay-v1:" .. name) end
local function page(name) return G.require("local.menu.panel.menu." .. name) end
local main = page("sectionMenus.mainMenu")
local browser = page("play.multiplayer.sessionList")
local requested, prepared, presented, busy = false, false, false, false
-- The host of a room without a map (it picks any map itself) is taken from the session browser straight to the
-- game's own map and seat screen, once per menu lifetime. Back from there reaches the browser as before (LOAD GAME
-- for a saved room stays reachable) and the creation page is not opened again.
local creationOpened = false
local function hostPicksMap()
    local map = query("room-map")
    return map == "" or map == "Maps\\Skirmish\\weplay_host_choice"
end
local function callbacks()
    return State.actionManager.createCallbacks(State.currentPageModule)
end
-- The room's map is part of its binding. The host's own creation page picks its map from a list,
-- so the creation calls of an owned room host always get the room's map (docs/OPEN-ROOMS-PLAN.md).
if mode == "room-host" then
    local roomMap = query("room-map")
    -- A room without a map (the host picks it in the game's browser) forces nothing.
    if _G.type(roomMap) == "string" and roomMap ~= "" and roomMap ~= "Maps\\Skirmish\\weplay_host_choice" and G.Network and G.map then
        local create, load = G.Network.SessionCreate, G.map.loadSetupMapConfig
        if _G.type(create) == "function" and _G.type(load) == "function" then
            G.Network.SessionCreate = function(_, ...) return create(roomMap, ...) end
            G.map.loadSetupMapConfig = function(_, ...) return load(roomMap, ...) end
        end
    end
end
local function mapKey(path)
    if _G.type(path) == "string" then return path:gsub("\\", "/"):lower() end
end
local function step()
    if query("phase") == "failed" or not G.Network.IsLoggedIn() then return end
    if State.currentPageModule == main and not requested then
        requested = true
        callbacks().toSessionList()
        return
    end
    if mode == "room-host" then
        if not creationOpened and State.currentPageModule == browser and hostPicksMap()
            and _G.type(browser.weplayCanOpenMixedCreation) == "function"
            and _G.type(browser.weplayOpenMixedCreation) == "function"
            and browser.weplayCanOpenMixedCreation() == true then
            creationOpened = true
            browser.weplayOpenMixedCreation()
        end
        return
    end
    if not prepared then
        if State.currentPageModule ~= browser or not browser.weplayCanPrepareMixedGuest() then return end
        local map = query("room-map")
        local count = _G.tonumber(query("room-players"))
        if not mapKey(map) or not count or count % 1 ~= 0 or count < 2 or count > 8 then return end
        prepared = true
        G.map.loadSetupMapConfig(map, nil)
        local current = G.MapSetup.GetCurrentMapData()
        if not G.MapSetup.IsValid() or _G.type(current) ~= "table" or mapKey(current.FilePath) ~= mapKey(map) then
            G.ui.messageBox("WePlay", "Die Karte dieses Raums konnte nicht geladen werden.")
            return
        end
        local created
        if gold then
            created = G.Network.SessionCreate(map, false, 2, false, false, nil, false)
        else
            G.Network.SetIsPrivate(false)
            created = G.Network.SessionCreate(map, false, false, count, false, false, nil, false)
        end
        if created ~= true then
            G.ui.messageBox("WePlay", "Die Lobby dieses Raums konnte nicht erstellt werden.")
            return
        end
        G.MapSetup.SetCoopMode(0)
        callbacks().toHostLobby({fixedTeams=false, fixedPositions=false, privateSession=false})
        return
    end
    local saved = query("room-saved-state") == "stream-verified"
    if not (saved or query("room-ready-action") == "1") or not G.Network.SessionIsInSession()
        or G.Network.IsHost() or G.Network.GetLocalPlayerSlot() < 2 then return end
    local actions = callbacks()
    if actions and _G.type(actions.toJoinLobby) == "function" then
        presented = true
        actions.toJoinLobby({fixedTeams=saved, fixedPositions=saved})
    end
end
return function()
    if busy or presented then return end
    busy = true
    step()
    busy = false
end
