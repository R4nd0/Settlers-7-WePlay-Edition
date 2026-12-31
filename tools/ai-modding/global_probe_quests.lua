-- Lab only: what would it cost an AI to take a neutral sector with clerics or traders instead of
-- soldiers, and which quests do the camps of the map offer? Reads only.
--   QAPI <table> <names>                          once: the functions this Lua state really has
--   QID  <profile id> <name>                      once: names of the two conquest quests
--   QST  <turn> <player> <sector> <own border 0/1> <owner> <camp> | <quest id>:<profile>:<name>:<startable> units{..} goods{..} | ...
-- One line every 6 turns, because the output channel is small.
local emit = ...
local calls, queue, sectors = 0, {}, nil
local AT = {[3000] = true, [9000] = true, [18000] = true, [30000] = true}
local protect = _G.KingfredoProtect

local function flat(value, depth)
    if type(value) ~= "table" then return tostring(value) end
    if (depth or 0) > 2 then return "..." end
    local parts = {}
    for key, inner in pairs(value) do parts[#parts + 1] = tostring(key) .. "=" .. flat(inner, (depth or 0) + 1) end
    table.sort(parts)
    return "{" .. table.concat(parts, ",") .. "}"
end

-- One fixed order of arguments. The price functions take (quest, player, camp) and do not check the
-- player: a camp in its place ends the game with an access violation. Never try orders here.
local function try(fn, ...)
    if not fn then return "none" end
    local ok, a, b = protect(fn, ...)
    if ok and a ~= nil then return flat(a) .. (b ~= nil and "/" .. flat(b) or "") end
    return "?" .. string.sub(string.gsub(tostring(a), "%s+", " "), 1, 60)
end

local function near(id)
    local found = {}
    for _, name in ipairs({"GetSectorStreetNeighbors", "GetSectorPassages"}) do
        local ok, list = protect(_G.Data[name], id)
        if ok and type(list) == "table" then for _, other in ipairs(list) do found[other] = true end end
    end
    return found
end

local function discover()
    local found, open = {}, {}
    local function add(id)
        if type(id) == "number" and id >= 0 and not found[id] then found[id] = true open[#open + 1] = id end
    end
    for player = 1, 4 do
        local ok, kind, id = protect(_G.Buildings.GetCastleOfPlayer, player)
        if ok and kind and id then
            local good, sector = protect(_G.Buildings.GetSectorOfBuilding, kind, id)
            if good then add(sector) end
        end
    end
    local index = 1
    while index <= #open do for id in pairs(near(open[index])) do add(id) end index = index + 1 end
    table.sort(open)
    return open
end

local function campLine(turn, player, sector, border)
    local Q = _G.Quest
    local ok, category, camp = protect(_G.Buildings.GetCampOfSector, sector)
    if not ok then return "camp error " .. tostring(category) end
    if category == nil or camp == nil then return nil end
    local parts = {}
    local good, list = protect(Q.GetQuestList, camp, player)
    if good and type(list) == "table" then
        for _, quest in pairs(list) do
            local _, profile = protect(Q.GetProfileIDByQuestID, quest)
            local _, kind = protect(Q.GetName, quest)
            parts[#parts + 1] = tostring(quest) .. ":" .. tostring(profile) .. ":" .. tostring(kind) .. ":"
                .. try(Q.IsStartable, quest, category, camp, player, 0, 0)
                .. " units" .. try(Q.GetAdaptedUnitCosts, quest, player, camp)
                .. " goods" .. try(Q.GetAdaptedGoodCosts, quest, player, camp)
        end
    end
    return tostring(border) .. " " .. tostring(_G.Data.GetSectorOwner(sector)) .. " " .. tostring(category) .. "/" .. tostring(camp) .. " | " .. table.concat(parts, " | ")
end

return function()
    calls = calls + 1
    if calls == 200 then
        for _, name in ipairs({"Quest", "Logic", "GUI", "AI", "Data", "ELQst"}) do
            local names = {}
            for key in pairs(type(_G[name]) == "table" and _G[name] or {}) do names[#names + 1] = tostring(key) end
            table.sort(names)
            for index = 1, math.max(1, #names), 10 do
                queue[#queue + 1] = "QAPI " .. name .. " " .. table.concat(names, " ", index, math.min(index + 9, #names))
            end
        end
        for _, name in ipairs({"DefaultProselytismQuest", "DefaultBribeQuest", "DefaultAttackQuest"}) do
            local profile = _G[name]
            queue[#queue + 1] = "QID " .. tostring(type(profile) == "table" and profile.m_ID or profile) .. " " .. name
        end
        queue[#queue + 1] = "QID feedback " .. flat(_G.Feedback and _G.Feedback.Quest or "none")
    end
    if AT[calls] then
        sectors = sectors or discover()
        for player = 1, 4 do
            local own = {}
            for _, id in ipairs(sectors) do if _G.Data.GetSectorOwner(id) == player then own[id] = true end end
            for _, id in ipairs(sectors) do
                local border = 0
                for other in pairs(near(id)) do if own[other] then border = 1 end end
                if (border == 1 or (player == 1 and calls == 3000)) and not own[id] then
                    queue[#queue + 1] = {calls, player, id, border}
                end
            end
        end
    end
    if calls % 6 ~= 0 then return end
    local item = table.remove(queue, 1)
    if type(item) == "string" then emit("debug", item .. "\n")
    elseif item then
        local ok, line = protect(campLine, item[1], item[2], item[3], item[4])
        if line then emit("debug", "QST " .. item[1] .. " " .. item[2] .. " " .. item[3] .. " " .. string.sub(tostring(line), 1, 1500) .. "\n") end
    end
end
