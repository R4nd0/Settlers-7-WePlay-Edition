-- Original WePlay global browser. Public data is parsed as data, never loaded
-- as a script. A room switch closes this menu-only game normally before launch.
-- With the WePlay Online panel of the main menu present (tools/gold/mixed_lobby_choice.lua) this button
-- opens that panel: one list, one status line, one behaviour. The list below is the fallback of a package
-- without it. It shows its messages in its own title line (no message box) and skips the launcher's
-- status line and every other line that starts with # (docs/CROSSPLAY-USABILITY-PLAN.md, "Stage 2 design").
local G, Panel, State = ...
local Strings = {title="WePlay Online",refresh="Aktualisieren / Refresh",join="Beitreten / Join",
    empty="Keine offenen Partien / No open games",
    noLauncher="Der WePlay-Launcher laeuft nicht. / The WePlay launcher is not running.",
    stale="Keine aktuelle Partieliste vom Launcher. / No fresh game list from the launcher.",
    notAccepted="Die Anfrage wurde nicht angenommen. Gleich noch einmal versuchen. / The request was not accepted. Try again in a moment.",
    joining="WePlay tritt der Lobby bei. Das Spiel bleibt offen. / WePlay is joining the lobby. The game stays open.",
    create="Lobby erstellen / Create lobby",
    confirm="WePlay tritt der Crossplay-Lobby bei. Fortfahren? / WePlay will join the crossplay lobby. Continue?",
    players="Spieler / players"}
local List = G.require("local.ui.listControl").listControl
local Confirm = G.require("local.ui.confirmDialog")
local create, update, destroy = Panel.create, Panel.update, Panel.destroy
local frame, list, notice, joinButton, confirmation, nonce, revision, lastChange, lastRead, problem, shown
local rows = {}
local mapMode = false
local function nativeVisible(visible)
    local action=visible and G.ui.show or G.ui.hide
    if State.sessionsList then action(State.sessionsList.getMainFrame()) end
    for _,control in _G.ipairs({State.quickMatchButtonID,State.createSessionButtonID,State.joinSessionButtonID}) do action(control) end
end
local function bridge(command) return G.UI.WriteToConsole(command) end
local function hex(value)
    if #value % 2 ~= 0 or value:find("[^0-9a-f]") then return nil end
    return (value:gsub("..",function(pair) return _G.string.char(_G.tonumber(pair,16)) end))
end
local function validID(value) return _G.type(value)=="string" and #value==32 and not value:find("[^0-9a-f]") end
-- The title line doubles as the status line: what is wrong, or what WePlay is doing.
local function say(key)
    local value=key and Strings[key] or Strings.title
    if notice and value~=shown then shown=value;G.label.setContent(notice,{value,true}) end
end
local function read()
    if mapMode then return true end
    local raw = bridge("weplay-directory-read-v1")
    if _G.type(raw)~="string" then problem="noLauncher";return false end
    if #raw>32768 then problem="stale";return false end
    local current, serial, body=raw:match("^weplay%-games%-ui%-v1|([0-9a-f]+)|(%d+)\n(.*)$")
    if not validID(current) or not serial or #serial>10 then problem="stale";return false end
    if current~=nonce or serial~=revision then nonce,revision,lastChange=current,serial,G.Game.GetRunTime() end
    if G.Game.GetRunTime()-lastChange>35000 then problem="stale";return false end
    local parsed={}
    for line in body:gmatch("[^\n]+") do
        -- A line that starts with # is not a lobby (the launcher's status line for the WePlay Online panel).
        if line:sub(1,1)~="#" then
        -- The sixth field is the lobby kind (l = LAN, p = public); a snapshot without it lists public games only.
        local id,state,players,capacity,title,kind=line:match("^([0-9a-f]+)|([ofsin])|([1-4])|([1-4])|([0-9a-f]+)|([lp])$")
        if not id then id,state,players,capacity,title=line:match("^([0-9a-f]+)|([ofsin])|([1-4])|([1-4])|([0-9a-f]+)$") end
        if not validID(id) or not title or #title>384 or #parsed>=128 then problem="stale";return false end
        title=hex(title);players,capacity=_G.tonumber(players),_G.tonumber(capacity)
        if not title or players>capacity then problem="stale";return false end
        local labels={o="Offen / Open",f="Voll / Full",s="Gestartet / Started",i="Andere WePlay-Version / Different WePlay version",
            n="Gerade nicht beitretbar / Not joinable right now"}
        parsed[#parsed+1]={id=id,enabled=state=="o" and players<capacity,
            text=(kind=="l" and "[LAN]   " or kind=="p" and "[Oeffentlich / Public]   " or "")..title:gsub("[{}]","").."   "..players.."/"..capacity.."   "..labels[state]}
        end
    end
    problem=nil
    if list then list.removeAll();for _,row in _G.ipairs(parsed) do list.addItem(row) end end
    rows=parsed
    return true
end
local function close()
    mapMode=false
    if confirmation then confirmation.destroy();confirmation=nil end
    if frame then G.frame.destroy(frame);frame=nil end
    nativeVisible(true)
    list,notice,joinButton=nil,nil,nil;rows={};shown=nil
