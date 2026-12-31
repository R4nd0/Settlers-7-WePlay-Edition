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

**Hidden matches:** `run_bot_match.py --hidden` (also `run_tournament.py --hidden`) plays on
a desktop of its own; no window appears and mouse and keyboard stay free. It needs DXVK,
so leave out `--native-renderer`. Only one hidden match runs at a time: with two, both
stopped computing turns (cause open), so a lock file refuses the second. The game copy must
be below `work/` or one of the permitted lab folders, and it is refused if Windows would ask
a firewall question for it.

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

## Earlier trade and research, owner settings (December 2026)

Cause of the gap: the WePlay strategies kept stock targets (`...PrefStock`)
above the starting stock for goods that training consumes (novice 1 beer,
brother 1 book, any merchant rank 1 garment; start: beer 5, book 3, garment 4).
While the stock stayed below its target the AIs did not train, so the first
trade post came at 12-16k turns and research started near 20k.

Changes (all strategy XML, multiplayer-safe):

- No stock target on goods that training consumes (beer, books, garments,
  jewellery, horses, wheels, weapons, coins): whoever can train trains
  (`cap_training_reserves`, all five AIs).
- The branch office goal carries a goal-name weight, so trading AIs post early.
- Lord George II and Lady Ute get the trade cleric's church and research goals.
- Each AI weights one victory point by its native goal name (a goal's name can
  be a preference; its significance is multiplied, see
  `Shared/Preferences.xml`): Lady Ute `TradePosts`, Queen Marry X
  `MostTechnologies` and `ChurchUpgrade`, Highpriest Fab `Army` and
  `MostKilledSoldiers`, Kingfredo `Culture` (highest prestige). Lord George II
  has none: quest victory points have no goal name. The names come from
  `AI.GetGoals(player, 2)` in the global state; kinds 0-3 are safe, kind 4
  crashes the game natively.
- Owner settings: [owner-settings.json](../tools/ai-modding/owner-settings.json)
  holds the owner's per-AI preference values (`null` removes one) and goal
  policies (`_goal_policies`: Low, Normal or High; missing goals are copied
  from `Config/AI/Shared/Goals`). They are applied last to every WePlay AI.
  The editable table lives in the lab folder and is merged into the JSON.

Revisions: Kingfredo 19, Queen Marry X 10, Highpriest Fab 12, Lord George II
11, Lady Ute 11. Pack digest `da246547…`, Shr outputs Gold `0b0a6b51…`, History
`8750cd8a…`.

Matches 201-210 (2 WePlay AIs as a team against 2 original AIs, x20; average
victory points per side at 10k / 20k / 30k / 40k / 60k turns):

| Run | WePlay wins | WePlay side | Original side |
| --- | --- | --- | --- |
| rc4.17 strategies | 0 of 9 | 1.3 / 1.56 / 2.0 / 1.78 / 2.56 | 1.7 / 3.0 / 3.33 / 3.78 / 5.89 |
| no training stock targets, VP weights | 1 of 7 decided | 1.6 / 1.56 / 2.0 / 2.33 / 2.44 | |
| owner settings, first table | 2 of 10 | 1.8 / 2.3 / 2.2 / 2.0 / 2.6 | 1.9 / 2.4 / 2.8 / 4.1 / 5.3 |
| owner settings, second table | 4 of 10 | 1.6 / 2.2 / 2.6 / 2.3 / 3.4 | 1.8 / 2.6 / 2.6 / 3.8 / 4.9 |

With the second table: Lord George II 12.8 trade posts per match (first at
2.9k turns), Lady Ute 4.5 (3.1k), Queen Marry X 6.5 technologies (first at
5.3k), Highpriest Fab 5.8 (7.4k). Open: George and Ute research nothing
despite their church, Kingfredo stays weak (0.2 technologies, 2.2 posts), and
the special trading outpost has no goal name to weight. These are lab results
on Gold copies; the release needs a new crossplay catalog approval for the
new Shr outputs.

## Research first, building material, aggressive generals (December 6, 2026, evening)

Owner feedback from watched test games, all strategy XML:

- Kingfredo builds his church first: the stronghold and the branch office now
  wait for a church (`after_church`). Before, the branch office took the first
  site at turn ~500 and the church came at turns 9,000 to 33,000. Church weight
  5.0, research and church upgrade 3.0, trade goals 0.2; his secondary goals
  (mints, smelters, smithies, armament, food boost, geologist) are Normal,
  his fortifications Low.
- Kingfredo and Queen Marry X upgrade the church as soon as it stands
  (`church_upgrade_early`; brothers need the upgraded church) and Kingfredo
  gets Queen's bookbindery goal. Queen's church upgrade and research goals are
  High again (the owner table had them Low).
- All five: generals attack (`attacking_generals`: AttackMode 7, Aggressive
  true; Lord George II and Lady Ute were passive); plain food from fishing
  grounds first, one fisher's hut per step (`fish_first`); a second placing
  goal each for stonecutters, sawmills and woodcutters (`stone_goal`,
  `material_goals`); stock targets grain 5, gold 2, wood 10 (the table had
  grain 0, which stopped farms, and wood 5).
- Lobby icons: the description index picks an original AI's text with its
  focus icons (decoded from the original `ainames.lua`): Kingfredo 8
  (research, military), Queen 3 (research, trade), Fab 11 (military,
  research), George and Ute 7 (trade, military).
- Stock targets are fixed preferences; the global Lua API has no setter for
  them (see `work/ai-lab/global-api-probe2.private.log`).

Matches 201-210, 2 WePlay AIs against 2 original AIs, x20 (run r24; the later
matches already had the church upgrade and bookbindery goals and one fisher's
hut per step, the earlier ones not):

| Run | WePlay wins | WePlay side 10k / 20k / 30k / 40k / 60k | Original side |
| --- | --- | --- | --- |
| owner settings, second table (r20) | 4 of 10 | 1.6 / 2.2 / 2.6 / 2.3 / 3.4 | 1.8 / 2.6 / 2.6 / 3.8 / 4.9 |
| this round (r24) | 6 of 10 | 2.1 / 2.7 / 3.4 / 3.2 / 4.5 | 1.4 / 1.7 / 1.9 / 2.9 / 4.1 |

Kingfredo's church stood at turns 501-506 in all four of his matches (first
technology 3.5k-6.5k); Queen Marry X researched 3-10 technologies from 3.5k-5.5k.
Revisions: Kingfredo 20, Queen Marry X 11, Highpriest Fab 13, Lord George II
12, Lady Ute 12. Pack `e53e1c35…`; the description indices change Interface.bba.

## Stock targets that grow during the game (December 6, 2026, night)

