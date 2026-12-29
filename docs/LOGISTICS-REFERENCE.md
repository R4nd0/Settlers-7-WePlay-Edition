# How the game moves goods

Read from the Gold executable (addresses below are Gold, image base 0x400000)
and from `Config/LogisticsConfig.xml` in `Shr.bba`. The older notes on NEO
logistics (`NEO-LOGISTICS-FIFO.md`, `NEO-LOGISTICS-DISTANCE.md`) describe the
hooks; this page describes the rules they change. The rules hold for every
player of a match, human or AI.

The rule for improvements (owner, 2026-12-29): only choices may change, meaning
order, source and route. Carriers do not get faster and do not carry more.

## 1. A goods request

Every missing good is one request (`ELLog::CRequestTask`). It looks for a
source, books it, and lives until the good has arrived.

| State (+4) | Meaning |
| --- | --- |
| 0 | no source found |
| 4 | a workshop has been told to make the good |
| 3 | a finished good is booked: it waits, or a carrier has it |
| 6 | the good lies in the storehouse of the building that asked, waiting to be fetched |
| 5 | changing from 3 to 6 |
| 1 | delivered |

The chosen source is stored at +0x5c (kind), +0x60 and +0x64 (place) and +0x68
(weight, a float: smaller is better).

## 2. Choosing the source (0x9491e0)

`cost` is the result of the native path search: road length divided by speed, so
roughly time. A smaller weight is better.

| Source | Function | Weight |
| --- | --- | --- |
| finished good in the own storehouse | 0x948940 | 0, always taken |
| free finished good in a storehouse or workshop | 0x948a50 | `150 * cost` |
| finished good booked by another request that may lose it | 0x948d60 | `150 * cost` |
| workyard that will make the good | 0x948250 | `315 * (cost + 17500 * waiting jobs + 12500 if nobody works there) + 3300000` |
| building that will make the good | 0x9485a0 | `300 * cost + 3300000` |

A workyard with more than five waiting jobs is not considered.

### The comparison that was lost with the online service

As sold, the game did not search for free goods itself. It sent its stock to
Ubisoft's service (`OSF::CMsgHandlerImpl`), and the request waited for the
answer (+0xb4: 0 not asked, 1 waiting, 2 answered, answer at +0xb8). With the
answer it compared **all** sources by weight.

The service is gone. The History editions search locally (Ubisoft 0x7a7b10), and
the Gold adapter does the same (`LocalTaskChoice` in `gold_startup.cpp`). That
local way asks in a fixed order: own storehouse, then free or booked goods, and
a workyard **only if there is no finished good at all**. The weights of
workyards are still calculated but no longer compared with finished goods.

In principle a finished good at the far end of the realm now wins against the
workyard next door. In practice it hardly matters: with the comparison back in
place, a lab match (four AIs, 36,000 turns) chose a workyard in 582 of 60,485
decisions that had a finished good, about 1 %. With the original comparison a finished good would win only up to a
path cost of 22,000 (`3300000 / 150`) plus twice the way from the workyard.

Among finished goods the game takes the one with the cheapest way, not simply
the first storehouse it finds.

A request without its good yet looks again every 100 turns and changes the
source only if the new weight is better by the factor 1.2 (`RescheduleMult`).

## 3. Going from storehouse to storehouse (0x9286b0)

A carrier brings a good to the next storehouse, where another carrier takes it
on. For each pair of source and destination:

1. Way shorter than `DirectPathLengthThreshold` (1000): straight to the
   destination.
2. Otherwise every finished storehouse of the player that has carriers is a
   candidate if it is nearer to the destination than the source is, and if both
   legs together are at most `HopPathLengthTolerance` (5000 in the file, 4500
   built in) longer than the direct way.
3. Of these the one with the **shortest first leg** wins, not the one with the
   shortest whole way.
4. The answer is stored for the pair and used again.

Rule 3 makes many short legs. After every leg the good waits again until a
carrier of that storehouse is free.

## 4. The settings file

`Config/LogisticsConfig.xml` holds all weights above: `WeightGet`
(read but not used), `WeightGetWithReassign`, `WeightWorkshop`, `WeightConsumerBuilding` and their
`…Offset`, `ProductionTaskPenalty`, `MaxAllowedProductionTasks`,
`NoWorkerPenalty`, `RescheduleMult`, `DirectPathLengthThreshold`,
`HopPathLengthTolerance`. A changed file changes the calculation of the match,
so every computer in a room needs the same one.

## 5. Measuring in the Gold bot lab

`native/build_gold.ps1 -GoldBotLab -LabNeo` builds the lab adapter with NEO
logistics always on (oldest request first, individual priorities kept). It uses
the same ordering code as the crossplay rooms, checks the same code regions
before it installs, and writes `neo turn N compared X changed Y kept Z marks M`
every 2,000 turns. `kept` counts comparisons it had to leave to the game.
`-LabSources` brings back the comparison of section 2 and writes
`sources asked N stock X workyard nearer Y`. Neither switch exists outside the
lab build.
