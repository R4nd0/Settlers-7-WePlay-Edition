# Desync and crashes in multiplayer

How to judge whether copies of a match drifted apart, which causes were found in Gold, Ubisoft History and Steam History, how each was cured, and what is still unexplained.
State: every cause in the table is corrected in the code. Three crashes and several scenarios are open, see the end.
Related: [mixed rooms](../gold/MIXED-ROOMS.md), [release gate for reloads](../RC4-RELOAD-RELEASE-GATE.md), [resume tool](../../tools/multiplayer-resume/README.md), [saved games](SAVED-GAMES.md) (faults after loading in detail).

Addresses assume image base `0x400000`. "U" is Ubisoft History, "S" is Steam History.

## Compare checksums

Every copy writes a replay `settlers7_*.rpl` (gzip, content starts with `bin1`). It holds one checksum per finished turn. **Equal checksums over all shared turns are the judge.** The line in the game log is not: the log also holds earlier matches.

```
python tools/local-pair/replay_crc.py A.rpl B.rpl C.rpl --min-common-checksums 3000
```

[replay_crc.py](../../tools/local-pair/replay_crc.py) needs exactly three replays of the same reload. It returns 1 for a mismatch or too few shared records. A checksum event has class `0x44A67F59` and 49 bytes; the value is at offset 41.

- Different raw bytes of two replays mean nothing.
- A record number counts from 0. It is not the turn number.
- The checksum has 42 direct inputs and one accumulator. It covers selected state, not the whole world. Equal checksums do not prove an equal world.
- One equal checksum after a guest left, or a match that stands still, proves nothing. Ask for a minimum of shared records.

**A useful test run:**

1. Give commands and add a computer player. Idle runs missed the fault with commands that were not relayed.
2. Run past the known fault turns. The animal faults appear at turns 510 and 2,792, the storehouse faults at 30,195 and 35,585.
3. Test a reload as well, with each edition as host.
4. Turning NEO off is only a control. It changes the simulation (here from record 23 on), so a clean run does not prove NEO guilty.

## Find the first difference

The turn of the desync message is late. Work backwards:

1. Take the first differing record and compare the 42 inputs. The desync save `DESYNCSAVE.s7s` is written at detection, so it already holds consequences.
2. If only the random counter and seed differ, find the first extra or missing draw. Seen draws: U `0x57b4f4` (weighted choice), `0x72f2fa` (spawn point).
3. A different animation or animal path is mostly a consequence. Go on to the actor that skipped or added the draw.
4. Follow that actor back to its first differing value. For carrier 65,562 this was 22 turns before the checksum differed.
5. Compare the input lists of that decision, including their **order**.

Trace code for this exists for the lab only: `native/lab_resume_rng_trace.inc` and `native/lab_resume_ai_trace.inc`, with fixed turn windows (about 2,000 to 2,300). `desync_diagnostics.h` watches the floating-point control word and never corrects it.

Both turn handlers walk the same 32 interface entries (Gold `0x442b30`, U `0x558d50`). Only Gold handles messages `0x35` (see storehouse order), `0x34` (a counter) and `0x1d` (old copy protection); the last two carry no state. History also calls `0x799f50` and `0x79a160`, which only collect values.

## Causes and cures

### Arithmetic: Gold computes differently

History is the reference; both History editions agree. Gold gets a guarded bridge. All nine are installed for fresh and saved worlds alike and act only in the owned match world.

