-- Lab only: the AI's own log (AI.GetLogLineCount / GetLogLines / GetLog; argument lists guessed,
-- every call protected and printed before the next one). Look for what the stone goal does.
local emit = ...
local calls = 0
local AT = {[3000] = true, [9000] = true}

local function dump(value, depth)
    if type(value) ~= "table" then return tostring(value) end
    if depth <= 0 then return "{...}" end
    local out, count = {}, 0
    for k, v in pairs(value) do
        count = count + 1
        if count > 60 then out[#out + 1] = "..." break end
        out[#out + 1] = tostring(k) .. "=" .. dump(v, depth - 1)
    end
    return "{" .. table.concat(out, ", ") .. "}"
end

local function try(label, fn, ...)
    emit("debug", "LOG call " .. label .. "\n")
    local ok, a, b = _G.KingfredoProtect(fn, ...)
    local text = ok and (dump(a, 2) .. (b ~= nil and (" | " .. dump(b, 2)) or "")) or ("error " .. tostring(a))
    emit("debug", "LOG " .. label .. " -> " .. string.sub(text, 1, 3000) .. "\n")
    return ok, a
end

return function()
    calls = calls + 1
    if not AT[calls] then return end
    local AI = _G.AI
    for player = 1, 2 do
        local ok, count = try("GetLogLineCount(" .. player .. ")", AI.GetLogLineCount, player)
        try("GetLog(" .. player .. ")", AI.GetLog, player)
        if ok and type(count) == "number" and count > 0 then
            try("GetLogLines(" .. player .. ",1,40)", AI.GetLogLines, player, 1, 40)
            try("GetLogLines(" .. player .. "," .. math.max(1, count - 40) .. "," .. count .. ")", AI.GetLogLines, player, math.max(1, count - 40), count)
        end
    end
end
