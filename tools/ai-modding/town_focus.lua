-- Lab only: make every AI value the map's town sectors (victory point sectors)
-- higher. No AI took them in the tournament (8 of 19 matches, mostly late).
-- AI.SetSectorScriptValueMultiplier(player, sector, factor) sets a factor on
-- the sector value in the AI's own sector table; it accepts AI players only.
-- Runs once, shortly after the map has started.
local G, sectors, factor = ...
local done = false

return function()
    if done or G.Network.InNetworkMode() or not G.game.started or not G.Game.InMapMode() then return end
    if G.Game.GetCurrentTurn() < 50 then return end
    done = true
    local set, players = 0, 0
    for _, player in ipairs(G.player.getActivePlayers()) do
        if G.UI.IsAIPlayer(player) then
            players = players + 1
            for _, sector in ipairs(sectors) do
                G.AI.SetSectorScriptValueMultiplier(player, sector, factor)
                set = set + 1
            end
        end
    end
    _G.KingfredoEmit("debug", "town focus x" .. tostring(factor) .. " on " .. #sectors .. " sectors for "
        .. players .. " AIs (" .. set .. " calls)\n")
end
