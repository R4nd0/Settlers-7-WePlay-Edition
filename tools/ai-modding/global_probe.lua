-- Lab only: inspect the global (simulation) Lua state, once, so the team
-- coordinator can be written against the API that runs in lockstep on every
-- client. Returns the per-turn hook.
-- Probe 1 (December 6) stopped the simulation at turn 1 without an error in
-- the debug stream; it called Game.GetCurrentTurn() every turn. The hook now
-- counts its own calls. Probe 2 listed the API (see docs/ai/WEPLAY-AIS.md).
-- Probe 3: players, teams and AI profiles as the global state sees them. Its
-- first run crashed the game natively (access violation) inside one of the
-- calls; each result is now emitted before the next call.
local emit = ...
local calls = 0
local done = false

local function dump(value, depth, seen)
    if type(value) ~= "table" then return tostring(value) end
    if depth <= 0 or seen[value] then return "{...}" end
    seen[value] = true
    local keys = {}
    local key = next(value)
    while key ~= nil do
        keys[#keys + 1] = key
        key = next(value, key)
    end
    table.sort(keys, function(a, b) return tostring(a) < tostring(b) end)
    local out = {}
    for i, k in ipairs(keys) do
        if i > 40 then out[#out + 1] = "..." break end
        out[#out + 1] = tostring(k) .. "=" .. dump(value[k], depth - 1, seen)
    end
    return "{" .. table.concat(out, ", ") .. "}"
end

local function try(label, fn, ...)
    local ok, a, b = _G.KingfredoProtect(fn, ...)
    return label .. " -> " .. (ok and (dump(a, 3, {}) .. (b ~= nil and (" | " .. dump(b, 3, {})) or "")) or ("error " .. tostring(a)))
end

return function()
    calls = calls + 1
    if done or calls < 600 then return end
    done = true
    local L, D = _G.LogicStats, _G.Data
    local lines = setmetatable({}, {__newindex = function(_, _, line) emit("debug", line .. "\n") end})
    emit("debug", "global probe 3 after " .. calls .. " turn calls\n")
    local B, AI = _G.Buildings, _G.AI
    -- Probe 4: castles, sectors from the castle, VP sectors and holders, AI goals.
    -- GetSectorOwner crashed natively for an unknown sector id (probe 3).
    -- Probe 5: AI profile names (WePlay identity), teams via VP, goals.
    local N = _G.Profiles_AINames
    lines[#lines + 1] = "ExposeGlobalFunc " .. type(_G.ExposeGlobalFunc) .. " coop " .. try("GetCoopMode", _G.Game.GetCoopMode)
    for player = 1, 4 do
        lines[#lines + 1] = try("AIFolder(" .. player .. ")", N.GetAIProfileFolderName, player)
        lines[#lines + 1] = try("AIName(" .. player .. ")", N.GetAIProfileDisplayName, player)
        lines[#lines + 1] = try("VPofPlayer(" .. player .. ")", L.GetVictoryPointsOfPlayer, player)
        lines[#lines + 1] = try("VPofTeam(" .. player .. ")", L.GetVictoryPointsOfTeam, player)
        lines[#lines + 1] = try("PlayerStateForVP(" .. player .. ")", L.GetPlayerStateForVP, player)
        for kind = 0, 2 do
            lines[#lines + 1] = try("AI.GetGoals(" .. player .. "," .. kind .. ")", AI.GetGoals, player, kind)
        end
    end
    lines[#lines + 1] = try("ComparePlayerVPRanks(1,2)", L.ComparePlayerVPRanks, 1, 2)
    local castleSector = {}
    for player = 1, 4 do
        local ok, kind, castle = _G.KingfredoProtect(B.GetCastleOfPlayer, player)
        if ok and castle then
            lines[#lines + 1] = try("GetSectorOfBuilding(11," .. castle .. ")", B.GetSectorOfBuilding, kind, castle)
            local ok2, sector = _G.KingfredoProtect(B.GetSectorOfBuilding, kind, castle)
            if ok2 and type(sector) == "number" then castleSector[player] = sector end
        end
    end
    local first = castleSector[1]
    if first then
        lines[#lines + 1] = try("GetSectorOwner(" .. first .. ")", D.GetSectorOwner, first)
        lines[#lines + 1] = try("GetSectorStreetNeighbors(" .. first .. ")", D.GetSectorStreetNeighbors, first)
        lines[#lines + 1] = try("GetSectorPassages(" .. first .. ")", D.GetSectorPassages, first)
        lines[#lines + 1] = try("AI.GetConquerValue(1," .. first .. ")", AI.GetConquerValue, 1, first)
        lines[#lines + 1] = try("AI.GetMilitaryValue(1," .. first .. ")", AI.GetMilitaryValue, 1, first)
        lines[#lines + 1] = try("AI.GetMilitaryThread(1," .. first .. ")", AI.GetMilitaryThread, 1, first)
    end
    local ok, ids = _G.KingfredoProtect(L.GetVictoryPointIDs)
    if ok and type(ids) == "table" and ids[1] then
        for n = 1, 3 do
            local id = ids[n]
            if id then
                lines[#lines + 1] = try("GetTypeVP(" .. id .. ")", L.GetTypeVP, id)
                lines[#lines + 1] = try("GetProfileIDVP(" .. id .. ")", L.GetProfileIDVP, id)
                lines[#lines + 1] = try("GetPlayersWhoObtainedVictoryPoint(" .. id .. ")", L.GetPlayersWhoObtainedVictoryPoint, id)
            end
        end
    end
    for player = 1, 4 do
        local okg, goals = _G.KingfredoProtect(AI.GetGoals, player, 0)
        if okg and type(goals) == "table" then
            local n = 0
            for _, goal in pairs(goals) do
                n = n + 1
                if n > 3 then break end
                lines[#lines + 1] = try("AI.GetGoalDetails(" .. player .. "," .. tostring(goal) .. ")", AI.GetGoalDetails, player, goal)
            end
        end
    end
    lines[#lines + 1] = try("Game.GetCurrentMapData()", _G.Game.GetCurrentMapData)
    emit("debug", "global probe 3 done\n")
end
