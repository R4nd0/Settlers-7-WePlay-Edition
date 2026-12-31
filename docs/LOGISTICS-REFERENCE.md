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

A request without its good yet looks again every 120 turns (its
timer of 100 is only checked every 30 turns) and changes the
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

AI realms are therefore held back mostly by goods that do not exist yet and by
busy workyards. The second row is a choice the game makes: goods
stay booked for jobs that cannot start. On average 18 coal, 18 plain food and
11 gold lay there while other jobs asked in vain for 38, 48 and 23.

### What perfect transport would be worth

Five matches with a measuring pack whose carriers walk ten times as fast (never
to be shipped) show what is lost by transport as a whole. Goods made up to turn
32,500, same five maps and seats, difference to the unchanged game:

| | matches | goods | difference | standard error |
| --- | --- | --- | --- | --- |
| as the game is | 19 | 6,280 | | |
| carriers ten times as fast | 5 | 7,168 | +14.2 % | 2.5 % |
| NEO order | 7 | 6,378 | +1.6 % | 2.3 % |
| NEO order and the rule of section 7 | 15 | 6,593 | +5.0 % | 1.7 % |

The +14.2 % do not say what better choices could reach,
as faster loaded ways are no choice. A second measuring variant
(`-LabBound`, never for players) lets only carriers **without goods** walk twenty
times as fast. Empty ways then cost almost nothing, loaded ways stay real:

| Turn 32,500, difference to the unchanged game | matches | difference | standard error |
| --- | --- | --- | --- |
| empty ways almost free | 5 | 0.0 % | 2.6 % |
| the same with NEO order and the rule of section 7 | 5 | +3.8 % | 2.6 % |
| the same with the carrier help of section 8 as well | 4 | +9.7 % | 2.8 % |
| for comparison: rule of section 7 alone, normal carriers | 15 | +5.0 % | 1.8 % |

Empty ways alone are therefore not the loss. Only when carriers may also step in
wherever goods wait does the free time turn into goods. About +10 % is the best
estimate for the ceiling of all rules that only choose better, and 4 to 5 points
of it lie above the rule of section 7 (difference 3.9 %, standard error 3.1 %, so
not certain). One seat plan is missing in that row: its match failed to start
three times.

Two other reserves were counted in running matches and are small:

- Exchanging booked goods between requests of the same player so that all ways
  together are shortest would save 3.9 % of the distance (one match, straight
  distances).
- Of about 220 goods at their goal, 111 belong to complete jobs and wait only for
  the workyard; 6 are locked for an incomplete job although another job asks for
  the same good in vain (one match).

### What the carriers do

Mean over one match with NEO order and the rule for scarce goods (seat plan 13,
105 carriers in the mean):

| Carriers | Number | Goods carried |
| --- | --- | --- |
| standing idle | 18 | |
| on the way out, loaded | 35 | 64 |
| on the way out, empty (pick-up or help) | 10 | |
| on the way home, loaded | 21 | 40 |
| on the way home, empty | 22 | |

Of 80 waiting goods, 68 lay at storehouses whose own carriers were all out, and
in 64 of these cases the same player had an idle carrier at another storehouse.
Reason: a carrier in a foreign storehouse takes only goods whose next stop is
its home, and an idle carrier helps a neighbour only with such goods (0x91afe0).

Letting further goods join a trip that brings them nearer to their goal does not
help: this case came up for 2 % of the goods looked at.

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

The rule has been built into NEO for all three editions (section 11).

Second lab rule, `-LabTake` (`gold_lab_take.h`): a job that lacks fewer goods may
take over a booking that has not been picked up yet, not only a request of a
higher group. It works without faults, but two matches made 1.6 % fewer goods
than the unchanged game (standard error 3.7 %), and most bookings change hands
again within 500 turns. Set aside; two matches neither prove nor rule out a gain.

## 8. Carriers that do not walk past waiting goods

Lab switch `-LabHelp` (`gold_lab_help.h`), always together with `-LabNeo`. It
changes only what a carrier decides to do next. Walking speed, three goods per
carrier, room in storehouses and priorities set by hand stay as they are.

1. Away from home, a pick-up at a building no longer ends the search for goods.
   The carrier could not serve it, and the original sends it home empty.
2. Away from home with nothing for home, the carrier takes waiting goods for
   another storehouse if that lies well enough on the way home, or if no good
   waits at home.
3. An idle carrier also helps a neighbour with goods that are not meant for its
   own home.
4. Away from home with nothing to take, the carrier looks for a storehouse that
   needs help before it goes home. The longer way may cost at most the loaded
   part, or twice that while no good waits at home.

First matches, one hour of game time each, compared with a match of the same
seat plan without this switch:

