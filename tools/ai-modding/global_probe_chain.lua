-- Lab only: the goals of the meat chain and every High goal that runs. Reads only.
--   CG <turn> <player> <group> <goal> <significance> | <plans, * = running>
-- Goals with "Culture" in the name are never asked for details, that crashes the game.
local emit = ...
local calls, queue = 0, {}
local EVERY, FIRST, PAUSE = 1000, 1000, 6
local WANT = {"Chain", "Opening", "AnimalEarly", "ButcherPerSource", "GoodAnimal", "GoodFancyFood", "Animalhunt"}
local function wanted(name)
    for _, part in ipairs(WANT) do if string.find(name, part, 1, true) then return true end end
    return false
end

local function shorten(details)
    local plans = {}
    for line in string.gmatch(string.gsub(details, "{br}", "\n"), "[^\n]+") do
        local color, plan, validity, good, bad = string.match(line,
            "{color:#(%x+)}class EAI::CPlan(%w+) %(([^)]*)%) %- (%d+)s, (%d+)f")
        if plan then
            plans[#plans + 1] = (color == "00FF00FF" and "*" or "") .. plan .. " " .. validity .. " " .. good .. "/" .. bad
        elseif #plans > 0 then
            local status = string.match(line, "Status: (.*)")
            local placing = string.match(line, "Placing: (.*)")
            if status then plans[#plans] = plans[#plans] .. " " .. string.gsub(status, "f$", "")
            elseif placing then plans[#plans] = plans[#plans] .. " [" .. placing .. "]" end
        end
    end
    return table.concat(plans, " | ")
end

return function()
    calls = calls + 1
    local AI, protect = _G.AI, _G.KingfredoProtect
    if calls >= FIRST and (calls - FIRST) % EVERY == 0 then
        queue = {}
        for player = 1, 4 do
            for kind = 0, 3 do
                local ok, goals = protect(AI.GetGoals, player, kind)
                if ok and type(goals) == "table" then
                    local ids = {}
                    for id, row in pairs(goals) do
                        local name = type(row) == "table" and type(row[1]) == "table" and row[1].text or ""
                        if (kind == 0 or wanted(name)) and not string.find(name, "Culture", 1, true)
                                then ids[#ids + 1] = id end
                    end
                    table.sort(ids)
                    for _, id in ipairs(ids) do queue[#queue + 1] = {calls, player, kind, id} end
                end
            end
        end
    end
    if calls % PAUSE ~= 0 then return end
    local item = table.remove(queue, 1)
    if not item then return end
    local ok, details = protect(AI.GetGoalDetails, item[2], item[4])
    if ok and type(details) == "string" then
        local name, significance = string.match(details, 'Goal "([^"]*)".-Sig%. ([%d%.e%-]+)')
        local plans = shorten(details)
        if wanted(tostring(name)) or string.find(plans, "*", 1, true) then
            emit("debug", "CG " .. item[1] .. " " .. item[2] .. " " .. item[3] .. " " .. tostring(name) .. " "
                .. tostring(significance) .. " | " .. string.sub(plans, 1, 300) .. "\n")
        end
    end
end
