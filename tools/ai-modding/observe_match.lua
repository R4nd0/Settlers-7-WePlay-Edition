-- Use the native world's outcomes. Never determine a winner from points alone.
local G, reportName, expectPortrait, keepOpen, turnDuration = ...
local observe = {}
local players
local previous = -1000
local finished = false
local closing = false
local closingFrames = 0
local waitingState
local checked = false
local statusLabel
local workshopGroups = {"Butchery", "HuntersHut", "ToolmakersShop", "BlacksmithsShop", "Coinage"}

-- Output goes to the in-memory channel of match_sink.lua (stream name, text).
local function append(stream, text)
    _G.KingfredoEmit(stream, text)
end

local function display(message)
    local ok, label = _G.KingfredoProtect(function()
        if statusLabel then
            G.label.setContent(statusLabel, {message, true})
            return statusLabel
        end
        return G.label.create(G.desktop.overlayFrame, {x=110, y=68},
            {message, true}, G.font.smallBold, G.UI.Anchor.Top, G.UI.Anchor.Left)
    end)
    if ok then statusLabel = label end
end

-- The setter only queues the duration; the getter can still report the old
-- value in the same update, so the score rows record the duration in effect.
-- Two steps: until the next turn starts, the game counts elapsed turns with the
-- new duration but restarts a late clock with the old one. More than 15 elapsed
-- turns count as late, so 100 ms straight to 5 ms (20 turns) never recovers from
-- one frame above 75 ms and stays at turn 1. 100 to 10 and 10 to 5 do.
local rampDone = turnDuration >= 10
function observe.configureSpeed()
    G.Game.SetGameTurnDuration(rampDone and turnDuration or 10)
    display("Bot test: requested " .. turnDuration .. " ms per turn (" .. (100 / turnDuration) .. "x)")
end

-- Seats in slot order (player ids ascending). Each seat is its own team in
-- free-for-all matches; team matches put two seats in one team.
local function roster()
    local entries = G.player.getActivePlayers()
    assert(#entries == 4 and not G.Network.InNetworkMode(), "unexpected world roster")
    local seats = {}
    for _, id in ipairs(entries) do
        assert(G.player.isPlayerAI(id) and not G.player.isPlayerHuman(id), "human in bot match")
        local team = G.player.getTeamAffiliation(id)
        assert(team >= 1 and team <= 4, "unexpected team layout")
        seats[#seats + 1] = id
    end
    table.sort(seats)
    return seats
end

-- The winner column holds the winning team (the seat in free-for-all matches).
-- GetWinningInfo returns the team: in team match 201 it gave 2 for Ludowig and
-- Zoe, whose points together (3 + 4) reached the 6 needed.
local function winningTeam(info)
    for _, id in ipairs(players) do
        if G.player.getTeamAffiliation(id) == info then return info end
    end
    return 0
end

local function economy(player)
    local stock = G.LogicStats.GetGoodCount(G.Data.Goods.Meat, player)
    local supplied = {}
    for _, group in ipairs(workshopGroups) do
        local amount = 0
        for _, workshop in pairs(G.village.getBuildings(G.Data.Groups[group], player)) do
            if G.Data.GetUsedFoodType(workshop.category, workshop.id) == G.Data.Goods.FancyFood then
                amount = amount + 1
            end
        end
        supplied[#supplied + 1] = tostring(amount)
    end
    return " | Sausage " .. stock .. " | Fed " .. table.concat(supplied, "/")
end

local function record(event, winner)
    local numbers = {G.Game.GetCurrentTurn(), G.Game.GetGameTurnDuration(),
                     G.LogicStats.GetVictoryPointsNeeded()}
    for _, id in ipairs(players) do
        numbers[#numbers + 1] = G.LogicStats.GetVictoryPointsOfPlayer(id)
    end
    numbers[#numbers + 1] = winner
    for i, n in ipairs(numbers) do
        assert(type(n) == "number" and n % 1 == 0, "invalid native score")
        numbers[i] = tostring(n)
    end
    local line = event .. "," .. table.concat(numbers, ",")
    local ok, stock = _G.KingfredoProtect(economy, players[1])
    display("Bot test: " .. (100 / numbers[2]) .. "x | Turn " .. numbers[1] ..
        " | Points " .. table.concat(numbers, " - ", 4, 7) .. " / " .. numbers[3] .. (ok and stock or ""))
    append(reportName, line .. "\n")
    G.system.logOut("KINGFREDO " .. line)
end

function observe.update()
    if finished then
        -- Give the runner time to read the final rows from memory before exit.
        closingFrames = closingFrames + 1
        if not keepOpen and not closing and closingFrames >= 1200 then
            closing = true
            G.system.exitApi()
        end
        return
    end
    if not G.game.started or not G.Game.InMapMode() then
        local state = "started=" .. tostring(G.game.started) .. " map=" .. tostring(G.Game.InMapMode())
        if state ~= waitingState then
            waitingState = state
            _G.KingfredoEmit("debug", "observer waiting: " .. state .. "\n")
        end
        return
    end
    if not checked then
        checked = true
        local ok, result = _G.KingfredoProtect(function()
            observe.configureSpeed()
            local teams = roster()
            if expectPortrait then
                local portrait = G.player.getPortraitIDOfPlayer(teams[1])
                local icon = G.iconFactory.getPlayerPortraitIcon(portrait, G.iconFactory.textureKeys.large)
                assert(portrait == 22 and icon.name == "kingfredo_portrait", "Kingfredo portrait unavailable")
            end
            return teams
        end)
        if not ok then
            display("Bot test check failed: " .. tostring(result))
            _G.KingfredoEmit("debug", "observer check failed: " .. tostring(result) .. "\n")
            return
        end
        players = result
        record("start", 0)
    end
    if not players then return end
    local turn = G.Game.GetCurrentTurn()
    if not rampDone and turn >= 3 then
        rampDone = true
        observe.configureSpeed()
    end
    if turn >= previous + 1000 then
        previous = turn
        record("progress", 0)
    end
end

function observe.gameEnded(state)
    if finished or not players then return end
    local states = G.gameEnd.states
    if state ~= states.victory and state ~= states.defeat then return end
    local info = G.LogicStats.GetWinningInfo()
    _G.KingfredoEmit("debug", "winning info: " .. tostring(info) .. "\n")
    record("end", winningTeam(info))
    finished = true
end

return observe
