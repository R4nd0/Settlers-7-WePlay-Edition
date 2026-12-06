-- WePlay team coordinator: runs in the global (simulation) Lua state, which
-- every client executes in lockstep, so all of its decisions are identical on
-- every machine. Rules that keep it multiplayer safe:
--  * read simulation state only (no local UI, no clocks, no random numbers);
--  * never call Game.GetCurrentTurn() here (it stalled the simulation in the
--    first probe) - the hook counts its own calls instead;
--  * query sector ids only when they were discovered from castles and street
--    neighbours (Data.GetSectorOwner crashed natively for an unknown id);
--  * iterate sorted arrays, never pairs() where the order matters.
-- Teams are not readable in this state (Game.GetTeamAffiliation is local
-- only). Each client's local script sends the roster once through the game's
-- own local->global command channel (LinkGlobalFunc -> ExposeGlobalFunc); the
-- first valid roster wins, later identical copies are ignored. Without a
-- roster the coordinator stays idle.
-- Lever: AI.SetSectorScriptValueMultiplier(player, sector, factor) on WePlay
-- AIs only:
--  * a neutral sector that two WePlay teammates border goes to the one with
--    more adjacent land (lower player id on ties); the other one leaves it;
--  * the whole team pushes against one focus enemy (most victory points, then
--    most shared border, then lowest id);
--  * victory point sectors are raised for every WePlay AI that borders them.
local emit = ... or function() end

local PERIOD = 200          -- hook calls (simulation turns) between steps
local START = 300           -- first step after this many calls
local HIGH, LOW = 3, 0.3
local MAX_SECTORS = 400
local PREFIXES = {
    {"Kingfredo", "Kingfredo"}, {"Queen", "Queen Marry X"}, {"HighpriestFab", "Highpriest Fab"},
    {"LadyUte", "Lady Ute"}, {"LordGeorge", "Lord George II"},
}

local protect = _G.KingfredoProtect or function(fn, ...) return true, fn(...) end
local L, D, B, AI = _G.LogicStats, _G.Data, _G.Buildings, _G.AI

local calls = 0
local teamOf = nil          -- player -> team, from the roster command
local weplay = nil          -- sorted WePlay players, player -> character name
local character = {}
local sectors = nil         -- sorted discovered sector ids
local neighbours = {}       -- sector -> sorted neighbour ids
local vpSectors = {}        -- sector -> true
local applied = {}          -- player -> sector -> factor last set
local steps = 0

local function call(fn, ...)
    local ok, a, b = protect(fn, ...)
    if ok then return a, b end
    return nil
end

