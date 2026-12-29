-- Lab only: why does a general attack or wait? Reads the AI's own sector table
-- (docs/AI-NATIVE-REFERENCE.md, sections 8 and 9) through the game's inspection functions.
--   ATK <turn> <player> own <sectors> | <sector>:<owner>:<conquer value>:<military>:<threat>:<defence> ...
--   GEN <turn> <player> <goal> <significance> | <details of the general's goal>
-- ATK lists foreign sectors with a conquer value, the best first. One line every 12 turns.
local emit = ...
local calls = 0
local FIRST, EVERY, PAUSE, SHOWN = 1500, 1500, 12, 14
local queue = {}
local sectors

local function discover(protect)
    local found, open = {}, {}
    local function add(id)
        if type(id) == "number" and id >= 0 and not found[id] then
            found[id] = true
            open[#open + 1] = id
        end
    end
    for player = 1, 4 do
        local ok, kind, id = protect(_G.Buildings.GetCastleOfPlayer, player)
        if ok and kind and id then
            local good, sector = protect(_G.Buildings.GetSectorOfBuilding, kind, id)
            if good then add(sector) end
        end
    end
    local index = 1
    while index <= #open do
        for _, name in ipairs({"GetSectorStreetNeighbors", "GetSectorPassages"}) do
            local read = _G.Data[name]
            local ok, near = false, nil
            if read then ok, near = protect(read, open[index]) end
            if ok and type(near) == "table" then
                for _, id in ipairs(near) do add(id) end
            end
        end
        index = index + 1
    end
    table.sort(open)
    return open
end

local function short(value)
    value = tonumber(value) or 0
    return value == math.floor(value) and tostring(value) or string.format("%.2f", value)
end

local function sectorLine(player, protect)
    local AI, own, rows = _G.AI, 0, {}
    for _, id in ipairs(sectors) do
        local owner = _G.Data.GetSectorOwner(id)
        if owner == player then
            own = own + 1
        else
            local ok, value = protect(AI.GetConquerValue, player, id)
            if ok and (tonumber(value) or 0) > 0 then
                local cells = {tostring(id), tostring(owner), short(value)}
                for _, name in ipairs({"GetMilitaryValue", "GetMilitaryThread", "GetMilitaryDefense"}) do
                    local good, number = protect(AI[name], player, id)
                    cells[#cells + 1] = good and short(number) or "?"
                end
                rows[#rows + 1] = {tonumber(value), table.concat(cells, ":")}
            end
        end
    end
    table.sort(rows, function(a, b) return a[1] > b[1] end)
    local parts = {}
    for index = 1, math.min(#rows, SHOWN) do parts[index] = rows[index][2] end
    return own .. " of " .. #sectors .. ", " .. #rows .. " targets | " .. table.concat(parts, " ")
end

return function()
    calls = calls + 1
    local AI, protect = _G.AI, _G.KingfredoProtect
    if calls >= FIRST and (calls - FIRST) % EVERY == 0 then
        if not sectors or #sectors == 0 then sectors = discover(protect) end
        for player = 1, 4 do
            queue[#queue + 1] = {"ATK", calls, player}
            for kind = 0, 3 do
                local ok, goals = protect(AI.GetGoals, player, kind)
                if ok and type(goals) == "table" then
                    for id, entry in pairs(goals) do
                        local name = type(entry) == "table" and type(entry[1]) == "table" and entry[1].text or ""
                        if name == "" or string.find(name, "General", 1, true) then
                            queue[#queue + 1] = {"GEN", calls, player, id, kind}
                        end
                    end
                end
            end
        end
    end
    if calls % PAUSE ~= 0 then return end
    local item = table.remove(queue, 1)
    if not item then return end
    local head = item[1] .. " " .. item[2] .. " " .. item[3] .. " "
    if item[1] == "ATK" then
        local ok, line = protect(sectorLine, item[3], protect)
        emit("debug", head .. "own " .. tostring(line) .. "\n")
    else
        local ok, details = protect(AI.GetGoalDetails, item[3], item[4])
        if ok and type(details) == "string" then
            emit("debug", head .. "k" .. item[5] .. " " .. string.sub(string.gsub(details, "[\r\n]+", " / "), 1, 500) .. "\n")
        end
    end
end
