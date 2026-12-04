# WePlay AI opponents

Four AI opponents join [Kingfredo](KINGFREDO.md). Each has its own portrait,
its own strategy folder under `Config/AI/` and a character:

| AI | Folder | Portrait index | Castle | Character | Start base |
| --- | --- | --- | --- | --- | --- |
| Queen Marry X | `QueenMarryX` | 23 | Graubart | research focus, active trade | `ClericTrade` |
| Highpriest Fab | `HighpriestFab` | 24 | Herrmann | strong military focus, military research only, no trade | `MilitaryCleric` |
| Lord George II | `LordGeorgeII` | 25 | Muntz | trade focus, active trade | `Trade` |
| Lady Ute | `LadyUte` | 26 | Ramirez | passive military that entrenches but retakes sectors she once held, active trade, victory points from sectors and quests | `TradeMilitaryNonAgg` |

The castle name of an AI profile selects one of the castle designs in
`Config/Castles.xml` (the castle forge). Kingfredo has Grimhold (base type
05). The four WePlay AIs each get an original design on a different base
type that fits their character: Graubart (type 01, many church parts) for
Queen Marry X, Herrmann (type 03, gargoyles, arrow slits and military parts)
for Highpriest Fab, Muntz (type 04, trade windows) for Lord George II and
Ramirez (type 02, walls and shields) for Lady Ute. None of them is used by
Kingfredo or by the original skirmish AIs Ludowig, Zoe and Balderus.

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

[run_tournament.py](../tools/ai-modding/run_tournament.py) runs the tournament
on one or more Gold test copies under `work/`, one match per copy at a time,
so two copies run two matches side by side. Each copy needs the lab container
grant (`lab_container.py grant`). Before every match the archive pair is
rebuilt from the current strategy modules, so every match uses the latest
revision of each AI; the build receipt is kept in the case directory.

- **Seats:** the five WePlay AIs (Kingfredo and the four above) play four at
  a time; one sits out in turn and the seats rotate.
- **Maps:** the map changes with every match. The default rotation uses four
  skirmish maps with four player slots: Grassland Mesa, Glacier Vale, Twin
  Peaks and Tower Island (`--maps` selects others).
- **End of a match:** the runner ends the game shortly after the observer
  reports a winner, when no victory point changed for `--stalemate-turns`
  turns (default 60,000), or after `--max-minutes` (default 28). The copy is
  restored in every case; a copy that could not be restored takes no further
  match.
- **Results:** one line per match in `work/kingfredo-matches/tournament.private.jsonl`
  (map, seats, revisions, outcome) and, with `--results-dir`, the full
  analysis per match.

`run_bot_match.py` takes `--roster "A,B,C,D"` (display names in seat order),
`--map`, `--max-minutes` and `--stalemate-turns` for single matches. A match
only checks for running clients of its own game copy, so parallel copies do
not block each other's restore. Create `work/stop-tournament` to stop after
the running matches.

Each game instance needs about 1.5 GB of memory. The lab channel reads the
game's memory in small chunks and skips a scan when memory runs short
(match 52 failed with a `MemoryError` while the machine's commit charge was
nearly exhausted).