| Fault | Seen at | Cure |
| --- | --- | --- |
| Time to the next waypoint off the street, animals and since 2026-12-30 settlers and soldiers: Gold converts to integer from another quotient; 1,810 of 8,197 test inputs differed | turn 510 | `crossplay_gold_animal_movement_time.h`, site `0x73ce56`, original `0xbaf0e0` |
| Path points off the street are not rounded when appended (the same actors) | turn 2,792 | `crossplay_gold_animal_path_points.h`, calls `0x746fef`, `0x747028` to `0x4efe60`; 18,458 points per History image matched |
| Unit pathfinding and movement precision | turn 1,278 | `crossplay_gold_movement_precision.h` and its wrapper; then 3,334 (Ubisoft) and 4,862 (Steam) equal checksums |
| Damage range, hit points, healing, work and travel time are cut from unrounded products; the same random number then gives another damage | turn 1,138 with two fighting AIs | `crossplay_gold_combat_rounding.h`, 16 places, see [HISTORY-WORLD](../gold/HISTORY-WORLD.md#damage-hit-points-and-work-time) |
| Random target of an animal, heading of a walker | two saves of turn 17,487 | `crossplay_gold_walk_rounding.h`, 4 places, see [HISTORY-WORLD](../gold/HISTORY-WORLD.md#random-targets-and-headings) |
| Place of a planted tree, work point of the forester, action point of an animal | CPU check only | `crossplay_gold_action_point_rounding.h`, 4 places, see [HISTORY-WORLD](../gold/HISTORY-WORLD.md#trees-and-action-points) |
| Building geometry | mixed worlds | `crossplay_gold_building_math.h`, `0x65ed40` |
| Resource geometry | mixed worlds | `crossplay_gold_resource_math.h`, `0x7436a0` |
| Workshop search angles, see below | after a reload | Gold's workshop bridge |

**Trap in such a bridge:** a C++ `bool` returns only AL. A test of the whole EAX took garbage in the upper bytes for "true" and replaced the quotient of a call that had been rejected. It appeared only with `/O2`. Test AL.

### After loading a save

| Cause | How it shows | Cure |
| --- | --- | --- |
| Seven rotation values (0 to 180 degrees in steps of 30) of the workshop search are neither initialised nor saved | copies pick different building sites after a reload | set them after the constructor: History `workshop_angles_bridge.inc`; Gold constructor `0xb0a0e0`, call `0xb0d78f`, values at `+0x64` |
| Gold resets saved requests, History does not | checksum differs in turn 0 | `crossplay_gold_resume_postload.h`, see [requests after loading](../gold/MIXED-ROOMS.md#loading-a-saved-match) |
| A computer player asks for a footprint with an absurd angle (about 1.2e28 degrees) | no desync: the host's main thread hangs in the terrain search | History reduces the angle before the call (`terrain_angle_bridge.inc`). Gold uses sine and cosine of `MSVCR90`, which reduce it themselves (`FPREM1`); its call `0x69b7f4` to `0x9c6aa0` passes the angle on the stack, Ubisoft in XMM2 |
| Missing map template or missing priority entry | wrong map variant, null pointer in a priority query | the variant is restored; the query skips a missing priority |

### Lobby state

| Cause | How it shows | Cure |
| --- | --- | --- |
| A guest kept old alliances of computer players after leaving a lobby | desync at turn 4,778 | update the team relation in both directions; 17,987 equal checksums afterwards |
| Rows of closed seats missing on a guest | `LogTaskCount` 122 instead of 130, desync in turn 1 | write closed rows and their teams before the setup comparison |

### Commands

| Cause | How it shows | Cure |
| --- | --- | --- |
| A room relayed only priority orders, not the other commands | turn 919, `BuildingsCount` 17 against 16 | `S7LOGC` relays every command |
| A storehouse order (`GUI.SetStorehouseGoodOrder`) also asks for a delivery at once. History creates the request after the turn (`0x559dab` to `0x77fe90`, kind 5). Gold only wrote message `0x35` (`0x4438ab` to `0x592ab0`) for its old controller | exactly one checksum differs | `LocalStorehouseRequest` in `native/gold_startup.cpp` creates it through `0x908490`. All Gold players need a build with it |

The order event itself is `CSetStorehouseGoodOrderEvent`, U `0x7bbe00`, Gold `0x8c5120`.

### NEO Logistics

**Distance query changed shared state (turn 30,195).** NEO compared warehouse distances with the game's own path search. That search is shared state. One copy then found an empty coordinate list for the computer player's `Storehouse.xml` goal (`MaxStorehouseDistance`); the others had 4,398 entries.
Saving and restoring only the access mask did not help. The cure is an own solver on the road graph that only reads and breaks ties by node (`native/neo_distance_bridge.inc`).

**Equal FIFO keys (turn 35,585).** A store collects requests of connected consumers in a temporary list, sorts it and takes the first eligible one. The copies met the consumers in a different order. Two requests from turn 32,266 had equal keys, and the stable merge kept the order each copy had. Carrier 65,562 went to consumer `0x1000e` on one copy and `0x1000f` on the others. The checksum differed at turn 35,607, after a skipped animation draw.
The cure is `native/neo_consumer_sort.h`: only in this list, equal keys are decided by the full consumer ID. The order inside one consumer stays. The main sort and the early stop use the same comparator and must stay as they are.

| Site | Ubisoft | Steam | Gold |
| --- | --- | --- | --- |
| Sort | `0x7a28e0` | `0x7a26b0` | `0x930e80`, merge `0x93b5b0` |
| Comparator | `0x78f380` | `0x78f150` | `0x91ad00` |
| Return of the preselection sort | `0x78ff2a` | `0x78fcfa` | |
| Sort and first eligible check | `0x78ff25`, `0x78ff8e` | `0x78fcf5`, `0x78fd5e` | `0x91b531`, `0x91b564` |
| Destination written | `0x79198d`, `0x791993` | `0x79175d`, `0x791763` | `0x91caaa`, `0x91cab2` |
| Carrier animation draw | `0x7eaf33` | `0x7ead03` | `0x8f29d6` |
| Animation component in the object | `+0x198` | `+0x198` | `+0x1a4` |

With both cures three Ubisoft copies ran the two original saves for 20:10 minutes each: 10,760 equal checksums up to turn 37,421 and 12,353 up to turn 30,237. Steam and Gold have the same rule; there it was checked on call and register level, not with these saves.

**A condition only Gold had (turn 17,486).** The Gold binding refused a booked request whose back reference `+0x70` was 0, and the original rank decided for it. Steam's brewer took water and grain in one trip, Gold's only the water. The cure is in [HISTORY-WORLD](../gold/HISTORY-WORLD.md#what-the-first-model-had-wrong). The desync saves showed it although the checksum broke only 95 turns later: 51 of 566,374 values differed, and the averages of the logistics told how long each request had taken.

**Two original sorts, one comparison that is no order (2026-12-30, not in a release yet).** The game calls a transport booking equal to every other one when its order no longer exists. Gold and History merge their lists differently, so the same entries can end in another order. This is in the original code and needs no NEO. In the sort such bookings now go to the end in every edition, equal among themselves; details and numbers are in [HISTORY-WORLD](../gold/HISTORY-WORLD.md). Rooms carry feature mask 115, so copies with and without the rule do not meet. The proof is a CPU model of both original sorts; no recorded desync has been traced to it.

**Rule:** a comparison or a query of ours must not write native state, it must refuse in every edition or in none, and every order must have a final tie-break that is equal on all copies.

## Support crash of 2026-11-17

Three players with Ubisoft History 1.12.1395 and RC3.25, map Throne of Tandria, with computer players. The game failed after about 46 minutes, and loading the saves failed as well. Build: PE timestamp `0x5d1b15c1`, image size `0x010e7000`, SHA-256 `4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f`.

**Host: `0xc0000005` at `0x00ed6ae1`, reads `0xc0`, ECX 0.** Chain: Lua `SetSlotCounts` `0x00ef15e0`, then `0x00ed2730`, then `0x00ed6ab0`, which uses a null handler (network manager `+0xa4c`).

- Cause: destroying the host lobby replaces its private state table. The resume extension kept the old one and refreshed seats after the session had been left.
- Cure in `tools/multiplayer-resume` (`host_lobby.lua`, `session_list.lua`): read the state through an accessor each time, drop delayed work when the lobby is no longer owned, no late seat refresh, START disabled without an own lobby.

**Why the resume was refused at all.** After `ChangeSavegame` the game mode is 3 (multiplayer Empire). Script and native NEO bridge accepted only 2 (Skirmish). Both now accept 2 and 3. The saved cooperative setting goes to `SessionCreate`; the map setup follows after the session exists.

**Client: `0x00d35ab0`, writes `0x30`, EDX 0.** A null link while an element is removed from a list. No dump was available. Cause unknown.

The two saves (`s1001` at turn 27,001, `s1009` at turn 18,103) also led to the two NEO faults above. Use the turn-27,001 save for a regression: the checkpoint at turn 30,002 ends too soon, because the host wins at 50:00 and the guests stop at turn 30,004.

### Read a support report correctly

| Entry | What it does not mean |
| --- | --- |
| `known_lan_desync_resolved: false` | a constant of the exporter, not a detected desync |
| `monitor_failed`, `recovery_required` | set by any failure of the memory monitor; no proof of full memory |
| graphics `probe_failed` | not a crash cause |
| "player left" on both sides | says nothing about cause or order |
| valid archive checksums of a save | do not prove that the engine can load the world |
| a file named DESYNCSAVE | check its date; it may be years old |

A save without its index in the LocalData folder is refused before the resume starts. An export of the Documents folder alone is therefore not enough to reproduce a case.

## The game loses its local service

Ubisoft and Steam reach the local service (UDP 9111) through two gates: our guard in the game and a Windows filter for the game's program.
The filter blocks everything but loopback. An elevated helper (`native/standalone_peer_policy.cpp`) adds permits for the
players' addresses, as long as the launcher renews a lease file every second (`tools/installer/network_peer_policy.py`).

Until 2027-01-01 that lease lasted 5 s. When the PC stood still for longer, the helper ended for good, without an error. From then on
Windows dropped every packet of the game. The match itself often went on, but the next room got no answer and the game crashed.
Six of about 170 lab runs show this picture. Holding the launcher for 6.5 s reproduces it at once.

Now the lease lasts 25 s (the helper accepts up to 30 s), and a lost lease writes `weplay_network_lease_lost` to the launcher's output.
If the launcher ends, the helper still removes the permits at once, because it watches the launcher's process.

If the service is lost all the same, History no longer crashes, but it cannot open another room until S7 is started again.
Seen in the lab by closing the lease file of a running match (`session-end-guard-kept-cleared` and `-request-silenced` in `native-status.txt`).

How to recognise it: in `LocalData/*-lan-server.jsonl` the `udp-datagram-observed` lines stop after a normal ping, while
`configuration-http-response` goes on. A test packet from another program arrives, because the filter counts for the game only.

## Other crashes

| Sign | Cause | State |
| --- | --- | --- |
| `0xc0000374` during a save transfer | two event objects free the same block | cured, see [save transfer](../gold/MIXED-ROOMS.md#save-transfer) |
| `0xc0000374` while two guests joined a History resume lobby | unknown, no replay; it did not happen when the save went to the guests one after the other | open |
| "Pure virtual function call" in History, mostly 20 to 40 s after a room ended | the game lost its local service before (next section). The request to open the next room gets no answer, the game deletes the session, and the time-out answer then calls the deleted object | guarded, `native/session_end_guard.h`: open requests of a deleted session get a receiver that does nothing |
| U and Steam `Settlers7R+0x8b92c2`, 1 to 6 s after the room of a match ended (`0xed68f0`, then `0xed4200` or `0xca01f0`) | same origin: the manager still names the deleted session (`+0xa4c`) and releases it a second time | guarded, `native/session_end_guard.h` clears that reference |
| U `0x00cb92be`, about 48 s after a room failed | guest left alone after a rejected setup | cured: the room ends with a message |
| Null pointer in both clients after 17,987 equal turns | request with a priority entry that no longer exists | cured in both History adapters, the query skips it. Gold had the same fault at `0x920421`, seen in three lab matches, and the cure only in the lab build until 2026-12-30: `MissingOrderPatches` in `gold_startup.cpp` |
| Jump to address 0 from `0x94a145` in Gold, any match with computer players, seen between turns 10,000 and 41,000 | a transport order takes the workplace of an order it belongs to; the reset of that order deletes the asking one inside its own update. Ubisoft has the same code (`0x7a8830`) | guarded in all three editions, `request_task_guard.h`; its calls were found in running Steam, Ubisoft and Gold copies |
| A multiplayer save cannot be loaded | an open seat at the start was saved as open | cured, it is recorded as closed |

## Limits

- Most runs used several copies on one PC over loopback. A LAN match on two PCs was checked for History only.
- Mixed rooms keep the original warehouse handoff in all editions; the History NEO distance rule is inactive there. A mixed run with a suitable warehouse in between has not been checked on its own.
- The Gold workshop correction has been seen to run 58 times in a private build; a mixed reload in the middle of such a search has not been checked on its own.
- The Steam reduction of extreme angles was checked on code level only. Why the computer player produced such an angle was not proven; the unset workshop angles are one source.
- Long matches, other maps and Internet matches with Gold have little coverage.
