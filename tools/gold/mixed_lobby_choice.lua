-- WePlay Online: the lobby list of a plain start, drawn over the main menu, for every edition. Public data is
-- parsed as data, never loaded as a script. The running game takes the chosen lobby without a restart
-- (bind-room, mixed_main.lua).
-- One status line says what the launcher is doing or why an attempt failed (docs/CROSSPLAY-USABILITY-PLAN.md,
-- "Stage 2 design"): the launcher writes its session state into the snapshot (`#s|state|reason|flags|count`),
-- this panel shows it. No message box, no confirmation, no fixed timer for the join itself.
-- A game that left its room and could unbind it (mixed_main.lua / mixed_room_menu.lua) is a plain game again and
-- this panel works like the first time. In a game that is bound the panel only explains and offers a button:
-- nothing restarts the game but a click on that button.
local G = ...
if not G.UI or _G.type(G.UI.WriteToConsole)~="function" then return end
local CREATE,RESTART,CANCEL=("0"):rep(32),("0"):rep(31).."1",("0"):rep(31).."2"
local LOOK=("0"):rep(31).."4" -- not a click: the list is on the screen, so the launcher keeps it fresh
local RESTART_LOCK="7765706c61793a72657374617274" -- "weplay:restart": the Gold host's restart request (room-lock file)
-- German with its umlauts, as UTF-8 like the game's own menu scripts (mixed_browser.lua does the same).
local T={
e={title="WePlay Online",join="Join",create="Create lobby",cancel="Cancel",back="Back",
 o="Open",f="Full",s="Started",i="Different WePlay version",n="Not joinable right now",lan="[LAN]   ",public="[Public]   ",
 hint="Pick a game and press Join, or create a lobby.",empty="No open games. Create a lobby and friends can join.",
 loading="Loading the game list ...",offline="The game list is not reachable. It is tried again.",
 row_i="Different WePlay version: both players need the same one. Pick another game.",
 row_f="This game is full. Pick another one.",row_s="This match has already started. Pick another one.",
 row_n="The host does not answer right now. Try again in a minute or pick another game.",
 save="save",ai="AI",entry="Play over the Internet: join a lobby or open one. Every edition plays together.",seconds="s",
 noLauncher="The WePlay launcher is not running. Start the game with the launcher.",
 stale="No fresh game list from the launcher. Is the launcher still running?",
 notAccepted="The request was not accepted. Try again in a moment.",
 noAnswer="The launcher does not answer. Is it still running?",
 asking="Asking the launcher ...",cancelling="Cancelling ...",
 s_consent="Checking ...",s_verifying="Checking the game files ...",s_connecting="Looking for a direct connection ...",
 s_asking="Asking the host ...",s_waiting="Joined. The lobby is being prepared ...",s_binding="Room ready. Opening the lobby ...",
 s_in_lobby="Room ready.",stillBound="This game is still tied to its last lobby. A new lobby needs a restart of the game.",
 roomAlive="This game is connected to a lobby; it opens in a moment. Restart only if nothing happens.",
 restart="Restart game",s_cancelling="Cancelling ...",s_closing="The room is being closed ...",
 s_restarting="The game restarts for a new lobby ...",
 s_lan_start="This game was started for LAN. For WePlay Online quit it and press Start S7 in the launcher.",
 onlineStart="Only with the launcher's button Play on LAN. This start is for WePlay Online.",
 restartManual="For another lobby quit the game and start it again with the launcher.",
 r_consent_missing="The Internet connection is not allowed yet. Quit the game, allow it in the launcher (Settings, Network) and start again.",
 r_name_invalid="The player name has special characters. Quit the game and change the name in the launcher.",
 r_name_taken="Another player in this lobby has your name. Quit the game and change the name in the launcher.",
 r_files_changed="The game files do not match this WePlay version. Repair the game in the launcher.",
 r_directory_down="The game list is not reachable. Check the Internet connection and try again.",
 r_directory_full="The game list is full at the moment. Try again in a few minutes.",
 r_lobby_gone="This lobby is no longer available. Pick another game.",r_lobby_full="This lobby is full.",
 r_started="This match has already started. Pick another game.",
 r_no_answer="The host does not answer. Try again in a minute or pick another game.",
 r_host_left="The host closed the lobby.",r_kicked="The host removed you from the lobby.",
 r_connection_lost="The connection to the lobby was lost. Join again.",
 r_overlay_failed="The connection could not be established. Try again.",
 r_game_not_bound="The game did not take the room. Try again.",
 r_restart_needed="This game cannot take another lobby. Quit the game and start it again with the launcher.",
 r_internal="That did not work. Try again. If it happens again, save a support package in the launcher (Help)."},
d={title="WePlay Online",join="Beitreten",create="Lobby erstellen",cancel="Abbrechen",back="Zurück",
 o="Offen",f="Voll",s="Gestartet",i="Andere WePlay-Version",n="Gerade nicht beitretbar",lan="[LAN]   ",public="[Öffentlich]   ",
 hint="Partie wählen und Beitreten drücken, oder eine Lobby erstellen.",empty="Keine offenen Partien. Erstelle eine Lobby, Freunde können beitreten.",
 loading="Die Partieliste wird geladen ...",offline="Die Partieliste ist nicht erreichbar. Es wird weiter versucht.",
 row_i="Andere WePlay-Version: Beide brauchen dieselbe. Eine andere Partie wählen.",
 row_f="Diese Partie ist voll. Eine andere wählen.",row_s="Diese Partie hat schon begonnen. Eine andere wählen.",
 row_n="Der Host antwortet gerade nicht. In einer Minute erneut versuchen oder eine andere Partie wählen.",
 save="Spielstand",ai="KI",entry="Über das Internet spielen: einer Lobby beitreten oder eine eröffnen. Alle Editionen spielen zusammen.",seconds="s",
 noLauncher="Der WePlay-Launcher läuft nicht. Starte das Spiel über den Launcher.",
 stale="Keine aktuelle Partieliste vom Launcher. Läuft der Launcher noch?",
 notAccepted="Die Anfrage wurde nicht angenommen. Gleich noch einmal versuchen.",
 noAnswer="Der Launcher antwortet nicht. Läuft er noch?",
 asking="Der Launcher wird gefragt ...",cancelling="Wird abgebrochen ...",
 s_consent="Prüfung ...",s_verifying="Spieldateien werden geprüft ...",s_connecting="Die direkte Verbindung wird aufgebaut ...",
 s_asking="Der Host wird gefragt ...",s_waiting="Beigetreten. Die Lobby wird vorbereitet ...",s_binding="Raum bereit. Die Lobby wird geöffnet ...",
 s_in_lobby="Raum bereit.",stillBound="Dieses Spiel hängt noch an seiner letzten Lobby. Eine neue Lobby braucht einen Neustart des Spiels.",
 roomAlive="Dieses Spiel ist mit einer Lobby verbunden; sie öffnet sich gleich. Neu starten nur, wenn nichts passiert.",
 restart="Spiel neu starten",s_cancelling="Wird abgebrochen ...",s_closing="Der Raum wird geschlossen ...",
 s_restarting="Das Spiel startet für eine neue Lobby neu ...",
 s_lan_start="Dieses Spiel wurde für LAN gestartet. Für WePlay Online beenden und im Launcher S7 starten wählen.",
 onlineStart="Nur mit dem Launcher-Knopf Im LAN spielen. Dieser Start ist für WePlay Online.",
 restartManual="Für eine weitere Lobby das Spiel beenden und über den Launcher neu starten.",
 r_consent_missing="Die Internetverbindung ist noch nicht erlaubt. Spiel beenden, im Launcher erlauben (Einstellungen, Netzwerk) und neu starten.",
 r_name_invalid="Der Spielername enthält Sonderzeichen. Spiel beenden und den Namen im Launcher ändern.",
 r_name_taken="In dieser Lobby heißt schon jemand so. Spiel beenden und den Namen im Launcher ändern.",
 r_files_changed="Die Spieldateien passen nicht zu dieser WePlay-Version. Das Spiel im Launcher reparieren.",
 r_directory_down="Die Partieliste ist nicht erreichbar. Internetverbindung prüfen und erneut versuchen.",
 r_directory_full="Die Partieliste ist gerade voll. In ein paar Minuten erneut versuchen.",
 r_lobby_gone="Diese Lobby gibt es nicht mehr. Eine andere Partie wählen.",r_lobby_full="Diese Lobby ist voll.",
 r_started="Diese Partie hat schon begonnen. Eine andere wählen.",
 r_no_answer="Der Host antwortet nicht. In einer Minute erneut versuchen oder eine andere Partie wählen.",
 r_host_left="Der Host hat die Lobby geschlossen.",r_kicked="Der Host hat dich aus der Lobby entfernt.",
 r_connection_lost="Die Verbindung zur Lobby ist abgebrochen. Erneut beitreten.",
 r_overlay_failed="Die Verbindung kam nicht zustande. Erneut versuchen.",
 r_game_not_bound="Das Spiel hat den Raum nicht übernommen. Erneut versuchen.",
 r_restart_needed="Dieses Spiel kann keine weitere Lobby aufnehmen. Spiel beenden und über den Launcher neu starten.",
 r_internal="Das hat nicht geklappt. Erneut versuchen. Passiert es wieder, im Launcher unter Hilfe ein Supportpaket speichern."}}
