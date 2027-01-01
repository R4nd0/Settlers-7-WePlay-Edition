-- Export the original Gold browser's creation callback for an owned mixed host.
-- Discovery completion and the selected network filter remain original UI state.
local G, Panel, State, states, create = ...
local function allowed()
 if not G.UI or _G.type(G.UI.WriteToConsole)~="function" then return false end
 local mode=G.UI.WriteToConsole("weplay-crossplay-v1:mode")
 if (mode~="host" and mode~="room-host") or not State.frame or State.lastDiscoveryFinished~=true
  or State.sessionListState~=states.idle or not G.Network.IsLoggedIn()
  or G.Network.SessionIsInSession() then return false end
 local selected=State.sessionsFilterList and State.sessionsFilterList.getSelectedItemData()
 if _G.type(selected)~="table" or _G.type(selected.lan)~="boolean" then return false end
 local discovery=G.Network.SessionGetDiscovery(false)
 return _G.type(discovery)=="table" and discovery.State==2
end
function Panel.weplayCanOpenMixedCreation() return allowed() end
function Panel.weplayOpenMixedCreation()
 if not allowed() then return false end
 create()
 return true
end

if not G.UI or _G.type(G.UI.WriteToConsole) ~= "function"
    or G.UI.WriteToConsole("weplay-crossplay-v1:mode") ~= "room-host" then return end
local function box(german, english) G.ui.messageBox("WePlay", G.require("local.tools.settings").weplayNeoLogistics.text(german, english)) end
local dialog
local originalCreate, originalUpdate, originalDestroy = Panel.create, Panel.update, Panel.destroy
local function closeDialog()
    if dialog then dialog.destroy(); dialog = nil end
end
local function openDialog()
    if dialog or not allowed() then return end
    local factory = G.require("local.menu.panel.shared.tools.loadSaveDialogFactory")
    dialog = factory.createLoadMultiplayerGameDialog()
    local width, height = G.system.getScreenSize()
    dialog.setPosition(width / 2, height / 2, G.UI.Anchor.Center, G.UI.Anchor.Center)
end
function Panel.weplayOpenSaved() openDialog() end
local function loadSlot(slot)
    if not allowed() then return end
    local map = G.UI.WriteToConsole("weplay-crossplay-v1:room-map")
    local data = G.MapSetup.GetMapDataBySavegame(slot)
    -- A room without a map yet (the host picks it, docs/OPEN-ROOMS-PLAN.md) takes the map of the save.
    if map == "" and _G.type(data) == "table" then map = data.MapPath end
    if _G.type(map) ~= "string" or _G.type(data) ~= "table" or _G.type(data.MapPath) ~= "string"
        or data.MapPath:gsub("\\", "/"):lower() ~= map:gsub("\\", "/"):lower() then
        box("Dieser Spielstand gehört zu einer anderen Karte als der Raum.", "This save belongs to another map than the room.")
        return
    end
    local neo = G.require("local.tools.settings").weplayNeoLogistics
    local rules, found = neo.savedRules(slot), false
    for _, name in _G.ipairs(rules and G.MapForge.GetTemplateNames(map) or {}) do found = found or name == rules end
    if rules and not found then
        box("Die Kartenvorlage dieses Spielstands fehlt. Lege die ursprüngliche Vorlage wieder an.",
            "The map template of this save is missing. Restore the original template.")
        return
    end
    if not neo.selectSaved(slot) then
        box("Dieser Spielstand lässt sich im Raum nicht verwenden.", "This save cannot be used in the room.")
        return
    end
    local source = G.Game.GetSaveGameFileName(slot)
    G.map.loadSetupMapConfig(map, rules)
    if not G.MapSetup.IsValid() or not G.Network.SessionCreate(map, false, 2, false, false, rules, false) then
        box("Die Lobby konnte nicht erstellt werden.", "The lobby could not be created.")
        return
    end
    G.MapSetup.SetCoopMode(0)
    local host = G.require("local.menu.panel.menu.play.multiplayer.hostLobby")
    host.weplayPrepareSavedRoom(source)
    State.callbacks.toHostLobby({fixedTeams=false, fixedPositions=false, privateSession=false})
end
function Panel.create(...)
    originalCreate(...)
    local _, height = G.system.getScreenSize()
    local button = G.button.create(State.browserFrame, {x=80,y=height-230}, "LOAD GAME",
        G.button.class.optionsButton, openDialog, nil, G.UI.Anchor.Top, G.UI.Anchor.Left)
    G.ui.setSize(button, 240, 45)
end
function Panel.update(...)
    if dialog then
        local types = G.require("local.menu.panel.shared.loadSaveListDialog").actionTypes
        for _, action in _G.ipairs(dialog.fetchActions()) do
            if action.actionType == types.confirm then
                local slot = action.data.itemData.data.slot
                closeDialog()
                loadSlot(slot)
                return
            elseif action.actionType == types.cancel then closeDialog(); return end
        end
    end
    originalUpdate(...)
end
function Panel.destroy(...)
    closeDialog()
    return originalDestroy(...)
end
