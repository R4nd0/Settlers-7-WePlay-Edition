# Plan: matches for up to 8 players, maps for 5, 6 and 8

> **Status: released for testing** in rc4.23-dev.2 (Development, 2027-01-01), state in section 14. File formats, the tool and the measured limits are in [MAPS.md](MAPS.md); how rooms work is in
> [MIXED-ROOMS](gold/MIXED-ROOMS.md). Words: **seen** = observed in the running game, **read** = read from code or files, **open** = not known yet.

## 1. Goal

1. Five to eight people and computer players play one match, in the LAN and in public rooms, with every mix of Ubisoft, Steam and Gold.
2. The game offers new maps for 5, 6 and 8 players. They are **generated** from a recipe and then, where needed, **edited by the agent**.
3. Everything that works today with 2 to 4 players keeps working unchanged.

Not part of this plan: more than 8 players (the game refuses it, see section 2), an editor for people, new campaign maps.

**First release:** two maps for 5 players, two for 6, two for 8. The four mirrored 4-player maps can come along.

## 2. What is known

| Fact | Kind |
| --- | --- |
| Gold and Ubisoft refuse a network session with more than 8 slots; the session message has 8 places | read |
| 8 AIs on a new map all built and grew for 9,000 turns; 6 AIs too | seen, one match each |
| AIs on seats 9 to 12 never act, whatever the sector | seen |
| 9,000 turns with 8 AIs took 64 s with loading, so at most about 7 ms per turn; a turn has 100 ms at normal speed | seen, early game only |
| The trade board has 5 places for flags. More players: the loading screen never closes | seen |
| Loading screen with 8 players: the list runs over the tip and the progress bar | seen |
| 6 player colours. Players 7 and 8 are both grey, the colour of neutral land | seen |
| Lobby rows are sized for at most 5 players; the map filter ends at 5 | read |
| A map has at most 63 sectors. The shipped maps have about 10 per player (5 to 21) | read, measured |
| `Maps.bba` is the same file for Ubisoft and Steam; Gold differs in two maps we do not use | read |
| The game opens a fixed list of archives. Loose map folders below `Base/` are not found | read, seen |

**Open:** late game with 8 players (turn time, picture rate, memory of the 32-bit process), any room with more than 4 seats, people playing on new maps,
a match to victory on a new map.

## 3. Order of work

```
Stage 0  Spikes: five questions that decide the design
   |
   +--> Stage 1  Interface for 8            (offline playable)   --+
   +--> Stage 2  Rooms for 8                (needs 1 to test)     --+--> Stage 5  Delivery --> Stage 6  Release
   +--> Stage 3  Generator and edit tool --> Stage 4  The maps    --+
```

Stages 1 and 3 can run side by side, they share no files. Stage 2 can be written beside stage 1 but is only accepted after it.

Branches: `claude/map-forge` for the tool and recipes, `claude/eight-seats` (from `main`) for interface and rooms. One writer per file.

## 4. Stage 0: spikes

Small, thrown away afterwards, each ends with a yes or no.

| # | Question | Why it decides | Way |
| --- | --- | --- | --- |
| S1 | Can the game open a **second map archive**? | Without it every player rebuilds a 1.4 GB file | Our adapter calls the game's own open function once more for `Base\BBA\WePlayMaps.bba`. Then the `DLC` and `UGC` folders the game knows. Last way out: build a new `Maps.bba` on the player's PC |
| S2 | Do colours 8 and 9 work in the core? | Flags, borders, units, minimap | Two entries in `PlayerColors.xml`, one match with 8 AIs, pictures |
| S3 | Does the original lobby start a session with 8 slots and 8 castles? | Base of stage 2 | One edition, host and one guest, six AIs |
| S4 | How does a late match with 8 behave? | Limits for map size and for the recommended PC | 8 AIs to turn 36,000: turn time, picture rate, memory, on DXVK and D3D12 |
| S5 | How many games can the lab run at once? | How rooms with 5+ people are tested | Start hidden copies one at a time and note memory and ports; two Golds need their own loopback addresses |

### Answers

| # | Answer |
| --- | --- |
| S1 | **Yes, without a second archive.** The game searches `Videos3.bba` too, and shows maps below `WIPMaps/Skirmish/`. The file is small and equal in all editions, so the maps go there (`tools/eight-players/eight_pack.py`). Seen in all three editions |
| S2 | **Yes.** Orange and white are entries 8 and 9 in `PlayerColors.xml`. The program also keeps a list of colour *names* with only seven entries: Ubisoft and Steam crashed on entering a room with eight seats until our adapter gave them a longer list (`native/player_colour_names.h`) |
| S3 | **Yes.** Rooms with 8 seats started twice with a Gold host, a Ubisoft and a Steam guest; the recordings of all three copies had equal checksums (about 450 turns each) |
| S4 | **It runs, with little reserve.** Gold with DXVK played 8 AIs to turn 36,022 without a fault. Memory rose from 1,599 to 1,696 MiB. On a busy PC single turns took up to 102 ms late in the match, a turn has 100 ms. Not measured: D3D12 and a quiet PC |
| S5 | Three editions and one more Gold ran at once. Two Golds need their own loopback addresses |

