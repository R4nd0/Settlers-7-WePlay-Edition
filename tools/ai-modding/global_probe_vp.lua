-- Lab only: names of the native victory point goals (AI.GetGoals(player, 2))
-- over the game, and the victory points with their types and display texts, so
-- strategy preferences can weight one victory point goal per AI by name.
local emit = ...
local calls = 0
local seen = {}
local AT = {[6000] = true, [12000] = true, [20000] = true}

local function call(fn, ...)
    local ok, a, b = _G.KingfredoProtect(fn, ...)
    if ok then return a, b end
end

return function()
    calls = calls + 1
    if not AT[calls] then return end
    local L, AI = _G.LogicStats, _G.AI
    if false then
        local ids = call(L.GetVictoryPointIDs) or {}
        for _, id in ipairs(ids) do
            emit("debug", "vp " .. tostring(id) .. " type " .. tostring(call(L.GetTypeVP, id))
                .. " profile " .. tostring(call(L.GetProfileIDVP, id))
                .. " class " .. tostring(call(L.GetClassVP, id))
                .. " category " .. tostring(call(L.GetCategoryVP, id))
                .. " text " .. tostring(call(L.GetDisplayTextVP, id)) .. "\n")
        end
    end
    -- Kinds 0-3 only: AI.GetGoals(player, 4) crashes the game natively.
    for player = 1, 4 do for kind = 0, 3 do
        local goals = call(AI.GetGoals, player, kind)
        if type(goals) == "table" then
            local names = {}
            for id, goal in pairs(goals) do
                local name = type(goal) == "table" and type(goal[1]) == "table" and goal[1].text or "?"
                local value = type(goal) == "table" and type(goal[2]) == "table" and goal[2].text or "?"
                names[#names + 1] = tostring(name) .. "=" .. tostring(value)
                seen[name] = true
            end
            table.sort(names)
            emit("debug", "goals" .. kind .. " call " .. calls .. " player " .. player .. ": " .. table.concat(names, " ") .. "\n")
        end
    end end
end
