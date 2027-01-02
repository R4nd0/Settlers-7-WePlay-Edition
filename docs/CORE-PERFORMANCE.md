# Speed of the game's own program code

Where the game's processor time goes, what limits it, and what can run on more
cores. Measured 2026-12-31 on a Ryzen 7 9800X3D in the hidden Gold bot lab (DXVK,
1280x720, four AIs, Grassland Mesa, NEO on, two matches). Addresses are Gold
addresses. Other programs ran on the PC at the same time. The human realms of a
long match were not measured.

## Structure

One thread does the game logic, the interface and the drawing calls. The logic of
a turn (`0x8ad730`) calls about 25 subsystems strictly one after the other, then
the AI (`0xae7be0`). A frame (`0x5a6800`) runs all due turns, for at most 100 ms,
and draws once. The renderer already hands some work to the engine's thread
manager (`0x7b2d10`, `0x7ad0c0`) and waits for it in the same frame.

## Where the time goes

Main thread, x20, about turn 26,000, share of all samples:

| Part | Share |
| --- | --- |
| turn logic without the AI | 37 % |
| AI: search for building sites (`EAI::CPlanPlaceObject`) | 22 % |
| drawing, with waits for the driver | 18 % |
| rest of the frame, with idle time | 9 % |
| AI: everything else | 9 % |
| interface and Lua | 7 % |

At x1 a turn cost 5.4 ms on average, 8.0 ms at p90 and 13.1 ms at most (401 turns
after turn 28,650, including the cost of the sampler). Early in a match the site search
takes about 29 %. About half of it is the search for the nearest street
(`0x64d5b0`), which calculates every street piece in reach with a square root
(`0x664090`).

## Finding 1: our list comparison asked Windows before every read

`Word` in `native/crossplay_logistics_binding.h` asked Windows whether the memory can
be read (`K32QueryWorkingSetEx`, else `VirtualQuery`) before every 4-byte read. One comparison
reads about 150 words, and each check of `NeoWorldReady` and of the clock added more.
Branch `claude/fast-list-compare` tries the read itself (`native/crossplay_guarded_read.h`)
in the three `Word` functions, the clock and the jump checks. Not released.

Measured 2026-12-31 in the running match of a crossplay room (three people and one
AI, x1, NEO on, hidden, DXVK). Steam kept the old adapter, Ubisoft and Gold had the
new one, so all three calculated the same turns. Time of the main thread in the
comparison, 30 s each, samples about every 2 ms along the frame pointers:

| From turn | Comparisons per turn (History) | Steam, old | Ubisoft, new | Gold, new |
| --- | --- | --- | --- | --- |
| 1,482 | 2 | 0.7 ms per turn | 0.03 ms | 0.1 ms |
| 2,678 | 10 | 3.3 ms | 0.3 ms | 0.4 ms |
| 4,275 | 17 | 6.9 ms | 0.5 ms | 0.8 ms |
| 5,466 | 21 | **8.1 ms** | **0.8 ms** | 0.7 ms |

One comparison cost 320 to 410 us with the old adapter and about 30 us with the new one. The
synthetic benchmark (64 and 0.65 us) had left out the clock and `NeoWorldReady`.
Lab matches of four AIs reach 137 comparisons per turn; at the old price that would be about
50 ms per turn (calculated, not measured in a room).

Old and new adapter calculate alike: turn checksums of all three copies equal over 6,300
turns, and over 1,850 more after save and reload; no pair refused.

Limits: one match, one map; old and new ran in different editions (Steam guest and
host, Ubisoft guest); Gold with the old adapter was not measured; frame times were not measured.

### The same for Gold's movement hooks

Gold copies in crossplay rooms correct the walking times and path points of settlers, soldiers
and animals (`GoldAnimal...`, `GoldMovement...`), about 140 calls per turn from the first minutes
on. Every call asked `NeoWorldReady`, and that read the whole player list of the running session
again (`CaptureStartedSession`), with one question to Windows per pointer: about 35 us per call.
The checks are the same now, but the memory is read instead (`Touch` in
`native/crossplay_guarded_read.h`). The check of the path grid was changed too; it hardly
counted, because this hook ran at most about once per second in the samples.