end
local function join()
    if mapMode then return end
    local row=list and list.getSelectedItemData()
    if not row or not row.enabled or not validID(nonce) or G.Network.SessionIsInSession()
        or not lastChange or G.Game.GetRunTime()-lastChange>35000 then return end
    if confirmation then return end
    local selected,token=row.id,nonce
    confirmation=Confirm.create(Confirm.types.confirmYesNo,Strings.confirm,true,false,nil,nil,function(action)
        local accepted=action.userData
        confirmation.destroy();confirmation=nil
        if not accepted then return end
        if G.Network.SessionIsInSession() or token~=nonce or not lastChange or G.Game.GetRunTime()-lastChange>35000 then return end
        if bridge("weplay-directory-join-v1:"..token..":"..selected)==true then
            -- An adapter that can take a room after it started (bind-room) keeps the game running: the
            -- launcher joins the lobby and the menu scripts return to the main menu in room mode.
            if bridge("weplay-crossplay-v1:late-bound")~=nil and bridge("weplay-crossplay-v1:late-bound")~=false then
                say("joining")
            else G.system.exitApi() end
        else say("notAccepted") end
    end,"WePlay")
end
local function createLobby()
    if not validID(nonce) or G.Network.SessionIsInSession() or not lastChange or G.Game.GetRunTime()-lastChange>35000 then return end
    -- A new lobby has no map: the host picks any map in the game's own browser and closes the room there.
    if bridge("weplay-directory-join-v1:"..nonce..":"..("0"):rep(32))==true then say("joining")
    else say("notAccepted") end
end
local function open()
    if frame or G.Network.SessionIsInSession() then return end
    -- The main menu's WePlay Online panel is the one implementation of this list when the package has it.
    local panel=G.weplayLobbyChoice
    if _G.type(panel)=="table" and _G.type(panel.offered)=="function" and panel.offered() then panel.open();return end
    nativeVisible(false)
    local width,height=G.system.getScreenSize()
    frame=G.frame.create("WePlay global games",State.browserFrame,45,205,width-90,height-340,G.defaultPriorities.todoHint+12)
    local bg=G.image.create(frame,{x=0,y=0},{name="whitepixel",u=0,v=0,w=1,h=1},G.UI.Anchor.Top,G.UI.Anchor.Left,true)
    G.image.setColor(bg,25,22,18,255);G.ui.setSize(bg,width-90,height-340)
    notice=G.label.create(frame,{x=20,y=10},{Strings.title,true},G.font.small,G.UI.Anchor.Top,G.UI.Anchor.Left,width-140)
    list=List.create(frame,{x=20,y=55},width-130,height-470,List.templates.genericListWithBackground,List.itemTemplates.singleTextItemTemplate,function()end)
    local refresh=G.button.create(frame,{x=20,y=height-405},{Strings.refresh,true},G.button.class.optionsButton,function()read()end,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
    G.ui.setSize(refresh,250,45)
    joinButton=G.button.create(frame,{x=285,y=height-405},{Strings.join,true},G.button.class.optionsButton,join,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
    G.ui.setSize(joinButton,220,45)
    local back=G.button.create(frame,{x=520,y=height-405},"Back",G.button.class.optionsButton,close,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
    G.ui.setSize(back,180,45)
    -- A new crossplay lobby of this running game (late-bound adapters only; the launcher asks for consent).
    if bridge("weplay-crossplay-v1:late-bound")~=nil and bridge("weplay-crossplay-v1:late-bound")~=false then
        local create=G.button.create(frame,{x=715,y=height-405},{Strings.create,true},G.button.class.optionsButton,createLobby,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
        G.ui.setSize(create,260,45)
    end
    if not read() then say(problem) end
end
function Panel.create(callbacks)
    create(callbacks)
    local width,height=G.system.getScreenSize()
    local supported=bridge("weplay-directory-read-v1")
    -- A LAN start has no WePlay Online (tools/gold/mixed_lobby_choice.lua, lanStart).
    local panel=G.weplayLobbyChoice
    local lan=_G.type(panel)=="table" and _G.type(panel.lanStart)=="function" and panel.lanStart()
    if supported~=nil and not lan then
        local button=G.button.create(State.browserFrame,{x=335,y=height-230},{Strings.title,true},G.button.class.optionsButton,open,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
        G.ui.setSize(button,230,45)
    end
end
function Panel.update()
    update()
    if not frame then return end
    if G.Network.SessionIsInSession() then close();return end
    local now=G.Game.GetRunTime()
    if not lastRead or now-lastRead>=1000 then
        lastRead=now
        -- Preserve the selected row while refreshing data and translated status.
        local selected=list.getSelectedItemData();local id=selected and selected.id
        local okay=read()
        if not okay then list.removeAll();rows={};say(problem) elseif shown~=Strings.joining then say(nil) end
        if id then for index,row in _G.ipairs(rows) do if row.id==id then list.setSelectedIndex(index-1) end end end
    end
    local selected=list.getSelectedItemData()
    if not mapMode and selected and selected.enabled then G.ui.enable(joinButton) else G.ui.disable(joinButton) end
end
function Panel.destroy() close();destroy() end
