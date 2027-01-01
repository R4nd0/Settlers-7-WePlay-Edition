-- Open the original browser and prepare the native local side of a room guest.
-- Host choices, Ready, and Start stay in the original lobby controls.
local G, State, mode, gold = ...
local function box(german, english) G.ui.messageBox("WePlay", G.require("local.tools.settings").weplayNeoLogistics.text(german, english)) end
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
-- G is the game's global table, which the game locks once its scripts are loaded (Script/Shared/ProtectGlobal.lua):
-- reading or writing a name it never declared raises an error. The kept originals are such a name, so they are
-- only ever read and written raw. (A plain read here once stopped this kernel right after unbind-room: no report
-- to the launcher, no menu rebuild, and so no plain kernel that could take the next room.)
local MAP_ORIGINALS = "weplayRoomMapOriginals"
local function mapOriginals() return _G.rawget(G, MAP_ORIGINALS) end
-- The room's map is part of its binding. The host's own creation page picks its map from a list,
-- so the creation calls of an owned room host always get the room's map (docs/OPEN-ROOMS-PLAN.md).
if mode == "room-host" then
    local roomMap = query("room-map")
    -- A room without a map (the host picks it in the game's browser) forces nothing.
    if _G.type(roomMap) == "string" and roomMap ~= "" and roomMap ~= "Maps\\Skirmish\\weplay_host_choice" and G.Network and G.map then
        -- The originals are kept once: a rebuilt menu wraps them, not an earlier wrapper, and leaving a
        -- late-bound room puts them back (a later LAN game or room must not get this room's map).
        local kept = mapOriginals() or {create = G.Network.SessionCreate, load = G.map.loadSetupMapConfig}
        if _G.type(kept.create) == "function" and _G.type(kept.load) == "function" then
            _G.rawset(G, MAP_ORIGINALS, kept)
            G.Network.SessionCreate = function(_, ...) return kept.create(roomMap, ...) end
            G.map.loadSetupMapConfig = function(_, ...) return kept.load(roomMap, ...) end
        end
    end
end
-- LOAD GAME on the map page of a new lobby: the saves are listed by the session browser, one page back.
local savedFrame, savedWanted
local function savedRoom()
    if mode ~= "room-host" then return end
    local current = State.currentPageModule
    local onMapPage = current ~= nil and current ~= main and current ~= browser and hostPicksMap()
        and not G.Network.SessionIsInSession() and _G.type(browser.weplayOpenSaved) == "function"
        and current == page("play.multiplayer.sessionCreation")
    if onMapPage and not savedFrame then
        -- Beside OK of the page, which is a centred frame 1300 wide at every screen width.
        local width = G.system.getScreenSize()
        savedFrame = G.frame.create("WePlay saved room", G.desktop.frame, (width - 1300) / 2 + 615, 930, 240, 45, G.defaultPriorities.confirmDialog - 10)
        local button = G.button.create(savedFrame, {x=0, y=0}, "LOAD GAME", G.button.class.optionsButton, function()
            savedWanted = true
            callbacks().toSessionList()
        end, nil, G.UI.Anchor.Top, G.UI.Anchor.Left)
        G.ui.setSize(button, 240, 45)
    elseif not onMapPage and savedFrame then
        local old = savedFrame
        savedFrame = nil
        G.frame.destroy(old)
    end
    if savedWanted and current == browser and browser.weplayCanOpenMixedCreation() == true then
        savedWanted = false
        browser.weplayOpenSaved()
    end
end
local function mapKey(path)
    if _G.type(path) == "string" then return path:gsub("\\", "/"):lower() end
end
-- The Map Forge variant of this room, as the launcher stored it in this profile (`#v|<name hex>` in its snapshot,
-- tools/installer/map_rules.py). nil: the standard rules. false: the launcher names one that the game does not find.
local function roomRules(map)
    local raw = query("directory-read")
    if _G.type(raw) ~= "string" then raw = G.UI.WriteToConsole("weplay-directory-read-v1") end
    local hex = _G.type(raw) == "string" and raw:match("\n#v|([0-9a-f]+)\n")
    if not hex then return nil end
    local wanted = hex:gsub("%x%x", function(pair) return _G.string.char(_G.tonumber(pair, 16)) end)
    for _, name in _G.ipairs(G.MapForge.GetTemplateNames(map) or {}) do
        if name == wanted then return name end
    end
    return false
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
        local rules = roomRules(map)
        if rules == false then
            box("Die Map-Forge-Regeln dieses Raums konnten nicht geladen werden.", "The Map Forge rules of this room could not be loaded.")
            return
        end
        G.map.loadSetupMapConfig(map, rules)
        local current = G.MapSetup.GetCurrentMapData()
        if not G.MapSetup.IsValid() or _G.type(current) ~= "table" or mapKey(current.FilePath) ~= mapKey(map) then
            box("Die Karte dieses Raums konnte nicht geladen werden.", "The map of this room could not be loaded.")
            return
        end
        local created
        if gold then
            created = G.Network.SessionCreate(map, false, 2, false, false, rules, false)
        else
            G.Network.SetIsPrivate(false)
            -- The original multiplayer page always passes 2 here; it is not the number of seats. With the seat count of
            -- a 4 player map the game filled its local lobby with CPU seats and opened them late: those seat events could
            -- arrive after the guest was seated and threw it off its seat again (room dropped after 10 s, field dev.23).
            created = G.Network.SessionCreate(map, false, false, 2, false, false, rules, false)
        end
        if created ~= true then
            box("Die Lobby dieses Raums konnte nicht erstellt werden.", "The lobby of this room could not be created.")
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
-- Leaving a late-bound room (docs/CROSSPLAY-USABILITY-PLAN.md, stage 3): when the room is over, or the player went
-- back to the main menu without a lobby, the game returns to its plain state without a restart. The adapter decides:
-- "room-departed" survives a menu rebuild (these locals do not), and "unbind-room" refuses inside a session. The
-- launcher learns of it through the normal request path with the reserved lobby id, then the menus are rebuilt.
local late = query("late-bound") == "1"
local leftMain, nextLeave, unbound, reportUntil, over = false, 0, false, nil, false
local function clock()
    if G.Game and _G.type(G.Game.GetRunTime) == "function" then return G.Game.GetRunTime() end
end
local function report()
    local raw = query("directory-read")
    -- History's own directory bridge answers on its original console commands.
    if _G.type(raw) ~= "string" then raw = G.UI.WriteToConsole("weplay-directory-read-v1") end
    local nonce = _G.type(raw) == "string" and raw:match("^weplay%-games%-ui%-v1|([0-9a-f]+)|")
    if not nonce or #nonce ~= 32 then return false end
    local left = nonce .. ":" .. ("0"):rep(31) .. "3"
    return query("directory-join:" .. left) == "1" or G.UI.WriteToConsole("weplay-directory-join-v1:" .. left) == true
end
local function finish()
    -- The launcher may not be listening right now: try for a few seconds, then return to the menu anyway.
    local now = clock()
    if not report() and now and reportUntil and now < reportUntil then return end
    reportUntil = nil
    over = true
    if G.state and _G.type(G.state.returnToMainMenu) == "function" then G.state.returnToMainMenu() end
end
local function leave()
    if unbound then
        if reportUntil then finish() end
        return true
    end
    if not late or G.Network.SessionIsInSession() then return false end
    local departed = query("room-departed") == "1"
    if not departed then
        -- The room is alive: only a player who was sent to the browser and came back to the main menu leaves it.
        if State.currentPageModule ~= main then
            leftMain = leftMain or requested
            return false
        end
        if not (requested and leftMain) then return false end
    end
    local now = clock()
    if now then
        if now < nextLeave then return departed end
        nextLeave = now + 1000
    end
    if query("unbind-room") ~= "1" then return departed end
    unbound = true
    local kept = mapOriginals()
    if kept and G.Network and G.map then
        G.Network.SessionCreate, G.map.loadSetupMapConfig = kept.create, kept.load
        _G.rawset(G, MAP_ORIGINALS, nil)
    end
    reportUntil = (now or 0) + 5000
    finish()
    return true
end
-- Returns true once the room was left and the launcher told (or given up on): the caller drops this room kernel.
return function()
    if busy then return over end
    busy = true
    savedRoom()
    if not leave() and not presented then step() end
    busy = false
    return over
end
