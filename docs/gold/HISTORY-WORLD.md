# Gold and History in one world: arithmetic, positions and NEO logistics

Why a Gold world and a History world drifted apart, how the Gold adapter now calculates like History, how the shared NEO logistics reads both engines, and how to measure whether two worlds are equal.
Current state: all corrections below are installed by the normal Gold adapter for a shared world (`InstallWorldMath` in `native/crossplay_production_world.inc`). They do nothing outside such a world.
Related: [setup, start and turns](HISTORY-BRIDGE.md), [rooms with several editions](MIXED-ROOMS.md), [Gold task field layout](EDITION.md#neo-layout-task-fields).

Addresses are virtual addresses at image base `0x400000`. "Pair" means two real game processes on one PC over loopback. "CPU check" means original code on a modeled CPU.

## The common cause

Gold was compiled for the x87 unit: intermediate results have more precision than a `float`. History uses SSE and rounds after **every** step to single precision. A difference in the last bit of a point is enough: another path, an animal that arrives one turn earlier, another animation, another number of random draws, and at last another checksum. The visible fault is often hundreds of turns after the cause.

Rules:

- **Gold is made to calculate like History**, never the other way round, and only at the places named below.
- Do not change the FPU precision of the whole process. It changes unrelated code.
- Do not touch random numbers, checksums, clocks or events to hide a difference. The random counter is only the first place where an earlier difference is seen.
- Each correction keeps the original control flow and changes one operand or one temporary value. It checks code bytes, call site, owner thread, object tables and value limits, and keeps registers, flags, x87/SSE state and `LastError`. A call that fails the check runs the original code.
- The corrections stay for the whole life of the shared world. The modules have no uninstall; a later room of the same process uses them again.
- Installation order: path points before movement time, because the path-point guard covers the original movement-time routine.

### Corrections in the order they were found

| First difference | Cause | Correction | Gold addresses |
| --- | --- | --- | --- |
| Finished turn 0, checksum | engine mode flag, input 39 of 42 | [start chapter](HISTORY-BRIDGE.md#start) | `0x10e5b79` |
| 1,518 different bytes in the saves of the first desync | building approach, waiting and activity points | `crossplay_gold_building_math.h` | `0x65ed40` initializer |
| 1,442 bytes left | approach points of trees, piles, mines, fields, spawns | `crossplay_gold_resource_math.h` | `0x7436a0` initializer |
| Finished turn 510 | travel time of animals | `crossplay_gold_animal_movement_time.h` | call `0x73ce56`, helper `0xbaf0e0` |
| Finished turn 2792 | smoothing points of animal paths | `crossplay_gold_animal_path_points.h` | calls `0x746fef`, `0x747028`, helper `0x4efe60` |
| Finished turn 1278, with AI players | A* search and combat movement of units | `crossplay_gold_movement_precision.h`, `_wrapper.h` | see below |
| Finished turn 1138, with AI players who fight | damage, hit points, healing, work and travel time | `crossplay_gold_combat_rounding.h` | [16 places](#damage-hit-points-and-work-time) |
| Finished turn 17486, Steam with Gold, two AI players, NEO on | NEO sort: Gold alone refused a booked request whose `+0x70` was 0 | both logistics bindings and the inline bridge | [binding](#what-the-first-model-had-wrong) |
| Found in the same two saves, no checksum yet | the two animal corrections left out settlers and soldiers; random targets and headings | the animal modules for every walker, `crossplay_gold_walk_rounding.h`, `crossplay_gold_action_point_rounding.h` | [walk off the street](#random-targets-and-headings) |

`crossplay_gold_workshop_angles.h` (constructor `0xb0a0e0`) is a further port for workshops. Alone it did not remove the turn 1278 fault.

After the building and resource corrections 65 bytes still differed, the first near animal records. They were never completely mapped. The full save files of two editions were never byte-equal.

## Building and resource points

- History converts degrees with single-precision steps (`degrees * 3.1415927 / 180`), takes sine and cosine from the hardware instructions `fsin`/`fcos` and rounds each product and sum. Gold uses x87 products and the CRT functions.
- The correction lets Gold's original initializer and its allocations run, then writes the bounded points again with History's arithmetic (`crossplay_building_point_math.h`). In a pair it recalculated 52 buildings and 35,195 resource objects.
- Resources use another object layout and six class tables. The building code cannot be reused for them.
- CPU check: 36,864 building values and 10,240 resource values equal to the original Steam History code (`tools/gold/verify_building_point_math.py`, `--kind building` or `resource`).

## Travel time off the street

At a waypoint, distance 9 and speed 0.2 (`float`) gives 44 ms in Gold and 45 ms in History: Gold truncates the x87 quotient, History rounds the quotient to `float` first. Gold carries 1 ms into the next segment and starts the next animation one turn early.

- The correction replaces only the quotient that goes into Gold's own integer conversion (`crossplay_movement_time_math.h`).
- It applies to every `ELSet::CGridMovement` (table `0xf404b0`, one constructor `0x73ca00`, no subclass): animals, settlers and soldiers off the street. History has one function for all of them. Until 2026-12-30 only registered animals were corrected.
- CPU check: 8,197 cases, equal to both History editions; uncorrected Gold differs in 1,810 (`verify_movement_time.py`). With walking speeds of settlers 601 of 3,000 whole and half distances differ, but only 1 of 6,000 random ones (`verify_walk_rounding.py`).
- Pairs then matched 1,561 (Ubisoft) and 1,550 (Steam) turns, past the old fault at 510.

## Path points off the street

Between two path nodes both engines add two temporary points at `ratio + 0.01` and `ratio - 0.01`. Gold keeps x87 precision there. A tiny difference changed the smoothing choice, one animal came two turns later, and random draws moved.

- The correction changes only the temporary point before each of the two original vector appends (`crossplay_path_point_math.h`).
- CPU check: 2,053 node lists and 18,458 points equal to both editions; uncorrected Gold differs in 1,817 lists (`verify_path_points.py`).
- Since 2026-12-30 every caller of the path builder `0x746f40` is corrected, not only animals. The bridge checks the output vector instead of the actor. A settler of the room of turn 17486 had 8 way points in Steam and 7 in Gold: Gold's point (109597.5, 130802.5) lay exactly on a diagonal, History's (109597.4922, 130802.4922) did not, so the smoothing dropped one point more. `verify_walk_rounding.py` reproduces both lists with the original code of both editions.
- Pairs matched 4,539 (Ubisoft) and 4,949 (Steam) turns.

## Random targets and headings

Two more places of the walk off the street, in `crossplay_gold_walk_rounding.h`. It must be installed after path points and travel time: both compare the function of the heading with the original.

| Gold | Ubisoft | Value |
| --- | --- | --- |
| `0x72b2b1`, `0x72b2da` | `0x72f34a`, `0x72f360` | random target of an animal, `2r * q - r` |
| `0x73cfe2`, `0x73cfee` | `0x73fa84`, `0x73fa8c` | heading, `a * 180 / pi + 90` |

CPU check against the original Ubisoft code: 6,000 targets (uncorrected Gold differs in 90) and 6,000 headings (2,101), all equal after the correction, the random draws too. `atan2` before the heading comes from a DLL in both editions and was not compared.

### Trees and action points

`crossplay_gold_action_point_rounding.h`, also after `GoldCombatRounding`. History rounds `angle * pi` before it divides by 180. The shared routine `0x5de490` stays original; only these calls go through a bridge:

| Gold | Ubisoft | Value |
| --- | --- | --- |
| `0x72148b` in `0x721340` | `0x73c150` | place of a new tree, lasting world state |
| `0x72170e` in `0x721620` | `0x73c4d0` | path goals around it |
| `0x73b7e7` in `0x73b770` | `0x734ad0` | work point of the forester |
| `0x724fb0` in `0x724f00` | `0x747170` | action point of an animal, read by hunters |

CPU check (`tools/gold/verify_action_points.py`): uncorrected Gold places 0.5 to 0.8 % of the trees one float step off; with the bridges all places, goals and work points are equal. No checksum break was ever traced to it.

Still unrounded: the middle point of deer and boar (9 of 30,000). Farmers (`0x6eea70`, `0x71f9c0`) were equal in all 3,000 cases, because their angle is 0 and their offsets are whole numbers.

## Path search and movement precision

With two AI players the checksums differed again at finished turn 1278, every time. Units took other paths before any random number differed.

| Item | Gold address |
| --- | --- |
| A* path search | `0x707e00` |
| Combat movement | `0x70c760` |
| Two calls of the CRT `atan2` in it | `0x70c69b`, `0x70ca7b` |
| CRT `atan2` | `0xdc5418` |

- A* and movement run once each, with x87 control set to single precision only inside that scope. The `atan2` calls get double precision back. The old control word is restored, also when an exception unwinds.
- Building a path may happen before the movement part is chosen; the execution needs the chosen part. Other threads keep their precision.
- The wrapper `crossplay_gold_movement_wrapper.h` must be installed too. An earlier build contained the precision part without its owner, so it did nothing. Check that both scopes have really run.
- CPU check: on 32 synthetic grids stock Gold gave 21 different paths in 96 queries, on 48 larger grids 70 in 192; with single precision none.
- Pairs with two AI players: 3,334 equal checksums with Ubisoft, 3,137 and later 4,862 (turns 0-4861) with Steam.

Ruled out as the cause of turn 1278: a worker thread (all sampled calls ran on the main thread), History's terrain-search and workshop-resume repairs (the fault came without them too), the workshop port alone, and a formation transform (0 corrections applied, 9,169 calls excluded, so it proved nothing).

## Damage, hit points and work time

A Gold/Ubisoft match with two AI players and two idle humans broke at finished turn 1138, every time. Count and seed of the random generator were equal until then. The first difference was the hit points of one unit in turn 1095.

- One strike (`0x70ad20`, Ubisoft damage range `0x720070`) draws one number and takes `random % (max - min + 1) + min`. The ends come from `0x70a9c0`: products of integers and `float` factors, cut to integers. Gold cuts the unrounded x87 product, History rounds each step to `float` first: 50 x 0.9 is 44 in Gold and 45 in History. A range that differs by one turns the same random number into another damage, seen as 52 against 63.
- The difference then waits until one copy counts the unit as dead: other states, 27 draws against 24, another checksum.
- This does not need an AI. Any fight in a match of Gold with a History edition can hit it.

Search for further places: every conversion to an integer in Gold's logic whose operand is not a stored `float`, compared with the same place in Ubisoft. These round in Ubisoft and are corrected:

| Gold | What | Steps |
| --- | --- | --- |
| `0x70ac9f`, `0x70acb6` | damage range, with and without the share for a majority | up to 3 |
| `0x70a717` | maximum hit points | 1 |
| `0x71d1ff` | hit points after a technology | 2 |
| `0x658f10` | hit points regained per turn | 2 |
| `0x66c584`, `0x66c5cc`, `0x66c6f6`, `0x66c744` | cost of healing | 1 |
| `0x8c61d1` | health step of a unit | 2 |
| `0xa32bdc`, `0xa32c8c` | work times | 1 |
| `0x70dc04` | travel time on a street | 1 |
| `0x70ef44`, `0x70ef61` | rest of a count, `(1 - x) * n` | 2 |
| `0x71ca73` | amount after a power function | 1 |

- `crossplay_gold_combat_rounding.h` runs the original instructions and stores a `float` after each step. The predicate is `WorldMathReady`, like buildings and resources, because maximum hit points are needed while the world is set up. Outside the shared world the unrounded calculation of Gold stays.
- Left alone: divisions by 100 (rounding can never reach the next integer), the random wait `0x724e40` (all 65,536 inputs equal), interface and preview code, and `0x6aeb10`, which was only seen to choose the look of a ruin.
- Fixture `crossplay_gold_combat_rounding_tests.cpp`: all bridges against SSE steps and against the unrounded chain, registers, stack, x87 depth, `LastError`, wrong thread, no world. It uses model frames, not Gold's code.
- Seen in the lab (Twin Peaks, copies on one PC, replay checksums compared, no difference in any run):

| Room | Computer players | Turns with equal checksums |
| --- | --- | --- |
| Ubisoft (host) + Gold | 2 | 2,623, and 8,006 with commands of both players |
| Steam (host) + Gold | 2 | 2,019, commands of both players |
| Steam (host) + Ubisoft + Gold | 1 | 2,041, commands of the players |

  Without the correction the first room broke at turn 1,138 in every run. In the 2,623 turn run all 64,536 recorded random draws were equal and Gold calculated 255 strikes.
- Two rooms of three editions in which two guests left ran on without a desync line (3,329 and 3,342 turns); only one copy was left, so there was no replay to compare.
- Not checked: other maps, later turns than 8,006, two PCs.

## Castle positions

The position event (`0x0ea630cc`, subtype 49) only redraws the lobby in History. The preparation row needs the original setter.

| | Ubisoft | Steam |
| --- | --- | --- |
| Setter (87 bytes), `thiscall(config, slot, castle)` | `0x5863e0` | `0x585ea0` |
| Lookup helper (121 bytes) | `0x585c20` | `0x5856e0` |

- The setter looks into the two index lists of the preparation. If the wanted castle is taken, it **swaps** the two players. Writing the one byte at row `+0x58` would lose that.
- `crossplay_preparation_positions.h` reads the lists (at most 25 nodes in all), checks links, repeats and double positions, predicts the complete swap and compares afterwards.
- Limits of `ProjectHistoryCastlePosition`: slots 1-2, castles 1-4, four-player map. Seen in real lobbies: swap of the two humans and back. Rooms use their own option path, see [MIXED-ROOMS](MIXED-ROOMS.md).
- A position change makes an earlier setup agreement invalid.

## NEO logistics binding (Gold and History)

This is the read-only access to the native transport tasks that the shared NEO logistics sorts. Source: `native/crossplay_gold_logistics_binding.h` (Gold only) and `native/crossplay_logistics_binding.h` (all three). The binding itself has no hooks, writes nothing and gives no right to start a world. The caller must have checked the executable, the shared world and the simulation thread.

### Tables and offsets

| Item | Gold | Ubisoft | Steam |
| --- | --- | --- | --- |
| Logic pointer | `0x10f8354` | `0x13a5220` | `0x13a2314` |
| Logic table | `0xf317e0` | `0x1141534` | `0x113fa54` |
| Main table (logic `+0x14c`) | `0xf4bb0c` | `0x1147f40` | `0x11464d0` |
| Priority table (main `+4`) | `0xf4beb4` | `0x1148328` | `0x1146850` |
| Request task table | `0xf4c684` | `0x1148a68` | `0x1146f90` |
| Production task table | `0xf4c74c` | `0x1148b6c` | `0x1147094` |
| Task registry, from priority | `+0x164c` | `+0x1134` | `+0x1134` |
| Transfer record registry, from transfers (main `+8`) | `+0x19c` | `+0x148` | `+0x148` |
| Reservation handle in the request | `+0x70`, no condition | not used | not used |
| Transfer wrapper check | `+0x1a8` = transfers `+0x194` | none | none |
| Original comparator | inlined and `0x91ad00` | `0x78f380` | `0x78f150` |

Gold has **two** comparator paths: the sort entry `0x91ad00` and an inlined copy at `0x91b747`. Both must be bridged. In the first bounded run the inlined path was never seen.

| Common task field | Offset |
| --- | --- |
| Own ID | `+0x08` |
| Priority | `+0x14` |
| Group, bucket (0-10) | `+0x1c`, `+0x20` |
| Parent ID | `+0x24` |
| Creation turn | `+0x2c` |
| Player (low byte, below 25) | `+0x34` |
| Parent pointer | `+0x38` |

A registry is an array of pairs (ID, pointer). The low 16 bits of an ID are the index; the whole ID with its generation must match.

### What the first model had wrong

The first Gold model came from synthetic data and accepted not one real comparison. The caller, the stack and the IDs were right; the meaning of the objects was wrong.

| Gold property | Right meaning |
| --- | --- |
| Request `+0x4c` | type of goods, not the reservation |
| Request `+0x70` | reservation handle, normally points back to the transfer record; it can be 0 while the reservation lives |
| Group 9 | occurs on real requests; not an error |
| Group 10 (unset) | unsupported, keep the original order |
| Transfers from a production task | several records may point to the same task, so there is no one-to-one reservation |

After the correction a Gold/Steam pair checked 12,356 comparisons without one refusal. NEO was off in that run; the policy would have changed 1,045 decisions.

**The back reference is no condition (2026-12-30).** Until then the Gold binding refused a request whose `+0x70` was not its reservation. History never asks for that. In a room of Steam and Gold one booked request of 106 had 0 there. Gold then used the original rank for it and History the creation turn. The two saves and a CPU model of the pickup give this course:

1. A brewer's water and grain lay in one storehouse. A worker takes several goods of one job only while they stand side by side in the sorted list. In Steam they did, in Gold the grain went to the end.
2. About turn 17390 Steam's brewer took both, Gold's only the water. The first different checksum came at turn 17486.

Both bindings now take the request from the reservation, as in History. The inline bridge at `0x91b747` reads the two reservations the original code holds there (`EDI` and `[esp+0x20]`) and accepts production tasks too. Everything else is still checked: record identity, registry, table, player, group and bucket. **A refusal in one edition only is a difference between the worlds:** a guard may be stricter than History only where it stops the room.

**Bookings whose order is gone (2026-12-30, not in a release yet).** Both originals look up the order of a booking by its number and call the booking equal to every other one when the order no longer exists. That is no order. Gold (`0x930e80`) merges from the bottom up, History (`0x7a28e0` in Ubisoft) halves the list, so the same entries can end in another order. This is in the original code and does not need NEO.

- **Seen:** a room of Steam and Gold (24,017 turns, two computer players, NEO on) counted such pairs once, between turns 23,215 and 23,622: 70 in Steam, 80 in Gold. Its turn checksums stayed equal to the end. The counters do not name the reason of a refusal; the vanished order is the likely one.
- **Model:** the original sorts of Gold and Ubisoft on a CPU model (`tools/gold/verify_orphan_order.py`, lists of 2 to 24 bookings). Without such bookings 0 of 2,500 lists differ, with one 1,036, with three 1,520.
- **Cure:** in the sort, and only there, such bookings go to the end and are equal among themselves (`OrphanOrder` in `crossplay_logistics_binding.h`). With this rule 0 of 7,500 lists differ. It applies with and without NEO, in every edition. The search passes over these bookings anyway.
- **Seen in game with the cure (December 30, 2026, lab adapters, NEO on):** Steam and Gold played 24,302 turns with two computer players. The rule met such pairs 41 times in Steam and 55 times in Gold, no comparison was refused, and no turn checksum differed. Steam, Ubisoft and Gold together played 6,433 turns and 1,833 more after saving and loading, also without a difference; such pairs did not occur there. The counts differ because the two sorts compare different pairs. Not played with the cure: Ubisoft or Gold as host, a room without NEO.
- No desync was ever traced to it. Copies with and without the rule must not share a room: the next release needs a new room catalog.

### Sorting policy

- An ordinary request is sorted by its creation turn and the inherited wish of the player. Equal turns count as equal, so the stable original order stays.
- Transfers from production and tasks with an unknown root get the original priority key. No rule for groups is added.
- Wishes come from the original priority command. The transport of the command never writes the ledger itself.
- Saved wishes are fully decoded and bound to the live tasks before they replace the ledger. If one step fails, the old ledger stays.
- The ledger has 65,536 marks. Keep it on the heap or static, never on a callback stack.
- Tasks, stock, reservations, checksums and time are never written.

### Shared feature mask

| Bit | Meaning | In a room with Gold |
| ---: | --- | --- |
| 1 | FIFO | yes |
| 2 | saved wish per task | yes |
| 4 | distance | no |
| 8 | workshop pickup | no |
| 16 | priority commands (needs bit 2) | yes |
| 32 | scarce goods (NEO7) | yes |

The shared mask is **51** (19 before NEO7). It is not the complete History NEO5, must not be shown as such, and must never run together with the NEO5 hooks.

- The host chooses with a checkbox in the lobby, off at first. The choice is frozen when the start is held. A guest who is already Ready blocks a change.
- `S7NSEL\0\x01` (120 bytes) carries the choice: `u32` features, revision, enabled, then at `+56` the content digest and at `+88` the digest of the configuration. For that hash, CIDs and human Ready fields are normalised in a copy; the native bytes stay.
- `S7NEOA\0\x01` (152 bytes) is the agreement: `u32` kind (1 offer, 2 confirm), features, enabled, then at `+56` content, `+88` setup, `+120` saved state. Both offers and both confirmations are needed. It is no permission to start.
- Saves of both editions held byte-identical NEO2 metadata with two live wishes. The world files themselves differ between editions.

Active NEO was seen in pairs with two humans and two AI players on Monhaim Valley at normal speed: 2,854 equal checksums with Steam and 3,412 with Ubisoft, storehouses of both humans finished, AI players expanded and got goods. The Ubisoft run ended with an unexplained failure of the world check.

## World evidence

### Reading the logs

`tools/gold/world_evidence.py` compares the turn records that each side sent itself. It opens no port and changes nothing.

```powershell
python tools/gold/world_evidence.py GOLD_LOG HISTORY_LOG --seconds 120
```

- It shows the common finished turns, the first different checksum, gaps and waiting input.
- Accepted are only schema 2 records of single end-of-turn events with the original-sender flag. A *received* record is no second witness.
- Equal repeats are harmless. Different repeats, turns that go back, a replaced or shortened log stop the comparison. `TurnExcluded` is counted apart and forbids a claim about stability or speed.
- A speed needs at least 30 live seconds without backlog. An old log gives a comparison but no speed.

### What a result proves

| Observation | Proves | Does not prove |
| --- | --- | --- |
| Equal frame fingerprints | transport is right | equal worlds |
| Desync flag clear | nothing for sure | equal checksums |
| Equal type 1 checksums for turns 0-n | equal checked state in that run | equal complete state, or turns after n |
| Command queued on the other side | delivery | that the building gets finished |
| Building progress 100 % | progress | that the object counts as finished; count the finished buildings |
| Idle run | little | commands. Use commands of both players and AI players |

A run that ends before the known fault turn says nothing about the correction.

### How a first difference was found

1. Take the first turn with a different type 1 checksum.
2. Record the inputs and accumulators of the original checksum on both sides (42 inputs on turn 0). The first different input is the lead.
3. If it is the random state, trace who drew the extra number, then look at the objects before that turn.
4. Compare the two `DESYNCSAVE` world payloads. They had equal length (23,964,766 bytes), so a byte comparison leads to the objects.
5. Rebuild the arithmetic, compare it on the modeled CPU with the original History code for thousands of cases, then run a pair past the fault turn.

### Speed

`SetGameTurnDuration(5)` asks for 20 times the speed. The setter only queues the value; the getter can still say 100 in the same update, so read it again later. The value was accepted in lab pairs, but the measured speed stayed near 9 to 13 turns per second. An accepted value is not a speed.

### Laboratory tools

- `tools/gold/pair_interface.py --edition ... --source ... --output ...` builds a test interface archive from an exactly known one. Options: `--duration-ms` (normal exit, default 180000), `--construction-probe` (one paid storehouse and one road per player), `--speed 1|20`, `--map-token`, `--ai-players 0|2`, `--ai-difficulty 0|1|2`. It never installs anything. The input archives are pinned, so a newer interface needs new pins.
- The construction probe must set the camera to **both** road ends, wait 250 ms and calculate the screen positions again. With old screen positions the road was not placed.
- `tools/gold/native_lobby_driver.lua` is the older driver. It stalls at "creating" and wraps jobs in `pcall`; use `native_pair_driver.lua`.
- Two games on one PC must get different CPU cores. When both had the same pair of cores, setup steps took hundreds to thousands of milliseconds instead of tens, and the ten-second limits failed.

## Open

- The 65 different bytes near animal records after the first corrections are not explained.
- The late world check failure of one Ubisoft pair (after turn 3411) is not explained in these notes.
- All runs here used Monhaim Valley. They prove nothing about other maps.
- Distance and workshop pickup (bits 4 and 8) do not exist for Gold.
- Equal type 1 checksums are not a proof of a completely equal state.