**Gate:** passed. No long matches are played any more (owner, 2026-12-31), so the late game with people is only seen in the play test of stage 6.

## 5. Stage 1: the interface for 8

All in `Interface.bba` and `Shr.bba`, for Gold and History.

| Part | Change | Accepted when |
| --- | --- | --- |
| Trade board | places 6 to 8 for flags in all five kinds of nodes | 8 flags on one node can be told apart |
| Colours | two more: **orange and white** (proposal). `PlayerColors.xml`, colour table and text colours in `stage/player.lua`, colour icons, colour choice in both lobbies | 8 players can be told apart on map, minimap, list and trade board, also with red-green weakness |
| Lobby, host and guest | rows shrink from 5 players on, so that 8 fit; closed seats too | every control can be reached, no overlap at 1280x720, 1920x1080 and 3440x1440 |
| Loading screen | list above the tip; two columns from 6 players on | tip and bar free |
| Ranking, victory points, end of match, statistics | check, then repair what overlaps | pictures with 5, 6 and 8 players |
| Map choice | filter for 6 and 8, seat count shown | new maps are found through it |
| Computer players | 5 WePlay characters and the originals must give 7 opponents | no empty or double name in one room without intent |

**Gate:** a person can start a match with 7 AIs offline and use every page. Pictures shown to the owner. 2 to 4 players look as before (picture comparison).

## 6. Stage 2: rooms for 8

The transport is made for 8 seats. The steps above it were built for 2 to 4 and say so in about 40 places.

**Rule:** no number is raised blindly. Every place gets one of three answers: use the seat count of the map, use the common limit 8, or remove because
it belongs to the old way with two people. The common limit becomes **one** constant per language.

| Group | Where | Today |
| --- | --- | --- |
| Seat count | `crossplay_diag.h`, `crossplay_production_context.cpp`, `crossplay_preparation_positions.h` | 2–4, or exactly 4 |
| Computer players | `crossplay_room_ai.h`, `crossplay_ai_profile*.h`, `crossplay_ai_preparation*.h`, `crossplay_saved_ai.h`, `crossplay_production_ai_setup.inc` | seats 2–4 or 3–4, in one place exactly two AIs |
| Closed seats | `crossplay_closed_*.h`, `crossplay_gold_closed_preparation.h`, `crossplay_neutral_setup*.h`, `crossplay_production_start_setup.inc` | seats 3–4, teams 1–4 |
| Colour, team, position | `crossplay_player_option.h`, `crossplay_history_position_codec.h` | players 1–2, colours 2–7, castles 1–4 |
| Session and resume | `crossplay_session_config.h`, `crossplay_resume_admission.h` | AI and closed seats only below 4 |
| Launcher | `crossplay_lobby.py`: `MAX_HUMANS = 4`, table of maps and their seats | 4 |
| Lists | `gold/local_gatherings.py`, `discord_directory.py`, Discord worker | 2–4 / up to 4 |

Then, in this order:

1. **Unit tests with 5, 6, 7 and 8 seats** beside every test that has 4 today. Any mix of people, AIs and closed seats.
2. **Simulated guests** at the room broker: 8 members, join and leave in any order, slow and lost members, amount of data at the host's upload.
3. **Real games in the lab**, as many as S5 allows, AIs on the other seats. Each edition once as host, also same-edition pairs.
4. **Commands by people** in every run; idle rooms hide faults.
5. **Save and reload** with 5 to 8 seats, leave and AI takeover on seats 5 to 8, equal checksums of all copies.
6. NEO logistics and the WePlay AIs with 8 players.

**Gate:** 8 seats, at least three real games of three editions, a short match with commands, equal checksums on all copies, save and reload, one
leaver. The existing room tests for 2 to 4 pass unchanged.

**Compatibility:** older versions must not see or enter such rooms. The content digest already separates versions; the test has to show it.

## 7. Stage 3: generator and edit tool

### Recipe

A map is one text file in the repository: parameters, seed, sectors used and edits. It holds **no game data**, only names and numbers. The tool builds
the map from the player's own files, and the same recipe gives the same bytes; the hash is part of the recipe.

