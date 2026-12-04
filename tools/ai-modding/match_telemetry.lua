-- Economy telemetry for every AI in the offline four-bot match. Read-only:
-- it queries the same LogicStats, Technology and Trade data as the game's
-- statistics screens and appends CSV rows to its own report file.
--
-- Rows (first field is the kind, second the simulation turn):
--   player,turn,team,player_id,name
--   goods,turn,team,good,stock,produced_round,produced_last_round,lost_round,stored_rounds
--   tech,turn,slot,technology,status,player_id      (on every status or owner change)
--   trade,turn,slot,name,owner_id                   (on every owner change)
--   expedition,turn,team,slot                       (on every change; -1 = none)
--   error,turn,section,message                      (first failure per section)
local G, reportName, sampleTurns = ...
local teams
local nextSample = 0
local goods
local techState, tradeState, expeditionState = {}, {}, {}
local failed = {}

local function csv(value)
    local text = tostring(value)
    if text:find('[,"\r\n]') then text = '"' .. text:gsub('"', '""') .. '"' end
    return text
end

local function row(lines, values)
    local fields = {}
    for i, value in ipairs(values) do fields[i] = csv(value) end
    lines[#lines + 1] = table.concat(fields, ",")
end

local function guarded(lines, turn, section, body)
    if failed[section] then return end
    local ok, message = pcall(body)
    if not ok then
        failed[section] = true
        row(lines, {"error", turn, section, tostring(message)})
    end
end

local function goodList()
    local list = {}
    for name, id in pairs(G.Data.Goods) do
        if type(id) == "number" and id ~= 0 then list[#list + 1] = {name = name, id = id} end
    end
    table.sort(list, function(a, b) return a.name < b.name end)
    return list
end

local function discoverTeams(lines, turn)
    local byTeam = {}
    for _, id in ipairs(G.player.getActivePlayers()) do
        byTeam[G.player.getTeamAffiliation(id)] = id
    end
    for team = 1, 4 do
        local id = byTeam[team]
        if id then row(lines, {"player", turn, team, id, tostring(G.Game.GetPlayerNameByPlayerID(id))}) end
    end
    return byTeam
end

local function sampleGoods(lines, turn)
    local stats = G.LogicStats
    local rounds = stats.GetNumberOfStoredRounds()
    for team = 1, 4 do
        local player = teams[team]
        if player then
            for _, good in ipairs(goods) do
                local stock = stats.GetGoodCount(good.id, player)
                local produced = stats.GetProductionCount(good.id, player, 0)
                local previous = rounds > 1 and stats.GetProductionCount(good.id, player, -1) or 0
                local lost = stats.GetGoodLoss(good.id, player, 0)
                if stock ~= 0 or produced ~= 0 or previous ~= 0 or lost ~= 0 then
                    row(lines, {"goods", turn, team, good.name, stock, produced, previous, lost, rounds})
                end
            end
        end
    end
end

local function technologyName(slot)
    local static = slot.technologyStatic
    if static and static.name then return static.name end
    if static and static.type then return G.infoData.TechnologiesToKey(static.type) end
    return "unknown"
end

local function sampleTechnologies(lines, turn)
    local names = {}
    for name, value in pairs(G.ELTech.TechnologyStatus) do names[value] = name end
    for key, slot in pairs(G.Technology.GetSlots(teams[1] or 1)) do
        if not slot.monastary and slot.technologyDynamic then
            local dynamic = slot.technologyDynamic
            local state = tostring(dynamic.status) .. ":" .. tostring(dynamic.player)
            if techState[key] ~= state then
                techState[key] = state
                local status = names[dynamic.status] or dynamic.status
                row(lines, {"tech", turn, key, tostring(technologyName(slot)), tostring(status), dynamic.player or 0})
            end
        end
    end
end

local function sampleTrade(lines, turn)
    for key, slot in pairs(G.Trade.GetSlots()) do
        local owner = G.Trade.GetSlotOwner(key)
        if tradeState[key] ~= owner then
            tradeState[key] = owner
            local name = slot.tradeStatic and slot.tradeStatic.name or key
            row(lines, {"trade", turn, key, tostring(name), owner or 0})
        end
    end
    for team = 1, 4 do
        local player = teams[team]
        if player then
            local slot = G.Trade.GetCurrentExpeditionSlot(player)
            if not slot or slot >= 256 then slot = -1 end
            if expeditionState[team] ~= slot then
                expeditionState[team] = slot
                row(lines, {"expedition", turn, team, slot})
            end
        end
    end
end

return function()
    if G.Network.InNetworkMode() or not G.game.started or not G.Game.InMapMode() then return end
    local turn = G.Game.GetCurrentTurn()
    if turn < nextSample then return end
    nextSample = turn + sampleTurns
    local lines = {}
    if not teams or next(teams) == nil then
        teams = {}
        guarded(lines, turn, "players", function() teams = discoverTeams(lines, turn) end)
    end
    if not goods then guarded(lines, turn, "goods-list", function() goods = goodList() end) end
    if goods then guarded(lines, turn, "goods", function() sampleGoods(lines, turn) end) end
    guarded(lines, turn, "tech", function() sampleTechnologies(lines, turn) end)
    guarded(lines, turn, "trade", function() sampleTrade(lines, turn) end)
    if #lines > 0 then G.Game.WriteToFile(reportName, table.concat(lines, "\n") .. "\n", true) end
end