| | seat plan 13, without | rules 1 to 3 | rules 1 to 4 | seat plan 17, without | rules 1 to 3 |
| --- | --- | --- | --- | --- | --- |
| idle carriers | 18 | 10 | 4 | 16 | 6 |
| goods on the way out | 64 | 69 | 72 | 66 | 76 |
| waiting goods | 80 | 61 | 63 | 90 | 75 |
| wait for the first carrier, turns | 81 | 66 | 76 | 89 | 77 |
| wait at stops, turns | 15 | 11 | 11 | 16 | 11 |

"Without" on seat plan 13 already contains rule 1. On seat plan 17 it is the
match with `-LabTake`. The columns are single matches.

Carriers are therefore used better and goods wait less. It does **not** make more
goods in AI realms. All five seat plans, goods up to turn 30,000:

| | matches | difference to the unchanged game | standard error |
| --- | --- | --- | --- |
| NEO order and the rule of section 7 | 15 | +5.0 % | 1.6 % |
| the same with rules 1 to 3 | 11 | +5.0 % | 1.7 % |
| the same with rules 1 to 3 or 1 to 4 | 14 | +4.8 % | 1.7 % |

With help against without: -0.2 % (standard error 1.7 %). The measuring variant
of section 6 reaches +9.4 % at the same turn, so about half of the ceiling is
used, all of it by the rule of section 7.

What keeps the rest away are empty ways. Every trip of every carrier followed in
two matches with rules 1 to 3 (`trips.py`, about 5 % faulty records from newly
created carriers left out): empty ways are about as long as loaded ones. For the
same loaded trips 27 to 40 % would be enough if every carrier could go from the
end of one trip straight to the best next one. In the game each carrier belongs
to one storehouse and has to return there. Late in a match this does not matter,
as 25 of 130 carriers stand idle then.

Not done: History editions, rooms, checksum comparison between computers.

## 9. What the workyards wait for, and urgent goods first

`yards.py` reads every open job of every workyard that needs goods. Shares of the
time, only yards that were seen working before, five matches each:

| The yard ... | as the game is | NEO order and the rule of section 7 |
| --- | --- | --- |
| works, or its worker has fetched the goods | 31.8 % | 32.6 % |
| worker on the way to a complete set of goods | 14.1 % | 13.5 % |
| has a complete set, no worker yet | 6.6 % | 7.8 % |
| waits for goods that are on their way | 23.8 % | 25.7 % |
| lacks a good that has no source | 23.7 % | 20.4 % |

Of about 20 yards in the last row, 5 to 7 could start at once if the goods held
by jobs that cannot start were shared out best (greedy count at one moment). No
free good lay unused.

The third measurement (`urgent.py`, one match with the rule) shows for whom
goods wait at the storehouses: 32 % for a yard that stands still without them,
19 % for the reserve of a yard that already has a complete set. The NEO order
looks only at the age of the request.

Lab switch `-LabUrgent` (`gold_lab_urgent.h`, needs `-LabNeo`): each job gets its
place in the supply of its yard. The present work and complete sets come first,
then the jobs whose last goods are on the way. Goods for place 0 (the yard stands
still until they arrive) travel first, those for place 1 and for building sites,
trade and army next, the rest last. Within a class the oldest goes first. A
request older than 3,000 turns is never in the last class, and priorities set by
hand decide before everything else.

Lab switch `-LabShare` (needs `-LabComplete` and `-LabUrgent`) extends the rule of
section 7: a request also steps back when its yard has other jobs in supply and a
yard with fewer asks for the same good. The goods its job lacks besides this one
and the jobs its yard has before it are added; the smaller sum gets the good.

Goods made, difference to the unchanged game (24 matches), same five seat plans:

| | matches | turn 20,000 | turn 30,000 | standard error at 30,000 |
| --- | --- | --- | --- | --- |
| NEO order and the rule of section 7 | 20 | +4.7 % | +4.8 % | 1.7 % |
| the same, urgent goods first | 20 | +4.9 % | +5.9 % | 1.7 % |
| the same, urgent goods first, reserves step back | 10 | +4.3 % | +4.2 % | 2.2 % |
| the same, urgent goods first, carrier help (section 8) | 10 | +6.5 % | +7.6 % | 2.2 % |

At turn 30,000 against the rule of section 7 alone: urgent first +1.0 % (standard
error 1.8 %), with reserves -0.7 % (2.2 %), with carrier help +2.6 % (2.2 %). None
of these is a proven extra gain. After 14 matches urgent first stood at +8.2 % at
turn 32,500 and fell to +6.1 % after 20: with a spread of about 5 % between equal
matches, ten matches per rule set cannot tell differences below 4 %.

What did change: with carrier help a delivery takes 247 turns instead of 259 and
waits 11 instead of 19 turns at stops. The yards work 30 to 33 % of the time under
every rule set. No faults in 40 matches.

Conclusion for AI realms: the proven gain is that of NEO order and the rule of
section 7 together; how much of it is the rule's is not separated. The best
combination cannot be told apart from the estimated ceiling of section 6 (+9.7 %,
standard error 2.8 %, four matches). Realms of human players: section 10.

### Places for the rule of section 7 in the Ubisoft edition