local BUSY={consent=true,verifying=true,asking=true,connecting=true,waiting=true,binding=true}
local frame,list,statusLabel,joinButton,createButton,cancelButton
local nonce,revision,lastChange,lastRead,language,problem,note,pending,shownText
local rows={}
local launcher={state="idle",reason="-",flags="-"}
local boundPanel,restartClicked,exiting,autoDone=false,false,false,false
local autoTries,autoNext=0,0
local enabled={}
local lookAt,lookedAt -- the next look request, and when the last one went out
local keys,lastClick,busySince,busyState -- Enter and Escape, the last click in the list, how long a step lasts
local function bridge(command) return G.UI.WriteToConsole("weplay-crossplay-v1:"..command) end
local function plain() return bridge("mode")=="solo" end
local function lateBound() return bridge("late-bound")=="1" end
-- The main-menu entry: a plain game, and a game that was bound late (its next lobby needs a restart).
local function offered() return plain() or lateBound() end
local function now() return G.Game.GetRunTime() end
-- The language of the game's own menus, else the launcher's (flag d or e); without both, both languages in one short line.
local function gameLanguage()
    local neo=G.require("local.tools.settings").weplayNeoLogistics
    return neo and neo.language and neo.language() or nil
end
local function text(key)
    if language then return T[language][key] end
    if T.d[key]==T.e[key] then return T.e[key] end
    return T.d[key].." / "..T.e[key]