Owner: the stock targets should grow during the game, for every good the AI
needs. Stock targets (`<Good>PrefStock`) are fixed preferences; the AI never
changes them at runtime and the Lua API has no setter. A lab probe (matches
401-410, `global_probe_prefstock.lua`) showed that `<Good>Stock`,
`<Good>Requests` and `<Group>Count` are filled on every evaluation, so each
WePlay AI now gets one late goal per good (`late_material_goals`,
`Goals/<AI><Good>Late.xml`, 24 per AI, all strategy XML):

- High policy; need is high while the stock is below a higher target, at least
  `start` workshops stand and fewer than `limit`; each time the goal acts it
  places one workshop.
- Building material always grows: planks, stone (targets about 40, up to 5
  sawmills/stonecutters), grain (about 30, up to 6 farms) and wood (about 40,
  up to 6 woodcutters, foresters where no woodcutter fits).
- Every other good only while it is requested (`<Good>Requests` above 0),
  from the first workshop on, up to 2-4 workshops (targets 8-20).
- Plain food grows through bakeries only (more fisher's huts empty the fishing
  grounds); hunters, coking plants and wells stay with the shared goals.

Wood needed its own fix: the game tears down woodcutters whose forest is cut,
and the shared forester goal (Normal) waits for inefficient woodcutters. In
r25 match 215 Kingfredo had 0-1 wood from turn 6,000 on (15% of the time) and
his sawmills stood idle (owner: he ran out of planks); his wood goal stayed off
because fewer than two woodcutters stood. Without the opening gate and with
the forester plan, the same match (r26) kept his wood above 1 all game:

| Kingfredo from turn 5,000 (same map and roster) | Wood at 0-1 | Wood mean | Plank mean | Grain min / mean |
| --- | --- | --- | --- | --- |
| late goals, wood gated (r25 match 215) | 15% | 38 | 39 | 0 / 12 |
| wood ungated with foresters (r26 match 215) | 0% | 29 | 30 | 5 / 32 |

The probe (`global_probe_late.lua`, one line per late goal) showed plank,
stone, flour, coin, plain food and beer goals at significance 0.83 within the
first 6,000 turns. Matches 211-214 (r25, before the wood fix) against the same
four r24 matches: WePlay side 2.25 / 2.5 / 3.25 / 4 / 4.75 points at
10k-60k against 2.25 / 3.25 / 4 / 3.75 / 5.25, 2 wins (one match without a
winner) against 3 — within the spread of four matches; mean WePlay plank
stock at 20k rose from 18 to 30, stone from 26 to 32, wood from 7 to 15.
Revisions: Kingfredo 21, Queen Marry X 12, Highpriest Fab 14, Lord George II
13, Lady Ute 13. Pack `b90563f0…`.

## AI points score (90-minute scenario)

The AIs are tuned by points for what they do, in a scenario of fixed length:
54,000 turns = 90 game minutes (100 ms per turn at x1, 5 ms at x20; 60 minutes
showed hardly any fights between the AIs). Speeds above x20 do not work in the
bot lab: 3 ms (x33) and 2 ms (x50) stall at turn 1. Run with `--max-turns 54000`
(also in `run_tournament.py`) and score the case directories:

    python tools/ai-modding/ai_points.py work/ai-lab/matches-X

The table is [ai_points.json](../tools/ai-modding/ai_points.json) (owner's
AI_Points_Training.xlsx): goods produced, soldiers / clerics / merchants /
generals / workers trained, enemy soldiers killed, clerics and merchants used
up. The report gives each AI's mean at 10/20/30/40/60/90 minutes, the category
sums (kills split into players and neutrals), the top goods and units, and the
team sides.

Telemetry: `gtotal` / `utotal` (cumulative `GetTotalGoodProduction`,
`GetTotalSettlerProduction`, `GetTotalSettlerLoss`), `vpstate` and `nloss`.

Kills, checked in three 4-AI free-for-all matches (500-502, x20, 54,000 turns):

- Players: the victory-point statistic `Generalissimo` (`GetPlayerStateForVP`)
  counts soldiers killed per player, exactly, and only soldiers of other
  players. AI soldier losses minus these kills match the neutrals' losses
  (match 501: 162 - 53 = 109 against 112 neutral losses). Fights with neutrals
  are not in the statistic.
- Neutrals own sector id 13 (previous owner of most sectors); their soldier
  losses are `nloss` (88 / 112 / 96 per match). The game does not say who killed
  them: per 500-turn interval they are credited to the AIs in proportion to
  their own soldier losses. The sum is exact (equals the neutral losses), the
  split between the AIs is an estimate.
- Player kills are valued at the mean kill points of the soldier types the AIs
  lost (the statistic counts soldiers, not types).
- "Use" is the loss of clerics and merchants, assumed to be research and trade
  consumption; it is not separated from other deaths.

Baseline, matches 500-502 (mean points after 90 minutes; Kingfredo / Highpriest
Fab / Queen Marry X: 2 matches, Lady Ute / Lord George II: 3):
Kingfredo 8956, Highpriest Fab 8284, Queen Marry X 7950, Lady Ute 7021,
Lord George II 5299. Lord George II lags in goods (2890 against about 3700) and
in clerics (research/trade use 100 against 1300).

## Foresters one to one (December 2026)

Owner: Kingfredo built more forester huts than woodcutter huts. Matches 510-515
(baseline, hut counts from telemetry `huts`, mean after turn 6,000): 5.5 forester
against 3.3 woodcutter huts (Kingfredo 5.3 : 3.5, Queen Marry X 6.6 : 3.3, Lord
George II 5.6 : 3.0, Lady Ute 5.0 : 2.6). Causes: the shared forester goal wants up
to four more foresters while woodcutters are inefficient, and the late wood goal
placed a forester with every woodcutter. `build_kingfredo.balanced_forester_goal`
replaces `Goals/Forester.xml` for all five AIs: a forester hut is wanted only while
fewer stand than woodcutter huts; the late wood goal no longer places foresters.

Same maps and seats again (matches 510, 511, 513, 514): woodcutter : forester huts
3.2 : 3.2 (Kingfredo), 3.4 : 3.2, 3.6 : 3.8, 3.3 : 3.2. Wood and plank production
unchanged. Points after 90 minutes differ between the two series (Kingfredo 9024
-> 6860, Lord George II 7131 -> 6392), but single matches vary by up to 10,000
points for one AI (Kingfredo 3,028 to 13,032 with the same code), so three or four
matches cannot show an effect; compare only series of many matches. Two of six
matches in each series did not start (turn 0) or stopped early.

## Stone drought (December 2026)

Outliers (3,000 against 9,000-13,000 points for the same AI) come from stone:
housing needs stone, and when stone production stops the population limit freezes
(66-88 against 170-215), so no further soldiers, clerics or workers are trained.
Matches 500-528 (telemetry `huts` with stonecutter huts, `geology`):

