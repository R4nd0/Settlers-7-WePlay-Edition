-- Local half of the WePlay team coordinator: once the map runs, send the team
-- roster (player, team, ...) to the global state through the game's own
-- local->global command channel. Every client in a multiplayer session sends
-- the same roster; the global handler keeps the first one. It is sent three
-- times, 200 turn updates apart, in case the global handler registers late.
local G = ...
local SENDS, GAP = 3, 200
local sent, waited = 0, 0

return function()
    if sent >= SENDS or not G.game.started or not G.Game.InMapMode() then return end
    if sent > 0 then
        waited = waited + 1
        if waited < GAP then return end
    end
    waited = 0
    sent = sent + 1
    local ids = {}
    for _, id in ipairs(G.player.getActivePlayers()) do ids[#ids + 1] = id end
    table.sort(ids)
    local args = {}
    for _, id in ipairs(ids) do
        args[#args + 1] = id
        args[#args + 1] = G.player.getTeamAffiliation(id)
    end
    _G.LinkGlobalFunc("WePlay.TeamRoster")(unpack(args))
    _G.KingfredoEmit("debug", "team roster sent (" .. sent .. "): " .. table.concat(args, ",") .. "\n")
end
