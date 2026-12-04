# WePlay AI opponents

Four AI opponents join [Kingfredo](KINGFREDO.md). Each has its own portrait,
its own strategy folder under `Config/AI/` and a character:

| AI | Folder | Portrait index | Character | Start base |
| --- | --- | --- | --- | --- |
| Queen Marry X | `QueenMarryX` | 23 | research focus, active trade | `ClericTrade` |
| Highpriest Fab | `HighpriestFab` | 24 | strong military focus, military research only, no trade | `MilitaryCleric` |
| Lord George II | `LordGeorgeII` | 25 | trade focus, active trade | `Trade` |
| Lady Ute | `LadyUte` | 26 | passive military that entrenches but retakes sectors she once held, active trade, victory points from sectors and quests | `TradeMilitaryNonAgg` |

## How they are built

[weplay_ais.py](../tools/ai-modding/weplay_ais.py) lists the profiles. Each
profile has a strategy module in [tools/ai-modding/ais/](../tools/ai-modding/ais/)
that starts from an original strategy folder (`BASE`), changes or adds XML
files and records a `REVISION`. Strategies are XML only, so every client of a
multiplayer game runs them identically.

[build_kingfredo.py](../tools/ai-modding/build_kingfredo.py) adds every profile
to the same archive pair as Kingfredo: the strategy files, the portrait
texture under `Graphics/Textures/GUI/<slug>_portrait.png` (a 256 × 256 atlas
with the same three cut-outs as Kingfredo's), an `AINameProfile` entry in
`Script/profiles/ainames.lua` and a portrait lookup in
`Script/local/ui/iconFactory.lua`. The build receipt lists each profile's
base, revision, files and portrait under `other_profiles`. The description
texts reuse original AI descriptions until the AIs get their own.

## Lab tournament

`run_bot_match.py --roster "A,B,C,D"` sets the four AIs of a lab match by
display name, in seat order. The tournament rotates the five WePlay AIs
(Kingfredo and the four above): four play, one sits out, and the seats
rotate. Before each match the archive is rebuilt from the current strategy
modules, so every match uses the latest revision of each AI. The match
telemetry and `analyze_match.py` report every AI by name.
