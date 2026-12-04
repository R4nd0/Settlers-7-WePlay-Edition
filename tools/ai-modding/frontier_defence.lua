-- Runs only in the local four-bot match with Kingfredo in the command seat.
local G = ...
local nextCheck = 0
local clericQuests = {GarrisonNovice = true, GarrisonBrother = true, GarrisonFather = true}
local militaryGroups = {"Pikeman", "Musketeer", "Cavalier", "Cannon"}

local function nearbyEnemies(sector, opponents)
    local distances = {[sector] = 0}
    local queue = {sector}
    local index = 1
    local enemies = {}
    while index <= #queue do
        local current = queue[index]
        index = index + 1
        local distance = distances[current]
        if distance > 0 then
            local owner = G.Data.GetSectorOwner(current)
            if opponents[owner] and not enemies[owner] then enemies[owner] = distance end
        end
        if distance < 2 then
            for _, neighbor in ipairs(G.Data.GetSectorStreetNeighbors(current)) do
                if not distances[neighbor] then
                    distances[neighbor] = distance + 1
                    queue[#queue + 1] = neighbor
                end
            end
        end
    end
    return enemies
end

local function garrison(camp, player)
    local feedback = G.Feedback.Quest.Possible
    for _, quest in ipairs(G.Quest.GetQuestList(camp.id, player)) do
        if clericQuests[G.Quest.GetName(quest)] and G.Quest.IsActive(quest)
                and G.Quest.IsStartable(quest, camp.category, camp.id, player, 0, 0) == feedback then
            G.GUI.StartQuest(quest, camp.category, camp.id, player, 0, 0)
            return true
        end
    end
    return false
end

local function recruit(player)
    if G.Data.GetPopulationLimit(player) - G.Data.GetPopulation(player) < 4 then return end
    local group = G.Data.Groups.Stronghold
    local profile = G.Data.GetProfileIDOfGroup(group)
    local offerByGroup = {}
    for _, offer in pairs(G.Profiles_ConsumerBldg.GetOffers(profile)) do
        if offer.OfferType == G.Data.ConBldgOfferTypes.Training and offer.SettlerGroup then
            offerByGroup[offer.SettlerGroup] = offer.OfferID
        end
    end
    for _, stronghold in ipairs(G.village.getBuildings(group, player)) do
        for _, name in ipairs(militaryGroups) do
            local settler = G.Data.Groups[name]
            local offer = settler and offerByGroup[settler]
            if offer and G.Buildings.GetTrainingOfferAvailability(stronghold.category, stronghold.id, offer)
                    == G.Feedback.Training.Possible then
                G.GUI.TrainSettler(stronghold.category, stronghold.id, settler)
                return
            end
        end
    end
end

return function()
    if G.Network.InNetworkMode() or not G.game.started or not G.Game.InMapMode() then return end
    local turn = G.Game.GetCurrentTurn()
    if turn < nextCheck then return end
    nextCheck = turn + 450
    local player = G.GUI.GetCurrentPlayer()
    if not G.UI.IsAIPlayer(player) or G.Game.GetPlayerNameByPlayerID(player) ~= "Kingfredo"
            or G.Game.GetPlayerPortraitByPlayerID(player) ~= 22 then return end

    local opponents = {}
    for _, opponent in ipairs(G.player.getActivePlayers()) do
        if opponent ~= player and not G.player.isInSameTeam(player, opponent) then
            opponents[opponent] = true
        end
    end
    local threatenedCamps, observedOpponents = {}, {}
    for _, camp in ipairs(G.village.getBuildings(G.Data.Groups.Building_Camp, player)) do
        local x, y = G.village.getPosition(camp)
        local sector = G.Data.GetSectorID(x, y)
        if sector >= 0 and G.Data.GetSectorOwner(sector) == player then
            local nearest = 3
            for enemy, distance in pairs(nearbyEnemies(sector, opponents)) do
                nearest = math.min(nearest, distance)
                observedOpponents[enemy] = true
            end
            if nearest <= 2 then
                threatenedCamps[#threatenedCamps + 1] = {camp = camp, distance = nearest}
            end
        end
    end
    if #threatenedCamps == 0 then return end
    table.sort(threatenedCamps, function(a, b)
        if a.distance == b.distance then return a.camp.id < b.camp.id end
        return a.distance < b.distance
    end)
    local upgradeStarted, clericSent = false, false
    for _, entry in ipairs(threatenedCamps) do
        local camp = entry.camp
        if not upgradeStarted and G.Buildings.IsUpgradePossible(camp.category, camp.id) then
            upgradeStarted = G.village.upgradeBuilding(camp)
        end
        if not clericSent then clericSent = garrison(camp, player) end
        if upgradeStarted and clericSent then break end
    end
    local strongestOpponent = 0
    for enemy in pairs(observedOpponents) do
        strongestOpponent = math.max(strongestOpponent, G.settlers.calcWeightedCurrentSoldiers(enemy, 0))
    end
    if G.settlers.calcWeightedCurrentSoldiers(player, 0) + 2 < strongestOpponent then recruit(player) end
end
