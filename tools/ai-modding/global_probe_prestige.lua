-- Lab only: prestige and culture of every player over the game (global state),
-- to see why Kingfredo falls behind in prestige.
local emit = ...
local calls = 0
local EVERY = 1000

local function call(fn, ...)
    local ok, a, b = _G.KingfredoProtect(fn, ...)
    if ok then return a, b end
    return "err"
end

return function()
    calls = calls + 1
    if calls % EVERY ~= 0 then return end
    local D, L = _G.Data, _G.LogicStats
    local parts = {}
    for player = 1, 4 do
        parts[#parts + 1] = player .. ": points " .. tostring(call(D.GetPrestigePoints, player))
            .. " level " .. tostring(call(D.GetPrestigeLevel, player))
            .. " deployed " .. tostring(call(D.GetPrestigeLevelDeployed, player))
            .. " culture " .. tostring(call(D.GetCulture, player))
            .. " used " .. tostring(call(D.GetUsedCulture, player))
            .. " vp " .. tostring(call(L.GetVictoryPointsOfPlayer, player))
    end
    emit("debug", "prestige call " .. calls .. " | " .. table.concat(parts, " ; ") .. "\n")
end