end
local function hex(value)
    if #value%2~=0 or value:find("[^0-9a-f]") then return nil end
    return (value:gsub("..",function(pair) return _G.string.char(_G.tonumber(pair,16)) end))
end
local function validID(value) return _G.type(value)=="string" and #value==32 and not value:find("[^0-9a-f]") end
local function fresh() return lastChange and now()-lastChange<=35000 end
-- "4E4E - Host - Twin Peaks (save, NEO, 1 AI)": the map by the name this game gives it, the rest in this game's words.
local mapNames={}
local function mapName(english)
    if mapNames[english] then return mapNames[english] end
    local found=english
    local setup=G.MapSetup
    for _,source in _G.ipairs({"GetSkirmishMaps","GetScenarioMaps","GetRotRMaps"}) do
        local paths=setup and _G.type(setup[source])=="function" and setup[source]()
        for _,path in _G.ipairs(_G.type(paths)=="table" and paths or {}) do
            local name=_G.type(path)=="string" and path:match("([^\\/]+)$")
            if name and name:gsub("^[sS]%d+_[mM]%d+_",""):gsub("_"," ")==english then
                local data=setup.GetMapDataByFilename(path)
                if _G.type(data)=="table" and _G.type(data.Name)=="string" and _G.type(G.UI.GetTextFromLoca)=="function" then
                    local own=G.UI.GetTextFromLoca(data.Name,nil,G.desktop.frame)
                    if _G.type(own)=="string" and own~="" then found=own end
                end
            end
        end
    end
    mapNames[english]=found
    return found