- Stone from stonecutters ends at 65-100 in total (nearby rocks gone, stonecutter
  huts back to 0 by 30,000 turns). Further stone: geologists (miners switched
  to geologist mode, blueprint from the street upgrade), conquest rewards, trade.
- Geologist mode runs from 20,000-40,000 turns with 3-9 mines; in several matches
  Highpriest Fab, Lord George II and Queen Marry X never get the blueprint.
- Highpriest Fab (match 521): church and well took the starting stone (16 -> 3),
  the three stonecutter huts were placed at turn 2,500-5,000 and never finished
  (stone stuck at 3, zero produced).
- Tried: goal name weight 3.0 on the stone goals ("stone first"): no effect (first
  stonecutter at turn 4,365 against 3,922, stone to 30,000 turns 82 against 83); removed.
- Lab: 3 of 9 matches per series stop at turn 0 (start hang), which costs
  measuring time.

## Stone gate, tools, start hang (December 2026)

Series of 9 matches on the same maps and seats (520-528), 4 AIs each, 54,000 turns;
only matches that started count (24, 24 and 20 AI runs):

| Series | Mean points | Median | Lowest | Tool stock 0 | Tools made | Stone to 30k / total |
| --- | --- | --- | --- | --- | --- | --- |
| baseline | 7035 | 7193 | 2518 | 11 % | 38 | 83 / 153 |
| stone gate (church and well wait for a stonecutter, stock 8 or no stone source) | 7581 | 7385 | 4604 | 11 % | 37 | 94 / 161 |
| + toolmaker food boost right behind the butcher, up to 8 stonecutters | 7450 | 7470 | 4987 | 3 % | 44 | 92 / 157 |

- The gate removes the stone dead ends (lowest value 2518 -> 4604) but delays the
  first church (mean turn 5,265 -> 9,196; Lady Ute 17,000). Kingfredo fell from 9429
  to 6325 in that series (4 matches, one church at turn 10,589; may be spread).
- Toolmaker food priority (`ToolmakersShop` 23.5 behind the butcher at 24; 19.5 in
  Kingfredo's conqueror list behind the butcher at 20; new for Lady Ute and Lord
  George II): tool stock 0 only 3 % of the samples instead of 11 %.
- Stone from stonecutters stays at about 157 in total, whatever the limit: the AIs
  own 4-8 sectors but stonecutter huts stand in only 1-3 of them (telemetry
  `stonesites`). Stone sources of conquered sectors stay unused (owner screenshot,
  match at turn 25,053: stone markers with 40 left and no hut next to them).
- `StoneSourceNeed` (CAnalyzeExpansionNeed with StonePile only) is in the gate as
  "no stone source", its values are not verified.
- Start hang: about one match in three stops at turn 1 right after the start (same
  first telemetry rows as healthy matches). `run_tournament.py` now plays such a
  match again, at most twice, and keeps the hung case as `match-N-stalledK`.

## Stonecutters after the first rocks (December 2026)

Matches 520-528 with sector telemetry (`sector`, `stonesites`, `storehouses`):

- Conquered sectors get a storehouse in 143 of 146 cases, a median 1,016 turns after
  the conquest; so a missing storehouse is not why stonecutters are missing.
- Only 38 of the 146 conquered sectors ever get a stonecutter hut (median 11,340
  turns after the conquest). Which of them hold rocks is not known; the game
  gives no per-sector rock count to the XML (`CAnalyzeResources` writes maps only).
- Every AI builds exactly three stonecutter huts at the start, in the home sector.
  They empty their rocks at turn 10,000-25,000 and are torn down; with none left the
  late stone goal (it needed one standing: `start=1`) never acted again, so in about
  half of the runs no stonecutter came back for the rest of the match (zero huts
  51 % of the time after turn 15,000).
- `LATE_MATERIAL['Stone']` now has `start=0` (like wood): the goal also places when none
  stands. Result over 36 AI runs per series (same code otherwise): no stonecutter
  after turn 15,000 only 22 % of the time (before 51 %), stone in total 176 (153),
  mean points 7530 (7151), lowest 4896 (3338).

## Map resources (December 2026)

`tools/ai-modding/map_resources.py` reads the resource entities of a skirmish map from
`Maps.bba` (nothing is written) and counts them per sector:

- `MapData.bin.gz` is a `bin1` container, not gzip. Each entity is its name (one length
  byte plus text) followed by a count word and three floats: world x, world y, amount.
  Resource names: `StonePile`, `IronMine`, `GoldMine`, `CoalMine`, `FishingGround`,
  `HuntingGround`.
- `SectorData.xml` holds the sector borders as loops of int32 cell pairs; one world unit
  is 1/100 cell, and the index of the sector in the file is the game's sector id. Check:
  the castles from `Info.xml` land in the sectors where the lab AIs placed their first
  stonecutters (Glacier Vale 15 / 9 / 26 / 21).

Stone per map (sectors with stone piles, piles, total amount): Grassland Mesa 9 / 52 /
9,473; Glacier Vale 13 / 47 / 7,992; Twin Peaks 12 / 58 / 9,518; Tower Island 16 / 76 /
13,245. A home sector holds three piles (Glacier Vale 171 to 924).

Stone matches 520-528 against the map data (218 sectors that the AIs owned): 94 hold stone,
and 81 of those got a stonecutter hut (86 %); of the 124 without stone piles, one did. So
stonecutters are placed where stone is. The AIs own a stone sector without a hut in 82 % of
the samples, and the stone stock sits at 10-49 for 86 % of them (median 21).

## Stone sectors: building sites, placement (December 2026)

Lab probes with `--global-script` (`global_probe_sites.lua`, `global_probe_log.lua`), match 520,
Grassland Mesa:

- `AI.GetBuildingSites(player)` returns the free building sites of a player as a list of
  `{x, y}` (the group argument changes nothing). Counted per sector: 800-1,000 free sites in
  every owned stone sector, also in conquered ones from turn 6,000. Missing space is not why only
  one stone sector has stonecutter huts at a time (the second gets them after the first is
  empty).
- `AI.GetLog*` return nothing useful (one `STOP` line; only profiler output is ever written, see
  AI-NATIVE-REFERENCE.md section 12).
- Tried and removed (36 AI runs each, matches 520-528): stone goal need up to stock 60-80 and a
  negative map of the own stonecutter huts in the placement helper (`Mode 1`, `Value -1`):
  stone in total 174 against 176, points 7200 against 7530, huts in two sectors at once 19 %
  of the time against 13 %. No gain.
- Next step agreed with the owner: geologists earlier (street upgrade 0.98 and geologist 0.99
  above the church and stronghold upgrades, below Consumers).

## Geologists earlier (December 2026)