Second room match, same day and same setup; Gold and Ubisoft had the newest adapter, Steam the
one of the first match. Gold's movement hooks, main thread:

| Sample | First match | Second match |
| --- | --- | --- |
| 1 (about turn 1,500) | 5.3 ms per turn | 0.12 ms |
| 2 (about turn 2,700) | 5.0 ms | 0.12 ms |
| 3 (about turn 4,300) | 4.7 ms | 0.21 ms |
| 4 (about turn 5,500) | **5.4 ms** | **0.20 ms** |

The list comparison uses `NeoWorldReady` as well: about 2 to 3 us per comparison on Ubisoft instead of
about 30, in few samples. The rest of the adapter fell from 3.0 to 4.4 ms per turn to 2.0 to 2.8 ms
on Ubisoft and Gold; Steam with the older adapter stayed at 2.8 to 3.4 ms. Checksums equal over
about 6,400 turns, and over 1,899 more after save and reload; no pair refused.

Limits: one match before and one after, not the same match; frame times were not measured.

## Finding 2: why speeds above x20 stand still

`EGame::CReplayManager::v1` (`0x5a24e0`) counts the due turns. Offline, with more
than 15 due (`cmp eax, 0xf` at `0x5a25ce`), it drops the whole backlog and returns 0.
At 2 ms per turn every frame longer than about 30 ms therefore calculates nothing, for ever.
Seen in the match: 0 turns per second at 2, 1 and 0.5 ms, 200 again at 5 ms.

With the limit raised to 127 in the memory of the running lab game, 2 ms and 1 ms
run. They reach **190 to 220 turns per second** at turn 30,000 to 37,000: the processor is the
limit there, and x20 is nearly all this copy can do late in a match.

## Finding 3: late crossplay matches with seven AIs

Measured 2027-01-02 on the same PC: WP_Four Volcanoes (8 seats), NEO on, saves from crossplay rooms
made at turns 7,141, 22,140 and 24,110, loaded again in a room of two people and six AIs. Then one person left and an
AI took the seat. Turn length 100 ms (x1), hidden, DXVK. Old is rc4.24, new is branch `claude/turn-20ms`.

One copy left on the PC, seven AIs, wall time of a turn on the main thread in ms:

| Edition, from turn | | Mean | p90 | p99 | Max | Frame p99 / max |
| --- | --- | --- | --- | --- | --- | --- |
| Gold, 22,650 | old | 6.06 | 8.51 | 11.70 | 15.51 | 21.0 / 66.5 |
| | new | 3.85 | 5.82 | 8.22 | 9.30 | 17.0 / 19.5 |
| Gold, 7,660 | old | 6.60 | 9.39 | 12.89 | 16.29 | 22.2 / 78.0 |
| | new | 4.33 | 6.23 | 8.45 | 8.76 | 16.9 / 19.4 |
| Ubisoft, 24,530 | old | 4.54 | 7.35 | 9.96 | 11.99 | 16.9 / 20.0 |
| | new | 4.47 | 7.44 | 11.32 | 13.71 | 16.9 / 21.1 |
| Ubisoft, 26,500 | old | 4.95 | 7.96 | 11.95 | 13.01 | 17.6 / 20.2 |
| | new | 4.67 | 7.99 | 12.03 | 13.30 | 17.0 / 20.8 |

Frames are held at 60 per second, so their mean is 16.6 ms everywhere. The guest left about one turn
apart in the old and the new run; from there on the turns are similar, not the same.

Two changes:

- **Gold asked Windows at least ten times for every transport order** whether memory can be read
  (`VirtualQuery` in `LocalTaskChoice`, the service list, the AI seats). These checks are the same, but the
  access itself is tried. Most of Gold's gain.
