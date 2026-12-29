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

## 6. What the measurements say

Gold bot lab, 2026-12-29, matches of four AIs over at most 36,000 turns (one
hour of game time). A turn is 100 ms of game time.

Every delivery followed in six matches, two per rule set, on two maps:

| | as the game is | NEO order | shorter chains |
| --- | --- | --- | --- |
| time from booking to the goal | 249 | 246 | 252 |
| of it waiting for the first carrier | 85 | 85 | 91 |
| of it waiting at stops | 18 | 16 | 15 |
| of it carried | 146 | 145 | 146 |
| legs per delivery | 1.15 | 1.15 | 1.12 |
| then lying at the goal until fetched | 488 | 417 | 509 |

Shorter chains means `DirectPathLengthThreshold` 20000 and
`HopPathLengthTolerance` 1000. 88 % of the deliveries need one leg at most, so
there is little to win from routes in these matches.

Five matches with NEO order against five without (same maps and seats) made
about the same number of goods: 7,196 against about 7,100 per match. Matches of
the same setting differ by some hundred goods, so this is no measurable gain.

Average number of open jobs in the matches without NEO, all four players:

| Job | Number |
| --- | --- |
| nothing there, something not available | 167 |
| part there, the rest not available | 94 |
| everything there, waiting for the workyard | 63 |
| nothing there, everything on its way | 45 |
| part there, the rest on its way | 30 |

AI realms are therefore held back by goods that do not exist yet and by busy
workyards, not by carriers. The second row is a choice the game makes: goods
stay booked for jobs that cannot start. On average 18 coal, 18 plain food and
11 gold lay there while other jobs asked in vain for 38, 48 and 23.

Limits: only AI realms of the first hour. A large realm of a human player with
long roads can behave differently and has not been measured this way.

## 7. Who gets a scarce good

The transport order (and so NEO logistics) decides which **booked** good a
carrier takes first. It does not decide who may book. A request without a good
asks again on its own schedule, and the first one that asks while a good is
free gets it. Only a request of a higher group may take over a booking whose
good has not been picked up (0x920570, 0x907d90).

Lab switch `-LabComplete` (`LabStepsBack` in `gold_startup.cpp`): a request
whose job lacks other goods too steps back while another request of the same
player for the same good belongs to a job that lacks fewer. After 3,000 turns
it no longer steps back. The rule only reads the state of the match and uses no
random numbers, so every computer would come to the same answer.

Result, 2026-12-29, goods made per match by all four players, 36,000 turns,
mean over the same five maps and seats:

| | matches | goods | soldiers |
| --- | --- | --- | --- |
| as the game is | 18 | 7,092 | 116 |
| NEO order | 7 | 7,213 | 125 |
| NEO order and this rule | 10 | 7,426 | 115 |
| the same, priorities set by hand decide first | 5 | 7,538 | 116 |

The rule gives 4.7 % more goods than the unchanged game (difference 334,
standard error about 140). The gain is uneven: +13 % on seat plan 17, +8 % on
15, +2 % on 13, none on 12 and 14 (-2 %, +1 %). Mostly food grows (fancy food
+23 %, plain food +13 %), coins +5 %, weapons and soldiers do not. The matches
do not separate the rule from the NEO order, because the rule was only run
together with it.

Priorities set by hand (last row of the table): a request marked as urgent, or
one below such a mark, never steps back for an ordinary one, and an ordinary one
steps back for it even when its own job lacks nothing else
(`GoldLabNeo::TaskIntent`, `LabIntent`). AI players set such marks too, so the
lab does exercise this path. The gain stays; whether it is larger than without
this change cannot be told from five matches.

Open before it can be used outside the lab:

- History editions (Ubisoft, Steam) need the same rule, and a room has to show
  equal turn checksums on all computers. Neither has been done.