```json
{ "map": "w08_m01", "players": 8, "size": 2048, "seed": 7, "symmetry": "quarter",
  "sources": ["s02_m05_Twin_Peaks", "s00_m16_Kronstedt"],
  "starts": {"sectors": 8, "monasteries": 6, "towns": 4},
  "edits": [ {"flatten": "sector 12", "at": [31.5, 40.0], "radius": 9},
             {"road": [[30, 41], [34, 44]]},
             {"add": "IronMine", "sector": 12, "at": [28, 39]} ],
  "sha256": "..." }
```

### Steps

| # | Part | Accepted when |
| --- | --- | --- |
| G1 | More symmetry: half turn, and four quarters (mirror twice). Several starts per part | quarter map from one shipped map passes `check` and a match |
| G2 | **Sector kit:** cut sectors out of several maps, turn by 90°, mirror, join. One material table, blended heights and ground, joined roads, new borders | no seam in the game, one road network |
| G3 | Layout from parameters: graph of sectors first (who borders whom), then fitting sectors from the kit | 20 seeds without a failure |
| G4 | **Rating** in numbers (section 8) | shipped maps get plausible values, known bad starts are found |
| G5 | **Edits:** raise, lower, flatten, smooth, paint; move, add, remove, copy objects; roads and their nodes; deposits, trees, borders, garrisons, victory points | each edit has a test; edits survive a new seed or are reported as lost |
| G6 | **Views for the agent:** cut-out with grid and coordinates, layers for height, slope, blocked ground, roads, owners, deposits | a fault seen in the game is found by its coordinates |

Known traps are already rules: houses of a start face a road node; new starts do not touch another start; a sector can look right and still be
useless, because the AI cannot connect a building there. So **no start counts before an AI has built on it**.

### Symmetry per player count

| Players | Layout | Fairness |
| --- | --- | --- |
| 8 | two starts, mirrored to four quarters | equal for pairs of four; the two kinds of starts are balanced by numbers |
| 6 | three starts, mirrored or turned by 180° | equal for the halves, three kinds are balanced |
| 5 | two mirrored pairs and a fifth start on the axis | never exact on a square grid; balanced by numbers and matches |

## 8. Stage 4: the maps

### Targets

| | 5 players | 6 players | 8 players |
| --- | --- | --- | --- |
| Sectors in total | 50–55 | 54–60 | 60–63 |
| Sectors per player | 10–11 | 9–10 | 7.5–7.9 |
| Side in cells | 1536–1792 | 1536–2048 | 2048 |
| Monasteries (three have subjects) | 3–5 | 3–6 | 3–6 |
| Steps between two starts | at least 3 | at least 3 | at least 2, better 3 |

First candidates: Twin Peaks and Tempest Taiga already give each of four players **two** starting sectors. They are the short way to a test map for 8.
Whitewater Falls and Badland Ridge have the most sectors for quarters. Battle of Tanholm and Throne of Tandria are left out, they differ between editions.

With 8 players the three subjects of the monasteries, the trade routes and the victory points become scarce. Trade and victory points get their own
profile per player count; the AI series shows whether matches end and who wins.

### Rating of a map

Per start, compared with the mean of all starts of the map:

- free level ground in the own sector and one step around: within 15 %
- coal, iron, gold, stone, fish, wood and fertile ground within two steps: each kind present, amounts within 20 %
- steps to the nearest enemy, trading post, monastery and town: difference at most 1

### Names

New maps start with **`WP_`**, folder and title, so that nobody takes them for original maps. The recommended game stands in brackets: `(FFA)`, `(3vs3)`,
`(4vs4)`, `(3vs5)`. A second recommendation such as 2vs2vs2vs2 stands in the description. (Owner, 2026-12-31.)

### Way of a map

1. Generate about 20 seeds per size, sort by rating, keep 5.
2. Short AI match per candidate: every seat builds and grows.
3. Pictures of the best three per size to the owner, who chooses two.
4. The agent edits by hand: sight lines, bridges, ugly seams, scarce ground, landmarks, a character of its own.
5. Fairness is judged by the rating above. Who wins and whether matches end in victory is only seen in the play test: no long AI series.
6. Camera tour of every sector in the game at player height, compared with the originals.
7. Freeze: the recipe gets its hash. Later changes are a new version of the map.

**Gate:** all of this for six maps, and the owner has seen the pictures.

## 9. Stage 5: delivery

1. **Recipes and builder in the package**, no game data. The launcher builds the map archive on installation, checks the hash and offers a map only if it is
   right. One map with 8 players has about 115 MB unpacked, so this also keeps the download small.
2. **The builder is a new program file.** Virus scanners have flagged our network helper before. Try to run it inside an existing program part first;
   check a separate file with Defender before any package.
