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

## Finding 1: our list comparison asks Windows before every read

`Word` in `native/crossplay_logistics_binding.h` calls `VirtualQuery` before every
4-byte read. The shipped comparison, built from `main` and run on a synthetic
world: 152 reads, **64 us per comparison**. With a guarded read (`__try`), as the
lab build has it: the same 152 reads, all decided, **0.65 us**.

The lab matches made 137 comparisons per turn on average and up to 174. In a
crossplay room that would be about **9 to 11 ms per turn, ten times a second**, on
the main thread. This is a calculation: it was not measured in a room. The benchmark
leaves out the clock read and the checks of `NeoWorldReady`, and Gold reads both
requests more than once, so a room can cost more. By the code the hook also reads
the world and both requests when NEO is off. `crossplay_gold_logistics_binding.h` and
`crossplay_gold_movement_precision.h` have the same `Word`.

The guarded read does not change a decision for readable memory. Difference: it
also reads pages that are readable but would be refused by the protection check.

## Finding 2: why speeds above x20 stand still

`EGame::CReplayManager::v1` (`0x5a24e0`) counts the due turns. Offline, with more
than 15 due (`cmp eax, 0xf` at `0x5a25ce`), it drops the whole backlog and returns 0.
At 2 ms per turn every frame longer than about 30 ms therefore calculates nothing, for ever.
Seen in the match: 0 turns per second at 2, 1 and 0.5 ms, 200 again at 5 ms.

With the limit raised to 127 in the memory of the running lab game, 2 ms and 1 ms
run. They reach **190 to 220 turns per second** at turn 30,000 to 37,000: the processor is the
limit there, and x20 is nearly all this copy can do late in a match.

## What is possible

| Step | Gain | Effort and risk |
| --- | --- | --- |
| guarded read in the product | about 9 to 11 ms per turn in rooms (calculated) | small; new adapter, pins, room test |
| nearest street: skip far pieces by a cheap distance bound | at most about 10 % of the main thread with four AIs | medium; must give the same bits in every edition |
| site search: keep results while nothing changed, or evaluate sites on several threads | at most the 22 to 29 % of the search | large; `0xb36860` has 64 indirect calls and writes to globals in its call tree, not proven safe |
| lab: raise the 15-turn limit and draw rarely | at most about 1.3 times late in a match | small; lab adapter only |
| lab: several matches at once, one copy each | probably 3 to 4 times the matches per hour on 8 cores (estimate) | medium; the lab allows one hidden match today |

**The turn as a whole cannot be spread over threads in a useful way.** The subsystems
change shared objects, lists and Lua in a fixed order, and every copy in a room must
get the same bits. Even if the whole AI cost nothing, a match would run at most
about 1.5 times as fast, and human players without AIs would gain nothing.

The measuring scripts are local in `work/core-profile/`.
