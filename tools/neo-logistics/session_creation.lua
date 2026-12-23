local G,Panel,getState=...
local M=G.require("local.tools.settings").weplayNeoLogistics
local Options=G.require("local.ui.optionsGroup")
local create,update,destroy=Panel.create,Panel.update,Panel.destroy
local group,item,map
-- The host of a WePlay Online lobby chooses it in the lobby (mixed_lobby_page.lua), like the Gold host.
local room=G.UI.WriteToConsole("weplay-crossplay-v1:mode")=="room-host"
local function refresh()
    local current=G.mapBrowser.filename
    if current~=map then
        map=current
        group.setSelectedItem(item,M.setup(map))
    end
end
function Panel.create(...)
    create(...)
    local State=getState()
    if not State.optionsFrame or room then return end
    group=Options.create(State.optionsFrame,{x=630,y=912},370,60,nil,G.font.small,
        Options.groupType.checkBoxGroup,Options.arrangeOrder.heightFirst,1,
        Options.buttonPlacement.toLeft,function(_,checked) M.select(checked) end)
    item=group.addItem(M.text("NEO-Logistik","NEO-Logistics"),
        M.text("Waren werden nach dem Alter der Aufträge gebracht; einzelne Aufträge lassen sich vorziehen. Alle Mitspieler brauchen dieselbe WePlay-Version.",
            "Goods are delivered by the age of the orders; single orders can be put first. All players need the same WePlay version."))
    map=nil;refresh()
    local supported=M.available() and not G.Network.IsQuickMatch()
    G.ui.enable(group.getWidget(item),supported)
    if not supported then group.setSelectedItem(item,false) end
end
function Panel.update(...)
    update(...)
    if group then refresh() end
end
function Panel.destroy(...)
    group,item,map=nil,nil,nil
    return destroy(...)
end
