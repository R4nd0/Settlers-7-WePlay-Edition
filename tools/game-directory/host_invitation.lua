-- Original WePlay replacement for the unavailable Ubisoft invitation overlay.
-- Only a nonce and mode cross this bridge. Room credentials stay in the launcher.
local G = ...
-- Room lock (docs/OPEN-ROOMS-PLAN.md): in a room that opened with open seats this button closes them instead and
-- reports the host's map and its player count.
local function lockRoom()
    local raw=G.UI.WriteToConsole("weplay-directory-read-v1")
    local nonce=_G.type(raw)=="string" and raw:match("^weplay%-games%-ui%-v1|([0-9a-f]+)|") or nil
    if not nonce or #nonce~=32 then
        G.ui.messageBox("WePlay","Raum kann nicht geschlossen werden. / The room cannot be closed.")
        return
    end
    local map,players=G.Network.GetMap(),G.Network.GetNbPlayerSlots()
    if _G.type(map)~="string" or #map<1 or #map>255 or _G.type(players)~="number" or players<2 or players>4 then
        G.ui.messageBox("WePlay","Bitte zuerst eine Karte waehlen. / Choose a map first.")
        return
    end
    local mapHex=map:gsub(".",function(c) return ("%02x"):format(c:byte()) end)
    local Confirm=G.require("local.ui.confirmDialog")
    local dialog
    dialog=Confirm.create(Confirm.types.confirmYesNo,
        "Freie Plaetze schliessen und mit den anwesenden Spielern starten? Danach kann niemand mehr beitreten. / Close the open seats and play with the players present? Nobody can join afterwards.",
        true,false,nil,nil,function(action)
            local accepted=action.userData
            dialog.destroy()
            if not accepted then return end
            local ok=G.UI.WriteToConsole("weplay-room-lock-v1:"..nonce..":"..players..":"..mapHex)==true
            G.ui.messageBox("WePlay",ok and "Raum wird geschlossen. / Closing the room."
                or "Raum kann nicht geschlossen werden. / The room cannot be closed.")
        end,"WePlay")
end
return function()
    if G.UI.WriteToConsole("weplay-crossplay-v1:mode")=="room-host" then
        local late=G.UI.WriteToConsole("weplay-crossplay-v1:late-bound")
        if late~=nil and late~=false and late~="0" then lockRoom();return end
    end
    local raw=G.UI.WriteToConsole("weplay-invitation-read-v1")
    local nonce,mode
    if _G.type(raw)=="string" and #raw<=96 then
        nonce,mode=raw:match("^weplay%-invitation%-ui%-v1|([0-9a-f]+)|([a-z]+)\n$")
    end
    if not nonce or #nonce~=32 then
        G.ui.messageBox("WePlay","Einladung im WePlay-Launcher teilen. / Share the invitation in the WePlay launcher.")
    elseif mode=="lan" then
        G.ui.messageBox("WePlay","Mitspieler waehlen LAN im WePlay-Launcher und treten dieser Partie bei. / Other players choose LAN in WePlay and join this game.")
    elseif mode=="guest" then
        G.ui.messageBox("WePlay","Bitte den Raum-Host um eine Einladung bitten. / Ask the room host to share an invitation.")
    elseif mode=="private" or mode=="public" then
        if G.UI.WriteToConsole("weplay-invitation-open-v1:"..nonce)~=true then
            G.ui.messageBox("WePlay","Einladung im WePlay-Launcher oeffnen. / Open the invitation in the WePlay launcher.")
        end
    else
        G.ui.messageBox("WePlay","Einladungen sind hier nicht verfuegbar. / Invitations are unavailable here.")
    end
end
