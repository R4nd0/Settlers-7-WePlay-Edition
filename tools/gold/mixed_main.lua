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
 -- A new menu opens the page the player used last (Game.CacheValue, mainState.lua): after a room that is the session
 -- browser. In a WePlay Online start it lists nothing, and Gold's has no way to WePlay Online (lab run r3,
 -- docs/OPEN-ROOMS-PLAN.md). Only the page this menu began with counts: a player who opens the browser stays there.
 -- The page's own Back, not state.returnToMainMenu(): that one builds the menu again, with the same last page.
 local restored
 local function leaveRestoredBrowser()
  if restored==false or State.currentPageModule==nil then return end
  local browser=G.require("local.menu.panel.menu.play.multiplayer.sessionList")
  local choice=G.weplayLobbyChoice
  if not (choice and choice.onlineStart and choice.onlineStart()) then restored=false;return end
  if State.currentPageModule~=browser then
   -- Not the browser yet: a room that just ended still shows its lobby. From the main menu on it is the player's way.
   if atMain() then restored=false end
   return
  end
  restored=true
  if _G.type(browser.isCreated)=="function" and not browser.isCreated() then return end
  restored=false
  State.actionManager.createCallbacks(browser).toMainMenu()
 end
 return {tick=function()
  local panel=G.weplayLobbyChoice
  if not bound and not G.Network.SessionIsInSession() then
   local due=true
   if G.Game and _G.type(G.Game.GetRunTime)=="function" then
    local now=G.Game.GetRunTime()
    local soon=panel and panel.expecting and panel.expecting()
    if now<nextPoll and not (soon and now>=nextPoll-750) then due=false else nextPoll=now+1000 end
   end
   if due then
    if G.UI.WriteToConsole("weplay-crossplay-v1:bind-room")=="1" then bound=true else leaveRestoredBrowser() end
   end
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
