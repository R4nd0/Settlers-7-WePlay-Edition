-- Bind one routing kernel to this original main-menu lifetime. No game controls
-- or preparation rows are written here. Native jobs execute without pcall.
local G, State, expectedMode, route, prepare, present, roomMenu = ...
if not G.UI or _G.type(G.UI.WriteToConsole)~="function" then return {tick=function()end} end
local mode=G.UI.WriteToConsole("weplay-crossplay-v1:mode")
if mode=="room-host" or mode=="room-guest" then
 -- A game that was bound late keeps the WePlay Online entry: its panel explains and offers the restart
 -- (docs/CROSSPLAY-USABILITY-PLAN.md, stage 2). It ticks only while the player has it open, and after the
 -- routing: nothing in the panel may keep a bound game from its lobby.
 local roomTick=roomMenu(G,State,mode)
 return {tick=function()
  -- The room was left and the game is plain again. Returning to the main menu does not rebuild this menu state
  -- when the player is already on the main menu (chain lab 2026-12-17: the next room's handoff was never asked
  -- for), so this kernel drops itself and the next tick builds the plain one, which takes the next room.
  if roomTick() then
   if State.weplayMixedMenu then State.weplayMixedMenu=nil end
   return
  end
  if G.weplayLobbyChoice and G.weplayLobbyChoice.active() then G.weplayLobbyChoice.tick() end
 end}
end
if mode=="solo" then
 -- Late room binding (docs/OPEN-ROOMS-PLAN.md): a History or Gold game that started
 -- without a room takes the launcher's room handoff when it appears. The
 -- console reads and deletes the handoff file and starts the room runtime; the
 -- original menu scripts are then rebuilt with the game's own return to the
 -- main menu, and this binder starts again in room mode. Never inside a session.
 local nextPoll,bound,panelClosed,returned=0,false,false,false
 -- After a restart the panel opens by itself, but only once the original main menu is the current page.
 local function atMain() return State.currentPageModule==G.require("local.menu.panel.menu.sectionMenus.mainMenu") end
 return {tick=function()
  local panel=G.weplayLobbyChoice
  if not bound and not G.Network.SessionIsInSession() then
   local due=true
   if G.Game and _G.type(G.Game.GetRunTime)=="function" then
    local now=G.Game.GetRunTime()
    if now<nextPoll then due=false else nextPoll=now+1000 end
   end
   if due and G.UI.WriteToConsole("weplay-crossplay-v1:bind-room")=="1" then bound=true end
  end
  if bound then
   -- The game took a room. The panel is closed first, while the menus it was drawn over still exist, and only
   -- once: if closing it fails, the next tick goes on without it. Then the menus are rebuilt.
   if not panelClosed then
    panelClosed=true
    if panel and _G.type(panel.close)=="function" then panel.close() end
   end
   if not returned and G.state and _G.type(G.state.returnToMainMenu)=="function" then
    returned=true
    G.state.returnToMainMenu()
   end
   return
  end
  if panel then panel.tick(atMain) end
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
