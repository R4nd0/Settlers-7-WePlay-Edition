local G, Panel, getState = ...
local M = G.require("local.tools.settings").weplayNeoLogistics
local Options = G.require("local.ui.optionsGroup")
local create, destroy = Panel.create, Panel.destroy
local group, item
function Panel.create(...)
    create(...)
    local State = getState()
    if not State.frame then return end
    local width, height = G.system.getScreenSize()
    local map = G.MapSetup.GetCurrentMapData().FilePath
    local function changed(_, checked)
        M.select(checked)
    end
    group = Options.create(State.frame, {x=780,y=height-330}, width-1110, 90,
        nil, G.font.small, Options.groupType.checkBoxGroup,
        Options.arrangeOrder.heightFirst, 1, Options.buttonPlacement.toLeft, changed)
    item = group.addItem(M.text("NEO-Logistik","NEO-Logistics"),
        M.text("Waren werden nach dem Alter der Aufträge gebracht. Gruppenprioritäten haben keine Wirkung; einzelne Aufträge lassen sich vorziehen.",
            "Goods are delivered by the age of the orders. Group priorities have no effect; single orders can be put first."))
    group.setSelectedItem(item, M.setup(map))
    local supported = M.available()
    G.ui.enable(group.getMainFrame(), supported)
    G.label.create(State.frame, {x=820,y=height-282},
        {supported and M.text("Ältere Aufträge zuerst; einzelne lassen sich vorziehen.","Older orders first; single orders can be put first.")
            or M.text("Für diesen Spielmodus nicht verfügbar.","Not available for this game mode."), true},
        G.font.tiny, G.UI.Anchor.Top, G.UI.Anchor.Left, width-1150)
end
function Panel.destroy(...)
    group, item = nil, nil
    return destroy(...)
end
