-- Economy, military and territory telemetry for every AI in the offline
-- four-bot match. Read-only: it queries the same LogicStats, Technology, Trade,
-- settler and sector data as the game's own screens and appends CSV rows to
-- its own report file.
--
-- Rows (first field is the kind, second the simulation turn):
--   player,turn,team,player_id,name,team_affiliation   ("team" columns give the seat; see discoverTeams)
--   goods,turn,team,good,stock,produced_round,produced_last_round,lost_round,stored_rounds
--   tech,turn,slot,technology,status,player_id      (on every status or owner change)
--   trade,turn,slot,name,owner_id                   (on every owner change)
--   expedition,turn,team,slot                       (on every change; -1 = none)
--   military,turn,team,weighted_soldiers,military_units,generals,strongholds,camps
--   units,turn,team,group,current,trained           (trained = game's running total)
--   civil,turn,team,churches,branch_offices,novices,brothers,fathers,merchants,merchant_princes,merchant_lords
--   vp,turn,vp_id,name,player_ids                  (on every change; player ids separated by ';')
--   workshops,turn,team,group,count                (every 5000 turns: mints, smelters, smiths, breweries,
--                                                    paper mills, bookbinderies, weaving mills, tailors)
--   territory,turn,team,sectors
--   sector,turn,sector_id,owner_id,previous_owner_id (on every owner change)
--   defence,turn,team,fortifications,fortified_camps,nearest_enemy_steps (4 = farther than 3)
--   goal,turn,team,goal_type,index,name,significance,details  (AI debug interface, every 2500 turns)
--   aisector,turn,team,sector,military_value,military_threat,military_defense,conquer_value
--   gtotal,turn,team,good,produced_total,lost_total  (cumulative since the start; AI points training)
--   utotal,turn,team,group,trained_total,lost_total  (cumulative; lost = killed or consumed; groups: units,
--                                                    clerics, merchants, generals, every profession, Carrier)
--   vpstate,turn,vp_id,name,team,value               (GetPlayerStateForVP per player and victory point; lab probe)
--   nloss,turn,owner_id,group,0,lost_total          (soldier losses of owners outside the match; owner 13 = neutrals)
--   huts,turn,team,woodcutters,foresters,stonecutters (woodcutter, forester and stonecutter huts standing)
--   stonesites,turn,team,sector:huts;...             (sector of every stonecutter hut; on every change)
--   shop,turn,team,group,id,mode,staff,workload_percent,food,missing  (every 1000 turns: the workshops of the meat chain;
--                                                    mode 3 = always; missing = what the game says the workshop lacks)
--   feeding,turn,team,group,none,plain,fancy,lack_plain,lack_fancy,workload_percent  (every 1000 turns: every kind of workshop
--                                                    that takes food, counted by the food setting of its base building;
--                                                    lack = the game says the workshop waits for this food)
--   fed,turn,team,fancy_stock,plain_stock,workshops,missing   (every 50 turns: workshops with fancy food, and those of them that wait
--                                                    for it, as group:count;...; a food boost takes the food from all when one waits)
--   storehouses,turn,team,sector:count;...           (sector of every storehouse and castle; on every change)
--   staffing,turn,team,group,count,staffed            (toolmakers, smelters, iron/gold mines, mints, paper mills, bookbinderies, goldsmiths, stables, wheelmakers, weavers, tailors)
--   bldgs,turn,team,standing,produced_total,free_sites,constructors,residences  (all buildings, completed so far, AI free sites)
--   site,turn,team,group,age,constructor,progress,status,needed;...  (every building under construction, upgrade or repair; age in turns since first seen,
--                                                    needed = good id=units still missing; u before the age = upgrade)
--   prestige,turn,team,points,level,deployed,culture,used_culture   (Data.GetPrestige*, emitted on change)
--   upgrades,turn,team,group,count,max_level,max_possible,upgradable   (church, stronghold, branch office, cathedral)
--   upgradecost,turn,team,group,cost    (lab probe: GetBuildingUpgradeCost while an upgrade is possible)
--   geology,turn,team,mines,staffed,geologist_mode,blueprint  (coal/iron/gold mines; blueprint 1 = geologist mode allowed)
--   goodid,turn,id,name                             (once; the numbers used by the site rows and the native code)
--   error,turn,section,message                      (first failure per section)
local G, reportName, sampleTurns = ...
local teams
local nextSample = 0
local goods
local techState, tradeState, expeditionState = {}, {}, {}
local sectorState = {}
local sectors
local unitGroups = {"Pikeman", "Musketeer", "Cavalier", "Cannon", "StandardBearer"}
local failed = {}

-- Output goes to the in-memory channel of match_sink.lua (stream name, text).
local function append(stream, text)
    _G.KingfredoEmit(stream, text)
end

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
    local ok, message = _G.KingfredoProtect(body)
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

-- Rows name the seat (slot order, player ids ascending) in the "team" column;
-- the player row also gives the team affiliation (equal to the seat in
-- free-for-all matches).
local function discoverTeams(lines, turn)
    local bySeat = {}
    for _, id in ipairs(G.player.getActivePlayers()) do
        bySeat[#bySeat + 1] = id
    end
    table.sort(bySeat)
    for seat = 1, 4 do
        local id = bySeat[seat]
        if id then
            row(lines, {"player", turn, seat, id, tostring(G.Game.GetPlayerNameByPlayerID(id)),
                        G.player.getTeamAffiliation(id)})
        end
    end
    return bySeat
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

local function count(list)
    local total = 0
    for _ in pairs(list or {}) do total = total + 1 end
    return total
end

local function sampleMilitary(lines, turn)
    local groups, stats = G.Data.Groups, G.LogicStats
    for team = 1, 4 do
        local player = teams[team]
        if player then
            row(lines, {"military", turn, team,
                G.settlers.calcWeightedCurrentSoldiers(player, 0),
                stats.GetSettlerCountByProfileClassGroup(groups.Settler_MilitaryUnit, player) or 0,
                stats.GetSettlerCountByProfileClassGroup(groups.Settler_General, player) or 0,
                count(G.village.getBuildings(groups.Stronghold, player)),
                count(G.village.getBuildings(groups.Building_Camp, player))})
            for _, name in ipairs(unitGroups) do
                local group = groups[name]
                if group then
                    row(lines, {"units", turn, team, name, stats.GetSettlerCount(group, player, 0) or 0,
                        stats.GetTotalSettlerProduction(group, player) or 0})
                end
            end
        end
    end
end

-- Research and trade depend on clerics (church) and merchants (branch office).
local civilGroups = {"Novice", "Brother", "Father", "Merchant", "MerchantPrince", "MerchantLord"}

local function sampleCivil(lines, turn)
    local groups, stats = G.Data.Groups, G.LogicStats
    for team = 1, 4 do
        local player = teams[team]
        if player then
            local values = {"civil", turn, team,
                count(G.village.getBuildings(groups.Church, player)),
                count(G.village.getBuildings(groups.BranchOffice, player))}
            for _, name in ipairs(civilGroups) do
                values[#values + 1] = groups[name] and stats.GetSettlerCount(groups[name], player, 0) or ""
            end
            row(lines, values)
        end
    end
end

-- Cumulative totals for the AI points score (tools/ai-modding/ai_points.py).
-- Goods produced, settlers trained and settlers lost per player, straight
-- from the game's statistics, so no sample interval can miss any.
local pointGroups = {"Pikeman", "Musketeer", "Cavalier", "Cannon", "StandardBearer", "Novice", "Brother", "Father",
    "Merchant", "MerchantPrince", "MerchantLord", "Settler_General", "Carrier",
    "Woodcutter", "Forester", "Stonecutter", "CoalMiner", "IronMiner", "GoldMiner", "Fisher", "Hunter",
    "GrainFarmer", "Shepherd", "PigBreeder", "HorseBreeder", "SawMillWorker", "Miller", "Baker", "Butcher",
    "Brewer", "Charburner", "Ironsmelter", "Toolmaker", "Blacksmith", "Coiner", "Goldsmith", "Papermaker",
    "Bookbinder", "Weaver", "Tailor", "Wheelmaker", "Constructor"}
local generalNames = {"DefaultGeneral", "GeneralA", "GeneralB", "GeneralC", "GeneralD", "GeneralE", "GeneralF",
    "GeneralG", "GeneralH", "GeneralI"}
local missingGroups

local function sampleTotals(lines, turn)
    local stats, groups = G.LogicStats, G.Data.Groups
    if not missingGroups then
        missingGroups = {}
        for _, name in ipairs(pointGroups) do
            if not groups[name] then missingGroups[#missingGroups + 1] = name end
        end
        for _, name in ipairs(generalNames) do
            if not groups[name] then missingGroups[#missingGroups + 1] = name end
        end
        if #missingGroups > 0 then
            row(lines, {"error", turn, "totals-groups", "no group: " .. table.concat(missingGroups, " ")})
        end
    end
    for team = 1, 4 do
        local player = teams[team]
        if player then
            for _, good in ipairs(goods) do
                local made = stats.GetTotalGoodProduction(good.id, player) or 0
                local lost = stats.GetTotalGoodLoss(good.id, player) or 0
                if made ~= 0 or lost ~= 0 then row(lines, {"gtotal", turn, team, good.name, made, lost}) end
            end
            local function unit(name, group)
                row(lines, {"utotal", turn, team, name,
                    stats.GetTotalSettlerProduction(group, player) or 0,
                    stats.GetTotalSettlerLoss(group, player) or 0})
            end
            for _, name in ipairs(pointGroups) do
                local group = groups[name == "Settler_General" and "Settler_General" or name]
                if group then unit(name, group) end
            end
            for _, name in ipairs(generalNames) do
                if groups[name] then unit(name, groups[name]) end
            end
        end
    end
end

-- Who holds each victory point (as the developer statistics dumpVPStats.lua reads it).
local vpState = {}

local function vpName(id)
    local stats = G.LogicStats
    local profile = stats.GetProfileIDVP(id)
    local info = G.infoData
    if info and info.VictoryPointsToKey and info.storage then
        local entry = info.storage[info.VictoryPointsToKey(profile)]
        if entry and entry.name then return tostring(entry.name):gsub(",", " ") end
    end
    return "vp" .. tostring(profile)
end

local function sampleVictoryPoints(lines, turn)
    local stats = G.LogicStats
    for _, id in ipairs(stats.GetVictoryPointIDs() or {}) do
        local holders = {}
        for _, player in ipairs(stats.GetPlayersWhoObtainedVictoryPoint(id) or {}) do
            holders[#holders + 1] = tostring(player)
        end
        local now = table.concat(holders, ";")
        if vpState[id] ~= now then
            vpState[id] = now
            row(lines, {"vp", turn, id, vpName(id), now})
        end
    end
end

local prestigeState = {}
local function samplePrestige(lines, turn)
    local D = G.Data or _G.Data
    for team = 1, 4 do
        local player = teams[team]
        if player and D then
            local values = {}
            for index, fn in ipairs({D.GetPrestigePoints, D.GetPrestigeLevel, D.GetPrestigeLevelDeployed,
                                     D.GetCulture, D.GetUsedCulture}) do
                local ok, value = _G.KingfredoProtect(fn, player)
                values[index] = ok and tostring(value) or "error"
            end
            local now = table.concat(values, ",")
            if prestigeState[team] ~= now then
                prestigeState[team] = now
                row(lines, {"prestige", turn, team, values[1], values[2], values[3], values[4], values[5]})
            end
        end
    end
end

-- Lab probe: the game's own per-player state of every victory point (the
-- "kills" statistic is one of them) and losses of non-match owners (neutrals).
local function sampleVpState(lines, turn)
    local stats = G.LogicStats
    for _, id in ipairs(stats.GetVictoryPointIDs() or {}) do
        for team = 1, 4 do
            local player = teams[team]
            if player then
                local ok, value = _G.KingfredoProtect(stats.GetPlayerStateForVP, id, player)
                row(lines, {"vpstate", turn, id, vpName(id), team, ok and tostring(value) or "error"})
            end
        end
    end
    -- Lab probe: soldiers of owners outside the match (neutrals and bandits own sector ids 10-16 here).
    local known = {}
    for _, player in pairs(teams) do known[player] = true end
    for owner = 0, 24 do
        if not known[owner] then
            for _, name in ipairs({"Settler_MilitaryUnit", "Settler_General", "Pikeman", "Musketeer", "Cavalier",
                    "Cannon", "StandardBearer"}) do
                local group = G.Data.Groups[name]
                if group then
                    local ok, lost = _G.KingfredoProtect(stats.GetTotalSettlerLoss, group, owner)
                    if ok and (lost or 0) ~= 0 then
                        row(lines, {"nloss", turn, owner, name, 0, tostring(lost)})
                    end
                end
            end
        end
    end
end

local function sampleHuts(lines, turn)
    local groups = G.Data.Groups
    for team = 1, 4 do
        local player = teams[team]
        if player then
            row(lines, {"huts", turn, team, count(G.village.getBuildings(groups.WoodcuttersHut, player)),
                count(G.village.getBuildings(groups.ForestersHut, player)),
                count(G.village.getBuildings(groups.StonecuttersHut, player))})
        end
    end
end

local stoneSites = {}
local function sampleStoneSites(lines, turn)
    for team = 1, 4 do
        local player = teams[team]
        if player then
            local perSector = {}
            for _, hut in pairs(G.village.getBuildings(G.Data.Groups.StonecuttersHut, player) or {}) do
                local x, y = G.village.getPosition(hut)
                local sector = G.Data.GetSectorID(x, y)
                perSector[sector] = (perSector[sector] or 0) + 1
            end
            local ids = {}
            for sector in pairs(perSector) do ids[#ids + 1] = sector end
            table.sort(ids)
            local parts = {}
            for _, sector in ipairs(ids) do parts[#parts + 1] = sector .. ":" .. perSector[sector] end
            local text = table.concat(parts, ";")
            if stoneSites[team] ~= text then
                stoneSites[team] = text
                row(lines, {"stonesites", turn, team, text})
            end
        end
    end
end

-- Where the workshops, storehouses and houses of the four players stand, every 8,000 turns:
-- layout,<turn>,<team>,<group>,x:y:e:f;...   e = share of the time the workshop worked in percent, f = food of its base building (2 plain, 3 fancy).
local LAYOUT = {"Castle", "Building_Storehouse", "Residence", "NobleResidence", "Lodge", "Farm", "Shelter",
    "WoodcuttersHut", "ForestersHut", "Sawmill", "StonecuttersHut", "HuntersHut", "FishersHut", "GrainBarn", "Windmill",
    "Bakery", "Brewery", "Piggery", "Butchery", "ShepherdsHut", "WeavingMill", "TailorsShop", "IronMinersHut",
    "CoalMinersHut", "GoldMinersHut", "IronSmelt", "ToolmakersShop", "BlacksmithsShop", "Coinage", "GoldsmithsShop",
    "WheelmakersShop", "Stable", "PaperMill", "Bookbindery", "EcoBldgWell", "Church", "Stronghold", "BranchOffice",
    "ConstructionBuilding"}
local layoutDone = 0
local function sampleLayout(lines, turn)
    local due = turn - turn % 8000
    if due <= layoutDone then return end
    layoutDone = due
    for team = 1, 4 do
        local player = teams[team]
        if player then
            for _, name in ipairs(LAYOUT) do
                local parts, known, group = {}, _G.KingfredoProtect(function() return G.Data.Groups[name] end)
                for _, building in pairs(known and group and G.village.getBuildings(group, player) or {}) do
                    local x, y = G.village.getPosition(building)
                    local text = (x - x % 1) .. ":" .. (y - y % 1)
                    if building.category == 13 then
                        local ok, share = _G.KingfredoProtect(G.Buildings.GetWorkshopEfficiency, building.category, building.id)
                        if ok and type(share) == "number" then share = share * 100 text = text .. ":" .. (share - share % 1) end
                        -- Food is set per base building.
                        local fed, food = _G.KingfredoProtect(function()
                            return G.village.getFoodType(G.village.getBaseBuildingOfWorkshop(building))
                        end)
                        if ok and fed and type(food) == "number" then text = text .. ":" .. food end
                    end
                    parts[#parts + 1] = text
                end
                if parts[1] then row(lines, {"layout", turn, team, name, table.concat(parts, ";")}) end
            end
        end
    end
end

local storeState = {}
local function sampleStorehouses(lines, turn)
    local groups = G.Data.Groups
    for team = 1, 4 do
        local player = teams[team]
        if player then
            local perSector = {}
            for _, name in ipairs({"Building_Storehouse", "Castle"}) do
                for _, building in pairs(G.village.getBuildings(groups[name], player) or {}) do
                    local x, y = G.village.getPosition(building)
                    local sector = G.Data.GetSectorID(x, y)
                    perSector[sector] = (perSector[sector] or 0) + 1
                end
            end
            local ids = {}
            for sector in pairs(perSector) do ids[#ids + 1] = sector end
            table.sort(ids)
            local parts = {}
            for _, sector in ipairs(ids) do parts[#parts + 1] = sector .. ":" .. perSector[sector] end
            local text = table.concat(parts, ";")
            if storeState[team] ~= text then
                storeState[team] = text
                row(lines, {"storehouses", turn, team, text})
            end
        end
    end
end

local function plain(value, depth)
    if type(value) ~= "table" then return tostring(value) end
    if depth > 2 then return "..." end
    local parts = {}
    for key, item in pairs(value) do parts[#parts + 1] = tostring(key) .. "=" .. plain(item, depth + 1) end
    table.sort(parts)
    return "{" .. table.concat(parts, " ") .. "}"
end

local shopsDone = 0
local function sampleShops(lines, turn)
    local due = turn - turn % 1000
    if due <= shopsDone then return end
    shopsDone = due
    local B = G.Buildings
    local function ask(call, ...)
        if not call then return "-" end
        local ok, value = _G.KingfredoProtect(call, ...)
        return ok and string.gsub(string.sub(plain(value, 0), 1, 160), "[,\r\n]", " ") or "?"
    end
    for team = 1, 4 do
        local player = teams[team]
        if player then
            for _, name in ipairs({"Piggery", "Butchery", "HuntersHut", "GrainBarn", "ToolmakersShop"}) do
                for _, building in pairs(G.village.getBuildings(G.Data.Groups[name], player) or {}) do
                    if building.category == 13 then
                        local kind, id, staff = building.category, building.id, 0
                        local ok, settlers = _G.KingfredoProtect(B.GetSettlers, kind, id)
                        for _ in pairs(ok and settlers or {}) do staff = staff + 1 end
                        local ok2, share = _G.KingfredoProtect(B.GetWorkshopEfficiency, kind, id)
                        share = ok2 and type(share) == "number" and share * 100 or -1
                        local ok3, base = _G.KingfredoProtect(G.village.getBaseBuildingOfWorkshop, building)
                        row(lines, {"shop", turn, team, name, plain(id, 0), (ask(G.Data.GetProductionMode, kind, id)), staff, share - share % 1,
                            ok3 and base and (ask(G.village.getFoodType, base)) or "-", (ask(B.GetWorkshopMissingGoods, kind, id))})
                    end
                end
            end
        end
    end
end

local FEEDING = {"FishersHut", "HuntersHut", "Sawmill", "WoodcuttersHut", "ForestersHut", "CoalMinersHut", "IronMinersHut",
    "GoldMinersHut", "IronSmelt", "StonecuttersHut", "CokingPlant", "GrainBarn", "Piggery", "ShepherdsHut", "Stable", "Windmill",
    "PaperMill", "WeavingMill", "Brewery", "Bakery", "WheelmakersShop", "ToolmakersShop", "Bookbindery", "Coinage",
    "BlacksmithsShop", "GoldsmithsShop", "TailorsShop", "Butchery"}
local feedingDone = 0
local function sampleFeeding(lines, turn)
    local due = turn - turn % 1000
    if due <= feedingDone then return end
    feedingDone = due
    local B = G.Buildings
    for team = 1, 4 do
        local player = teams[team]
        for _, name in ipairs(player and FEEDING or {}) do
            local set, lack, share, count = {[0] = 0, [2] = 0, [3] = 0}, {[2] = 0, [3] = 0}, 0, 0
            for _, building in pairs(G.Data.Groups[name] and G.village.getBuildings(G.Data.Groups[name], player) or {}) do
                if building.category == 13 then
                    local kind, id = building.category, building.id
                    local ok, base = _G.KingfredoProtect(G.village.getBaseBuildingOfWorkshop, building)
                    local ok2, food = _G.KingfredoProtect(G.village.getFoodType, ok and base)
                    food = ok2 and set[food] and food or 0
                    set[food] = set[food] + 1
                    local ok3, missing = _G.KingfredoProtect(B.GetWorkshopMissingGoods, kind, id)
                    for good in pairs(ok3 and type(missing) == "table" and missing or {}) do
                        if lack[good] then lack[good] = lack[good] + 1 end
                    end
                    local ok4, load = _G.KingfredoProtect(B.GetWorkshopEfficiency, kind, id)
                    share, count = share + (ok4 and type(load) == "number" and load or 0), count + 1
                end
            end
            if count > 0 then
                share = share / count * 100
                row(lines, {"feeding", turn, team, name, set[0], set[2], set[3], lack[2], lack[3], share - share % 1})
            end
        end
    end
end

local FED_TURNS = 50
local nextFed = 0
local function sampleFed(lines, turn)
    local B = G.Buildings
    for team = 1, 4 do
        local player = teams[team]
        if player then
            local fed, waiting = {}, {}
            for _, name in ipairs(FEEDING) do
                local count, missing = 0, 0
                for _, building in pairs(G.Data.Groups[name] and G.village.getBuildings(G.Data.Groups[name], player) or {}) do
                    if building.category == 13 then
                        local ok, base = _G.KingfredoProtect(G.village.getBaseBuildingOfWorkshop, building)
                        local ok2, food = _G.KingfredoProtect(G.village.getFoodType, ok and base)
                        if ok2 and food == 3 then
                            count = count + 1
                            local ok3, goodsMissing = _G.KingfredoProtect(B.GetWorkshopMissingGoods, building.category, building.id)
                            if ok3 and type(goodsMissing) == "table" and goodsMissing[3] then missing = missing + 1 end
                        end
                    end
                end
                if count > 0 then fed[#fed + 1] = name .. ":" .. count end
                if missing > 0 then waiting[#waiting + 1] = name .. ":" .. missing end
            end
            row(lines, {"fed", turn, team, G.LogicStats.GetGoodCount(3, player), G.LogicStats.GetGoodCount(2, player),
                table.concat(fed, ";"), table.concat(waiting, ";")})
        end
    end
end

local function sampleStaffing(lines, turn)
    local groups = G.Data.Groups
    for team = 1, 4 do
        local player = teams[team]
        if player then
            for _, name in ipairs({"ToolmakersShop", "IronSmelt", "IronMinersHut", "GoldMinersHut", "Coinage", "PaperMill", "Bookbindery",
                    "GoldsmithsShop", "Stable", "WheelmakersShop", "WeavingMill", "TailorsShop", "Sawmill"}) do
                local total, staffed = 0, 0
                for _, building in pairs(G.village.getBuildings(groups[name], player) or {}) do
                    if building.category == 13 then
                        total = total + 1
                        if next(G.Buildings.GetSettlers(building.category, building.id)) then staffed = staffed + 1 end
                    end
                end
                row(lines, {"staffing", turn, team, name, total, staffed})
            end
        end
    end
end

local function sampleBuildings(lines, turn)
    local groups, stats = G.Data.Groups, G.LogicStats
    for team = 1, 4 do
        local player = teams[team]
        if player then
            local standing = count(G.village.getBuildings(groups.Building, player))
            local ok, produced = _G.KingfredoProtect(stats.GetTotalBuildingProduction, groups.Building, player)
            local free = ""
            local ok2, sites = _G.KingfredoProtect(G.AI.GetBuildingSites, player)
            if ok2 and type(sites) == "table" then free = count(sites) end
            local constructors = groups.Constructor and stats.GetSettlerCount(groups.Constructor, player, 0) or ""
            local residences = groups.Residence and count(G.village.getBuildings(groups.Residence, player)) or ""
            row(lines, {"bldgs", turn, team, standing, ok and tostring(produced) or "", free, constructors, residences})
        end
    end
end

-- Building sites that do not get finished: what do they wait for?
local siteSeen, groupNames = {}, nil

local function flat(value)
    if type(value) ~= "table" then return tostring(value) end
    local parts = {}
    for key, item in pairs(value) do
        parts[#parts + 1] = tostring(key) .. "=" .. flat(item)
    end
    table.sort(parts)
    return "(" .. table.concat(parts, " ") .. ")"
end

local function sampleSites(lines, turn)
    local groups, B = G.Data.Groups, G.Buildings
    local function ask(call, kind, id)
        if not call then return "-" end
        local result = {_G.KingfredoProtect(call, kind, id)}
        if not result[1] then return "?" end
        local parts = {}
        for index = 2, #result do parts[#parts + 1] = flat(result[index]) end
        return table.concat(parts, ";")
    end
    if not groupNames then
        groupNames = {}
        for name, id in pairs(groups) do groupNames[id] = name end
    end
    for team = 1, 4 do
        local player = teams[team]
        if player then
            for _, building in pairs(G.village.getBuildings(groups.Building, player) or {}) do
                local kind, id = building.category, building.id
                local ok, finished = _G.KingfredoProtect(B.IsBuildingFinished, kind, id)
                local ok2, busy = _G.KingfredoProtect(B.IsBuildingConstructionInProgress, kind, id)
                local key = tostring(kind) .. ":" .. flat(id)
                if not (ok and not finished or ok2 and busy) then
                    siteSeen[key] = nil
                else
                    siteSeen[key] = siteSeen[key] or turn
                    local good, group = _G.KingfredoProtect(B.GetBuildingProfileGroup, kind, id)
                    row(lines, {"site", turn, team, good and groupNames[group] or tostring(group), (finished and "u" or "") .. (turn - siteSeen[key]),
                        ask(B.GetAssignedConstructor, kind, id), ask(B.GetBuildingConstructionProgress, kind, id),
                        ask(B.GetConstructionSiteStatus, kind, id), ask(B.GetBuildingConstructionNeededGoods, kind, id)})
                end
            end
        end
    end
end

local upgradeState = {}
local function sampleUpgrades(lines, turn)
    local groups, B = G.Data.Groups, G.Buildings
    for team = 1, 4 do
        local player = teams[team]
        if player then
            for _, name in ipairs({"Church", "Stronghold", "BranchOffice", "Cathedral"}) do
                local count, maxLevel, maxPossible, upgradable = 0, -1, -1, 0
                for _, building in pairs(G.village.getBuildings(groups[name], player) or {}) do
                    count = count + 1
                    local ok, level = _G.KingfredoProtect(B.GetBuildingUpgradeLevel, building.category, building.id)
                    if ok and type(level) == "number" and level > maxLevel then maxLevel = level end
                    local ok2, possible = _G.KingfredoProtect(B.GetBuildingMaxUpgradeLevel, building.category, building.id)
                    if ok2 and type(possible) == "number" and possible > maxPossible then maxPossible = possible end
                    local ok3, can = _G.KingfredoProtect(B.IsUpgradePossible, building.category, building.id)
                    if ok3 and can then upgradable = upgradable + 1 end
                end
                if upgradable > 0 then
                    -- What the next upgrade costs and what stands in stock (lab probe).
                    for _, building in pairs(G.village.getBuildings(groups[name], player) or {}) do
                        local ok4, cost = _G.KingfredoProtect(B.GetBuildingUpgradeCost, building.category, building.id)
                        if ok4 and type(cost) == "table" then
                            local parts = {}
                            local idName = {}
                            for _, good in ipairs(goods or {}) do idName[good.id] = good.name end
                            for k, v in pairs(cost) do
                                parts[#parts + 1] = tostring(idName[k] or k) .. "=" .. (type(v) == "table" and "{" .. (function()
                                    local q = {}
                                    for k2, v2 in pairs(v) do q[#q + 1] = tostring(k2) .. ":" .. tostring(v2) end
                                    return table.concat(q, "/")
                                end)() .. "}" or tostring(v))
                            end
                            local costKey = team .. name .. "cost" .. table.concat(parts, ";")
                            if upgradeState[costKey] == nil then
                                upgradeState[costKey] = true
                                row(lines, {"upgradecost", turn, team, name, table.concat(parts, ";")})
                            end
                        end
                        break
                    end
                end
                local key = team .. name
                local text = count .. "," .. maxLevel .. "," .. maxPossible .. "," .. upgradable
                if upgradeState[key] ~= text then
                    upgradeState[key] = text
                    row(lines, {"upgrades", turn, team, name, count, maxLevel, maxPossible, upgradable})
                end
            end
        end
    end
end

local function sampleGeology(lines, turn)
    local groups, modes = G.Data.Groups, G.Data.BuildingProductionModes
    for team = 1, 4 do
        local player = teams[team]
        if player then
            local total, staffed, geologist, allowed = 0, 0, 0, 0
            for _, name in ipairs({"CoalMinersHut", "IronMinersHut", "GoldMinersHut"}) do
                for _, mine in pairs(G.village.getBuildings(groups[name], player) or {}) do
                    if mine.category == 13 then
                        total = total + 1
                        if next(G.Buildings.GetSettlers(mine.category, mine.id)) then staffed = staffed + 1 end
                        if G.Data.GetProductionMode(mine.category, mine.id) == modes.Geologist then
                            geologist = geologist + 1
                        end
                        if G.Data.GetProductionModeFeedback(mine.category, mine.id, modes.Geologist)
                                ~= G.Feedback.ProductionMode.BlueprintRequired then
                            allowed = 1
                        end
                    end
                end
            end
            row(lines, {"geology", turn, team, total, staffed, geologist, allowed})
        end
    end
end

-- Workshops behind coins, weapons and clerics, counted every 5000 turns.
local workshopGroups = {"Coinage", "IronSmelt", "BlacksmithsShop", "Brewery", "PaperMill", "Bookbindery",
    "WeavingMill", "TailorsShop"}
local nextWorkshops = 0

local function sampleWorkshops(lines, turn)
    if turn < nextWorkshops then return end
    nextWorkshops = turn + 5000
    local groups = G.Data.Groups
    for team = 1, 4 do
        local player = teams[team]
        if player then
            for _, name in ipairs(workshopGroups) do
                if groups[name] then
                    row(lines, {"workshops", turn, team, name, count(G.village.getBuildings(groups[name], player))})
                end
            end
        end
    end
end

-- Road steps from the player's camps to the nearest enemy sector (0-3, 4 = farther).
local function nearestEnemy(player)
    local nearest = 4
    local rivals = {}
    local own = G.player.getTeamAffiliation(player)
    for _, id in pairs(teams) do
        if id ~= player and G.player.getTeamAffiliation(id) ~= own then rivals[id] = true end
    end
    for _, camp in pairs(G.village.getBuildings(G.Data.Groups.Building_Camp, player) or {}) do
        local x, y = G.village.getPosition(camp)
        local start = G.Data.GetSectorID(x, y)
        local distances, queue, index = {[start] = 0}, {start}, 1
        while index <= #queue do
            local current = queue[index]
            index = index + 1
            local owner = G.Data.GetSectorOwner(current)
            -- Only the other match players count; neutral and bandit owners do not.
            if distances[current] > 0 and rivals[owner] and not G.player.isInSameTeam(player, owner) then
                nearest = math.min(nearest, distances[current])
            end
            if distances[current] < 3 then
                for _, neighbor in ipairs(G.Data.GetSectorStreetNeighbors(current) or {}) do
                    if not distances[neighbor] then
                        distances[neighbor] = distances[current] + 1
                        queue[#queue + 1] = neighbor
                    end
                end
            end
        end
    end
    return nearest
end

local function sampleDefence(lines, turn)
    for team = 1, 4 do
        local player = teams[team]
        if player then
            local fortified = 0
            for _, camp in pairs(G.village.getBuildings(G.Data.Groups.Building_Camp, player) or {}) do
                if G.Buildings.HasFortifications(camp.category, camp.id) then fortified = fortified + 1 end
            end
            row(lines, {"defence", turn, team, count(G.village.getBuildings(G.Data.Groups.Fortification, player)),
                fortified, nearestEnemy(player)})
        end
    end
end

-- The game offers no sector list, so walk the road and passage links from
-- every castle and camp sector. Only IDs the game returned are queried.
local function discoverSectors()
    local found, queue = {}, {}
    local function add(id)
        if type(id) == "number" and id >= 0 and not found[id] then
            found[id] = true
            queue[#queue + 1] = id
        end
    end
    for team = 1, 4 do
        local player = teams[team]
        if player then
            for _, group in ipairs({G.Data.Groups.Castle, G.Data.Groups.Building_Camp}) do
                for _, building in pairs(G.village.getBuildings(group, player) or {}) do
                    local x, y = G.village.getPosition(building)
                    add(G.Data.GetSectorID(x, y))
                end
            end
        end
    end
    local index = 1
    while index <= #queue do
        local current = queue[index]
        index = index + 1
        for _, neighbor in ipairs(G.Data.GetSectorStreetNeighbors(current) or {}) do add(neighbor) end
        local ok, passages = _G.KingfredoProtect(G.Data.GetSectorPassages, current)
        if ok and type(passages) == "table" then
            for _, neighbor in ipairs(passages) do add(neighbor) end
        end
    end
    table.sort(queue)
    return queue
end

local function sampleTerritory(lines, turn)
    for team = 1, 4 do
        local player = teams[team]
        if player then row(lines, {"territory", turn, team, G.Data.GetSectorCountOfPlayer(player) or 0}) end
    end
    if not sectors or #sectors == 0 then sectors = discoverSectors() end
    for _, id in ipairs(sectors) do
        local owner = G.Data.GetSectorOwner(id) or 0
        if sectorState[id] ~= owner then
            row(lines, {"sector", turn, id, owner, sectorState[id] or -1})
            sectorState[id] = owner
        end
    end
end

-- The AI's own view through the game's AI debug interface (as the aiUtil panel
-- uses it): goal significance per goal type, the details text of each goal,
-- and military value, threat and defence per sector.
local nextAISample = 0
local AI_SAMPLE_TURNS = 2500

local function oneLine(value)
    return (string.gsub(tostring(value), "[\r\n]+", " | "))
end

local function sampleAI(lines, turn)
    local ai = G.AI
    for team = 1, 4 do
        local player = teams[team]
        if player then
            local listed = 0
            for goalType = 0, 3 do
                local goals = ai.GetGoals(player, goalType)
                if type(goals) ~= "table" then
                    row(lines, {"goal", turn, team, goalType, 0, "GetGoals returned " .. type(goals), "", ""})
                    goals = {}
                end
                for index, goal in ipairs(goals) do
                    listed = listed + 1
                    local name = goal[1] and goal[1].text or "?"
                    local significance = goal[2] and goal[2].text or "?"
                    local details = goalType == 0 and oneLine(ai.GetGoalDetails(player, index)) or ""
                    row(lines, {"goal", turn, team, goalType, index, oneLine(name), oneLine(significance), details})
                end
            end
            if listed == 0 then
                -- The list can be empty outside the developer panel; ask for details directly.
                for index = 1, 60 do
                    local ok, details = _G.KingfredoProtect(ai.GetGoalDetails, player, index)
                    if ok and details ~= nil and tostring(details) ~= "" then
                        row(lines, {"goal", turn, team, -1, index, "", "", oneLine(details)})
                    end
                end
            end
            if sectors then
                for _, id in ipairs(sectors) do
                    if G.Data.GetSectorOwner(id) == player then
                        row(lines, {"aisector", turn, team, id, ai.GetMilitaryValue(player, id) or "",
                            ai.GetMilitaryThread(player, id) or "", ai.GetMilitaryDefense(player, id) or "",
                            ai.GetConquerValue(player, id) or ""})
                    end
                end
            end
        end
    end
end

return function()
    if G.Network.InNetworkMode() or not G.game.started or not G.Game.InMapMode() then return end
    local aiTurn = G.Game.GetCurrentTurn()
    if aiTurn >= nextAISample and teams and next(teams) ~= nil then
        nextAISample = aiTurn + AI_SAMPLE_TURNS
        local aiLines = {}
        guarded(aiLines, aiTurn, "ai", function() sampleAI(aiLines, aiTurn) end)
        if #aiLines > 0 then append(reportName, table.concat(aiLines, "\n") .. "\n") end
    end
    local turn = G.Game.GetCurrentTurn()
    if turn >= nextFed and teams and next(teams) ~= nil then
        nextFed = turn + FED_TURNS
        local fedLines = {}
        guarded(fedLines, turn, "fed", function() sampleFed(fedLines, turn) end)
        if #fedLines > 0 then append(reportName, table.concat(fedLines, "\n") .. "\n") end
    end
    if turn < nextSample then return end
    nextSample = turn + sampleTurns
    local lines = {}
    if not teams or next(teams) == nil then
        teams = {}
        guarded(lines, turn, "players", function() teams = discoverTeams(lines, turn) end)
    end
    if not goods then
        guarded(lines, turn, "goods-list", function()
            goods = goodList()
            for _, good in ipairs(goods) do row(lines, {"goodid", turn, good.id, good.name}) end
        end)
    end
    if goods then guarded(lines, turn, "goods", function() sampleGoods(lines, turn) end) end
    guarded(lines, turn, "tech", function() sampleTechnologies(lines, turn) end)
    guarded(lines, turn, "trade", function() sampleTrade(lines, turn) end)
    guarded(lines, turn, "military", function() sampleMilitary(lines, turn) end)
    guarded(lines, turn, "civil", function() sampleCivil(lines, turn) end)
    guarded(lines, turn, "workshops", function() sampleWorkshops(lines, turn) end)
    guarded(lines, turn, "victory-points", function() sampleVictoryPoints(lines, turn) end)
    if goods then guarded(lines, turn, "totals", function() sampleTotals(lines, turn) end) end
    guarded(lines, turn, "huts", function() sampleHuts(lines, turn) end)
    guarded(lines, turn, "stonesites", function() sampleStoneSites(lines, turn) end)
    guarded(lines, turn, "storehouses", function() sampleStorehouses(lines, turn) end)
    guarded(lines, turn, "layout", function() sampleLayout(lines, turn) end)
    guarded(lines, turn, "staffing", function() sampleStaffing(lines, turn) end)
    guarded(lines, turn, "shop", function() sampleShops(lines, turn) end)
    guarded(lines, turn, "feeding", function() sampleFeeding(lines, turn) end)
    guarded(lines, turn, "bldgs", function() sampleBuildings(lines, turn) end)
    guarded(lines, turn, "sites", function() sampleSites(lines, turn) end)
    guarded(lines, turn, "prestige", function() samplePrestige(lines, turn) end)
    guarded(lines, turn, "upgrades", function() sampleUpgrades(lines, turn) end)
    guarded(lines, turn, "geology", function() sampleGeology(lines, turn) end)
    guarded(lines, turn, "vpstate", function() sampleVpState(lines, turn) end)
    guarded(lines, turn, "territory", function() sampleTerritory(lines, turn) end)
    guarded(lines, turn, "defence", function() sampleDefence(lines, turn) end)
    if #lines > 0 then append(reportName, table.concat(lines, "\n") .. "\n") end
end
