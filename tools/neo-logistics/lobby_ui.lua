-- NEO-Logistics in the lobby of History: START and Ready wait until every game has the same setting. What a WePlay room adds
-- (its texts, START, the choice, the end of the room) is in tools/gold/mixed_lobby_page.lua, for both editions.
local G,Panel,getState=...
local M=G.require("local.tools.settings").weplayNeoLogistics
local create,update,destroy=Panel.create,Panel.update,Panel.destroy
local mode=G.UI.WriteToConsole("weplay-crossplay-v1:mode")
local room=mode=="room-host" or mode=="room-guest" or mode=="host" or mode=="guest"
local told
-- One line in the lobby chat for the setting; the chat exists only once the game created its room, until then it is tried
-- again. Every join, Ready and START compares the settings again for a moment: tell that once, later only a real change.
local function tell(State,value)
    local settled=value=="0" or value=="1"
    if room or value==told or not settled and told~=nil or not State.chatOutput then return end
    State.chatOutput.addChatMsg(value=="1" and M.text("NEO-Logistik: AN","NEO-Logistics: ON")
        or value=="0" and M.text("NEO-Logistik: AUS","NEO-Logistics: OFF")
        or M.text("NEO-Logistik: Einstellungen werden abgeglichen","NEO-Logistics: settings are being compared"))
    told=settled and value or ""
end
local function refresh()
    local State=getState()
    if not State.frame then return end
    local value=M.networkState()
    local settled=value=="0" or value=="1"
    tell(State,value)
    if not settled and State.startButton then G.ui.enable(State.startButton,false) end
    for _,slot in _G.ipairs(State.slots or {}) do
        if slot.readyButtonID then G.ui.enable(slot.readyButtonID,settled) end
    end
end
function Panel.create(...) create(...);told=nil;refresh() end
function Panel.update(...) update(...);refresh() end
function Panel.destroy(...) told=nil;return destroy(...) end
