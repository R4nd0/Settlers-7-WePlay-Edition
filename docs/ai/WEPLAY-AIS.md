# The five WePlay AIs

How Kingfredo, Queen Marry X, Highpriest Fab, Lord George II and Lady Ute are built, tuned and tested, and what the measurements showed.
State: shipped in all three editions since rc4.16, as XML only. No Lua policy and no native AI class is part of a release.
The engine's side (goals, plans, variables) is in [ENGINE-AI.md](ENGINE-AI.md); packing them into a release in [WEPLAY-AIS-RELEASE.md](../WEPLAY-AIS-RELEASE.md).

- [The opponents](#the-opponents)
- [How they are built](#how-they-are-built)
- [Play styles and fixed layouts](#play-styles-and-fixed-layouts)
- [Lab](#lab)
- [Measuring](#measuring)
- [Rules that came out of the tuning](#rules-that-came-out-of-the-tuning)
- [What was measured](#what-was-measured)
- [Tried and rejected](#tried-and-rejected)
- [Lua in the lab](#lua-in-the-lab)
- [Open](#open)

## The opponents

| AI | Folder, module in `ais/` | Portrait | Castle | Base strategy | Character |
| --- | --- | --- | --- | --- | --- |
| Kingfredo | `Kingfredo` (in `build_kingfredo.py`) | 22 | Grimhold | `MilitaryTradeCleric` | conqueror with a coin and weapon economy; church first |
| Queen Marry X | `QueenMarryX` | 23 | Graubart | `ClericTrade` | research, active trade |
| Highpriest Fab | `HighpriestFab` | 24 | Herrmann | `MilitaryCleric` | military, military research, no trade |
| Lord George II | `LordGeorgeII` | 25 | Muntz | `Trade` | trade; no church and no research |
| Lady Ute | `LadyUte` | 26 | Ramirez | `TradeMilitaryNonAgg` | entrenches, retakes lost sectors, trade, sectors and quests |

All default to **Hard**. The castle name selects a design in `Config/Castles.xml`; each AI has a different base type. The lobby text and focus icons reuse an original AI's description: Kingfredo 8, Queen 3, Fab 11, George and Ute 7.

## How they are built

| Part | File |
| --- | --- |
| Builder, Kingfredo and all shared goals | `tools/ai-modding/build_kingfredo.py` |
| The other four profiles and strategies | `tools/ai-modding/weplay_ais.py`, `tools/ai-modding/ais/*.py` (`BASE`, `REVISION`) |
| Play style of every AI (few `High` goals, house upgrades, quest points) | `tools/ai-modding/play_styles.py` |
| Fixed groups of buildings, last step of the pack | `tools/ai-modding/fixed_layouts.py` (`build_kingfredo.finish`) |
| Owner's values, applied to every AI before its play style | `tools/ai-modding/owner-settings.json` (`null` removes a value; `_goal_policies` sets Low, Normal or High and copies missing goals from `Shared/Goals`) |
| Release pack and pinned hashes | `tools/ai-modding/ai_pack.py`, `ai-pack-pins.json` |
| Portraits | `assets/modding/*_portrait.png` (256 × 256 atlas with three cut-outs) |

```powershell
python tools/ai-modding/build_kingfredo.py work/my-copy/Base/BBA outputs/Kingfredo          # Gold: Data/Base/BBA
python tools/ai-modding/play_kingfredo.py work/my-copy outputs/Kingfredo work/kingfredo-run-01
```

- The build writes a matching pair: `Shr.bba` (strategies, portraits) and `Interface.bba` (`AINameProfile` entries in `Script/profiles/ainames.lua`, portrait lookups in `Script/local/ui/iconFactory.lua`), plus a receipt with bases, revisions and files.
- `play_kingfredo.py` starts a prepared copy with that pair and restores the archives afterwards. If it was interrupted, close the game and run it again with `--recover`.
- Kingfredo's default is `--strategy conqueror`. The others (`balanced`, `competitive`, `sausage`, `research-first`, `novice-supply`, `smaller-housing-buffer`, `fishing`, `economy`, `frontier-defence`) are older comparison builds; `variable-probe`, `native-noop` and `native-surplus` need the Gold bot lab adapter.
- New files are added with `bba.Archive.add` (`tools/lan/bba.py`): gzip payloads, new entries at the end of the folder's sibling chain, filename hash table rebuilt (CRC32 of the backslash path, linear probing, S7Packer's table size). Existing entries stay byte for byte. Test: `tests/test_bba_add.py`. `--packer` still uses S7Packer.
- The archives contain data from your own game. Distribute the builder, never the archives.

## Play styles and fixed layouts

Since December 31, 2026 the pack ends with two more steps. Both are XML only, the same in every edition; the original AIs keep every goal they had.

**Play styles** (`play_styles.py`). The game runs two `High` goals at a time, so only the goals of an AI's style stay `High`. Preferences named after goals did nothing and are gone. Houses are upgraded before the street, quests are wanted, and the AIs with merchants keep 30 wool for the wool quest. Lady Ute's generals are defensive, the others attack.

**Replaced shared goals** (`build_kingfredo.replace_shared_goals`). A shared goal and a goal of the same name in a strategy both run. A shared goal that a WePlay AI replaces therefore gets `MinValidity` 99, and every original AI gets the original as `Shared<Name>.xml`.

**Fixed layouts** (`fixed_layouts.py`), a meat chain that feeds itself:

| Stage | Starts with | Pig farms | Grain barns | Butchers |
| --- | --- | --- | --- | --- |
| 1 | the first pig farm goal | 1 | 2 | 3 |
| 2 | 3 butchers and 18 fancy food, or 2 butchers and 25 grain | 2 | 4 | 6 |
| 3 | 6 butchers and 30 fancy food, or 4 butchers and 25 grain | 3 | 6 | 9 |

- Mills and breweries add grain barns. Every hunter adds two butchers.
- Food is set per base building. A farm with pigs and a lodge with a hunter therefore refuse other workshops.
- Butcher, pig farm, hunter, toolmaker and iron smelter get fancy food first, the others from 3 butchers or 20 fancy food in stock.
- Three butchers are one order (`MultiBuild`), because the helper for refining workshops refuses a second one while the first works below 75 %.
- Other buildings wait while 22 or more planks are requested. Wood, stone, storehouse, tools, iron and the chain never wait.

Measured in the Gold lab with NEO Logistics, two WePlay AIs against two original AIs (December 31, 2026):

| | Fixed layouts | Play styles with own copies of the shared goals |
| --- | --- | --- |
| Victory points in 6 pairs, WePlay to original | 21 to 15 | 21 to 19 |
| Animals made per AI | 58 | 33 |
| Fancy food made per AI | 172 | 117 |
| Coins made per AI | 71 | 63 |

The lead of +0.67 per match has a standard error of about 1.5, so better results are not proven. Rooms and the History editions have not been played with this pack.

`tests/test_play_styles.py` pins the digest of the tested pack. The added files keep their order, because the game reads goals in the order of the archive directory.

## Lab

Gold only, in an AppContainer without network rights. Everything lies under `work/`. Each game instance needs about 1.5 GB of memory.

```powershell
python tools/ai-modding/lab_container.py create work/gold-bot-build
./native/build_gold.ps1 -OutputDirectory work/gold-bot-build -PlatformIndependent -LocalSimulation -GoldBotLab
python tools/ai-modding/lab_container.py grant work/my-gold-copy work/gold-bot-build work/kingfredo-matches
```

`create` writes the pin that the adapter build needs, so it comes first. `remove` with the same folders takes the rights and the container away. An ungranted case folder shows up as "Access denied" for `Shr.bba` and a stop at turn 0.

**One match:**

```powershell
python tools/ai-modding/run_bot_match.py <copy> <adapter build> <archives> work/kingfredo-matches/match-01 --speed 20 --native-renderer --no-lab-policies
```

| Option | Use |
| --- | --- |
| `--roster "A,B,C,D"`, `--map`, `--teams` | seats in order, map, two against two |
| `--max-minutes`, `--max-turns`, `--stalemate-turns` | end conditions |
| `--no-lab-policies` | leaves out the lab-only Lua policies, so the match shows what players get |
| `--no-telemetry` | no economy data |
| `--global-script`, `--town-focus` | lab scripts in the simulation state |
| `stop.request` in the case folder | ends the match and restores the copy |

**A series:** `run_tournament.py <copy> [<copy>…] --first-match 520 --count 9 --max-turns 54000 --speed 20`. It rebuilds the archives before every match, rotates four of the five AIs over the seats and the maps (default Grassland Mesa, Glacier Vale, Twin Peaks, Tower Island), runs one match per copy at a time (`--adapter` and `--source-archives` name the adapter build and the unpatched archive pair; their defaults are local lab folders) and writes `tournament.private.jsonl`. `--seats 'A,B,C,D;E,F,G,H'` sets fixed rosters, `--teams` plays two WePlay AIs against two original AIs. Create `work/stop-tournament` to stop after the running matches.

- About one start in three hangs at turn 1. The tournament repeats such a match at most twice and keeps it as `match-N-stalledK`.
- Rosters of original AIs hung when `run_bot_match.py` was called directly; through the tournament they run.
- Speed: x20 (5 ms per turn) is the proven speed. The tools accept 50 (2 ms), but earlier runs at x33 and x50 stalled at turn 1. Check the turn counter before you trust such a run.
- NEO Logistics is not active in this lab.

## Measuring

Score: points for what an AI does in **54,000 turns = 90 game minutes** (100 ms per turn at x1). 60 minutes showed hardly any fights.

| Tool | Gives |
| --- | --- |
| `ai_points.py <series>` with `ai_points.json` | points per AI for goods, trained units, kills, research and trade use |
| `vp_speed.py` | victory points at 10k to 60k turns, team wins |
| `analyze_match.py <case>… --output report.md` | research order, trade posts, army, sectors, stock over time |
| `compare_upgrades.py`, `george_prestige.py` | first building upgrades, prestige level 5 |
| `map_resources.py` | resources per sector from `Maps.bba` |

- **Noise:** the same AI with the same code varies by up to 10,000 points between matches. With nine matches per series, differences below about 1,000 points per AI mean nothing. Compare the same maps and seats.
- Kills of player soldiers come from the statistic `Generalissimo` and are exact. Kills of neutrals are split by each AI's own losses and are an estimate. "Use" is the loss of clerics and merchants, taken as research and trade.
- Neutral players own sector id 13. `GetGoodLoss` can return wrapped 32-bit values. `Researched` means in progress, `Assigned` means completed.
- Map data: `MapData.bin.gz` is a `bin1` container, not gzip. Each entity is a length byte and name, a count word and three floats (x, y, amount). `SectorData.xml` holds borders as int32 cell pairs, one world unit is 1/100 cell, and the index of a sector is its id in the game.

| Map | Sectors with stone / piles / amount |
| --- | --- |
| Grassland Mesa | 9 / 52 / 9,473 |
| Glacier Vale | 13 / 47 / 7,992 |
| Twin Peaks | 12 / 58 / 9,518 |
| Tower Island | 16 / 76 / 13,245 |

## Rules that came out of the tuning

1. **Few goals at `High`.** Kingfredo with a dozen high goals and stock targets for everything won less than AIs with one focus. Give an AI one character and leave the rest at `Normal` or `Low`.
2. **No stock target on goods that training consumes** (`cap_training_reserves`). It was the reason for trade posts at turn 12,000 to 16,000 and research near 20,000.
3. **`Consumers` alone at the top of the blueprints** (1.0). Church, branch office and stronghold all wait for it. Then geologist 0.99 and street upgrade 0.98.
4. **Open early:** branch office and church have no production condition. Kingfredo's stronghold and branch office wait for his church (`after_church`).
5. **Weight one victory point by its goal name:** Ute `TradePosts`, Queen `MostTechnologies` and `ChurchUpgrade`, Fab `Army` and `MostKilledSoldiers`, Kingfredo `Culture` and `MostTechnologies`, George `TradePosts`.
6. **Growing stock targets** (`late_material_goals`, 24 goals per AI): one more workshop while the stock is below its target. Building material always, other goods only while they are requested. Plain food grows through bakeries, because more fisher's huts empty the grounds.
7. **`start=0` for wood and stone.** The three first stonecutters empty their rocks by turn 10,000 to 25,000 and are torn down. A goal that needs one standing never acts again.
8. **Stone gate:** church and well wait for a stonecutter while there are fewer than 8 stones. Without stone, housing stops, the population limit freezes at 66 to 88 (healthy: 170 to 215), and nothing is trained.
9. **As many foresters as woodcutters**, not more (`balanced_forester_goal`).
10. **One iron mine and one smelter from the start** (`EARLY_IRON`), without a condition on the tool stock. Without tools no smelter gets a worker.
11. **Toolmaker right behind the butcher** in the food list.
12. **Early animal goals:** one pig farm, up to three hunters, up to four fishers, and one butcher per hunter or pig farm.
13. **Attacking generals** (`AttackMode` 7, `Aggressive` true) for all but Lady Ute, who is defensive since the play styles.

## What was measured

Same nine matches (520 to 528) before and after each change, Gold, x20, 54,000 turns. Points are means over all AIs.

| Change | Effect | Points |
| --- | --- | --- |
| Stone gate | lowest result 2,518 → 4,604; first church later (turn 5,265 → 9,196) | 7,035 → 7,581 |
| Toolmaker food | tool stock empty 11 % → 3 % | 7,581 → 7,450 (noise) |
| Stone `start=0` | no stonecutter after turn 15,000: 51 % → 22 % of the time; stone 153 → 176 | 7,151 → 7,530 |
| Geologist blueprint earlier | reached in 25 of 36 → 32 of 32; median turn 22,152 → 11,832 | 7,530 → 7,671 |
| Early iron | first iron at turn 16,325 → 9,286; tools empty 12 % → 2 % | 7,671 → 8,148 |
| Housing without `WaitForConstruction` | buildings and residences unchanged, so the gain is unexplained | 7,795 → 8,528 |
| Early food chains | first animal 19,623 → 9,028, sausage 20,125 → 14,577 | 8,528 → 8,566 (noise) |
| Church upgrade value 0.995 | Fab's church level 1 at 31,192 → 13,293 and 17,057; Queen and Kingfredo not clearly earlier | noise |
| George without church and research | merchants 28 → 42, princes 14 → 22 | 8,975 → 10,125 |

**Teams of two against two original AIs** (ten matches, decided wins of the WePlay side): rc4.17 strategies 0 of 9, without training stock targets 1 of 7, owner settings 2 of 10 and 4 of 10, research first and attacking generals 6 of 10.

**All five against each other** (17 matches, 8 maps, final revisions):

| AI | Matches | Mean points | Median | Wins |
| --- | --- | --- | --- | --- |
| Queen Marry X | 14 | 10,501 | 10,123 | 5 |
| Kingfredo | 13 | 10,127 | 9,945 | 7 |
| Highpriest Fab | 13 | 8,827 | 8,787 | 1 |
| Lord George II | 13 | 8,504 | 7,630 | 3 |
| Lady Ute | 15 | 7,565 | 7,694 | 1 |

George depends on the map (6,711 on the first four maps, 10,596 on the other four).

### Where the economy is stuck

- **Coins limit generals and soldiers.** A match gives about 100 to 165 coins, and soldiers use 80 to 100 of them. Gold limits coins, not mints or coal: an AI owns one or two deposits, a mine gives about 69 gold in 90 minutes, and the first gold comes at turn 9,000 to 18,000.
- **Second general:** in about 5 to 8 of 36 runs, at turn 44,000 to 51,000. The original AIs are the same (2 of 8, after turn 50,000).
- **Church upgrade gates books and brothers.** The first brother follows church level 1 by 1,016 turns, the first book by about 760. The material is there in 65 % of the waiting samples, but the order comes 4,000 to 12,000 turns after it is possible.
- **Branch office level 1 follows prestige level 5** by 2,500 to 5,500 turns in 7 of 9 runs. The way to an earlier upgrade is earlier prestige. Princes follow level 1 by about 1,000 turns, lords by about 16,400.
- **Building sites are not short** (2,400 to 4,100 free per AI). Conquered sectors get a storehouse after about 1,000 turns in 143 of 146 cases. Stonecutters go only where stone is, but often one sector after the other.

## Tried and rejected

| Idea | Result |
| --- | --- |
| A second food boost goal for smelter and mines | about a third of all points lost. The second list of the fixed layouts has the same values for the same workshops and sits in `Low` |
| Early goldsmith for George and Ute | George 8,561 → 6,588; it takes gold and iron from coins and weapons |
| `Culture` 3.0 for George | 8,975 → 8,100; prestige buildings delay everything else |
| George's early goals wait for the branch office | office 3,500 turns earlier, points 10,125 → 8,959 |
| Lady Ute without church | 8,902 → 8,405, noise; she keeps it |
| Upgrade goals (`upgrade_goals`) | first series better, repeat not; function stays in the file but is not called |
| Two gold mines from the start | first gold not earlier |
| Goal for a second general, coin stock target 10 | a second general not earlier |
| Stone goal weight 3.0, higher stone need, negative stone map | no more stone |
| Iron mine only once tools run low | Kingfredo had no mine at turn 10,000 in 6 of 7 runs |
| Kingfredo passive, or one high `Ornamentation` value (6.0) | gives up counter pressure; pins research on one technology |
| Team coordinator (`team_coordinator.lua`) | changes 0 to 4 sectors per AI, no effect |

Lab switches for repeats, all off by default: `WEPLAY_EARLY_GOLDSMITH`, `WEPLAY_NO_CHURCH`, `WEPLAY_GEORGE_GATE` (set to 1).

## Lua in the lab

- `pcall` and `xpcall` do not return in this game's Lua. Use `coroutine.resume` (`KingfredoProtect` in `match_sink.lua`).
- There is no file output: `G.Game.WriteToFile` writes nothing and `io` is missing. The observer keeps rows in memory and `lab_channel.py` reads them from the process every three seconds. A lost block is skipped after 20 seconds.
- Do not wrap `system.setUpdateFunctions` or the global `update` function: the game resumes it as a coroutine, and map loading breaks.
- `--global-script` runs a module every turn in the simulation state through `GlobalCallback_OnTurnUpdate` in `Script/globalState.lua`. This state runs in lockstep on every client, so it would be the place for multiplayer-safe Lua. Known traps:

| Call | Effect |
| --- | --- |
| `Game.GetCurrentTurn()` in the hook | stops the simulation; count the calls instead |
| `Data.GetSectorOwner(id)` with an unknown id | crashes the game; find sectors through `Buildings.GetCastleOfPlayer`, `Buildings.GetSectorOfBuilding` and `Data.GetSectorStreetNeighbors` |
| `AI.GetGoals(player, kind)` | kinds 0 to 3 are safe (0 goal file names, 2 victory point goals), 4 crashes; no result in the UI state |
| `AI.GetBuildingSites(player)` | list of free sites as `{x, y}` |
| `AI.SetSectorScriptValueMultiplier(player, sector, factor)` | works for AI players only |
| Teams | no getter; the local-to-global command channel was missing on Tower Island |
| `AI.GetLog*` | empty, the AI log is off |

`global_probe.lua` and its variants are the probes behind this table.

## Open

- Why upgrades are ordered 4,000 to 12,000 turns after they are possible (builders, order of material or prestige).
- More coins, and with them a second general.
- Several stone sectors at the same time.
- Lady Ute is the weakest; no tested change helped.
- Town sectors, technologies and castle domination get no native goal, see [victory points](ENGINE-AI.md#behaviour-found-in-the-native-code).