- **Nearest street**: a bounding box test in front of the measurement (`native/street_search_cull.h`) skips streets that
  are farther away than the best one so far. The search costs about a third to a quarter, in all editions. On Ubisoft
  and Steam it lowers the mean a little; the slowest turns stay as they were.

Same results: turn checksums equal to the old adapters from the same save, 2,315 turns (Ubisoft with Gold) and 2,321
turns (Ubisoft with Steam), up to the turn in which the guest left. Every street search calculated both ways in
running matches: about 6,000 to 7,000 per edition, none different.

What is left at the slowest turns is the game's own AI: the list of building sites (`0xb6cfe0`), made again when the
building grid changed, 4 to 6 ms at most, and the site search. Finding 4 deals with them.

Limits: one map and three saves. With two copies on one PC they share the cores; there single turns reached 20 to
35 ms of wall time with old and new adapters alike, at 8 to 9 ms of processor time (p99). Slower processors, the
remaster renderer and Steam alone were not measured. The stutter that players reported was not reproduced.

## Finding 4: the expensive parts of a late turn, calculated cheaper

Measured 2027-01-02, same PC and map, after finding 3. In the slowest turns of a late match two things cost most: a computer
player connects a new building to its streets and measures the way to every building it has, and each computer player makes
its list of building sites again. `native/turn_cost.h` replaces these calculations by others with the same result:

| Part | Files | What is cheaper | Time of one calculation, old to new |
| --- | --- | --- | --- |
| list of building sites | `building_sites.h` | asks first whose ground a field is, then for the square somewhere in memory | 2.3 to 0.2 ms (Gold 1.6 to 0.3) |
| ways that cannot win | `turn_cost.h` | a way is never shorter than the straight line; if the line is longer than the best way so far, no search | 1 to 2 ms to nothing, for six to nine tenths of them |
| way search (A*) | `grid_search.h` | asks for the memory of all neighbours ahead, sinks heap entries from below, no calls for known small functions | about half |
| placement check | `footprint_check.h` | no memory allocation per check, the map is looked up once | 0.55 to 0.22 us |
| removal from the street net list | `recent_list.h` | looks from the end, where recent elements stand | 9 to 0.03 us |
| map of the neighbourhood of streets | `street_influence.h` | is the same for all computer players, calculated once per street net | 0.6 to 0.1 ms |

Gold has the first three; the others are not ported. Each part checks the bytes of all functions it knows. If one
differs, that part stays with the original, with the same results.

**The same turns in a room**, two people and six AIs, Steam with Ubisoft on one PC, from turn 24,110. Once one copy, once the
other ran with the original functions put back. Processor time of a turn on the main thread in ms, as two games share the PC:

| Edition | Same turns | | Mean | p90 | p99 | Max |
| --- | --- | --- | --- | --- | --- | --- |
| Steam | 2,994 | old | 4.33 | 7.04 | 10.99 | 16.43 |
| | | new | 2.79 | 3.47 | 5.72 | 8.36 |
| Ubisoft | 2,257 | old | 4.15 | 6.64 | 9.66 | 12.80 |
| | | new | 3.08 | 3.95 | 6.55 | 9.92 |

**One copy alone, seven AIs**, wall time in ms. Old is rc4.24. The turns are similar, not the same:

| Edition, from turn | | Mean | p90 | p99 | Max | Longest frame |
| --- | --- | --- | --- | --- | --- | --- |
| Steam, 24,490, graphics of a player's report | old | 4.98 | 7.72 | 10.83 | 13.94 | 31.6 |
| | new, three measurements | 2.84 to 3.48 | 3.64 to 4.49 | 4.75 to 6.29 | 6.70 to 10.24 | 18.7 to 34.2 |
| Ubisoft, 24,490 | old (finding 3) | 4.54 | 7.35 | 9.96 | 11.99 | 20.0 |
| | new | 3.10 | 3.98 | 5.70 | 8.09 | 20.4 |
| Gold, 22,500 | old (finding 3) | 6.06 | 8.51 | 11.70 | 15.51 | 66.5 |
| | new | 3.74 | 4.87 | 8.06 | 10.94 | 23.0 |