end
local function titleText(title)
    local start,info=title:match("^(.-) %(([^()]*)%)$")
    if start then
        local parts={}
        for part in info:gmatch("[^,]+") do
            part=part:match("^%s*(.-)%s*$")
            local count=part:match("^([1-3]) AI$")
            if part=="save" then part=text("save") elseif count then part=count.." "..text("ai") elseif part~="NEO" then start=nil;break end
            parts[#parts+1]=part
        end
        info=" (".._G.table.concat(parts,", ")..")"
    end
    if not start then start,info=title,"" end
    local before,map=start:match("^(%x%x%x%x %- .* %- )(.-)$")
    if map then start=before..mapName(map) end
    return start..info
end
-- problem: "none" (no snapshot: the launcher is not running), "stale" (not rewritten for 35 s), "bad" (not a list).
local function read()
    local raw=bridge("directory-read")
    -- History's own directory bridge answers on its original console command (also in a bound process).
    if _G.type(raw)~="string" then raw=G.UI.WriteToConsole("weplay-directory-read-v1") end
    if _G.type(raw)~="string" then problem="none";return false end
    if #raw>32768 then problem="bad";return false end
    local current,serial,body=raw:match("^weplay%-games%-ui%-v1|([0-9a-f]+)|(%d+)\n(.*)$")
    if not validID(current) or not serial or #serial>10 then problem="bad";return false end
    if current~=nonce or serial~=revision then nonce,revision,lastChange=current,serial,now() end
    if not fresh() then problem="stale";return false end
    local parsed,status={},nil
    for line in body:gmatch("[^\n]+") do
        if line:sub(1,1)=="#" then
            -- The launcher's session state. Any other line that starts with # is skipped (later additions).
            local state,reason,flags,count=line:match("^#s|([a-z_]+)|([a-z0-9_%-]+)|([a-z%-]+)|(%d+)$")
            if state and #count<=10 then status={state=state,reason=reason,flags=flags,count=count} end
        else
            -- The sixth field is the lobby kind (l = LAN, p = public); a snapshot without it lists public games only.
            local id,state,players,capacity,title,kind=line:match("^([0-9a-f]+)|([ofsin])|([1-4])|([1-4])|([0-9a-f]+)|([lp])$")
            if not id then id,state,players,capacity,title=line:match("^([0-9a-f]+)|([ofsin])|([1-4])|([1-4])|([0-9a-f]+)$") end
            if not validID(id) or not title or #title>384 or #parsed>=128 then problem="bad";return false end
            title=hex(title);players,capacity=_G.tonumber(players),_G.tonumber(capacity)
            if not title or players>capacity then problem="bad";return false end
            parsed[#parsed+1]={id=id,state=state,kind=kind,title=title:gsub("[{}]",""),players=players,capacity=capacity,
                enabled=state=="o" and players<capacity}
        end
    end
    launcher=status or {state="idle",reason="-",flags="-"}
    language=gameLanguage() or launcher.flags:find("d",1,true) and "d" or launcher.flags:find("e",1,true) and "e" or language
    for _,row in _G.ipairs(parsed) do
        row.text=(row.kind=="l" and text("lan") or row.kind=="p" and text("public") or "")..titleText(row.title).."   "..row.players.."/"..row.capacity.."   "..text(row.state)
    end
    rows=parsed;problem=nil
    return true
end
local filled -- the rows the list shows now (id and text of each row): an unchanged snapshot does not redraw the list
local function fill()
    if not list then return end
    local key={}
    for index,row in _G.ipairs(rows) do key[index]=row.id..":"..row.text end
    key=_G.table.concat(key,"\n")
    -- Redrawing the list on every read (once per second, four times while a join is under way) made it flicker.
    if key==filled then return end
    filled=key
    local selected=list.getSelectedItemData();local id=selected and selected.id
    list.removeAll()
    for index,row in _G.ipairs(rows) do
        list.addItem(row)
        if row.id==id then list.setSelectedIndex(index) end
    end
end
local function close()
    -- The panel is gone before its frame is destroyed: if the engine refuses the destroy (a frame the menu
    -- rebuild already took), the panel is still closed and never ticks again.
    local old=frame
    frame=nil
    list,statusLabel,joinButton,createButton,cancelButton=nil,nil,nil,nil,nil
    rows={};enabled={};shownText=nil;pending=nil;note=nil;boundPanel=false;filled=nil
    lastClick,busySince,busyState=nil,nil,nil
    lookAt,lookedAt=nil,nil
    if keys then keys.destroy();keys=nil end
    if old then G.frame.destroy(old) end
end
-- One request file for everything: <nonce>:<id>. The adapter creates it only when the nonce is the snapshot's.
local function send(id)
    if not validID(nonce) or not fresh() then return false end
    if bridge("directory-join:"..nonce..":"..id)=="1" then return true end
    if G.UI.WriteToConsole("weplay-directory-join-v1:"..nonce..":"..id)==true then return true end
    -- A bound Gold host has no join command left; its lock command carries the restart request.
    return id==RESTART and bridge("room-lock:"..nonce..":2:"..RESTART_LOCK)=="1"
end
local function request(id,kind)
    note=nil
    if send(id) then pending={kind=kind,count=launcher.count,state=launcher.state,reason=launcher.reason,since=now()}
    elseif lookedAt and now()-lookedAt<3000 then
        -- The launcher has not taken this panel's own look request yet, and there is one file for all: the click waits.
        pending={kind=kind,count=launcher.count,state=launcher.state,reason=launcher.reason,since=now(),id=id}
    else note="notAccepted" end
end
local function look(time)
    if pending or boundPanel or problem or (lookAt and time<lookAt) then return end
    if launcher.state~="idle" and launcher.state~="failed" then return end
    if send(LOOK) then lookAt,lookedAt=time+45000,time else lookAt=time+3000 end
end
local function busy() return BUSY[launcher.state]==true end
-- Create and Join work from idle and after a failure, never while a request or an attempt is in progress.
local function ready()
    return not problem and not pending and not boundPanel and not G.Network.SessionIsInSession()
        and (launcher.state=="idle" or launcher.state=="failed")
end
local function join()
    local row=list and list.getSelectedItemData()
    if not row or not row.enabled or not ready() then return end
    request(row.id,"join")
end
-- A second click on the same row within half a second joins it (method 1: the mouse).
local function clicked(index,row,_,_,method)
    if method~=1 or not row then return end
    local time=now()
    if lastClick and lastClick.id==row.id and time-lastClick.time<=500 then lastClick=nil;join()
    else lastClick={id=row.id,time=time} end
end
local function createLobby()
    -- A new lobby has no map: the host picks any map in the game's own browser and closes the room there.
    if ready() then request(CREATE,"create") end
end
-- The only way this panel restarts the game: a click on its Restart button in a game that is bound.
local function restartGame()
    if not boundPanel or problem or pending or launcher.state=="restarting" then return end
    request(RESTART,"restart")
    restartClicked=pending~=nil
end
local function cancel()
    if not boundPanel and (busy() or (pending and pending.kind~="cancel")) then request(CANCEL,"cancel") end
end
local function back()
    -- Leaving the panel ends an attempt in progress: the game is never bound behind the player's back.
    if not boundPanel and (busy() or (pending and pending.kind~="cancel")) then send(CANCEL) end
    close()
end
local function statusText()
    if boundPanel then
        if launcher.state=="restarting" or (pending and pending.kind=="restart") then return text("s_restarting") end
        -- No channel to the launcher from this game (a bound Gold guest), or the request was refused.
        if problem or note then return text("restartManual") end
        if launcher.state=="failed" then return text("r_"..launcher.reason) or text("r_internal") end
        -- The room is alive on the launcher's side: the game is on its way into the lobby.
        if launcher.state=="in_lobby" or launcher.state=="binding" then return text("roomAlive") end
        return text("stillBound")
    end
    if problem=="none" then return text("noLauncher") end
    if problem then return text("stale") end
    if pending then return text(pending.kind=="cancel" and "cancelling" or "asking") end
    if launcher.state=="failed" then return text("r_"..launcher.reason) or text("r_internal") end
    if launcher.state~="idle" then
        local line=text("s_"..launcher.state) or text("s_consent")
        -- A step that takes longer says that it is still running.
        if busySince and now()-busySince>=10000 then line=line.." ".._G.math.floor((now()-busySince)/1000).." "..text("seconds") end
        return line
    end
    if note then return text(note) end
    local row=list and list.getSelectedItemData()
    if row and not row.enabled then return text("row_"..(row.state=="o" and "f" or row.state)) end
    if #rows>0 then return text("hint") end
    return text(launcher.flags:find("x",1,true) and "offline" or launcher.flags:find("l",1,true) and "loading" or "empty")
end
local function set(control,value)
    if not control or enabled[control]==value then return end
    enabled[control]=value
    if value then G.ui.enable(control) else G.ui.disable(control) end
end
local function show()
    if not frame then return end
    local value=statusText()
    if value~=shownText then shownText=value;G.label.setContent(statusLabel,{value,true}) end
    if boundPanel then
        -- In a bound game the second button is Restart; nothing else can be asked for.
        set(joinButton,false)
        set(createButton,not problem and not pending and launcher.state~="restarting")
        set(cancelButton,false)
        return
    end
    local selected=list.getSelectedItemData()
    set(joinButton,ready() and selected~=nil and selected.enabled==true)
    set(createButton,ready())
    set(cancelButton,busy() or (pending~=nil and pending.kind~="cancel"))
end
local function open()
    if frame or G.Network.SessionIsInSession() then return end
    local solo=plain()
    if not solo and not lateBound() then return end
    boundPanel=not solo
    read()
    local List=G.require("local.ui.listControl").listControl
    local width,height=G.system.getScreenSize()
    frame=G.frame.create("WePlay lobby choice",G.desktop.frame,45,205,width-90,height-340,G.defaultPriorities.confirmDialog+10)
    local bg=G.image.create(frame,{x=0,y=0},{name="whitepixel",u=0,v=0,w=1,h=1},G.UI.Anchor.Top,G.UI.Anchor.Left,true)
    G.image.setColor(bg,25,22,18,255);G.ui.setSize(bg,width-90,height-340)
    G.label.create(frame,{x=20,y=10},{text("title"),true},G.font.small,G.UI.Anchor.Top,G.UI.Anchor.Left,width-140)
    list=List.create(frame,{x=20,y=55},width-130,height-520,List.templates.genericListWithBackground,List.itemTemplates.singleTextItemTemplate,clicked)
    -- The one status line: what is happening, or why it failed.
    statusLabel=G.label.create(frame,{x=20,y=height-458},{"",true},G.font.small,G.UI.Anchor.Top,G.UI.Anchor.Left,width-140)
    local y=height-405
    joinButton=G.button.create(frame,{x=20,y=y},{text("join"),true},G.button.class.optionsButton,join,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
    G.ui.setSize(joinButton,220,45)
    createButton=G.button.create(frame,{x=255,y=y},{text(boundPanel and "restart" or "create"),true},G.button.class.optionsButton,
        boundPanel and restartGame or createLobby,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
    G.ui.setSize(createButton,260,45)
    cancelButton=G.button.create(frame,{x=530,y=y},{text("cancel"),true},G.button.class.optionsButton,cancel,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
    G.ui.setSize(cancelButton,200,45)
    local backButton=G.button.create(frame,{x=745,y=y},{text("back"),true},G.button.class.optionsButton,back,nil,G.UI.Anchor.Top,G.UI.Anchor.Left)
    G.ui.setSize(backButton,170,45)
    -- Enter joins the chosen game, Escape goes back, like the game's own dialogs.
    local forms,types=G.require("local.ui.formManager"),G.GUI and G.GUI.EventType
    if forms and forms.create and types then
        keys=forms.create(frame,{[types.OnActionConfirm]={func=function() if not boundPanel then join() end end,param=nil},
            [types.OnActionCancel]={func=back,param=nil}},true,true,forms.priorities.confirmDialog)
    end
    fill();lastRead=now();show()
end
-- The launcher starts S7 either for WePlay Online or for LAN (its state lan_start). The main menu offers only the
-- entry of that start; the other one stays visible, is greyed out and says why. Without a snapshot (the launcher is
-- not there, or it has not written one yet) neither is taken away.
local startKind,kindRead
local hinted={}
local function kind()
    local time=now()
    if not frame and (not kindRead or time-kindRead>=1000) then
        kindRead=time
        if read() then startKind=launcher.state=="lan_start" and "lan" or "online" end
    end
    return startKind
end
local function entry(name,on,reason)
    local dialog=G.fancyDialog
    local owner=dialog and dialog[1]
    local button=owner and owner.buttons and owner.buttons[name]
    if not button then return end
    dialog.setButtonState(1,name,on)
    -- The original hint of a disabled entry ("not available offline") would be wrong here.
    if reason and hinted[button.id]~=reason then
        hinted[button.id]=reason
        G.ui.callback.mouseIn(button.id,dialog.mouseInCB,1,text(reason))
    elseif not reason then hinted[button.id]=nil end
end
-- Called by the main menu whenever it refreshes its entries (hud.lua, setOnlineStatus).
local function menuEntries(online)
    local start=kind()
    entry("Multiplayer",online and start~="online",online and start=="online" and "onlineStart" or nil)
    entry("WePlay Online",start~="lan",start=="lan" and "s_lan_start" or nil)
end
-- After a restart the launcher asks the panel to open by itself (flag a), once, on the main menu of a plain game.
local function autoOpen(atMain)
    if autoDone then return end
    if G.Network.SessionIsInSession() then return end
    local time=now()
    if time<autoNext then return end
    autoNext=time+1000;autoTries=autoTries+1
    if not plain() or autoTries>120 then autoDone=true;return end
    if atMain and not atMain() then return end
    if not read() then return end
    autoDone=true
    if launcher.flags:find("a",1,true) then open() end
end
-- Called from the main-menu tick (mixed_main.lua).
local function tick(atMain)
    if not frame then autoOpen(atMain);return end
    if G.Network.SessionIsInSession() then close();return end
    -- The game took the room: the lobby follows, the panel is done.
    if not boundPanel and not plain() then close();return end
    local time=now()
    -- Once per second; four times per second while something is in progress.
    if not lastRead or time-lastRead>=((pending or busy()) and 250 or 1000) then
        lastRead=time
        if read() then fill() elseif filled~="" then list.removeAll();rows={};filled="" end
    end
    if pending and pending.id then
        if send(pending.id) then pending.id=nil
        elseif time-pending.since>4000 then pending=nil;note="notAccepted" end
    end
    look(time)
    if launcher.state~=busyState then busyState,busySince=launcher.state,busy() and time or nil end
    if pending then
        if launcher.count~=pending.count then
            -- The launcher took the request (its count changed): from now on its state is the answer. The state
            -- of before the click may still stand for a moment; it is not shown as the answer.
            pending.taken=pending.taken or time
            if launcher.state~=pending.state or launcher.reason~=pending.reason or time-pending.taken>=600 then pending=nil end
        elseif pending.kind~="cancel" and time-pending.since>10000 then
            pending=nil;note="noAnswer"
        end
    end
    if launcher.state=="restarting" then
        -- The launcher agreed to the restart this panel's button asked for: the game exits, once.
        if boundPanel and restartClicked and not exiting then exiting=true;show();G.system.exitApi();return end
    elseif not (pending and pending.kind=="restart") then
        -- No restart is under way (any more): a later click on the button works again.
        exiting=false;restartClicked=false
    end
    show()
end
G.weplayLobbyChoice={entryHint=function() language=gameLanguage() or language;return text("entry") end,open=open,tick=tick,close=close,available=plain,offered=offered,active=function() return frame~=nil end,
    expecting=function() return frame~=nil and busy() end, -- a room may come any moment
    menuEntries=menuEntries,lanStart=function() return kind()=="lan" end,onlineStart=function() return kind()=="online" end}