Owner: raise the geologist blueprint above the church and stronghold upgrades.
`owner-settings.json` for all five AIs: `StreetUpgradeBPPrefValue` 0.98 (the geologist is
its child), `GeologistBPPrefValue` 0.99, `ConsumersBPPrefValue` 1.0 (church, branch office and
stronghold must stay first; Kingfredo's base had 0.9).

Matches 520-528 (32 AI runs; match 520 ended by victory points at turn 25,857 and is left
out), against the series with the same code and the old values (36 runs):

| | before | after |
| --- | --- | --- |
| Geologist blueprint reached | 25 of 36 | 32 of 32 |
| Median turn of the blueprint | 22,152 | 11,832 |
| First mine switched to geologist (median) | 25,677 | 17,370 |
| Mines in geologist mode (mean peak) | 4.8 | 6.7 |
| First church (mean turn) | 6,852 | 6,205 |
| Stone to 30,000 / in total | 91 / 176 | 108 / 199 |
| Points after 90 minutes (mean) | 7,530 | 7,671 |

Per AI (points, blueprint): Fab 8,720, Queen Marry X 8,548, George 7,243, Lady Ute 7,177,
Kingfredo 6,879 (each 6-7 runs). The church did not come later. Hung starts: 4 of 12
starts, replayed by the retry (match 528 twice).

## Tools and iron (December 2026)

Kingfredo's weak runs (lowest third of 49 runs, 5,298 points against 9,792): not lost
fights (0.1 sectors lost against 0.4) and not fewer resources (same sectors and mines at turn
15,000), but an economy that lags from the start: grain, flour, coal, novices and cloth begin
4,000-17,000 turns later, and the tool stock is empty for 23 % (turns 10,000-30,000) and 39 %
(30,000-54,000) of the time against 3 % in the strong runs. Tools need iron; the iron
smelter's own worker needs a tool, so with tool stock 0 no smelter is staffed (in the worst
runs ore was mined and coal stood, but 0 iron came). The first smelter stood at turn 10,000
in almost no run.

- `ToolmakersShop` fancy food right behind the butcher (23.5 against 24; 19.5 in Kingfredo's
  list against 20) lowered the empty-stock share from 11 % to 3 % earlier.
- `EARLY_IRON`: one iron mine and one smelter, on demand (not continuous), placed from the
  start as soon as an iron deposit is owned; the normal late goals take over later. A first
  version only placed them once the tool stock fell below about 12-17; Kingfredo's stock
  stays near 16 until about turn 10,000, so he had no iron mine in 6 of 7 runs at turn 10,000
  (owner saw it); without that gate the mine comes in the first minutes. Series 520-528 against the geologist series: first iron at turn 13,042 against
  16,325, iron by turn 30,000 16 against 15, tools by turn 30,000 24 against 21, empty tool
  stock 6 % / 11 % against 12 % / 13 %, points 7,981 against 7,671 (32 runs each).
- Tried and removed: a second food boost goal that gives smelter, iron mine and coal mine
  fancy food while ore or coal stock is low (owner idea: only at the start): all five AIs lost
  about a third of their points (5,082), first iron at turn 22,082. Two goals with
  `CPlanFoodBoost` do not work side by side; a change has to go into the single list.
- New telemetry rows `staffing` (toolmakers, smelters, iron mines: standing and staffed).

Series 520-528, three variants of `EARLY_IRON` (32 AI runs each; the geologist series is the
baseline):

| | baseline | with tool gate | without gate (current) |
| --- | --- | --- | --- |
| Points (mean / lowest) | 7,671 / 4,145 | 7,981 / 3,453 | 8,148 / 4,658 |
| Tool stock 0 (10-30k / 30-54k) | 12 % / 13 % | 6 % / 11 % | 2 % / 4 % |
| Tools by turn 30,000 | 21 | 24 | 27 |
| Iron by turn 30,000 / 54,000 | 15 / 48 | 16 / 52 | 20 / 60 |
| First iron ore / iron (median turn) | 14,600 / 16,325 | 15,555 / 13,042 | 13,056 / 9,286 |

Kingfredo 6,879 -> 7,576 (first iron at turn 11,302, iron mine standing at turn 10,000 in
more runs). One AI in a run of 9 stopped at turn 40,120 (match 526) and is left out.

## Building and generals (December 2026)

Owner: building material piles up while the construction queue is empty and there is free
space; generals are rarely or never recruited.

Measured with the new `bldgs` telemetry (series 520-528, 32 AI runs):

- Net new buildings per 1,000 turns: 4.2 (to turn 10,000), 2.7, 2.2, 1.5, 0.7 (turn
  40,000-54,000); in the same time plank 22 -> 36, stone 24 -> 45, wood 12 -> 63 in stock.
- 2,400-4,100 free building sites per AI (`AI.GetBuildingSites`), 3 constructors for most
  of the game (4-5 at the end), 13-24 residences after 90 minutes.
- Generals: 1.0-1.3 alive at the end for all five AIs (Kingfredo exactly 1 in 6 of 6 runs).
  The goal `TrainGenerals` already has policy High/Normal; a general costs 10 coins and 1
  weapon, and coins reach 10 in only 9-24 % of the samples (both together 3-16 %); a whole game
  yields about 100 coins, which the soldiers use up. So the coin economy limits generals.
- `housing_goal`: `WaitForConstruction` back to `false` (the shared goal's value; it had been
  set to `true`, one residence at a time). Series 520-528: points 8,528 against 7,795 (36 and
  32 runs), but buildings (133 against 131) and residences (18 against 20) did not change, so
  the gain is not explained; kept because it is the game's own behaviour.

## Coins (December 2026)

A game yields 112-165 coins (matches 520-528, series housing/build, 68 AI runs); the soldiers
use about 80-100 of them, a general costs 10, and the stock averages 4-6 (0 in 10-14 % of the
samples). Gold made (96-134) matches coins made, so gold limits coin; mints (1.6-2.3) and
coal (145-208) do not. Each AI owns 1-2 gold deposits (map data), a mine gives about 69 gold
in 90 minutes, and the first gold comes only at turn 9,000-18,000 (median 14,567; 10 of 36 AIs
own no gold deposit at turn 10,000).

Tried and removed: up to two gold mines on demand from the start (`EARLY_IRON['Gold']`, 36
runs): first gold at turn 15,833 (14,567), gold 106 (120), coins 125 (126), points 8,155 (8,528).
The wait is not the placement. Telemetry `staffing` now also lists gold mines and mints.

## Second general (December 2026)

Owner: one general leads at most 35 military units; the second general makes sense from about
25 units. Lab: 94 runs with one general peaked at 35 units (median 27), 10 runs with two at up to
60 (median 46). In 48 runs that reached 30 units with one general only 15 got a second one, although
10 coins and a weapon were ready in 41 % of those samples.

