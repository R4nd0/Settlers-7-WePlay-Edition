-- Owned session-browser extension. The caller supplies the existing UI module
-- and its private state; saved roles come exclusively from validated metadata.
local G, Panel, getState = ...
local Resume = G.require("local.tools.settings").weplayMPResume
local console = G.UI and G.UI.WriteToConsole
local mixedRoomHost = _G.type(console) == "function" and console("weplay-crossplay-v1:mode") == "room-host"
local function box(german, english) G.ui.messageBox("WePlay", G.require("local.tools.settings").weplayNeoLogistics.text(german, english)) end
local dialog
local originalCreate, originalUpdate, originalDestroy = Panel.create, Panel.update, Panel.destroy
local function closeDialog()
    if dialog then dialog.destroy(); dialog = nil end
end
local function openDialog()
    if dialog then return end
    dialog = G.require("local.menu.panel.shared.tools.loadSaveDialogFactory").createLoadMultiplayerGameDialog()
    local width, height = G.system.getScreenSize()
    dialog.setPosition(width / 2, height / 2, G.UI.Anchor.Center, G.UI.Anchor.Center)
end
function Panel.weplayOpenSaved() openDialog() end -- the map page of a WePlay Online lobby (mixed_room_menu.lua)
local function loadSlot(slot)
    local record = Resume.lookup(slot)
    if not record then
        box("Für diesen Spielstand ist nicht gespeichert, wer ihn gespielt hat. Er lässt sich nicht im Mehrspieler laden.",
            "This save does not record who played it. It cannot be loaded in multiplayer.")
        return
    end
    local template = record.template ~= "" and record.template or nil
    if template then
        local found = false
        for _, name in _G.ipairs(G.MapForge.GetTemplateNames(record.map) or {}) do
            if name == template then found = true; break end
        end
        if not found then
            box("Die Kartenvorlage dieses Spielstands fehlt. Lege die ursprüngliche Vorlage wieder an.",
                "The map template of this save is missing. Restore the original template.")
            return
        end
    end
    local savePath = G.Game.GetSaveGameFileName(slot)
    if not savePath or savePath == "" then return end
    G.map.loadSetupMapConfig(record.map, template)
    G.Network.SetIsQuickMatch(false)
    G.Network.SetIsPrivate(false)
    -- An open room passes the 2 of the original page: with more the game fills its lobby with computer players first
    -- and opens those seats late, on top of a guest who has just joined (mixed_room_menu.lua).
    local humans = 0
    for _, player in _G.ipairs(record.players) do if player.role == 1 then humans = humans + 1 end end
    local State = getState()
    local filter = State.sessionsFilterList.getSelectedItemData()
    if not G.Network.SessionCreate(record.map, false, not mixedRoomHost and filter.lan, mixedRoomHost and 2 or humans, true, true, record.template, record.coop == 1) then
        box("Die Lobby konnte nicht erstellt werden.", "The lobby could not be created.")
        return
    end
    -- Match the original session-creation page: advertise the actual saved
    -- cooperative mode, then apply that same choice to the created setup.
    G.MapSetup.SetCoopMode(record.coop)
    local function applyResume()
        local loaded = G.Network.ChangeSavegame(savePath)
        if not loaded or loaded == "" or (not mixedRoomHost and not Resume.applyRoster(record)) then
            G.Network.SessionLeave()
            box("Der Mehrspieler-Spielstand konnte nicht geladen werden.", "The multiplayer save could not be loaded.")
            return false
        end
        return true
    end
    local host = G.require("local.menu.panel.menu.play.multiplayer.hostLobby")
    host.weplayPrepareResume(applyResume, record)
    State.callbacks.toHostLobby({fixedTeams = true, fixedPositions = true, privateSession = false})
end
function Panel.create(callbacks)
    originalCreate(callbacks)
    local State = getState()
    local width, height = G.system.getScreenSize()
    local button = G.button.create(State.browserFrame, {x = 80, y = height - 230}, "LOAD GAME",
        G.button.class.optionsButton, openDialog, nil, G.UI.Anchor.Top, G.UI.Anchor.Left)
    G.ui.setSize(button, 240, 45)
end
function Panel.update()
    if dialog then
        local types = G.require("local.menu.panel.shared.loadSaveListDialog").actionTypes
        for _, action in _G.ipairs(dialog.fetchActions()) do
            if action.actionType == types.confirm then
                local slot = action.data.itemData.data.slot
                closeDialog(); loadSlot(slot); return
            elseif action.actionType == types.cancel then closeDialog(); return end
        end
    end
    originalUpdate()
end
function Panel.destroy()
    closeDialog()
    originalDestroy()
end
return Panel
