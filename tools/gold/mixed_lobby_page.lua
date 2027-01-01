-- The host and join page of a WePlay room, both editions (docs/OPEN-ROOMS-PLAN.md, "Lab run r3").
-- 1. The original draws its rows only on its own lobby events and stops at the first value that is missing. The room
--    writes some values without such an event (a CPU's profile and team arrive after "seat 2 is a CPU"), so a page drawn
--    in between stayed half built, without a Ready button. The rows are drawn again whenever the room differs from them.
-- 2. In a LAN lobby a seat is taken the moment a player joins. Here the host gives the seat first and the player appears
--    in it a moment later; until then the original page would still put a CPU on it. Such a seat cannot be changed.
-- 3. The lobby of a loaded save: the match takes seats and teams from the save, the game's lobby shows those of the map.
--    The page shows what is in the save, the percent of it that has arrived, and why a START did not begin.
-- 4. What a WePlay room adds to the lobby: the entry in the lobby list, who joined and who is not ready, the START that
--    closes the room first, NEO-Logistics, and the end of the room. The same script and the same words in both editions.
local G,Panel,getState=...
local EVERY=250
local create,update,destroy,rows=Panel.create,Panel.update,Panel.destroy,Panel.updatePlayerSlots
local drawn,last,told,progress,progressText
local function query(name) return G.UI.WriteToConsole("weplay-crossplay-v1:"..name) end
local function room()
    local mode=query("mode")
    return (mode=="room-host" or mode=="room-guest") and G.Network.SessionIsInSession()==true
end
-- "1": the host may change this seat, "0": it belongs to a player. Asking with room-seat-edit also keeps the next
-- player away from the seat for a moment, until the change is visible in the lobby.
local function free(slot,name)
    if _G.type(slot)~="number" or not G.Network.IsHost() or not room() then return true end
    return query(name..":".._G.string.format("%d",slot))~="0"
end
local snapshot,joined
local function picture()
    local N,values=G.Network,{}
    for slot=1,N.GetNbPlayerSlots() do
        local state=N.GetPlayerSlotState(slot)
        values[#values+1]=_G.tostring(state)
        values[#values+1]=_G.tostring(N.GetPlayerNameForNetworkSlot(slot))
        for _,read in _G.ipairs({N.GetPlayerColor,N.GetTeamID,N.GetStartPosition,N.GetPlayerPortraitID,N.GetPlayerSlotReadyState}) do
            values[#values+1]=_G.tostring(read(slot))
        end
    end
    values[#values+1]=_G.tostring(N.GetLocalPlayerSlot())
    local roster=query("room-saved-roster")
    values[#values+1]=_G.tostring(roster)
    if _G.type(roster)=="string" and roster~="" then values[#values+1]=_G.table.concat(joined(snapshot()),",") end
    return _G.table.concat(values,"|")
end
if not G.Network.weplaySeats then
    G.Network.weplaySeats=true
    for _,name in _G.ipairs({"SetPlayerSlotState","SetAIPlayerProfileID"}) do
        local original=G.Network[name]
        G.Network[name]=function(slot,...)
            if free(slot,"room-seat-edit") then return original(slot,...) end
        end
    end
    -- A CPU whose profile is still on its way has no portrait number yet: the first portrait until it is there.
    local portrait=G.iconFactory.getPlayerPortraitIcon
    G.iconFactory.getPlayerPortraitIcon=function(index,key) return portrait(index or 1,key) end
end
-- The original only moves within the texture an image already has and stops when it is another one. The WePlay computer
-- players bring their own portrait texture; such a seat drawn while the page was being built left the page half built.
if not G.image.weplayTextures then
    G.image.weplayTextures=true
    local map=G.image.setMappingTexture
    G.image.setMappingTexture=function(id,texture)
        if not texture then return end -- no value yet: the picture stays until it is there
        local widget=G.ui.widgetList[id]
        if widget and widget.texture~=texture.name then
            G.image.setTexture(id,texture)
            widget.texture=texture.name
            return
        end
        return map(id,texture)
    end
end
local function neo() return G.require("local.tools.settings").weplayNeoLogistics end
local function text(german,english) return neo().text(german,english) end
local function saved()
    local raw,seats=query("room-saved-roster"),nil
    if _G.type(raw)~="string" then return end
    for slot,kind,team,name in raw:gmatch("(%d):([HCN]):(%d):(%x*)") do
        seats=seats or {}
        name=name:gsub("..",function(pair) return _G.string.char(_G.tonumber(pair,16)) end)
        seats[_G.tonumber(slot)]={kind=kind,team=_G.tonumber(team),name=(name:gsub("[{}]",""))}
    end
    return seats
end
function snapshot()
    local raw=query("directory-read")
    -- History's own directory bridge answers on its original console command.
    if _G.type(raw)~="string" then raw=G.UI.WriteToConsole("weplay-directory-read-v1") end
    return _G.type(raw)=="string" and #raw<=32768 and raw or nil
end
function joined(raw)
    local line=raw and raw:match("\n#m|([0-9a-f,]*)\n")
    local names={}
    for value in (line or ""):gmatch("[0-9a-f]+") do
        if #value%2==0 and #names<8 then
            local name=value:gsub("..",function(pair) return _G.string.char(_G.tonumber(pair,16)) end)
            names[#names+1]=(name:gsub("[{}]",""))
        end
    end
    return names
end
local function show(id,value) if id then G.ui.show(id,value) end end
local function list(control) if control then G.ui.show(control.getMainFrame(),false) end end
local function write(slot,label,font,text)
    if slot[label] then
        G.label.setContent(slot[label],{G.misc.shortenTranslatedText(font,text,slot.nameLabelSize),true})
    end
end
-- The picture of a computer player of the save. The save names only the player; the list of the computer players has its
-- portrait. currentPortraitID is the original's own note of what the row shows: with it a later player gets his own picture.
local function computerPortrait(slot,name)
    if not slot.playerPortraitID then return false end
    for _,player in _G.ipairs(G.MapSetup.GetAINamesListSorted()) do
        if player.name==name and player.portraitIndex then
            slot.currentPortraitID=player.portraitIndex
            G.image.setMappingTexture(slot.playerPortraitID,
                G.iconFactory.getPlayerPortraitIcon(player.portraitIndex,G.iconFactory.textureKeys.large))
            return true
        end
    end
    return false
end
-- Drawn over the original's rows. Until the save is there a guest still sits in its own lobby (seat 1): nothing to show.
local function savedRows(State)
    if not State or not State.slots or not room() then return end
    if query("mode")=="room-guest" and G.Network.GetLocalPlayerSlot()<2 then return end
    local seats=saved()
    if not seats then return end
    local N=G.Network
    local states=N.Services.SessionConfig.PlayerSlotState
    local present={}
    for _,name in _G.ipairs(joined(snapshot())) do present[name]=true end
    for number,slot in _G.ipairs(State.slots) do
        local seat=seats[number]
        if seat and slot.nameLabelID then
            local state=N.GetPlayerSlotState(number)
            local name=G.player.getPlayerNameForNetworkSlot(number,state)[1]
            local here=state==states.Human and name~=nil and name~=""
            if not here then
                local label,kind
                local portrait=seat.kind=="C" and computerPortrait(slot,seat.name)
                if seat.kind=="H" then
                    label=seat.name~="" and seat.name or text("Spieler","Player")
                    kind=present[label] and text("Spieler aus dem Spielstand, beigetreten","Player from the save, joined")
                        or text("Platz aus dem Spielstand, wartet auf einen Spieler","Seat from the save, waiting for a player")
                elseif seat.kind=="C" then
                    label=seat.name~="" and seat.name or "Computer"
                    kind=text("Computerspieler aus dem Spielstand","Computer player from the save")
                else
                    label,kind=text("Leerer Platz","Empty seat"),text("Im Spielstand nicht besetzt","Not played in the save")
                end
                write(slot,"nameLabelID",G.font.default,label)
                write(slot,"relationLabelID",G.font.buttonSmall,kind)
                show(slot.playerPortraitID,portrait);show(slot.playerPortraitClipID,portrait)
                show(slot.colorImageID,false)
                show(slot.readyImageID,false);show(slot.readyBracketImageID,false)
            end
            local plays=seat.kind~="N" and seat.team>0
            show(slot.teamImageID,plays);show(slot.teamBracketImageID,plays);show(slot.teamBackgroundImageID,plays)
            if plays then
                G.image.setMappingTexture(slot.teamImageID,{name="gui_icons_02",u=(seat.team-1)*48,v=993,w=48,h=23})
            end
            -- Nothing of a save can be chosen here: no lists, no start position, no "Open" or "Against computer".
            list(slot.teamListID);list(slot.colorListID);list(slot.startPositionListID)
            show(slot.startPositionImageID,false);show(slot.startPositionBracketImageID,false);show(slot.startPositionBackgroundImageID,false)
            for _,id in _G.pairs(slot.slotDestinationButtonID or {}) do show(id,false) end
        end
    end
end
local NOTICES={
    left={"WePlay: Ein Mitspieler ist vor dem Spielstart gegangen.","WePlay: A player left before the match began."},
    again={"WePlay: Die Partie hat nicht begonnen: Die Einstellungen der Spieler stimmten nicht überein. Sie werden neu abgeglichen, danach geht START wieder.",
        "WePlay: The match did not begin: the settings of the players did not match. They are being compared again, then START works again."},
    settings={"WePlay: START muss noch warten: Die Einstellungen der Spieler stimmen noch nicht überein. Bleibt es dabei, die Lobby neu öffnen.",
        "WePlay: START has to wait: the settings of the players do not match yet. If this stays so, open the lobby again."}}
local function notice(State)
    local raw=query("room-notice")
    if _G.type(raw)~="string" or raw=="" or raw==told or not State.chatOutput then return end
    local words=NOTICES[raw:match("^%d+:(%a+)$")]
    if words then State.chatOutput.addChatMsg(text(words[1],words[2])) end
    told=raw
end
local function transfer(State)
    local percent=_G.tonumber(query("room-saved-progress") or nil)
    local line=percent and text("Spielstand wird übertragen: ","Transferring the saved game: ")..percent.." %" or ""
    if progress~=State.frame then
        if line=="" then return end
        progress,progressText=State.frame,""
        State.weplayProgressID=G.label.create(State.frame,{x=75,y=188},{"",true},G.font.small,G.UI.Anchor.Top,G.UI.Anchor.Left,480)
    end
    if line~=progressText then progressText=line;G.label.setContent(State.weplayProgressID,{line,true}) end
end
-- The room. MODE is fixed for the life of this menu: binding and leaving a room rebuild the menus.
local MODE=query("mode")
local ROOM=MODE=="host" or MODE=="guest" or MODE=="room-host" or MODE=="room-guest"
local GUEST=MODE=="room-guest"
-- Open room (docs/OPEN-ROOMS-PLAN.md): it stays open for everyone until the host presses START. As soon as the host sits here
-- with its map, the game reports that map: only then is the lobby listed, so nobody joins a lobby without a map. START closes
-- the room for the people present; once the launcher reports it closed (flag `c`), the original START is replayed as soon as
-- everyone is ready. While somebody is not, the button opens the room again. No message boxes: every state is a chat line.
local HOST=MODE=="room-host" and _G.tostring(query("late-bound"))=="1"
local MAP,PLACES,OPEN,INFO,RULES="weplay:map:","weplay:places:","weplay:open:","weplay:info:","weplay:rules:" -- online_session.*_ANNOUNCE
local CLOSE_WAIT=10000 -- the launcher closes or opens the room within a moment; otherwise the click can be repeated
local START="{shadow}{color:#FFFFFFFF}"
local locked,pending,click,closingSince,reopeningSince,probed,again=false
local announced,placesTold,infoTold,sentAt,lastPump=false
local rulesTold
local note,noteUntil,shown,candidate
local sent,neoTold,ended,lastEnd,reopenShown={}
local group,item,syncing,defaultAsked
local function now() return G.Game.GetRunTime() end
local function past(since,wait) local time=now();return time-since>=wait or time<since end
local function flag(raw,letter) -- nil: the launcher says nothing (no snapshot is no answer)
    local flags=raw and raw:match("\n#s|[^|\n]*|[^|\n]*|([a-z%-]*)|")
    if flags then return flags:find(letter,1,true)~=nil end
end
-- The one request file for the launcher: the host's map as the lock itself, or with a prefix in front as a report.
local function send(raw,prefix)
    local nonce=raw and raw:match("^weplay%-games%-ui%-v1|([0-9a-f]+)|")
    if not nonce or #nonce~=32 then return false end
    local map,players=G.Network.GetMap(),G.Network.GetNbPlayerSlots()
    if _G.type(map)~="string" or #map<1 or #map+#prefix>255 or _G.type(players)~="number" or players<2 or players>8 then return false end
    local request=nonce..":"..players..":"..(prefix..map):gsub(".",function(c) return ("%02x"):format(c:byte()) end)
    local taken=query("room-lock:"..request)=="1" or G.UI.WriteToConsole("weplay-room-lock-v1:"..request)==true
    if taken then sentAt=now() end
    return taken
end
-- Who sits here: the names that are not ready, computer players, free seats, seats for people (taken or free).
local function seats()
    local N,missing,computers,open,people=G.Network,{},0,0,0
    local states,me=N.Services.SessionConfig.PlayerSlotState,N.GetLocalPlayerSlot()
    for slot=1,N.GetNbPlayerSlots() do
        local state=N.GetPlayerSlotState(slot)
        if state==states.CPU then computers=computers+1
        elseif state==states.Human or state==states.Open then
            local name=state==states.Human and G.player.getPlayerNameForNetworkSlot(slot,state)[1] or ""
            people=people+1
            if name=="" then open=open+1
            elseif slot~=me and not N.GetPlayerSlotReadyState(slot) then missing[#missing+1]=(name:gsub("[{}]","")) end
        end
    end
    return missing,computers,open,people
end
-- One local chat line for each distinct text, posted when it changes. The lobby chat exists only once the game created its
-- room; until then the text is tried again.
local function say(key,line)
    if sent[key]==line then return true end
    local State=getState()
    local output=State and State.chatOutput
    if not output then return false end
    output.addChatMsg(line)
    sent[key]=line
    return true
end
local function title(State,line)
    if State.titleLabelID and State.weplayTitle~=line then State.weplayTitle=line;G.label.setContent(State.titleLabelID,{line,true}) end
end
-- The lobby of a save: the original shows a guest's seat and Ready only at START, the room knows both. nil: no save here.
local function savedLine(names)
    if not saved() then return end
    local state,seats=query("room-saved-state"),_G.tonumber(query("room-saved-seats") or nil)
    if seats and #names<seats then return text(". Es fehlen noch Mitspieler aus dem Spielstand.",". Players of the save are still missing."),false end
    if state=="ready-verified" then return text(". Alle sind bereit, START startet das Spiel.",". Everyone is ready, START starts the game."),true end
    if state=="streams-verified" then return text(". Der Spielstand ist bei allen, es sind noch nicht alle bereit.",". Everyone has the save, not everyone is ready yet."),false end
    return text(". Der Spielstand wird übertragen.",". The save is being sent."),false
end
local function status(raw)
    local names=joined(raw)
    if #names<2 then
        if flag(raw,"q") then
            return text("WePlay: Die Partieliste ist nicht erreichbar oder voll. Mitspieler sehen diese Lobby gerade nicht. Es wird weiter versucht.",
                "WePlay: The game list cannot be reached or is full. Players do not see this lobby at the moment. It is tried again.")
        end
        if announced and flag(raw,"p") then return text("WePlay: In der Liste. Warte auf Mitspieler.","WePlay: listed. Waiting for players to join.") end
        return text("WePlay: Die Lobby wird in die Liste gestellt ...","WePlay: the lobby is being listed ...")
    end
    local missing,_,open,people=seats()
    local line=text("WePlay: Beigetreten ","WePlay: joined ").._G.table.concat(names,", ").." ("..#names.."/"..G.Network.GetNbPlayerSlots()..")"
    local savedState=savedLine(names)
    if savedState then return line..savedState end
    -- The launcher names a player as soon as it is accepted, a moment before it has its seat here.
    if people-open<#names then return line..text(". Die Lobby öffnet sich gerade beim neuen Mitspieler.",". The lobby is opening for the new player.") end
    if #missing==0 then return line..text(". Alle sind bereit, START startet das Spiel.",". Everyone is ready, START starts the game.") end
    return line..text(". Noch nicht bereit: ",". Not ready yet: ").._G.table.concat(missing,", ")
        ..text(". START schließt den Raum und wartet dann.",". START closes the room and then waits.")
end
local function waitingLine(raw)
    local state,ready=savedLine(joined(raw))
    if state and not ready then return text("WePlay: Raum geschlossen","WePlay: room closed")..state end
    local missing=seats()
    if #missing==0 then return text("WePlay: Raum geschlossen. Das Spiel startet gleich.","WePlay: room closed. The game starts in a moment.") end
    return text("WePlay: Raum geschlossen. Das Spiel startet, sobald alle bereit sind. Es fehlt noch: ",
        "WePlay: room closed. The game starts as soon as everyone is ready. Still missing: ").._G.table.concat(missing,", ")..
        text(". Der Knopf öffnet den Raum wieder.",". The button opens the room again.")
end
local function showRoom(raw,line)
    -- A value that changes back at once (a seat being settled) is not worth a line: it has to stand for two looks.
    if not line then
        if note then line=note
        else
            line=pending and not closingSince and waitingLine(raw) or status(raw)
            if line~=candidate then candidate=line;return end
        end
    end
    if line~=shown and say("room",line) then shown=line end
end
local function tell(raw,line,wait)
    note,noteUntil=line,wait and now()+wait or nil
    showRoom(raw,line)
end
local function startLabel(State,reopen)
    if reopen==reopenShown then return end
    reopenShown=reopen
    G.button.setContent(State.startButton,reopen and {START..text("RAUM ÖFFNEN","REOPEN ROOM"),true} or START.."START")
end
local function opened()
    locked,pending,click,closingSince,reopeningSince,probed=false,false,nil,nil,nil,nil
    if Panel.weplayRoomReopened then Panel.weplayRoomReopened() end
end
local function closeRoom(callback,arguments)
    local raw=snapshot()
    if #joined(raw)<2 then
        local _,_,open=seats()
        again=nil
        if open>0 then tell(raw,text("WePlay: Noch ist niemand beigetreten.","WePlay: nobody has joined yet."),4000)
        else tell(raw,text("WePlay: Hier braucht es mindestens einen Mitspieler. Einen Platz öffnen, oder allein über Einzelspieler spielen.",
            "WePlay: this needs at least one other player. Open a seat, or play alone through Singleplayer."),7000) end
    elseif send(raw,"") then
        locked,pending,closingSince,click,again=true,true,now(),{callback,arguments},nil
        tell(raw,text("WePlay: Der Raum wird geschlossen ...","WePlay: closing the room ..."))
    elseif sentAt and not past(sentAt,3000) then
        again={callback,arguments} -- the launcher still reads the last report: the click counts a moment later
        tell(raw,text("WePlay: Der Raum wird geschlossen ...","WePlay: closing the room ..."))
    else
        again=nil
        tell(raw,text("WePlay: Der Raum kann nicht geschlossen werden. Lobby verlassen und neu erstellen.",
            "WePlay: the room cannot be closed. Leave the lobby and create a new one."),4000)
    end
end
local function startClicked(callback,...)
    if ended or again then return end
    if not locked then return closeRoom(callback,{...}) end
    if not pending then return callback(...) end -- closed, and the original did not begin: its own START again
    if not reopenShown or reopeningSince then return end
    local raw=snapshot()
    if send(raw,OPEN) then
        reopeningSince=now()
        tell(raw,text("WePlay: Der Raum wird wieder geöffnet ...","WePlay: opening the room again ..."))
    else tell(raw,text("WePlay: Das ging gerade nicht. Gleich noch einmal drücken.","WePlay: that did not work just now. Press again in a moment."),4000) end
end
-- Twice a second: at most one report to the launcher (it is repeated until the launcher took it), and the room line.
local function pump()
    if lastPump and not past(lastPump,500) then return end
    lastPump=now()
    local raw=snapshot()
    if again and not locked then return closeRoom(again[1],again[2]) end
    if not locked then
        local _,computers,_,people=seats()
        -- A save is for the people who played it; a computer player or a closed seat is no seat for a guest.
        local places=_G.tonumber(query("room-saved-seats") or nil) or people
        local info=(saved() and "s" or "")..(G.UI.WriteToConsole("weplay-crossplay-neo-v1:selection")=="1" and "n" or "")
            ..":".._G.math.min(computers,7)
        -- A Map Forge variant goes first: the launcher sends its file to every guest before the guest loads the map.
        local rules=not announced and G.Network.GetMapForgeTemplateName()
        if _G.type(rules)=="string" and rules~="" and not rulesTold then
            rulesTold=send(raw,RULES..rules:gsub(".",function(c) return ("%02x"):format(c:byte()) end)..":")
        elseif not announced then announced=send(raw,MAP)
        elseif places~=placesTold then if send(raw,PLACES..places..":") then placesTold=places end
        elseif info~=infoTold then if send(raw,INFO..info..":") then infoTold=info end end
    elseif not closingSince and flag(raw,"c")==false then
        -- The host asked for it, or a guest left between START and the match: open for everyone again, START starts anew.
        opened()
        tell(raw,text("WePlay: Der Raum ist wieder offen. START startet erneut.","WePlay: the room is open again. START starts anew."),6000)
    elseif reopeningSince and past(reopeningSince,CLOSE_WAIT) then
        reopeningSince=nil
        tell(raw,text("WePlay: Der Raum konnte nicht geöffnet werden.","WePlay: the room could not be opened."),4000)
    end
    if noteUntil and now()>=noteUntil then note,noteUntil=nil,nil end
    showRoom(raw)
end
-- Every frame: the START button of an open room, and the replay of the original click in a closed one.
local function drive(State)
    if closingSince then
        local raw=snapshot()
        if flag(raw,"c") then closingSince,note,noteUntil,probed=nil,nil,nil,nil
        elseif past(closingSince,CLOSE_WAIT) then
            -- Not closed: the room stays open and START can be pressed again.
            locked,pending,closingSince,click=false,false,nil,nil
            tell(raw,text("WePlay: Der Raum konnte nicht geschlossen werden. START erneut drücken.",
                "WePlay: the room could not be closed. Press START again."),4000)
        end
    end
    if not State.startButton then return end
    if not locked then
        startLabel(State,false)
        G.ui.enable(State.startButton,true) -- the original lights it only when everyone is ready; this one closes the room first
    elseif pending and not closingSince then
        local missing=seats()
        if #missing>0 or reopeningSince then
            startLabel(State,true)
            G.ui.enable(State.startButton,not reopeningSince)
            probed=nil
        elseif probed and G.ui.isEnabled(State.startButton) then
            local original=click
            pending,click=false,nil
            original[1](_G.unpack(original[2]))
        elseif not probed or past(probed,500) then
            -- The original page decides whether START is allowed; it looks only at its own events.
            startLabel(State,false)
            probed=now()
            Panel.updatePlayerSlots()
        end
    end
end
-- A room that ended (adapter "room-end"): the title and one chat line say so for host and guest; START and Ready stay off.
local function roomEnd(State)
    if not lastEnd or past(lastEnd,500) then
        lastEnd=now()
        local kind=query("room-end")
        ended=kind=="late" or kind=="room" or kind=="lobby"
    end
    if not ended then return end
    title(State,text("Raum beendet. Zurück drücken.","Room ended. Press Back."))
    say("end",text("WePlay: Der Raum wurde beendet (Verbindung oder Abgleich der Einstellungen fehlgeschlagen). Zurück drücken, dann über WePlay Online erneut beitreten oder eine neue Lobby erstellen.",
        "WePlay: the room ended (connection or settings check failed). Press Back, then join again or create a new lobby through WePlay Online."))
    if State.startButton then G.ui.enable(State.startButton,false) end
    for _,slot in _G.ipairs(State.slots or {}) do
        if slot.readyButtonID then G.ui.enable(slot.readyButtonID,false) end
    end
end
-- A guest waits on the host page of its own local session until the room has a seat for it: nothing there is the real lobby.
local function joining(State)
    if not GUEST or not State or not State.startButton then return end
    if not ended then
        title(State,text("Beitritt zur Lobby ...","Joining the lobby ..."))
        say("join",text("WePlay: Du trittst der Lobby bei. Die Plätze erscheinen gleich.","WePlay: joining the lobby. The seats appear in a moment."))
    end
    show(State.startButton,false);show(State.startButtonOrnamentID,false)
    for _,slot in _G.ipairs(State.slots or {}) do show(slot.frame,false) end
end
-- Every join, Ready and START compares the settings again for a moment: tell that once, later only a real change.
local function neoLine()
    local value=neo().networkState()
    local settled=value=="0" or value=="1"
    if value==neoTold or not settled and neoTold~=nil then return end
    local line=value=="1" and text("NEO-Logistik: AN","NEO-Logistics: ON") or value=="0" and text("NEO-Logistik: AUS","NEO-Logistics: OFF")
        or text("NEO-Logistik: Einstellungen werden abgeglichen","NEO-Logistics: settings are being compared")
    if say("neo",line) then neoTold=settled and value or "" end
end
-- NEO-Logistics of a room is chosen here, in both editions. The adapter decides whether it can still be changed.
local function neoQuery(name) return G.UI.WriteToConsole("weplay-crossplay-neo-v1:"..name) end
local function neoChange(_,checked)
    if syncing or not G.Network.IsHost() or _G.type(checked)~="boolean" then return false end
    return neoQuery("stage:"..(checked and "1" or "0"))=="1"
end
local function neoRefresh()
    if not group then return end
    local value,selectable=neoQuery("selection"),neoQuery("selectable")=="1"
    if value~="0" and value~="1" and selectable and G.Network.IsHost() and not defaultAsked then
        defaultAsked=true
        neoQuery("stage:0")
        value=neoQuery("selection")
    end
    syncing=true
    group.setSelectedItem(item,value=="1")
    syncing=false
    G.ui.enable(group.getWidget(item),selectable and (value=="0" or value=="1") and G.Network.IsHost() and neoQuery("capabilities")=="NEO-FIFO-INTENT-1")
end
local function neoBox(State)
    local Options=G.require("local.ui.optionsGroup")
    local width,height=G.system.getScreenSize()
    group=Options.create(State.frame,{x=width-380,y=height-350},330,60,nil,G.font.small,Options.groupType.checkBoxGroup,
        Options.arrangeOrder.heightFirst,1,Options.buttonPlacement.toLeft,neoChange)
    item=group.addItem(text("NEO-Logistik","NEO-Logistics"),
        text("Waren werden nach dem Alter der Aufträge gebracht; einzelne Aufträge lassen sich vorziehen. Gilt für alle Spieler dieser Partie.",
            "Goods are delivered by the age of the orders; single orders can be put first. Applies to every player of this match."))
    neoRefresh()
end
-- Lab automation uses the same action as the visible checkbox.
local selectNEO=Panel.weplaySelectNEO
function Panel.weplaySelectNEO(value)
    if not group then return selectNEO~=nil and selectNEO(value) end
    if not G.ui.isEnabled(group.getWidget(item)) or _G.type(value)~="boolean" then return false end
    local okay=neoChange(item,value)
    neoRefresh()
    return okay
end
local function forget()
    locked,pending,click,closingSince,reopeningSince,probed,again=false,false,nil,nil,nil,nil,nil
    announced,infoTold,sentAt,lastPump=false,nil,nil,nil
    rulesTold=nil
    note,noteUntil,shown,candidate=nil,nil,nil,nil
    sent,neoTold,ended,lastEnd,reopenShown={},nil,nil,nil,false
    group,item,syncing,defaultAsked=nil,nil,nil,nil
end
function Panel.create(...)
    local button=G.button and G.button.create
    if HOST then
        G.button.create=function(frame,position,label,class,callback,...)
            local id
            local wrapped=callback
            if _G.type(callback)=="function" then
                wrapped=function(...)
                    local State=getState()
                    if State and id and State.startButton==id and G.Network.IsHost() then return startClicked(callback,...) end
                    return callback(...)
                end
            end
            id=button(frame,position,label,class,wrapped,...)
            return id
        end
    end
    create(...)
    if HOST then G.button.create=button end
    local State=getState()
    if not ROOM or not State or not State.frame then return end
    forget()
    State.weplayTitle=nil
    if MODE=="room-host" and State.startButton then neoBox(State) end
    if HOST and G.Network.IsHost() then
        -- A new room starts with every seat for people and no save, NEO-Logistics or computer player; a page built again reports.
        infoTold=not placesTold and ":0" or nil
        placesTold=placesTold and -1 or G.Network.GetNbPlayerSlots()
        pump()
    end
    joining(State)
end
function Panel.destroy(...)
    if ROOM then forget() end
    return destroy(...)
end
function Panel.updatePlayerSlots(...)
    drawn=nil -- stays so when the original stops half way: the next look draws the rows again
    local current=room() and picture() or nil
    rows(...)
    savedRows(getState())
    joining(getState())
    drawn=current
end
function Panel.update(...)
    update(...)
    local State=getState()
    if not State or not State.frame or State.supressUpdates==true or not State.slots then return end
    if ROOM then
        roomEnd(State)
        if HOST and not ended and G.Network.IsHost() then drive(State);pump() end
    end
    local time=now()
    if last and time>=last and time-last<EVERY then return end
    last=time
    if ROOM and not ended then neoRefresh();neoLine() end
    if not room() then return end
    notice(State)
    transfer(State)
    if State.aiChooserFrame and State.currentChoosenAISlot and not free(State.currentChoosenAISlot,"room-seat-taken") then
        G.ui.hide(State.aiChooserFrame,true)
        State.currentChoosenAISlot=nil
    end
    if picture()~=drawn then Panel.updatePlayerSlots() end
end