Tried and removed: one goal per extra general (`TrainGenerals` plan with a single general in its list,
need from `MilitaryValue`), thresholds 30-36 (never acted), 12-18 and 8-14 (36 runs each): a second
general in 8 of 36 runs, at turn 44,000-50,000 (median), often with a small army (1-18 units). The
variable `MilitaryValue` is about half the number of units, but the timing did not follow the
threshold, so something else decides when a general is hired (condition of the plan or the
game). Points 8,790-9,220 against 8,528 in the base series: not a reliable gain.

### Original AIs and the second general (December 2026)

`run_tournament.py --seats 'A,B,C,D;E,F,G,H'` plays fixed seats (one list per match), here the eight
original AIs (matches 600/601, Grassland Mesa, x20, 54,000 turns; names as in the game catalogue:
Field Marshal Ludowig, Princess Zoe, King Balderus, Countess Emilia; Country Bumpkin Rupert, Princess
Loretta, Maid Marielle, Druid Mystizia). Calling `run_bot_match.py` directly with these rosters hung
at start (menu); through the tournament they run.

Only 2 of the 8 hired a second general, both `GeneralB` (the first entry of the shared list), at
turn 50,336 (King Balderus) and 52,851 (Princess Loretta), with 13-14 units alive (peaks 27-28)
and 2-3 coins left in stock right after the hire, weapons 10-19, one stronghold each. Countess
Emilia peaked at 35 units and hired none. So the original AIs recruit as rarely and as late as the
WePlay AIs (turn 44,000-50,000); no trigger beyond the coins appeared.

Tried and removed: `CoinPrefStock` 10.00f for all five AIs (owner idea: hold 10 coins for the general;
the value is set at the start and cannot change later, so it applies from turn 1). Checked in the built
Preferences.xml of every profile. 36 runs: a second general in 5 of 36 (as before), at turn 51,400
(46,885), soldiers trained 52 (54), coin stock 5.8 (4.8), points 8,264 (8,528). A stock target on coins
does not hold coins back from soldier training (unlike beer, books or garments for clerics and merchants).

## Food chains (December 2026)

Owner, from the economy screens: plain food is easiest through fish, one fisher per fishing ground;
meat through hunters, one per sector with game, and at least one butcher per hunter or pig farm.
Map data (`map_resources.py`, now with `HuntingGroundSpawn`): game in 8-24 sectors, 40-62 spawns per
map; fishing grounds in 6-12 sectors (4-5 in a home sector on Glacier Vale and Twin Peaks, none in the
home sectors on Grassland Mesa and Tower Island).

Before: first pig at turn 18,088 (median), first sausage 20,125, fancy food stock below 5 in 54 % of the
samples up to turn 10,000 and 60 % from 10,000 to 30,000 (108 AI runs).

Early goals (`EARLY_IRON` table, on demand, from the start): a pig farm (1), `Animal#hunt` hunters' huts
(up to 3), `PlainFood#fish` fishers' huts (up to 4) and `butcher_per_source_goal` (a butcher is wanted while
there are fewer butchers than hunters' huts plus pig farms, up to 6). The table keys may carry `#name`
for several goals per good.

Series 520-528 (36 AI runs each):

| | base | pig farm + butcher | hunters + fishers + butchers per source |
| --- | --- | --- | --- |
| First animal / sausage (median) | 19,623 / 20,125 | 15,113 / 20,131 | **9,028 / 14,577** |
| Sausage by turn 30,000 / 54,000 | 40 / 157 | 54 / 179 | **72 / 205** |
| Fancy food stock < 5 (to 10k / 10-30k) | 54 % / 60 % | 47 % / 52 % | 53 % / **33 %** |
| Goods points | 3,888 | 3,842 | 4,019 |
| Points (mean) | 8,528 | 8,521 | 8,566 |

The chain starts earlier, but the points do not move yet: brothers and fathers (4.0 / 0.89) still wait
for books (first paper turn 33,000-39,000 for the cleric AIs).

## Upgrades of church, stronghold and branch office (telemetry, December 2026)

Row `upgrades,turn,team,group,count,max_level,max_possible,upgradable` (on every change; groups Church,
Stronghold, BranchOffice, Cathedral). Source: `Buildings.GetBuildingUpgradeLevel` (level of the best
building; -1 while it is under construction, 0 when it stands), `GetBuildingMaxUpgradeLevel` (church 3,
stronghold 2, branch office 2) and `IsUpgradePossible` (number of buildings that can be upgraded now).
Probe match 520, 30,000 turns: Queen Marry X church built 8,523, upgrade possible from 12,546, level 1 at
24,601 and level 2 at 29,620 (12,000 turns between possible and done); Highpriest Fab church upgrade
possible from 20,078, none done by 30,000; Lord George II branch office level 1 at 29,119 (possible from
25,105). The levels can now be matched with the first books, brothers, fathers and trade posts.

### What the upgrades cost and when they happen (series 520-528 with the upgrade telemetry)

Probe row `upgradecost` (while an upgrade is possible): level 1 of church, stronghold and branch office
costs 10 planks, 2 iron and 10 stone; level 2 of the church 10 planks, 3 iron, 10 stone.

