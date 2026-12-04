-- This offline diagnostic can issue commands only as the selected AI player.
local G = ...
local groups = {"CoalMinersHut", "IronMinersHut", "GoldMinersHut"}
local lastCheck = -100

local function manageGroup(group, player, modes)
    local staffed = {}
    for _, mine in pairs(G.village.getBuildings(group, player)) do
        local category, id = mine.category, mine.id
        if category == 13 then  -- the stock workshop entity category
            local mode = G.Data.GetProductionMode(category, id)
            local workers = G.Buildings.GetSettlers(category, id)
            if mode ~= modes.Idle and next(workers) then
                staffed[#staffed + 1] = {
                    category = category,
                    id = id,
                    mode = mode,
                    missing = G.Buildings.GetWorkshopResourceMissing(category, id),
                }
            end
        end
    end
    table.sort(staffed, function(a, b)
        if a.missing ~= b.missing then return a.missing end
        local aWorking, bWorking = a.mode == modes.Geologist, b.mode == modes.Geologist
        if aWorking ~= bWorking then return aWorking end
        return a.id < b.id
    end)
    -- With an odd number of staffed mines, keep one available for prospecting.
    local quota = math.ceil(#staffed / 2)
    for index, mine in ipairs(staffed) do
        if index <= quota and (mine.missing or mine.mode == modes.Geologist) then
            if mine.mode ~= modes.Geologist and
                    G.Data.GetProductionModeFeedback(mine.category, mine.id, modes.Geologist)
                    ~= G.Feedback.ProductionMode.BlueprintRequired then
                G.GUI.SetProductionMode(mine.category, mine.id, modes.Geologist)
            end
        elseif mine.mode == modes.Geologist then
            G.GUI.SetProductionMode(mine.category, mine.id, modes.Always)
        end
    end
end

return function()
    if G.Network.InNetworkMode() or not G.game.started or not G.Game.InMapMode() then return end
    local turn = G.Game.GetCurrentTurn()
    if turn >= lastCheck and turn - lastCheck < 100 then return end
    lastCheck = turn
    local player = G.GUI.GetCurrentPlayer()
    if not G.UI.IsAIPlayer(player) or G.Game.GetPlayerNameByPlayerID(player) ~= "Kingfredo"
            or G.Game.GetPlayerPortraitByPlayerID(player) ~= 22 then return end
    for _, name in ipairs(groups) do
        manageGroup(G.Data.Groups[name], player, G.Data.BuildingProductionModes)
    end
end