One measurement per edition is left out of this table, because other programs were busy on the PC (three to four
processor cores, where it was checked). They were worse: Steam p99 8.65 and
max 14.95, Gold 12.2 and 19.97, Ubisoft 10.95 and 13.64. That Ubisoft run also had 17 frames of 100 to 270 ms of processor time
outside the turns, in the first 70 seconds after the guest left. They did not come back in the repetition; the cause is not known.


**Same results, shown in two ways.** Calculations made both ways in running matches with seven AIs, none different:

| | Lists | Way searches | Ways tested for skipping (skipped) | Placement checks | Removals | Street maps |
| --- | --- | --- | --- | --- | --- | --- |
| Steam | 673 | 12,402 | 472 (364) | 854,725 | 41,485 | 668 asked, 117 calculated |
| Gold | 895 | 14,409 | 444 (293) | | | |

And rooms of two people and six AIs in which one copy ran with the original functions put back: Ubisoft original with Steam new,
4,436 turns, and Steam original with Ubisoft new, 4,538 turns, no checksum different. In Ubisoft the calculations were not
compared one by one; its functions are the same code as Steam's.

Gold with Ubisoft breaks in such a room, in two runs at the same turn, 2,403 turns after loading the save of turn 22,140: once with Gold
new and Ubisoft original, once with the original functions in both. Each copy had the same checksums in both runs. So this is the
open fault in `docs/EIGHT-PLAYERS-PLAN.md`, not an effect of this change, and Gold new and original agree for 2,405 turns.

The extended detail and shadow ranges of the player's graphics: drawing took 3.8 ms per frame with them, and 4.0 ms
without them while other programs used the PC. No share of them can be seen here; this is a fast desktop.

What is left is spread. The next candidates:

- remember the answer of the nearest street while the street net is the same: 47 % of the questions came again within 90 s,
  none of 8,775 remembered answers was wrong, about 3 % of a turn. Not built: one way of adding a street does not raise the
  game's counter of changes, so every change of the net would have to be watched;
- our comparison of transport bookings (`crossplay_logistics_active.h`): about 5 % with its guarded reads, perhaps half of it can go;
- memory allocation of the game, about 7 % in hundreds of places;
- the single way search that still has to run, 1.5 to 3 ms, in rows of 15 to 20 turns when a building is connected. A better
  estimate would make it shorter, but may choose another of several equal ways and so change the match.

## What is possible

| Step | Gain | Effort and risk |
| --- | --- | --- |
| guarded read in the list comparison | 7 ms per turn at turn 5,466 of a small match, more with more comparisons (measured) | done on `claude/fast-list-compare`, adapters pinned; not released |
| the same for Gold's movement hooks | about 5 ms per turn, Gold in rooms only (measured) | done on `claude/fast-list-compare`, adapters pinned; not released |
| Gold: no question to Windows per transport order; nearest street by a bounding box | 2.2 ms per turn on Gold, up to 0.3 ms on Ubisoft (measured) | done on `claude/turn-20ms`; not pinned, not released |
| sites list, way search, placement check, street net | p99 of a late turn 48 % lower on Steam, 32 % on Ubisoft (same turns, finding 4) | done on `claude/turn-20ms`; not pinned, not released |
| site search: keep results while nothing changed, or evaluate sites on several threads | at most the 22 to 29 % of the search | large; `0xb36860` has 64 indirect calls and writes to globals in its call tree, not proven safe |
| lab: raise the 15-turn limit and draw rarely | at most about 1.3 times late in a match | small; lab adapter only |
| lab: several matches at once, one copy each | probably 3 to 4 times the matches per hour on 8 cores (estimate) | medium; the lab allows one hidden match today |

**The turn as a whole cannot be spread over threads in a useful way.** The subsystems
change shared objects, lists and Lua in a fixed order, and every copy in a room must
get the same bits. Even if the whole AI cost nothing, a match would run at most
about 1.5 times as fast, and human players without AIs would gain nothing.

The measuring scripts are local in `work/core-profile/`.
