-- Lab only: a computer player takes neutral neighbour sectors with the game's own two other ways:
-- coins and garments ("bribe") or clerics ("clerics"). It starts the same quest as a human player's
-- click and pays the same price. One sector quest and one victory point quest at a time, the cheapest first.
-- The game takes GUI.StartQuest only for the player who owns the user interface ("PlayerID not UI owner!"),
-- in the lab the first seat. The other seats need native code. A sector that changes its owner proves
-- nothing by itself (the army may have taken it): the BUY lines also carry the stock of coins.
-- Arguments: game environment, {player name = "bribe" | "clerics" | "both"}, first turn, emit.
local G, wanted, first, emit = ...
local QUESTS = {bribe = {Bribe = true}, clerics = {Proselytism = true}, both = {Bribe = true, Proselytism = true}}
local POINTS = {bribe = {"TradeQuest"}, clerics = {"ScienceQuest"}, both = {"TradeQuest", "ScienceQuest"}}
local NEUTRAL, EVERY, PATIENCE = 13, 150, 9000
local protect = _G.KingfredoProtect
local nextCheck, running, tried, names = first, {}, {}, nil

local function log(turn, player, ...)
    local parts = {...}
    for i, part in ipairs(parts) do parts[i] = tostring(part) end
    emit("debug", "BUY " .. turn .. " " .. player .. " " .. table.concat(parts, " ") .. "\n")
end

local function near(id)
    local found = {}
    for _, name in ipairs({"GetSectorStreetNeighbors", "GetSectorPassages"}) do
        local ok, list = protect(G.Data[name], id)
        if ok and type(list) == "table" then for _, other in ipairs(list) do found[#found + 1] = other end end
    end
    return found
end

-- Sectors beside the player's own ones that no player holds (owner above 8), in a fixed order.
local function border(player)
    local kind, id = G.Buildings.GetCastleOfPlayer(player)
    if not kind or not id then return {} end
    local home = G.Buildings.GetSectorOfBuilding(kind, id)
    local seen, open, found, index = {[home] = true}, {home}, {}, 1
    while index <= #open do
        for _, other in ipairs(near(open[index])) do
            if not seen[other] then
                seen[other] = true
                local owner = G.Data.GetSectorOwner(other)
                if owner == player then open[#open + 1] = other elseif owner > 8 then found[#found + 1] = other end
            end
        end
        index = index + 1
    end
    table.sort(found)
    return found
end

local function total(list)
    local sum = 0
    if type(list) == "table" then for _, amount in pairs(list) do if type(amount) == "number" then sum = sum + amount end end end
    return sum
end

local function text(list)
    local parts = {}
    if type(list) ~= "table" then return tostring(list) end
    for key, amount in pairs(list) do parts[#parts + 1] = tostring(key) .. "=" .. (type(amount) == "table" and "table" or tostring(amount)) end
    table.sort(parts)
    return table.concat(parts, ",")
end

local function stock(player)
    return "coins " .. tostring(G.LogicStats.GetGoodCount(G.Data.Goods.Coin, player))
        .. " garments " .. tostring(G.LogicStats.GetGoodCount(G.Data.Goods.Garment, player))
end

-- The cheapest quest of one kind that the game would start now.
local function choose(turn, player, entry, points)
    local best
    local function wantedQuest(quest)
        local name = tostring(G.Quest.GetName(quest))
        if not points then return entry.quests[name] end
        if not G.Quest.IsVictoryPointQuest(quest) then return false end
        for _, ending in ipairs(entry.points) do if string.sub(name, -#ending) == ending then return true end end
        return false
    end
    for _, sector in ipairs(border(player)) do
        local category, camp = G.Buildings.GetCampOfSector(sector)
        if category and camp then
            for _, quest in ipairs(G.Quest.GetQuestList(camp, player)) do
                if wantedQuest(quest) and (tried[player .. ":" .. quest] or 0) <= turn
                        and G.Quest.IsStartable(quest, category, camp, player, 0, 0) == G.Feedback.Quest.Possible then
                    local goods = G.Quest.GetAdaptedGoodCosts(quest, player, camp)
                    local units = G.Quest.GetAdaptedUnitCosts(quest, player, camp)
                    local price = total(goods) + total(units)
                    if not best or price < best.price then
                        best = {price = price, quest = quest, category = category, camp = camp, sector = sector, goods = goods, units = units}
                    end
                end
            end
        end
    end
    return best
end

return function()
    if G.Network.InNetworkMode() or not G.game.started or not G.Game.InMapMode() then return end
    local turn = G.Game.GetCurrentTurn()
    if turn < nextCheck then return end
    nextCheck = turn + EVERY
    if not names then
        names = {}
        for _, player in ipairs(G.player.getActivePlayers()) do
            local mode = wanted[tostring(G.Game.GetPlayerNameByPlayerID(player))]
            if mode and G.UI.IsAIPlayer(player) and player == G.GUI.GetCurrentPlayer() then names[#names + 1] = {id = player, quests = QUESTS[mode], points = POINTS[mode]} end
        end
        table.sort(names, function(a, b) return a.id < b.id end)
    end
    for _, entry in ipairs(names) do
        local player = entry.id
        for _, slot in ipairs({"sector", "point"}) do
            local key = player .. slot
            local now = running[key]
            if now then
                local owner = G.Data.GetSectorOwner(now.sector)
                local done = G.Quest.GetFulfilledCount(now.quest, player)
                local open = G.Quest.GetQuestInstanceList(now.camp, player, now.quest)
                local state = "fulfilled " .. tostring(done) .. " instances " .. (type(open) == "table" and #open or tostring(open))
                if (type(done) == "number" and done > now.done) or (slot == "sector" and owner ~= NEUTRAL) then
                    log(turn, player, slot, "END", now.name, now.sector, "owner", owner, state, stock(player), "after", turn - now.turn)
                    running[key] = nil
                elseif turn - now.turn > PATIENCE then
                    log(turn, player, slot, "GIVEN UP", now.name, now.sector, state, stock(player))
                    tried[player .. ":" .. now.quest] = turn + PATIENCE
                    running[key] = nil
                elseif type(open) == "table" and #open == 0 then
                    -- Refused (no goods yet) or ended without success: the same click again.
                    now.clicks = now.clicks + 1
                    if turn >= now.look then log(turn, player, slot, "AGAIN", now.name, now.sector, "clicks", now.clicks, state, stock(player)) end
                    if G.Quest.IsStartable(now.quest, now.category, now.camp, player, 0, 0) == G.Feedback.Quest.Possible then
                        G.GUI.StartQuest(now.quest, now.category, now.camp, player, 0, 0)
                    end
                elseif turn >= now.look then
                    log(turn, player, slot, "RUNS", now.name, now.sector, state, stock(player))
                end
                if turn >= now.look then now.look = turn + 900 end
            else
                local best = choose(turn, player, entry, slot == "point")
                if best then
                    G.GUI.StartQuest(best.quest, best.category, best.camp, player, 0, 0)
                    best.name, best.turn, best.look, best.clicks = tostring(G.Quest.GetName(best.quest)), turn, turn + 150, 1
                    best.done = tonumber(G.Quest.GetFulfilledCount(best.quest, player)) or 0
                    running[key] = best
                    log(turn, player, slot, "START", best.name, best.sector, "price", text(best.goods), text(best.units), stock(player))
                end
            end
        end
    end
end
