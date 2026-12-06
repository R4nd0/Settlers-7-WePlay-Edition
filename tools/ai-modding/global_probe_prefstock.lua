-- Lab only: does EAI::CPlanModifyVariable change a stock target (PrefStock)?
-- Every 1000 hook calls: grain/plank/stone stock of each player and the
-- grain goals plus the probe goal (name, list value, AI.GetGoalDetails text).
local emit = ...
local calls = 0

local function call(fn, ...)
    local ok, a, b = _G.KingfredoProtect(fn, ...)
    if ok then return a, b end
end

local WATCH = {["GoodGrain.xml"] = true, ["KingfredoGrain.xml"] = true, ["KingfredoPrefStockProbe.xml"] = true,
    ["GoodPlank.xml"] = true, ["KingfredoPlank.xml"] = true}

local function oneLine(value)
    return (tostring(value):gsub("[\r\n]+", " | "))
end

return function()
    calls = calls + 1
    if calls % 1000 ~= 0 then return end
    local AI, L, D, N = _G.AI, _G.LogicStats, _G.Data, _G.Profiles_AINames
    for player = 1, 4 do
        local folder = call(N.GetAIProfileFolderName, player)
        local stock = {}
        for _, good in ipairs({"Grain", "Plank", "Stone", "Flour", "Bread"}) do
            stock[#stock + 1] = good .. "=" .. tostring(call(L.GetGoodCount, D.Goods[good], player))
        end
        emit("debug", "psp call " .. calls .. " player " .. player .. " " .. tostring(folder) .. " "
            .. table.concat(stock, " ") .. "\n")
        for kind = 0, 3 do  -- kind 4 crashes natively
        local goals = call(AI.GetGoals, player, kind)
        if type(goals) == "table" then
            for id, goal in pairs(goals) do
                local name = type(goal) == "table" and type(goal[1]) == "table" and goal[1].text or "?"
                local value = type(goal) == "table" and type(goal[2]) == "table" and goal[2].text or "?"
                local plain = tostring(name):gsub("{color:#%x+}", "")
                if calls == 1000 and player == 1 then
                    emit("debug", "psn kind " .. kind .. " " .. tostring(id) .. " " .. plain .. " = " .. tostring(value) .. "\n")
                end
                if WATCH[plain] or plain:find("Probe") or plain:find("Obs") then
                    emit("debug", "psg call " .. calls .. " player " .. player .. " " .. tostring(id) .. " "
                        .. tostring(name) .. " = " .. tostring(value) .. " :: "
                        .. oneLine(call(AI.GetGoalDetails, player, id)) .. "\n")
                end
            end
        end
        end
    end
end