`0x7a7b10` is the counterpart of
`0x9491e0`; the result has the same layout (+8 is the good).

| | Gold | Ubisoft |
| --- | --- | --- |
| own storehouse | call at 0x94942e | call at 0x7a7d57 (`e8 b4 f1 ff ff` to 0x7a6f10) |
| after the search among finished goods | in `LocalTaskChoice` | 0x7a7dcd (`83 7f 08 00 0f 85 f3 01 00 00`), task in esi, result in edi |
| request: state, birth, player, parent | +4, +0x2c, +0x34, +0x38 | the same |
| request: type of good | +0x4c | +0x48 |
| job: list of requests | +0x40, +0x44 | +0x3c, +0x40 |
| job: kind and number of the yard | +0x4c, +0x50 | +0x48, +0x4c |

Steam holds the same code 0x230 lower (0x7a7b27, 0x7a7b9d, 0x7a6ce0), read from
the running game: its program file on disk does not show these bytes.

## 10. Realms of human players, measured with recordings

The Ubisoft edition replays its own match recordings. A recording of a match of
three humans and one AI replays with equal turn checksums, so it can serve as a
test bench: play it up to turn T, switch a rule on, and compare the goods of the
next 10,000 turns with the same turns of the original. Later the comparison loses
its meaning, because the recorded commands no longer fit the changed realm.

Difference to the original, goods of the three humans together:

| Rule on at turn | NEO as in rc4.22 | NEO and the rule of section 7 | the same, carriers ten times as fast |
| --- | --- | --- | --- |
| 15,000 | +7.8 % | +3.7 % | |
| 20,000 | +11.6 % | | |
| 30,000 | +14.2 % | +14.3 % | +15.0 % |
| 40,000 | +15.3 % | +22.1 % | +19.8 % |
| 50,000 | +14.2 % | +15.9 % | +13.6 % |
| 60,000 | +2.5 % | +7.2 % | +6.1 % |
| 70,000 | +7.6 % | +15.2 % | +15.2 % |
| 80,000 | +6.6 % | +14.3 % | |
| 90,000 | +6.7 % | +10.8 % | |

In this match NEO alone gives about +10 %, and the rule adds 3.6 points to it
(standard error 1.5, 8 pairs of windows). A control whose rule practically never
acts gives -0.1 %. Windows of one match are not independent of each other.

A second recording (6 November) leaves the real match at turn 985: from there on
the recorded commands act on a different world. It shows badly led realms, not
realms as humans led them, but it can still compare rules with each other. The
base is its own replay:

| Rule on at turn | NEO as in rc4.22 | NEO and the rule of section 7 |
| --- | --- | --- |
| 40,000 | -0.6 % | -4.6 % |
| 60,000 | +1.8 % | -0.4 % |
| 80,000 | -2.8 % | -3.4 % |
| 100,000 | +3.0 % | +0.8 % |
| 120,000 | +7.3 % | +2.0 % |
| 140,000 | +10.3 % | +20.5 % |

There the rule adds -0.7 points (standard error 2.3, 6 pairs): five windows are
slightly worse, one is much better.

**Result for the rule:** both matches together give +1.7 points for the humans
(standard error 1.4, 14 pairs) and +1.3 for all four players (1.1). That is not
proven. The gain of NEO itself is large in the first match and small in the second.

- In the first match human realms gain more from NEO than AI realms do (section 9:
  +4.8 %).
- The last column is a measuring variant and never ships. In the five windows
  measured with both, it gives +13.9 % against +14.9 % for the rule with normal
  carriers. In that match the ways are no longer what limits a human realm once NEO
  and the rule are on; other orders, routes or carrier help cannot add much there. What remains
  is goods that do not exist yet.

## 11. The rule in the product (NEO7)

NEO contains the rule of section 7 for all three editions, for every player of
the match: `native/neo_scarce_goods.h`, for rooms of different editions
`native/crossplay_logistics_scarce.h`. It compares requests of workyards only;
with building sites and trade included, human realms lost goods. Everybody in a
room needs the same version: rooms of the same edition compare wire revision 7,
mixed rooms feature mask 51 (32 is the rule). Older versions are refused.

Observed in running games, 2026-12-30:

- Without NEO the new adapter replays the recording with equal checksums (52,524
  turns). With NEO on at turn 40,000 the humans make 19.7 % more goods.
- Gold, Ubisoft and Steam in one room with NEO and an AI: 6,239 turns, save,
  reload, 1,672 turns more, all checksums equal; 305 decisions of the rule, the
  same number in each copy.
- Gold and Ubisoft with two AIs: 20,104 turns, 311 decisions, save, reload, 1,512
  turns more, all checksums equal.

One of the recording runs with the new adapter ended with an access violation near
turn 70,000; five repeats of the same run did not. A run with the rc4.22 adapter
and NEO still off also crashed once. These are the only two in more than 70 runs. The cause
is open.

Not tested: two PCs, matches over the Internet, long matches of several humans.
