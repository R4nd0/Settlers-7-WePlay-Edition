-- Bind one routing kernel to this original main-menu lifetime. No game controls
-- or preparation rows are written here. Native jobs execute without pcall.
local G, State, expectedMode, route, prepare, present, roomMenu = ...
if not G.UI or _G.type(G.UI.WriteToConsole)~="function" then return {tick=function()end} end
local mode=G.UI.WriteToConsole("weplay-crossplay-v1:mode")
if mode=="room-host" or mode=="room-guest" then
 -- A game that was bound late keeps the WePlay Online entry: its panel asks the launcher for a restart
 -- (docs/CROSSPLAY-USABILITY-PLAN.md, stage 2). It ticks only while the player has it open.
 local roomTick=roomMenu(G,State,mode)
 return {tick=function()
  if G.weplayLobbyChoice and G.weplayLobbyChoice.active() then G.weplayLobbyChoice.tick() end
  return roomTick()
 end}
end
if mode=="solo" then
 -- Late room binding (docs/OPEN-ROOMS-PLAN.md): a History or Gold game that started
 -- without a room takes the launcher's room handoff when it appears. The
 -- console reads and deletes the handoff file and starts the room runtime; the
 -- original menu scripts are then rebuilt with the game's own return to the
 -- main menu, and this binder starts again in room mode. Never inside a session.
 local nextPoll=0
 -- After a restart the panel opens by itself, but only once the original main menu is the current page.
 local function atMain() return State.currentPageModule==G.require("local.menu.panel.menu.sectionMenus.mainMenu") end
 return {tick=function()
  if G.weplayLobbyChoice then G.weplayLobbyChoice.tick(atMain) end
  if G.Network.SessionIsInSession() then return end
  if G.Game and _G.type(G.Game.GetRunTime)=="function" then
   local now=G.Game.GetRunTime()
   if now<nextPoll then return end
   nextPoll=now+1000
  end
  if G.UI.WriteToConsole("weplay-crossplay-v1:bind-room")=="1" and G.state
   and _G.type(G.state.returnToMainMenu)=="function" then G.state.returnToMainMenu() end
 end}
end
if mode~=expectedMode then return {tick=function()end} end
local function page(name)return G.require("local.menu.panel.menu."..name)end
local Pages={Main=page("sectionMenus.mainMenu"),Browser=page("play.multiplayer.sessionList"),
 Creation=page("play.multiplayer.sessionCreation")}
local function callbacks()return State.actionManager.createCallbacks(State.currentPageModule)end
local actions={
 open_browser=function()callbacks().toSessionList()end,
 can_open_host_creation=function()return Pages.Browser.weplayCanOpenMixedCreation()==true end,
 can_prepare_guest=function()return Pages.Browser.weplayCanPrepareMixedGuest()==true end,
 open_host_creation=function()return Pages.Browser.weplayOpenMixedCreation()end,
 prepare_guest_map=prepare,
 -- This callback reads the native APPLIED settings itself; bootstrap choices
 -- cannot authorize a guest page. It returns true only after original entry.
 open_guest_lobby=present,
}
return route(G,State,Pages,actions)
