-- Observe the original History browser's completed discovery. Its own callbacks
-- own lastDiscoveryFinished and the idle state; no session or Ready is created.
local G, Panel, State, states, create = ...
function Panel.weplayCanPrepareMixedGuest()
 if not G.UI or _G.type(G.UI.WriteToConsole)~="function" then return false end
 local mode=G.UI.WriteToConsole("weplay-crossplay-v1:mode")
 if (mode~="guest" and mode~="room-guest")
  or not State.frame or State.lastDiscoveryFinished~=true
  or State.sessionListState~=states.idle or not G.Network.IsLoggedIn()
  or G.Network.SessionIsInSession() then return false end
 local discovery=G.Network.SessionGetDiscovery(false)
 return _G.type(discovery)=="table" and discovery.State==2
end
-- History: the original browser's own "Create session" callback, for the host of a room that was bound late
-- (mixed_room_menu.lua takes that host straight to the map and seat screen). The Gold menu has its export in
-- mixed_browser.lua and passes no callback here.
if _G.type(create)=="function" then
 local function allowed()
  if not G.UI or _G.type(G.UI.WriteToConsole)~="function" then return false end
  if G.UI.WriteToConsole("weplay-crossplay-v1:mode")~="room-host"
   or not State.frame or State.lastDiscoveryFinished~=true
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
end