Cleric AIs (21 runs), median turn: church built 7,033, upgrade possible 17,078, level 1 31,714, level 2
40,784; first brother 37,040 (1,016 turns after level 1 in every run), first book 38,190 (760 turns after
level 1), first father 44,563; the bookbindery stood and was staffed at 25,133, so books and brothers
wait for the church upgrade (owner's impression confirmed). Possible -> level 1: church 12,361 turns,
stronghold 12,336, branch office 8,560. Per AI (church): Highpriest Fab possible 17,078, level 1 31,192;
Kingfredo 13,035 and 38,693 (his street and geologist values 0.98/0.99 stand above the church upgrade
0.97); Queen Marry X 19,585 and 31,714.

Traders: a merchant prince follows branch office level 1 by 1,014 turns (82 % of the runs), a merchant
lord only 16,399 turns after it (level 2 at about 35,000-48,000).

The wait is not the material: in 65 % of the waiting samples plank >= 10, stone >= 10 and iron >= 2 were all
in stock (iron missing in 21 %, plank 5 %, stone 3 %). After "possible" the order comes 4,000-12,000 turns
later (flag drops to 0; median 10,084 Fab church, 8,051 Kingfredo, 7,334 Queen) and the upgrade is done 2,500-5,000
turns after the order.

### Upgrade goals (December 2026)

`upgrade_goals` adds one high-policy goal per standing building type (church, stronghold, branch
office) that orders `CPlanUpgradeConsumer` as soon as the strategy's own `<Group>Count` is Available
(matches 520-528, 8 complete runs against the earlier series, points mean over 54,000 turns).

- First level-1 turn (median): Highpriest Fab church 31,192 -> 23,738, Kingfredo church 38,693 -> 30,737;
  Queen Marry X church unchanged (31,714 -> 32,668); strongholds and branch offices unchanged (28-47k).
- Points: Queen 10,383 -> 11,552, Fab 9,031 -> 9,796, Lord George II 9,513 -> 7,957, Lady Ute 8,488 -> 8,551,
  Kingfredo 8,190 -> 8,181; all AIs 9,103 -> 9,260. Eight runs per series: only the cleric gain is plausible,
  George's drop needs a repeat. The goal alone does not fix stronghold/branch office timing; materials
  (iron 21-26% missing) and the three builders remain the suspects.

**Repeat (same matches 520-528, 8 complete runs) did not confirm it, so the goals are no longer used.**
Church level 1 (median): Fab 32,197 and Kingfredo 31,998 (the 23,738 / 30,737 of the first run were noise),
Queen 31,969; stronghold 34-42k, branch office 37-42k. Points: Queen 9,466, Fab 8,964, George 7,945,
Ute 6,696, Kingfredo 8,947; all AIs 8,383 (first run 9,260, series without the goals 9,103). George lost
about 1,600 points in both runs. The upgrade is not held back by a missing goal; the order comes late
for another reason (builders, material or prestige order) and is still open. `upgrade_goals` stays in
`build_kingfredo.py` but is not called.

### Church value 0.995 and early goldsmith (December 2026, matches 520-528, 9 runs each)

- `ChurchUpgradeBPPrefValue 0.995f` for Fab, Queen Marry X and Kingfredo (above geologist 0.99): church level 1
  (median) Fab 31,192 -> 13,293 / 17,057 (two series), Queen 31,714 -> 29,441 / 33,207, Kingfredo 38,693 ->
  31,420 / 28,667. Points: Fab 9,031 -> 9,622 / 8,901, Queen 10,383 -> 10,379 / 9,353, Kingfredo 8,190 ->
  8,156 / 9,279. Only Fab's upgrade is clearly earlier; the points effect is inside the noise. Kept.
- Early goldsmith (one, on demand) for George and Ute made it worse: George lords 6.7 -> 0.1, jewelry 28 -> 4.7,
  points 9,513 -> 6,866, Ute 8,488 -> 6,828. Not used (`EARLY_GOLDSMITH` stays in the code, parameter
  `goldsmith`, off). Without it George still reached only 7,353 and 2 lords, so his drop against the earlier
  series is not the goldsmith: run-to-run spread with nine matches is large (about +-1,000 points per AI).

### George alone against three Country Bumpkin Rupert, with and without the early goldsmith (matches 520-528, 9 runs each)

Lab only: `WEPLAY_EARLY_GOLDSMITH=1` switches the goldsmith on for George and Ute. Rupert is no proven
peaceful AI (about 10-15 soldiers by turn 20,000, like George); no fights were analysed.
George (mean per run): points 8,561 -> 6,588 (Rupert 7,801 -> 8,011); branch office level 1 at turn 27,677 -> 39,739
(only 6 of 9 reached it); gold 118 -> 78, iron 47 -> 35, jewelry 25 -> 13 (less, not more), coins 217 -> 150,
weapons 6.5 -> 2, musketeers 44 -> 31, pikemen 18 -> 14, merchants 26 -> 10, princes 10 -> 5; tools unchanged
(46 / 45), horses and wheels unchanged. The goldsmith clearly costs George, in a field without attackers too, so
the loss is not a result of fights. Owner (December 2026): George needs prestige to upgrade the trade post
before his trade route activity starts, which fits the later level 1 and the missing princes and lords.

### George: prestige level 5 gates the branch office upgrade (matches 520-528, George vs three Rupert, 9 runs)

Telemetry `prestige,turn,team,points,level,deployed,culture,used_culture` (Data.GetPrestige*, on change).
Prestige level 5 first reached (turn) -> branch office level 1 (turn): 18,577 -> 23,094; 14,554 -> 33,237;
25,638 -> 28,162; 29,656 -> 32,689; 18,628 -> 23,162; 9,553 -> 28,699; 12,052 -> 15,566; 26,630 -> 31,651;
23,617 -> 29,142. In 7 of 9 runs level 1 follows level 5 by 2,500-5,500 turns (the build time); in two it
comes about 19,000 turns later (other reasons). Level 5 itself comes at 9,500-29,700 (median 18,600), at
15-35 prestige points. The owner's note (George needs prestige before the trade post upgrade) holds:
the way to an earlier upgrade is earlier prestige, not a better upgrade goal.

### George: Culture 3.0 worse, no church better (George vs three Rupert, matches 520-528, 9 runs each)

| George | base | Culture 3.0 | no church / upgrade / research |
| --- | --- | --- | --- |
| prestige level 5 (median) | 18,628 | 24,678 | 20,613 |
| branch office built | 4,525 | 8,541 | 8,036 |
| branch office level 1 | 28,699 | 31,168 | 24,632 |
| points | 8,975 | 8,100 | 10,125 |
| merchants / princes / lords | 28.1 / 14.4 / 6.7 | 23.6 / 10.7 / 3.6 | 41.6 / 22 / 8.3 |

Culture 3.0 pulls building room and material to prestige sources and delays level 5 and the office: reverted.
Without church (owner: whoever does not research needs no church; novices were never trained beyond the
starting four) George has +13% points and clearly more traders. Revision 10 of `lord_george_ii.py` drops
`trade_research_goals` (ChurchLvl0, ChurchUpgrade, ResearchTech) and the Low entries in owner-settings.
Lady Ute still has the church; the same test is open for her.

### Lady Ute with and without church (vs three Rupert, matches 520-528; lab switch `WEPLAY_NO_CHURCH=1`)

With church (7 complete runs) / without (9): points 8,902 / 8,405, merchants 20.9 / 24.6, princes 8 / 8, lords 0 / 1.7,
branch office level 1 at 28,870 / 27,160, prestige level 5 at 10,545 / 10,551. No gain for Ute (inside the noise),
so she keeps the church; George's gain from dropping it is not transferable one to one.

### Branch office timing: Rupert vs George

Rupert places the branch office by turn 504 and it stands at 2,005 (all 27 cases); George places it at 4,525
(8,036 without church) and it stands at 7,532 (10,555), with more buildings by turn 2,000 (31 against 21
in match 522: stonecutters, foresters and further own goals). Which strategy folder Rupert uses is unknown
(no mapping found in the archives). Idea: make George's own early goals wait for the branch office.

## George: constructor and housing goals wait for the branch office (December 2026)

Idea from the Rupert comparison. George vs 3 Rupert, 9 matches, medians, against the
no-church series: branch office placed/standing 8,036 -> 4,519, level 1 24,632 -> 24,704,
level 5 prestige 20,613 -> 21,118, points 10,125 -> 8,959 (merchants 41.6 -> 37.4,
princes 22 -> 17.2, lords 8.3 -> 6.1). The office comes about 3,500 turns earlier, but
nothing downstream improves (level 1 is gated by prestige level 5), points are inside
noise or lower. Left as lab switch `WEPLAY_GEORGE_GATE=1`, off by default. The stone
goal has no rule set and was not gated.

## Versus of the five mod AIs (December 2026)

9 matches 520-528 at 54,000 turns, x20, four of the five AIs per match (rotating seats and
maps), all current revisions, George's branch office gate off. Points table, mean (median),
n = games with a complete score, wins = highest score in the match:

| AI | n | mean | median | wins |
|---|---|---|---|---|
| Queen Marry X | 7 | 10,731 | 11,598 | 4 |
| Highpriest Fab | 7 | 9,254 | 9,878 | 1 |
| Kingfredo | 7 | 8,881 | 8,865 | 3 |
| Lady Ute | 8 | 7,287 | 6,230 | 1 |
| Lord George II | 7 | 6,711 | 6,633 | 0 |

George scores 10k against three Rupert but only 6.7k against the mod AIs; Ute 8.4k vs 7.3k.
The two traders lose ground when the opponents are not passive (military pressure and
competition for sectors), Queen leads. Spread per AI is large (about +-3,000), n is small.

## Versus on four more maps and conclusion (December 2026)

Matches 530-538, same setup (54,000 turns, x20, four of five AIs, rotating seats), maps Crows
Nest, The Race, Badland Ridge, Whitewater Falls (match 531 ended at 50,388 turns, no score):

| AI | n | mean | median | wins |
|---|---|---|---|---|
| Kingfredo | 6 | 11,581 | 11,056 | 4 |
| Lord George II | 6 | 10,596 | 12,439 | 3 |
| Queen Marry X | 7 | 10,270 | 9,849 | 1 |
| Highpriest Fab | 6 | 8,330 | 8,675 | 0 |
| Lady Ute | 7 | 7,883 | 8,060 | 0 |

George is map dependent (6.7k on the first four maps, 10.6k here). Both series together
(17 matches, 8 maps):

| AI | n | mean | median | wins |
|---|---|---|---|---|
| Queen Marry X | 14 | 10,501 | 10,123 | 5 |
| Kingfredo | 13 | 10,127 | 9,945 | 7 |
| Highpriest Fab | 13 | 8,827 | 8,787 | 1 |
| Lord George II | 13 | 8,504 | 7,630 | 3 |
| Lady Ute | 15 | 7,565 | 7,694 | 1 |

### Known limits of the shipped packs (December 2026, found in the native code)

Details in [AI-NATIVE-REFERENCE.md](AI-NATIVE-REFERENCE.md), sections 4 and 5. The shipped
packs still have these faults; the play styles below correct the first three.
For the first point a tested method exists: lab switch `WEPLAY_REPLACE_SHARED_GOALS=1` of
`build_kingfredo.py`. It also changes files that the original AIs load.

- **Goals named like shared goals do not replace them, both run.** Affected in every AI:
  `Forester`, `GoodGrain`, `GoodPlainFood`, `GoodWater`, `Population`, `TrainGenerals`;
  also `GoodCoin` (Kingfredo, Queen Marry X, Highpriest Fab, Lord George II), `GoodWool`
  (Lady Ute, Lord George II), `GoodCloth` and `GoodGarment` (Lady Ute), `GoodBeer`,
  `GoodIron` and `GoodWeapon` (Highpriest Fab). Limits in our copies, such as the forester
  limit, the gate of the well or the smaller housing buffer, do not hold back the shared goal.
- **Goal-name weights do nothing.** The game never connects a goal with the preference of
  its name; the lab shows the same significance with and without a weight. Without effect
  are therefore the entries for `ChurchLvl0`, `ChurchUpgrade`, `BranchOfficeLvl0`,
  `BranchOfficeUpgrade`, `ResearchTech`, `Culture`, `TradePosts`, `MostTechnologies`, `Army`
  and `MostKilledSoldiers`, in the packs and in `owner-settings.json`. Earlier results in
  this document that name such a weight as the cause need another explanation.
- **Two food boosts.** Every AI has an own food boost goal beside the shared `FoodBoost`.
  Match 332 shows both active at once, the combination that failed in the smelter test above.
- **Goal policies without effect.** `_goal_policies` for `ResearchTech`, `TrainGenerals`,
  `GarrisonClerics` and `SendExpeditions` are ignored, because these goals use `DefaultONE`.

### A rare crash of the game itself (found December 29, 2026)

Gold lab matches ended now and then with an access violation at the same place, with old and new
packs: 5 of 491 matches with the packs up to rc4.22, 0 of 21 later ones with the same kind of packs,
and 5 of 62 matches with the play styles below. Those five were all on Twin Peaks (5 of 39 there;
4 of the first 7, then 1 of 32). The figures are too small to say how much more often it happens with
the play styles. Matches with the guard are not counted.

**Cause (Gold, read in the code and recorded in one lab match).** `ELLog::CRequestTask` (vtable
`0xf4c684`) is a transport order. In its update (`0x949ed0`) it may take a workplace that another
order has reserved (`0x91f350`; a house: `0x91f060`). The game compares the priorities of both orders
(`0x907d90`), releases the reservation and resets the other order. A reset deletes all sub-orders, and
their sub-orders. If the asking order is one of them, it is deleted inside its own update, which then
calls `0x94a145` on freed memory. The game does not check for this case. The recorded match shows the
order that takes a reservation and its deletion through nested resets
(`0x946dbf` -> `0x946d52` -> `0x909c58`, seven levels recorded, the first one cut off).

**The other editions.** Ubisoft has the same functions without the check (`0x7a8830`, `0x794800`,
`0x77f6e0`). Steam has the same code 0x230 bytes earlier: all five calls were found there in the running
game. A crash was not observed in either.

**Guard:** `native/request_task_guard.h`, for all three editions. The four functions that take a
reservation also refuse a parent of the asking order; the order tries again later, as after every
other refusal. It reads only the parent pointers of the orders. A match in which this never happens
runs as before, and a copy without the guard crashes in the same turn, so the guard cannot be the
reason for a desync. It checks every call before it changes one and installs nothing on a mismatch.
Fixture: `native/request_task_guard_tests.cpp`. The "stale entity guard" of the lab adapter covers
another place.

Seen in the game: in a guarded match on Twin Peaks an order asked its own parent (about turn
5,500); the guard refused and the match ran on to its end at turn 36,171.

The lab adapter names the deleting code after such a crash (`ReportDeletion` in
`native/gold_ai_extensions.h`). Two build switches measure the original behaviour:
`S7_REQUEST_TASK_GUARD_OFF` and `S7_REQUEST_TASK_GUARD_OBSERVE`.

### Play styles (December 29, 2026, not shipped)

`tools/ai-modding/play_styles.py` makes each AI follow its own style. It is applied last, changes
XML only and is off until new pack pins are approved: `WEPLAY_PLAY_STYLES=1`. Without the switch the
packs stay as they are. Test: `tests/test_play_styles.py`.

| AI | Style | Main goals (`High`) | Dropped |
| --- | --- | --- | --- |
| Kingfredo | researcher with an army | church, books, stronghold, stone, coins | branch office, trade, expeditions |
| Queen Marry X | researcher with trade, the army defends | church, books, stone | |
| Highpriest Fab | conqueror, stronghold before the church | stronghold, weapons, stone | merchants' goods |
| Lord George II | trader | branch office, garments, coins | clerics' goods |
| Lady Ute | defends her land, trades | branch office, weapons, garments, stone | church, research; `Aggressive` is off |

For all five: only the goals of the style, the opening and the replaced shared goals stay `High`,
because the game runs two of them at a time and every AI had 46 to 53. Preferences with the name of a
goal are gone, the second food boost too, and own goals named like shared ones replace them.

The installer builds the same AI files as the lab (`ai_pack.py`, 760 files compared). With the switch on
it also changes 14 shared goal files; the original AIs keep their goals under other names. Gold and
History get the same pack digest.

**Strength.** Team matches of two WePlay AIs against two original AIs, 36,000 turns at speed 20, four
maps, the same seats for each pack. Value: victory points of our team minus those of the other.

| Packs | Matches | Mean | Standard deviation |
| --- | --- | --- | --- |
| before | 20 | -0.75 | 3.1 |
| first version | 9 | +0.67 | 2.7 |
| final version | 17 | +1.29 | 1.8 |

The final version is 2.0 +/- 0.8 victory points better than the packs before (standard error). Limits
of this result: the second half of the matches was added after a look at the first half; three
crashed matches of the final version, all on Twin Peaks, are missing; almost no match was decided
within the hour. One match says nothing, the difference between two equal line-ups is up to six points.

**Behaviour** at 60 minutes, mean per match, before -> final version:

| AI | Changed | Still open |
| --- | --- | --- |
| Kingfredo | books 2 -> 9, brothers 1 -> 4, prestige 36 -> 47, no merchants | soldiers 21 -> 14, less army than intended |
| Queen Marry X | prestige 31 -> 52, branch office upgraded more often | books only 3 -> 5; soldiers 23 -> 15 |
| Highpriest Fab | soldiers 20 -> 25, prestige 37 -> 46 | |
| Lord George II | garments 25 -> 52, merchants 18 -> 28, prestige 26 -> 43 | coins 100 -> 68 |
| Lady Ute | no clerics, soldiers 25 -> 29, prestige 42 -> 47 | sectors 6.0 -> 5.3 |

**Quests (December 31, 2026).** All five AIs go for quest victory points, by the owner's choice. How it works and
what it measured (no proven gain, no loss) is in `AI-NATIVE-REFERENCE.md`, section 11. Queen Marry X, Lord George II and
Lady Ute keep 30 wool in stock for the Field of Mandrakes: they take it earlier, but not more often.

**Houses first (in the styles).** Added after the strength series above, so its numbers do not cover it:

- Residences and noble residences are upgraded before new ones are built (owner). The population goal
  prefers the upgrade by itself; it lacked the prestige unlock. Order now: `Consumers` (then church or
  stronghold for the three with that style), `Constructor`, `ResidenceUpgrade`, `StreetUpgrade`,
  `Geologist`. The geologist comes two unlocks later than before.

**Tried and left out (lab packs `style-3` to `style-7`, December 29, 2026):**

- Housing is wanted from about 28 free places down, not from 16.
- Upgrades that bind ten planks and ten stone wait while many planks are on order; more sawmills and
  woodcutters. Lord George II is exempt.
- One builders' goal per AI. Lord George II orders no musketeers. He makes no weapons, so each would
  cost him four coins and a fancy food, and coins are what his army lacks.
- The coin goal of Queen Marry X and Lord George II no longer waits for a delivery quest.

Observed in five matches with `style-7`: first house upgrade at turn 6,000 to 21,000 (before: 12,000 to
never), and 24 to 42 free places at turn 35,000, where Queen Marry X and Lady Ute had none in the five
matches with `style-4`.

| AI | Population limit at turn 35,000, `style-2` | `style-7` |
| --- | --- | --- |
| Kingfredo | 161 | 171 |
| Queen Marry X | 114 | 134 |
| Highpriest Fab | 141 | 166 |
| Lord George II | 146 | 153 |

**No gain in victory points is shown.** Our team minus the original AIs on the same five line-ups:

| Pack | Matches | Mean | Standard deviation |
| --- | --- | --- | --- |
| `style-2` | 17 | +0.76 | 2.6 |
| `style-7` | 12 | -0.17 | 2.7 |
| `style-8` (gold and coal mines without waiting for a first one, both goals `High`; not kept) | 5 | 0.00 | 1.9 |

The differences are inside the noise. With free housing the AIs still train only about one soldier per
1,000 turns, because coins are short.

**Mixed rooms (December 29, 2026).** Lab rooms over loopback on Twin Peaks, with the guard, the
play styles in every copy and the rounding fix of branch `claude/room-leaver`. All replays held equal
turn checksums; every player gave commands at the start.

| Host and guests | WePlay AIs | Equal turns |
| --- | --- | --- |
| Steam, Ubisoft, Gold | Lord George II | 4,044 |
| Ubisoft, Gold | Kingfredo, Queen Marry X | 8,050 |
| Gold, Steam | Highpriest Fab, Lady Ute | 8,039 |

Not covered: longer matches, a reload with these packs, and rooms over the Internet.

Builders grew from 3 to 4 to about 7 for Kingfredo, Lord George II and to 6 for Fab. The goal asks for
that: its sets for `ConstructorCount` name six as normal (`constructor_goal` in `build_kingfredo.py`).

### Final state of the five AIs

Shipped as XML only (no Lua policies); lab switches stay off: `WEPLAY_EARLY_GOLDSMITH`,
`WEPLAY_NO_CHURCH` (Ute keeps the church), `WEPLAY_GEORGE_GATE`.
- Queen Marry X, Kingfredo: top group, church value 0.995.
- Highpriest Fab: church value 0.995 (church level 1 about 31k -> 13-17k turns), mid field.
- Lord George II: no church, upgrade or research (+13 % points), strong on some maps, weak on others.
- Lady Ute: church kept; weakest on average, no tested change helped (church, goldsmith, upgrade goals).
Tried and rejected: upgrade goals, early goldsmith, Culture 3.0, gating George's goals on the branch
office. Differences below about 1,000 points are inside the noise at 9 matches.
