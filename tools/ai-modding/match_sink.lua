-- Output channel of the offline four-bot match. The retail game gives Lua no
-- working file output (G.Game.WriteToFile writes nothing, io is absent), so
-- each block stays in memory as one string
-- "KFTEL|<origin>|<sequence>|<length>|<body>" in a ring of recent blocks;
-- run_bot_match.py reads them from the process. body is "<stream>\n<text>".
-- origin tells apart scripts that may run in separate Lua states.
-- Returns emit(stream, text).
if _G.KingfredoEmit then return _G.KingfredoEmit end
local keep = 256
local ring = {}
local sequence = 0
local origin = string.match(tostring(ring), "(%x+)$") or "0"

local function emit(stream, text)
    sequence = sequence + 1
    local body = stream .. "\n" .. text
    ring[(sequence - 1) % keep + 1] = "KFTEL|" .. origin .. "|" .. sequence .. "|" .. #body .. "|" .. body
end

-- pcall and xpcall do not return in this game's Lua; a coroutine catches errors
-- the same way. Returns true, results... or false, message.
_G.KingfredoProtect = function(fn, ...)
    -- coroutine.create needs a Lua function; wrap C functions too.
    return coroutine.resume(coroutine.create(function(...) return fn(...) end), ...)
end

_G.KingfredoEmit = emit
return emit
