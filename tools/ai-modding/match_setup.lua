-- Four-bot roster for the offline match: all Hard, one team each unless the
-- staging script passes teams (one team number per slot, e.g. {1,1,2,2}).
-- The staging script passes the roster (AI display names, slot order).
local G, roster, map, teams = ...
map = map or "Maps/Skirmish/s02_m06_Grassland_Mesa"
roster = roster or {"Kingfredo", "Field Marshal Ludowig", "Princess Zoe", "King Balderus"}
assert(#roster == 4, "expected four AI names")
teams = teams or {1, 2, 3, 4}
assert(#teams == 4, "expected four team numbers")
local setup = G.MapSetup

G.Network.SetGameMode(1)
G.map.loadSetupMapConfig(map)
setup.SetCoopMode(0)
local players = setup.GetActivePlayers(true)
assert(#players == 4 and setup.GetAvailableSlots() == 4, "expected four slots")

local catalog = {}
for _, profile in ipairs(setup.GetAINamesListSorted()) do
    assert(catalog[profile.name] == nil, "ambiguous AI profile")
    catalog[profile.name] = profile.profileID
end
local assigned = {}
for slot, name in ipairs(roster) do
    local player = players[slot]
    local profile = assert(catalog[name], "missing AI profile: " .. name)
    assert(not assigned[player] and not setup.IsNeutralPlayer(player), "invalid playing slot")
    assigned[player] = true
    setup.SetPlayerTypeAI(slot)
    setup.SetProfileID(slot, profile)
    setup.SetAIDifficultyLevelByPlayerID(player, 2)
    setup.SetAIPeacefulFlagByPlayerID(player, false)
    setup.SetTeamAffiliation(player, teams[slot])
end

assert(setup.IsValid(), "engine rejected an all-AI roster")
local final = setup.GetActivePlayers(true)
assert(#final == #roster, "active roster changed")
for slot, player in ipairs(players) do
    assert(final[slot] == player and setup.IsAIPlayer(player), "engine did not retain the AI")
    assert(setup.GetProfileIDByPlayerID(player) == catalog[roster[slot]], "profile changed")
    assert(setup.GetAIDifficultyLevelByPlayerID(player) == 2, "difficulty changed")
    assert(setup.GetAIPeacefulFlagByPlayerID(player) == false, "peaceful flag changed")
    assert(setup.GetTeamAffiliation(player) == teams[slot], "team changed")
end
return roster
