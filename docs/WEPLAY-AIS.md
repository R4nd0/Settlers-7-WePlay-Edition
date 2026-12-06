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

## Archive writer

`bba.Archive.add` (in [tools/lan/bba.py](../tools/lan/bba.py)) adds new files
and their missing folders to a production BBA archive without an external
tool. Existing entries, payloads and links stay byte for byte; new entries
are appended to the directory and linked at the end of their folder's
sibling chain, as S7Packer links them, and the filename hash table is
rebuilt for all entries (CRC32 of the backslash path, linear probing,
S7Packer's table size). New files are stored gzip-compressed. The format
follows S7Packer (MIT), as the rest of `bba.py` does.

`build_kingfredo.py` writes `Shr.bba` with it by default; `--packer` still
selects S7Packer 1.2. On the real Gold `Shr.bba` the 95 files of the five
WePlay AIs are added in 0.2 seconds, every original file stays identical,
the directory tree reaches all 906 entries and every name resolves through
the hash table. Lab match 77 loaded such an archive: all four AI profiles
were found, Kingfredo's portrait passed the observer's check, and the match
ran 139,000 turns without a fault. `tests/test_bba_add.py` covers the writer
with an invented archive.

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

## Victory point tuning (December 2026)

Goal: more victory points for the AIs, sooner, from the rc4.17 Stable
strategies (Kingfredo 13, Queen Marry X 4, the other three 5). Every round
played the same six matches (1-3 and 101-103: same maps and seats) on two Gold
lab copies at x20, without NEO logistics (its Gold pins need the unrelocated
image, which the lab container does not get). All changes are XML only.

| Round | Change | Revisions (K / Q / F / G / U) |
| --- | --- | --- |
| baseline | rc4.17 Stable | 13 / 4 / 5 / 5 / 5 |
| 1 | grain reserve (12) and a second grain farm goal; Queen Marry X builds a bookbindery as soon as she has a church | 14 / 5 / 6 / 6 / 6 |
| 2 | one more mint while gold piles up (`gold_mint_goal`, up to four) | 15 / 6 / 7 / 7 / 7 |
| 3 | one more iron smelter while iron ore piles up and one more smithy while iron piles up (`armoury_goals`, up to three each) | 16 / 7 / 8 / 8 / 8 |

Observed in the lab (total points held by all AIs, mean over the matches):

| Round | Decided | Mean win turn | 10k / 20k / 30k / 40k / 60k | Mean held |
| --- | --- | --- | --- | --- |
| baseline | 3 of 5 | 100,596 | 2.2 / 3.2 / 4.0 / 4.8 / 6.6 | 5.42 |
| 1 | 5 of 6 | 102,068 | 2.2 / 3.8 / 4.8 / 5.7 / 7.2 | 6.67 |
| 2 | 4 of 6 | 138,260 | 2.2 / 3.7 / 4.2 / 5.7 / 7.8 | 6.68 |
| 3 | 5 of 6 | 99,496 | 2.2 / 3.5 / 4.8 / 5.7 / 7.0 | 6.45 |

(The baseline's match 1 hung at turn 0 on an ungranted case directory and is
missing.) Against the baseline, round 3 held more points over the game in all
five paired matches and decided Tower Island (match 101), which the baseline
left open. The first 20,000 turns did not get faster in any round. Rounds 1-3
differ by less than the spread between maps; six matches cannot separate them.

- **Bottlenecks found:** grain at 0-7 until turn 25,000 (round 1); gold at
  20-86 with one or two mints and coins at 0-10 (round 2 raised coins to
  14-54 by turn 60,000); then weapons at 0-6, with Lord George II holding 46
  iron ore and 4 iron (round 3 doubled the smithies of Queen Marry X and
  Highpriest Fab on Grassland Mesa).
- **Characters:** Lady Ute (sectors, trade posts, prestige) won 4 of 5
  matches in round 3; Kingfredo fell to 0.25 points per match and needs his
  own round (weak armies despite weapons in stock); Lord George II stays at
  about 1 point.
- **Not reachable from XML:** town sector, technology and castle domination
  victory points get no native goal, and the native statistic plans cannot be
  used in strategy XML ([KINGFREDO-NATIVE-AI.md](KINGFREDO-NATIVE-AI.md#victory-point-goals)).

`vp_speed.py` reports these numbers for any set of match directories
(`--json` keeps them for comparisons).

Lab fixes made on the way: `run_tournament.py` grants its matches directory to
the lab container (an ungranted directory left restored archives without the
container's access and the game stopped with "Access denied" for Shr.bba), and
the lab channel skips a lost block after 20 seconds. The score report writes
one block per 1,000 turns, so one lost block had held every later score back
until the runner's no-progress stop ended a running game (round 2 match 101,
round 3 matches 3 and 103 before their reruns).

## Team matches and the team coordinator (December 2026)

Lab tournaments now play two WePlay AIs as a team against two original AIs
(`run_tournament.py --teams`: every pair of WePlay AIs against every pair of
Ludowig, Zoe and Balderus; the teams swap slots every four matches). Team
victory points are pooled, and `LogicStats.GetWinningInfo` returns the
winning team. `vp_speed.py` reports team wins and the points of each side.

Baseline (matches 201-210, round 3 strategies): the original AIs won all 9
decided matches. Princess Zoe and Field Marshal Ludowig collect trade posts,
technologies and prestige early; the WePlay AIs hold as many sectors and
soldiers but convert fewer of them into points.

`--global-script` runs a Lua module on every turn in the global (simulation)
state, through `GlobalCallback_OnTurnUpdate` in `Script/globalState.lua`.
That state runs in lockstep on every client, so it is the place for
multiplayer-safe AI logic. Probes found:

- `Game.GetCurrentTurn()` in that hook stopped the simulation; count calls.
- `Data.GetSectorOwner` with an unknown sector id crashes the game natively;
  discover sectors from `Buildings.GetCastleOfPlayer` (type, id),
  `Buildings.GetSectorOfBuilding(type, id)` and `Data.GetSectorStreetNeighbors`.
- `AI.GetGoals(player, 0)` lists the goal file names, so WePlay AIs are
  recognised by their prefixes (`Kingfredo`, `Queen`, ...).
- There is no team getter in that state. The game's own local-to-global
  command channel (`LinkGlobalFunc` -> `ExposeGlobalFunc`) delivers the
  roster, but the registry behind it loads after `globalState.lua` and was
  missing entirely on Tower Island (matches 204 and 208).

[team_coordinator.lua](../tools/ai-modding/team_coordinator.lua) (with the
local sender [team_roster.lua](../tools/ai-modding/team_roster.lua)) uses
`AI.SetSectorScriptValueMultiplier`: one focus enemy per team, contested
neutral sectors to one teammate, victory point sectors raised. Matches
201-210 with the coordinator, same seats and maps:

| Run | Original wins | WePlay side 10k / 20k / 30k / 40k / 60k | Original side |
| --- | --- | --- | --- |
| without | 9 of 9 | 1.3 / 1.56 / 2.0 / 1.78 / 2.56 | 1.7 / 3.0 / 3.33 / 3.78 / 5.89 |
| with | 9 of 9 | 1.6 / 1.6 / 2.1 / 2.0 / 2.3 | 1.4 / 2.9 / 2.9 / 4.4 / 5.8 |

No effect beyond the spread: the coordinator changed only 0-4 sectors per AI,
because the AIs border few sectors at a time. It stays a lab tool and is not
part of the release; the gap to the original AIs is in trade posts,
technologies and prestige, which the strategy XML has to address.