3. **Names and descriptions** in all languages of the game (`Shr.bba`), preview picture and loading picture per map.
4. **Content check** of rooms and LAN covers the new archive. If building fails, the maps are missing in the list and everything else works.
5. **Repair, update, uninstall** know the new file. Saved games name their map: a map is never removed or changed under the same name.
6. Player guide in German and English: how to play with 8, which PC is recommended, how the maps differ.

**Gate:** installation, update and repair on a clean Windows for all three editions; same hash everywhere.

## 10. Stage 6: release

1. Development release with the six maps.
2. **Play test with people:** at least one room with 5, one with 6 and one with 8 seats, three editions, with voice or chat for reports. This cannot be
   replaced by the lab.
3. Fix, second development release if needed.
4. Stable only after a match of 8 seats with at least 5 people ended in victory without a desync, and without new faults for 2 to 4 players.

## 11. Risks

| Risk | Sign | Answer |
| --- | --- | --- |
| Late game too slow or out of memory with 8 | S4 | smaller maps, lower unit limits, recommend 6 |
| Desync more likely with more copies | checksums in every run | compare recordings per turn; no release with an open desync |
| **Open fault (2027-01-02):** Ubisoft and Gold calculate differently in a room with six AIs, rc4.24 included | seen in three lab runs; the save of turn 24,110 breaks 81 turns after loading, at normal speed; Ubisoft with Steam stayed equal | find the cause from that save, before the next release |
| One slow PC slows down all | turn time per member | show it in the room, state a recommended PC |
| Host upload with 7 guests | simulated guests | measure before the play test, state a minimum |
| Widening breaks rooms for 4 | existing tests | unchanged tests for 2 to 4 are part of each gate |
| Generated maps look alike | owner's choice of pictures | different sources and landmarks, hand edits |
| Matches never end | AI series | own victory point profile per size |
| Second archive impossible | S1 | build a new `Maps.bba`; needs space and time on the player's PC |

## 12. Decisions of the owner

| # | Question | Proposal | Needed before |
| --- | --- | --- | --- |
| 1 | Which colours for players 7 and 8? | orange and white, built | stage 1 accepted |
| 2 | How many maps in the first release? | two per size | stage 4 |
| 3 | Teams or everyone alone? | both; maps for 8 are built for 4 against 4, for 6 for 3 against 3, for 5 for everyone alone | stage 4 |
| 4 | Which candidates become maps? | from pictures | stage 4, step 3 |
| 5 | Names of the maps | `WP_Name (game)`, see section 8 | decided |
| 6 | New archives, adapters and content digest | bundled, one approval | before a package |
| 7 | Who plays the test with 5 to 8 people? | friends or the Discord community | stage 6 |
| 8 | Each release | as always | stage 6 |

## 13. Rules for all stages

- Tests on the hidden desktop, muted, only in the lab copies, always with the lab queue. The owner's installation is never touched.
- Seen in the game and tested in code are reported apart. One match is one match.
- No game data in the repository or package; recipes, code and our own pictures only.
- Results go into [MAPS.md](MAPS.md) (maps, formats) and [MIXED-ROOMS](gold/MIXED-ROOMS.md) (rooms). This file keeps the plan and the state below.

## 14. State

| Stage | State |
| --- | --- |
| 0 Spikes | answered, section 4 |
| 1 Interface | built. Seen with 8 players in Gold with DXVK at 1280x720 and 1920x1080: lobby, loading screen, trade board, victory points, statistics, reports. With four players victory points, trade board and report look as before. Not seen: D3D12 with 8 players, ultrawide |
| 2 Rooms | built for 2 to 8 seats. Played with each edition as host and two guests of the other editions: 6 seats (Ubisoft), 8 seats (Steam, Gold), a guest who leaves, save and reload with 6 and 8 seats. Recordings of all copies equal, 400 to 700 turns per match; with the five WePlay AIs and with NEO up to 4,000 ([MIXED-ROOMS](gold/MIXED-ROOMS.md)). More than three people at once only in simulated rooms. Not played: rooms of one edition only (Steam with Steam and so on) with more than 4 seats |
| 3 Generator | built (`tools/mapsmith`), see [MAPS.md](MAPS.md) |
| 4 Maps | six maps final, every start seen building in a short match. The fifth start of both maps for five is a little weaker |
| 5 Delivery | archive step, package lists, licence texts and the message for a blocked generator are in; Defender finds nothing in the generator (2026-12-31). Installation, check, repair of a damaged map archive and removal passed for all three editions on the development PC (2026-12-31), the update from an earlier build too. On a clean Windows (Sandbox) repair built the maps for Ubisoft. The Discord worker for 8 seats is built and tested, but not deployed yet: until then the running one refuses public rooms with more than 4 seats |
| 6 Release | first Development release is out ([RC4.23-DEV.2](RC4.23-DEV.2-RELEASE-NOTES.md)); open: the play test with people, then fixes, then Stable |
