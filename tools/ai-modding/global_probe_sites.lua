-- Lab only: free building sites the AI sees (AI.GetBuildingSites(player) -> list of {x, y}),
-- counted per sector at several turns, so they can be compared with the sectors holding stone
-- (map_resources.py). Run with --global-script on a match of about 30,000 turns.
local emit = ...
local calls = 0
local AT = {[2500] = true, [6000] = true, [12000] = true, [20000] = true, [30000] = true}

return function()
    calls = calls + 1
    if not AT[calls] then return end
    local AI, D = _G.AI, _G.Data
    for player = 1, 4 do
        local ok, sites = _G.KingfredoProtect(AI.GetBuildingSites, player)
        if ok and type(sites) == "table" then
            local perSector, total = {}, 0
            for _, site in pairs(sites) do
                local ok2, sector = _G.KingfredoProtect(D.GetSectorID, site.x, site.y)
                if ok2 and type(sector) == "number" then
                    perSector[sector] = (perSector[sector] or 0) + 1
                    total = total + 1
                end
            end
            local ids = {}
            for sector in pairs(perSector) do ids[#ids + 1] = sector end
            table.sort(ids)
            local parts = {}
            for _, sector in ipairs(ids) do parts[#parts + 1] = sector .. ":" .. perSector[sector] end
            emit("debug", "SITES call " .. calls .. " player " .. player .. " total " .. total .. " | " ..
                table.concat(parts, ";") .. "\n")
        else
            emit("debug", "SITES call " .. calls .. " player " .. player .. " error " .. tostring(sites) .. "\n")
        end
    end
end
