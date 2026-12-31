-- Lab only: why does an AI do (or not do) something? Uses the game's own inspection
-- functions (docs/AI-NATIVE-REFERENCE.md, section 12). For every player with an AI it
-- prints each goal with group, significance and the state of every plan. One goal every
-- 12 turns, because the output channel is small. Kind 4 of GetGoals would crash the game.
--   GOAL <turn> <player> <group> <goal> <significance> | <plan> <validity> <successes>/<failures> <status> [<placing>] | ...
-- A star in front of the plan: the goal is running this plan now.
local emit = ...
local calls = 0
local EVERY, FIRST, PAUSE = 9000, 1500, 12
-- The text of a placing plan names its building. Culture.xml has a plan with the group
-- InvalidID; for it the game reads address 0 and crashes (0xb093ba, seen in two matches).
-- Goals with "Culture" in the name are therefore listed without details.
local queue, stamp = {}, 0

local function shorten(details)
    local plans = {}
    for line in string.gmatch(string.gsub(details, "{br}", "\n"), "[^\n]+") do
        local color, plan, validity, good, bad = string.match(line,
            "{color:#(%x+)}class EAI::CPlan(%w+) %(([^)]*)%) %- (%d+)s, (%d+)f")
        if plan then
            -- green text = the plan this goal is running
            plans[#plans + 1] = (color == "00FF00FF" and "*" or "") .. plan .. " " .. validity .. " " .. good .. "/" .. bad
        elseif #plans > 0 then
            local status = string.match(line, "Status: (.*)")
            if status then
                -- the game leaves the f of its format text at the end
                plans[#plans] = plans[#plans] .. " " .. string.gsub(status, "f$", "")
            else
                local placing = string.match(line, "Placing: (.*)")
                if placing then plans[#plans] = plans[#plans] .. " [" .. placing .. "]" end
            end
        end
    end
    return table.concat(plans, " | ")
end

return function()
    calls = calls + 1
    local AI, protect = _G.AI, _G.KingfredoProtect
    if calls >= FIRST and (calls - FIRST) % EVERY == 0 then
        queue, stamp = {}, calls
        for player = 1, 4 do
            for kind = 0, 3 do
                local ok, goals = protect(AI.GetGoals, player, kind)
                if ok and type(goals) == "table" then
                    local ids = {}
                    for id, row in pairs(goals) do
                        local name = type(row) == "table" and type(row[1]) == "table" and row[1].text or ""
                        if string.find(name, "Culture", 1, true) then
                            emit("debug", "GOAL " .. calls .. " " .. player .. " " .. kind .. " " .. name .. " " ..
                                tostring(row[2] and row[2].text) .. "% | details skipped\n")
                        else
                            ids[#ids + 1] = id
                        end
                    end
                    table.sort(ids)
                    for _, id in ipairs(ids) do queue[#queue + 1] = {player, kind, id} end
                end
            end
        end
        emit("debug", "GOALS " .. calls .. " queued " .. #queue .. "\n")
    end
    if calls % PAUSE ~= 0 then return end
    local item = table.remove(queue, 1)
    if not item then return end
    local ok, details = protect(AI.GetGoalDetails, item[1], item[3])
    if ok and type(details) == "string" then
        local name, significance = string.match(details, 'Goal "([^"]*)".-Sig%. ([%d%.e%-]+)')
        emit("debug", "GOAL " .. stamp .. " " .. item[1] .. " " .. item[2] .. " " .. (name ~= "" and name or "(engine)") ..
            " " .. tostring(significance) .. " | " .. string.sub(shorten(details), 1, 700) .. "\n")
    end
end
