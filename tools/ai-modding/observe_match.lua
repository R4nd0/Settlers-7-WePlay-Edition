-- Use the native world's outcomes. Never determine a winner from points alone.
local G, reportName, expectPortrait, keepOpen, turnDuration = ...
local observe = {}
local players
local previous = -1000
local finished = false
local closing = false
local checked = false
local statusLabel
local workshopGroups = {"Butchery", "HuntersHut", "ToolmakersShop", "BlacksmithsShop", "Coinage"}

local function display(message)
    local ok, label = pcall(function()
        if statusLabel then
            G.label.setContent(statusLabel, {message, true})
            return statusLabel
        end
        return G.label.create(G.desktop.overlayFrame, {x=110, y=68},
            {message, true}, G.font.smallBold, G.UI.Anchor.Top, G.UI.Anchor.Left)
    end)
    if ok then statusLabel = label end
end

function observe.configureSpeed()
    G.Game.SetGameTurnDuration(turnDuration)
    local actual = G.Game.GetGameTurnDuration()
    assert(actual == turnDuration, "engine rejected requested match speed")
    display("Bot test: " .. actual .. " ms per turn (" .. (100 / actual) .. "x)")
end

local function roster()
    local entries = G.player.getActivePlayers()
    assert(#entries == 4 and not G.Network.InNetworkMode(), "unexpected world roster")
    local byTeam = {}
    for _, id in ipairs(entries) do
        assert(G.player.isPlayerAI(id) and not G.player.isPlayerHuman(id), "human in bot match")
        local team = G.player.getTeamAffiliation(id)
        assert(team >= 1 and team <= 4 and not byTeam[team], "unexpected team layout")
        byTeam[team] = id
    end
    return byTeam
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
    local ok, stock = pcall(economy, players[1])
    display("Bot test: " .. (100 / numbers[2]) .. "x | Turn " .. numbers[1] ..
        " | Points " .. table.concat(numbers, " - ", 4, 7) .. " / " .. numbers[3] .. (ok and stock or ""))
    G.Game.WriteToFile(reportName, line .. "\n", true)
    G.system.logOut("KINGFREDO " .. line)
end

function observe.update()
    if finished then
        if not keepOpen and not closing then
            closing = true
            G.system.exitApi()
        end
        return
    end
    if not G.game.started or not G.Game.InMapMode() then return end
    if not checked then
        checked = true
        local ok, result = pcall(function()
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
            G.system.logOut("KINGFREDO check failed: " .. tostring(result))
            return
        end
        players = result
        record("start", 0)
    end
    if not players then return end
    local turn = G.Game.GetCurrentTurn()
    if turn >= previous + 1000 then
        previous = turn
        record("progress", 0)
    end
end

function observe.gameEnded(state)
    if finished or not players then return end
    local states = G.gameEnd.states
    if state ~= states.victory and state ~= states.defeat then return end
    local winner = G.LogicStats.GetWinningInfo()
    if not players[winner] then winner = 0 end
    record("end", winner)
    finished = true
end

return observe