local function sortedNumbers(list)
    local out = {}
    if type(list) == "table" then
        for _, value in ipairs(list) do
            if type(value) == "number" then out[#out + 1] = value end
        end
    end
    table.sort(out)
    return out
end

-- Roster command: flat list player, team, player, team, ... The registry that
-- defines ExposeGlobalFunc loads after globalState.lua, so the handler is
-- registered on the first hook call where it exists.
local registered = false
local function onRoster(...)
    if teamOf then return end
    local args, roster, count = {...}, {}, 0
    for i = 1, #args - 1, 2 do
        local player, team = tonumber(args[i]), tonumber(args[i + 1])
        if not player or not team or player < 1 or player > 8 then
            emit("debug", "coordinator roster rejected at call " .. calls .. "\n")
            return
        end
        roster[player] = team
        count = count + 1
    end
    if count < 2 then return end
    teamOf = roster
    emit("debug", "coordinator roster received at call " .. calls .. "\n")
end

local function register()
    if registered or type(_G.ExposeGlobalFunc) ~= "function" then return end
    registered = true
    _G.ExposeGlobalFunc("WePlay.TeamRoster", onRoster)
    emit("debug", "coordinator listening at call " .. calls .. "\n")
end

local function identify()
    local players = sortedNumbers(call(L.GetActivePlayers))
    weplay = {}
    for _, player in ipairs(players) do
        local goals = call(AI.GetGoals, player, 0)
        local found = nil
        if type(goals) == "table" then
            for _, goal in pairs(goals) do   -- set membership only, order irrelevant
                local name = type(goal) == "table" and type(goal[1]) == "table" and goal[1].text
                if type(name) == "string" then
                    for _, prefix in ipairs(PREFIXES) do
                        if string.find(name, prefix[1], 1, true) then found = prefix[2] break end
                    end
                end
                if found then break end
            end
        end
        if found then
            weplay[#weplay + 1] = player
            character[player] = found
        end
    end
    return players
end

local function discover(players)
    local seen, queue, head = {}, {}, 1
    for _, player in ipairs(players) do
        local kind, castle = call(B.GetCastleOfPlayer, player)
        if type(kind) == "number" and type(castle) == "number" then
            local sector = call(B.GetSectorOfBuilding, kind, castle)
            if type(sector) == "number" and not seen[sector] then
                seen[sector] = true
                queue[#queue + 1] = sector
            end
        end
    end
    while queue[head] and #queue < MAX_SECTORS do
        local sector = queue[head]
        head = head + 1
        local list = sortedNumbers(call(D.GetSectorStreetNeighbors, sector))
        neighbours[sector] = list
        for _, other in ipairs(list) do
            if not seen[other] then
                seen[other] = true
                queue[#queue + 1] = other
            end
        end
    end
    sectors = {}
    for _, sector in ipairs(queue) do
        sectors[#sectors + 1] = sector
        neighbours[sector] = neighbours[sector] or {}
    end
    table.sort(sectors)
    for _, id in ipairs(sortedNumbers(call(L.GetVictoryPointIDs))) do
        local sector = call(L.GetSectorIDForVP, id)
        if type(sector) == "number" and seen[sector] then vpSectors[sector] = true end
    end
end

local function setFactor(player, sector, factor)
    applied[player] = applied[player] or {}
    if (applied[player][sector] or 1) == factor then return 0 end
    call(AI.SetSectorScriptValueMultiplier, player, sector, factor)
    applied[player][sector] = factor
    return 1
end

local function step()
    local owner = {}
    for _, sector in ipairs(sectors) do owner[sector] = call(D.GetSectorOwner, sector) or 0 end
    local function team(player) return teamOf[player] end
    local function isPlayer(id) return type(id) == "number" and teamOf[id] ~= nil end

    -- Border counts: how many of a player's sectors touch each sector.
    local border = {}
    for _, sector in ipairs(sectors) do
        local holder = owner[sector]
        if isPlayer(holder) then
            for _, other in ipairs(neighbours[sector]) do
                border[other] = border[other] or {}
                border[other][holder] = (border[other][holder] or 0) + 1
            end
        end
    end

    local changes, perTeamFocus = 0, {}
    for _, player in ipairs(weplay) do
        local myTeam = team(player)
        if myTeam then
            -- One focus enemy per team, chosen identically for each member.
            local focus = perTeamFocus[myTeam]
            if focus == nil then
                local best, bestVp, bestContact = 0, -1, -1
                for _, enemy in ipairs(sortedNumbers(call(L.GetActivePlayers))) do
                    if isPlayer(enemy) and team(enemy) ~= myTeam then
                        local vp = call(L.GetVictoryPointsOfPlayer, enemy) or 0
                        local contact = 0
                        for _, sector in ipairs(sectors) do
                            if owner[sector] == enemy and border[sector] then
                                for _, mate in ipairs(weplay) do
                                    if team(mate) == myTeam then contact = contact + (border[sector][mate] or 0) end
                                end
                            end
                        end
                        if vp > bestVp or (vp == bestVp and contact > bestContact) then
                            best, bestVp, bestContact = enemy, vp, contact
                        end
                    end
                end
                focus = best
                perTeamFocus[myTeam] = focus
            end
            for _, sector in ipairs(sectors) do
                local holder = owner[sector]
                local mine = border[sector] and border[sector][player] or 0
                local factor = 1
                if mine > 0 and holder ~= player and not (isPlayer(holder) and team(holder) == myTeam) then
                    if vpSectors[sector] then
                        factor = HIGH
                    elseif isPlayer(holder) then
                        if holder == focus then factor = HIGH end
                    else
                        -- Neutral: does a teammate WePlay AI claim it?
                        for _, mate in ipairs(weplay) do
                            if mate ~= player and team(mate) == myTeam then
                                local theirs = border[sector][mate] or 0
                                if theirs > mine or (theirs == mine and theirs > 0 and mate < player) then
                                    factor = LOW
                                end
                            end
                        end
                    end
                end
                changes = changes + setFactor(player, sector, factor)
            end
        end
    end
    steps = steps + 1
    if changes > 0 or steps == 1 then
        local parts = {}
        for _, player in ipairs(weplay) do
            local myTeam = team(player)
            local high, low = 0, 0
            for _, factor in pairs(applied[player] or {}) do   -- counting only
                if factor == HIGH then high = high + 1 elseif factor == LOW then low = low + 1 end
            end
            parts[#parts + 1] = player .. ":" .. (character[player] or "?") .. " team " .. tostring(myTeam)
                .. " focus " .. tostring(myTeam and perTeamFocus[myTeam]) .. " high " .. high .. " low " .. low
        end
        emit("debug", "coordinator step " .. steps .. " call " .. calls .. " changes " .. changes .. " | "
            .. table.concat(parts, "; ") .. "\n")
    end
end

return function()
    calls = calls + 1
    register()
    if calls < START or not teamOf then return end
    if not weplay then
        local players = identify()
        discover(players)
        local names = {}
        for _, player in ipairs(weplay) do names[#names + 1] = player .. "=" .. character[player] end
        local vpCount = 0
        for _, sector in ipairs(sectors) do if vpSectors[sector] then vpCount = vpCount + 1 end end
        emit("debug", "coordinator ready: weplay " .. table.concat(names, ",") .. " sectors " .. #sectors
            .. " vp sectors " .. vpCount .. "\n")
    end
    if #weplay == 0 or (calls - START) % PERIOD ~= 0 then return end
    step()
end
