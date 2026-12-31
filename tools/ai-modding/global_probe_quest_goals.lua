-- Lab only: why does an AI not take a quest victory point? Every 600 turns one line for each quest goal
-- and for the goals that push VPRatio, for every player with an AI. Reads only.
--   QG <turn> <player> <group> <goal> <significance> | <plan> <validity> <successes>/<failures> <status>
-- A star in front of the plan: the goal is running it now. Goals with "Culture" in the name are never asked
-- for details, that crashes the game (global_probe_goals.lua).
local emit = ...
local calls, queue = 0, {}
local EVERY, FIRST, PAUSE = 600, 1500, 6

local function shorten(details)
    local plans = {}
    for line in string.gmatch(string.gsub(details, "{br}", "\n"), "[^\n]+") do
        local color, plan, validity, good, bad = string.match(line,
            "{color:#(%x+)}class EAI::CPlan(%w+) %(([^)]*)%) %- (%d+)s, (%d+)f")
        if plan then
            plans[#plans + 1] = (color == "00FF00FF" and "*" or "") .. plan .. " " .. validity .. " " .. good .. "/" .. bad
        elseif #plans > 0 then
            local status = string.match(line, "Status: (.*)")
            if status then plans[#plans] = plans[#plans] .. " " .. string.gsub(status, "f$", "") end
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
                        if string.find(name, "Quest", 1, true) and not string.find(name, "Culture", 1, true)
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
        emit("debug", "QG " .. item[1] .. " " .. item[2] .. " " .. item[3] .. " " .. tostring(name) .. " "
            .. tostring(significance) .. " | " .. string.sub(shorten(details), 1, 300) .. "\n")
    end
end
