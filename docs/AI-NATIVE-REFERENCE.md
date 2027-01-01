# Native AI reference (`EAI` / `CAI`)

How the computer players of The Settlers 7 work inside the executable, written
for people who change the AI XML, the Lua side or the native adapter.

**Evidence.** Everything here was read from the unencrypted History/Gold
executable (SHA-256 `76ae5c8a…bf5ab`, image base `0x400000`) with
`tools/ai-modding/native_map.py` and `native_pseudo.py`. Addresses are Gold
addresses. Statements marked *(open)* were not settled by reading. Statements marked **(seen in game)**
were compared with the goal lists that lab matches 311 and 332 recorded through
`AI.GetGoals`. **Everything else has not been confirmed in a running match**;
test it in the lab before a release depends on it. Names of
functions are ours unless they come from RTTI or from a string in the program.
No code of the game is reproduced here.

## 1. The layers

```
analyzers (functors)      read the game state, write variables
        v
variable server           one per player: "<Good>Stock", "MilitaryValue", ...
preference server         one per player: Preferences.xml, "<Good>PrefStock", ...
        v
fuzzy module per goal     variables -> decision variable (0..1)
        v
goals in 4 policy groups  significance = decision variable x penalty
        v
plans of a goal           validity check, first valid one runs, next one on failure
        v
tasks                     the actual orders (build, upgrade, train, research)
```

Separate from that chain: the general state machine, the cleric and trader
priority managers and five influence maps.

## 2. Time slicing

| What | When |
|---|---|
| `CMain::Update` `0xae7be0` | every logic turn |
| `CPlayerAI::Update` `0xae9ca0` | every 4th turn per player: players 1/2, 3/4, 5/6, 7/8 take turns |
| Analyzers and active goals | every turn on Normal and Hard, every 6th turn on Easy |
| New goals (`0xb4b030`) | inside `CPlayerAI::Update`; Easy six times rarer |
| Cleric and trader priorities | when more than 25 turns passed since the last run |
| Hard only | reward `AICheatReward` every 1,800 turns |

Analyzers run in the order of a sorted map, and one that reports "not finished"
ends the pass; the next turn continues there. Values of one pass can therefore
be a few turns apart, and an expensive analyzer delays all later ones.

## 3. Fuzzy layer

* A variable is a base value plus the sum of its modifiers
  (`GetVariableValue` `0xaef540`). Modifiers are small objects that expire
  (`VarServer_UpdateModifiers`). An analyzer overwrites the base value, a
  modifier survives that.
* Input values are clamped to the smallest and largest bound of the variable's
  sets before the memberships are calculated.
* Set types in the XML (`FLV/SetList/Set/Type`): `0` singleton (rectangle:
  1 between the bounds), `1` triangle, `2` left shoulder, `3` right shoulder.
  The saddle class exists but cannot be reached from XML.
* Terms: `CFuzzySetProxy` (`Name` = `Variable::Set`), `CFuzzyOperatorAND`
  (minimum), `CFuzzyOperatorOR` (maximum), `CFuzzyHedgeVery`,
  `CFuzzyHedgeFairly`.
* Defuzzification (`0xb894e0`) is a centroid with 15 samples over the range of
  the output variable. No rule fired means 0.

### Goals with `<Good>` instead of rules

A goal file that names a `Good` gets its fuzzy module from code
(`0xb50420`). It decides `<Good>Need` from two inputs.

| Input | Sets (min, peak, max) |
|---|---|
| `<Good>StockByRequestRatio` | ExtremLow ≤0.1..0.2; VeryLow 0.01..0.2-0.5..0.75; Low 0.5, 0.75, 1; Normal 0.75, 1, 1.25; High 1, 1.25 and more; NA 5 and more |
| `<Good>ProdByConsRatio` | NA about -1; Low up to 1, ending 1.25; Normal 1..1.25 and more, up to 1.5; High 1.5 and more |
| `<Good>Need` (output) | Low 0..0.4; Normal 0.1, 0.4, 0.7; High 0.4, 0.7, 0.8; VeryHigh 0.7, 0.8, 0.9; ExtremHigh 0.8, 0.9, 1 |

Resulting `Need`:

| Stock/requests | production/consumption NA | Low | Normal | High |
|---|---|---|---|---|
| ExtremLow | ExtremHigh | ExtremHigh | ExtremHigh | ExtremHigh |
| VeryLow | VeryHigh | ExtremHigh | High | Normal |
| Low | High | VeryHigh | Normal | Normal |
| Normal | Normal | Normal | Normal | Low |
| High | Low | Normal | Low | Low |
| NA | Low | Low | Low | Low |

### Variables per good, unit or building group

`0xb3d7e0` creates these names for every item: `ProdRate`, `ConsRate`,
`ProdByConsRatio`, `Need`, `Production`, `Stock`, `Requests`,
`StockByRequestRatio`, `PlannedProduction`, `Value`, `PrefValue`, `PrefStock`.
`0xb3d260` does the same for resources: `ResourceNeed`, `ResourceValue`,
`ResourcePrefValue`. `PrefValue`, `PrefStock` and `ResourcePrefValue` live in
the preference server and can be set in `Preferences.xml`.

Helpers that nearly every plan uses:

| Function | Meaning |
|---|---|
| `0xb40a80` free stock | `PrefStock` = 0: `Stock - Requests > 0`; otherwise `Stock - Requests >= PrefStock` |
| `0xb40bf0` production covers | statistics: production at least 1 and `production - consumption x factor >= 0` |
| `0xb405d0` can obtain | a producer exists, or for one recipe every ingredient has a producer or stock |
| `0xb40cc0` raise need | adds a modifier to `<Good>Need` (missing ingredients recursively with 0.75 of the amount) |
| `0xb40f30` raise stock target | raises `<Good>PrefStock` permanently to at least 5, recursively for missing ingredients |
| `0xb41190` find training building | cheapest recipe over the ingredients' `Value`, own building with enough level |


## 4. Loading an AI

`0xae80d0` (`CMain`: add AI) receives player, folder, difficulty (0 Easy,
1 Normal, 2 Hard) and `AllowHumanAttack`. The folder name `Empty` creates
nothing. Then, for `Config\AI\<folder>`:

1. `Shared\Preferences.xml`, then `<folder>\Preferences.xml` (later values win).
2. `<folder>\Functors.xml`, then from `Shared\Functors.xml` only the analyzer
   types that are still missing. A strategy therefore replaces a shared
   analyzer by listing the same type with its own `Config`.
3. Every `*.xml` of `Shared\Goals`, then every `*.xml` of `<folder>\Goals`
   (`GoalMgr_Load` `0xb4a9d0`). **There is no replacement by file name (seen in
   game: match 311 lists `GoodCoin.xml` and `GoodGrain.xml` twice).** Both goals
   run, and the one that wants more wins in practice.

**Replacing a shared goal, the way that works (seen in game, match i2):**

1. In `Shared\Goals\<Name>.xml` set `MinValidity` to a value no goal reaches (99). The
   goal is still loaded, but none of its plans is examined any more.
2. Give every strategy that has no own version the original file under another name,
   `<folder>\Goals\Shared<Name>.xml`. The original AIs keep all their goals this way.
3. The own version keeps its place and its name.

`replace_shared_goals` in [build_kingfredo.py](../tools/ai-modding/build_kingfredo.py) does
this for all 13 names that our packs share with `Shared\Goals` (lab switch
`WEPLAY_REPLACE_SHARED_GOALS=1`, off by default). Plans that had worked by turn 28,500, for
goals with one of these names:

| | i1, shipped packs | i2, with the switch |
|---|---|---|
| Kingfredo: names of which both copies worked | 4 | 0 |
| Queen Marry X | 5 | 0 |
| Lady Ute | 5 | 0 |
| Princess Zoe (original AI): goals that worked | 11 | 11, all under the new name |

This shows that the method works, not that the AIs play better: every match starts with
other random numbers (two matches with the same line-up, g1 and g3, went apart within
the first 1,000 turns), so strength needs a series.

**What does not work:** a preference of 0 with the name of the goal. Match g2: the shared
`GoodCoin` kept its significance of 1.2. Section 5 explains why.

`CPlayerAI` is 0x204 bytes. Fields that matter to an adapter:

| Offset | Content |
|---|---|
| +00 / +04 / +05 | difficulty / `AllowHumanAttack` / player |
| +08 / +0c | turn of the last `Update` / of the last goal update |
| +24 / +28 | id of the variable server / preference server |
| +2c / +7c | cleric / trader priority manager |
| +cc | five influence maps, 0x38 bytes each |
| +1e8 / +1ec | analyzer manager / goal manager |
| +1f0 | sector table (section 9) |

## 5. Goals

### Policy groups

| `Policy` | Group | Round over all goals | Active at the same time |
|---|---|---|---|
| `High` | 0 | every update | 2 |
| `Normal` | 1 | 10 | 5 |
| `Low` | 2 | 50 | 10 |
| `DefaultONE` | 3 | 80 | 10 |

The four groups and the limit of two active `High` goals were **seen in game**.

**A goal whose `DecisionVariable` is `DefaultONE` always goes to group 3; its
`Policy` is ignored** (`0xb5245e`; seen in game: match 332 lists them there although
their files say `Low`). In the original files these are `BuildFortifications`,
`FoodBoost`, `GarrisonClerics`, `ReConnectBuildings`, `ResearchTech`,
`SendExpeditions`, `TrainGenerals`, `UpgradeStreets` and `UseReward`. The goals of
the generals share the group and its 10 places. To move such a goal, give it an own
decision variable with a rule.

All 28 `Good…` goals are `High`. An AI therefore works on **two goods at a time**, and
a goal that runs long, such as a building waiting for material, blocks one of the two.

"Round" is the interval in the constructor (`0xb4a320`). One update examines
`goals / interval` goals, at least one, and updates come every 4th turn. With 61
`Normal` goals that is 6 per update, so a goal is examined about every 40 turns.
The number of `Normal` goals therefore changes how quickly every one of them
reacts. A group whose slots are all taken is not evaluated at all; new `High`
goals wait until one of the two running ones ends.

### Life of a goal

1. `CGoal_Update` (`0xb5c340`) runs the fuzzy module. Significance = decision
   variable x penalty factor (goal weights are dead, see below). Below
   `MinValidity` the goal is invalid.
2. A valid inactive goal asks every plan for its validity and keeps those above
   0, sorted; the plan's own penalty is subtracted.
3. The group starts its most significant goals until the slots are full.
4. An active goal runs its plan. If a plan fails, the next valid one follows.
   Without a next plan the goal has failed.
5. If an active goal becomes invalid, it is aborted only if the plan permits it
   (vtable entry 7).

| Event | Penalty (falls linearly to nothing) |
|---|---|
| Goal succeeded | 100 turns |
| Goal failed or aborted | 300 turns |
| Plan failed | 50 turns, 50 more for each further failure, at most 150; success clears it |

### Goal weights do nothing

A comment in the original `Shared/Preferences.xml` says that a preference with the
name of a goal multiplies its significance. The multiplication exists (`0xb5c6f0`),
but it uses the preference reference at +48 of the goal, and no code in the goal
range ever stores anything but 0 there. **Seen in game** (hidden match g1, turns 1,500
to 28,500): the church goal had 0.85 with weight 5.0 and with no weight, the branch
office upgrade 0.92 with 0.2, with 1.0 and with no weight, and the statistic victory
points were equal for all four AIs although three of them set one to 3.0.

What does steer a goal: its `RuleSet`, its `MinValidity`, its `Policy`, and the
preferences that analyzers and plans read (`<Good>PrefStock`, `<Good>PrefValue`,
`<Name>BPPrefValue`, branch weights and so on).

### Goal object (0x68 bytes)

+04 flags (1 valid, 2 active, 4 disabled), +08 significance, +0c last update,
+10 player, +14 plan vector (begin +18, end +1c), +24 selected plan, +28 valid plans, +38/+3c penalty
start/duration, +40 `MinValidity`, +44 decision variable, +48 preference (always 0),
+4c debug name, +5c goal id, +64 fuzzy module.

## 6. Plans

### Interface

| Entry | Meaning |
|---|---|
| 0 / 1 / 2 | destructor / class id / type query |
| 3 / 4 | save and load / version of the saved form |
| 5 | start; result 2 = cannot start |
| 6 | reset at the end |
| 7 | may be aborted when the goal becomes invalid |
| 8 | debug text |
| 9 | release what is held, on abort |
| 10 | validity, 0 = not possible |
| 11 | read the `Plan` element of the XML |
| 12 | execute: 0 running, 1 done, 2 failed |
| 13, 14 | extra entries: placement search, building the state machine |

`CPlan` base: +08 task list, +10 current task, +14 player, +18 validity,
+1c/+20 penalty, +24 status text, +34 successes, +38 failures, +3c last update.
The status text is what the plan last reported ("Blueprint not available"); it
is the quickest way to see in a live process why a goal does not run.

Plans with an own state machine call their action functions with 0 on entering a
state, 1 on every update and 2 on leaving.

### Two cost rules

Plans check costs in one of two ways, and this decides how early an AI acts:

* **Strict:** every cost good needs free stock above `PrefStock`, or a
  production of at least 1.2 times the consumption. Used by
  `CPlanUpgradeConsumer`, `CPlanBuildFortifications`, `CPlanFullfillQuest`. On
  failure the plan raises the `Need` of the missing good.
* **Loose:** the good can be obtained at all. Used by
  `CPlanUpgradeBaseBuilding` and most others. The order is given, and the
  building site waits for the goods.

### Plan catalogue

| Plan | Valid when | Does |
|---|---|---|
| `CPlanUpgradeConsumer` | own building of the `Group`, not at the maximum, not being upgraded, blueprint present, strict costs | upgrade; on start `PrefStock` of the next level's goods rises to 5 |
| `CPlanUpgradeBaseBuilding` | fewer than two upgrades of this plan running, loose costs, blueprint | upgrade |
| `CPlanBuildFortifications` | own sector with the highest threat, at least the sector limit; strict costs, blueprint | upgrade of the sector's fortification |
| `CPlanTrainGeneral` | fewer generals than allowed; a training building; `MilitaryValue < SuperiorityPref x EnemyMilitaryValue`; at least one general has a full army | trains the next general of the `Generals` list |
| `CPlanTrainUnit` | the general exists; its army is weaker than `EnemyMilitaryValue x SuperiorityPref`, or `<General>SiegeWeaponNeed` is above 0 | distributes the next recruits by the `SettlerList` weights; types without goods get none |
| `CPlanFoodBoost` | always | every `CheckIntervall` turns lowers the food setting of the least valuable workshops when food is short, raises the best ones when there is a surplus. Never ends and works on all workshops: only one goal may use it |
| `CPlanFullfillQuest` | goods or settlers of the quest present, strict | reserves, delivers |
| `CPlanUseDeliveryQuest` | trade post; the best trade is rated above 1.5 | trade until the rating falls below 1.5 |
| `CPlanUseConsumer` | a consumer building whose recipe gives the wanted good; recipe cost at most output x `Value` | switches the production of that building on |
| `CPlanGarrisonCleric` | a cleric type that can be trained; own fortification sector | orders the clerics with priority 4, sends them |
| `CPlanResearchTechnology` | technology analyzer found one | state machine below |

Smaller plans:

| Plan | Valid when / does |
|---|---|
| `CPlanConnectBuildings` | connects own buildings that have no road |
| `CPlanKockDownGatherer` (spelled like this) | demolishes gatherers without resources |
| `CPlanModifyVariable`, `CPlanRaise` | put a modifier on a variable; `ModifyVariable` ends after 50 turns |
| `CPlanRaisePremiseNeeds` | raises the `Need` of the goods that `NeededGood` is made of |
| `CPlanRepairFortifications` | repairs the damaged own sector with the highest value |
| `CPlanSendExpedition` | sends the expedition that the analyzer `TradeBoard` chose |
| `CPlanSwitchToGeologist`, `CPlanToggleMinerMode` | switch mines between miner and geologist |
| `CPlanToggleAlwaysProduction` | permanent production on or off, fixed validity 0.75 |
| `CPlanUpgradeConstructor` | upgrade; raises `CultureNeed` while the blueprint is missing |
| `CPlanUpgradeStorehouse` | upgrade, strict costs with factor 1.2 |
| `CPlanUpgradeStreet` | upgrades the street that `UpgradableStreets` proposes |

**Troop lists.** The `CPlanTrainUnit` goal of a general comes from
`<strategy>\UnitTrainingPlans\<General>.xml` (`0xb5e720`), for example
`GeneralA.xml`. When the strategy has no such file, the one in
`Shared\UnitTrainingPlans` is used. Unlike goals (section 4), a file here
therefore **does replace** the shared one. Only the two `NonWarfare` strategies of
the original use this.

A missing blueprint raises `CultureNeed` by a modifier (+1.0, for
fortifications +0.75). Missing blueprints are therefore the reason why an AI
builds prestige objects.

**Rating of a trade** (`0xb1ddd0`): sum of `Value` received divided by the sum of
`Value` given. A good's `Value` follows its scarcity, so the same trade changes
its rating during the match.

**`CPlanResearchTechnology`:**
`Evaluate all available Technologies` -> `Order needed clerics` ->
`Send clerics and wait` -> finished. It returns to the evaluation when another
player outbids it, when a new level of the church makes better clerics
available, and after 1,800 turns of waiting for clerics. The rating combines the
clerics' cost with the distance to a victory point, weighted by the preference
in `VPRatio`; a technology that completes a victory point at once is taken
immediately. Technologies within two steps of a victory point get cleric
priority 1, all others 2.

**Placement plans** (building, workshop, prestige object, doodad) evaluate all
sites over several updates, then place, connect to the road network and, for
buildings, wait until construction is finished. `CPlanPlaceWorkshop` looks for a
free slot at an existing base building first. If the slot is not good enough it
places a new base building, connects it and compares: if the old slot is still
better, the new building is demolished again. A building that cannot be connected
is demolished as well.

*Placement lock.* Before it searches, a placement plan locks the influence map of its own group and of every
group that its `MapConfigs` name (`0xb2f050`, `0xb65a10`; maps of layer 2 and 3 are exempt). If one of them is
already locked the plan fails with `Could not lock Placementhelper`. **Seen in game** (hidden match
ch7-open-4-00, `global_probe_chain.lua`): a butcher goal got this answer in every sample from turn 4,000 to
11,000 while another goal had a butcher in work, so the lock seems to last until the new base building stands,
not only for the search. Every extra distance rule therefore makes other goals wait: use few of them, and
never let woodcutter and sawmill name the same third group.

*Several workshops at once.* `CPlacementHelperRefiner` refuses a workshop while the present ones of its kind work
below 75 % on average, or when its ingredient is worth more than half of the product (`0xb33ee0`). Three butchers
for one pig farm are refused this way one after the other. `<MultiBuild>` of `CPlanPlaceWorkshop` (default 1; the
original files use 2 and 3 for sawmills, bakeries, mines) is the number of workshops of one plan.

**Seen in game** (hidden match ch8-open-6-00): with `<MultiBuild>3</MultiBuild>` both AIs had three butchers standing by turn 8,000;
with single plans the first one stood at about 12,600 and the team ended with 1.5 per AI.

The further workshops go only to the base building that the same plan starts (`0xb0d030`). If the plan finds a free slot at an existing
base building, it places one workshop, and the next order for that kind is refused with `Producer already in planning` until it stands.
**Seen in game**: an order for three grain barns took the last slot of the start farm and gave one barn (ch12-open-11-00). With a rule that
keeps the order away from present barns it started a farm with three barns, which stood at about turn 7,000 (ch13-open-12-00).

*Who switches a workshop on and off.* Production mode 3 is always, 2 is on demand. The analyzer `AlwaysProduction` (`0xb763a0`,
`0xb76600`) sets every workshop of a good to 3 when `Need` > 0.2 or stock < `PrefStock` + `Need`, and otherwise back to 2. It overrides
`CPlanToggleAlwaysProduction`: **seen in game** (ch9-open-6-00, `shop` rows of `match_telemetry.lua`), a manned pig farm that lacked
nothing stood mostly in mode 2 from turn 4,000 to 12,000, while a goal switched it on about every 120 turns. `AnimalPrefStock` is 0,
and without a butcher there is probably no `AnimalNeed` *(not logged)*. With `AnimalPrefStock` 6 the pig farm stayed
in mode 3 in every sample (ch10-open-8-00, one match).

*Too many building sites.* A site gets a constructor only when every unit it needs is reserved (see "Building sites: when a builder comes"),
so many open sites block each other. In 22,586 samples of lab matches, sites older than 4,000 turns are rare (about 1 per AI) while the open sites
lack fewer than 18 planks together, 3 to 4 at 25 to 35 planks and 8 at 35 to 50. The stock of planks is the same in all cases: the planks are spread
over the sites. **Measured** in 11 hidden matches (ch10 to ch13): goods arrived at sites without a constructor in 0 of 9,985 sample steps, while the
stock held enough planks for one more site in 85 to 94 % of the samples. Those planks are reserved for other sites. More constructors do not help:
in ch14-crew-2-00 (unlock `Constructor` first) an AI had ten of them, none at work, beside 25 to 38 open sites and 19 to 51 planks from turn 20,000 to the end.
Such a full stop (no constructor at work for 4,000 turns, 5 or more sites, 15 or more planks) hit 12 of 1,046 WePlay AI players and 10 of 1,046 original ones.

*When the refiner rule counts an ingredient.* An ingredient is free of charge for the price check when its free stock is above `PrefStock` or its
production covers 1.2 x consumption. Otherwise its `Value` counts. `Value` is `PrefValue` x `Need`: with `GrainPrefValue` 0.6 against
`AnimalPrefValue` 0.25 a second pig farm is refused as long as grain is short.

*Limits are relative.* A map value is divided by the highest value of its map before it is compared with
`LowFilter`. Where several workshops of a kind stand close together elsewhere, a single one counts little: with
limit 0.35 to 0.45 a lone windmill still ended up at a pig farm, 14 and 20 fields away.

### Soldier orders: the order book

`CPlanTrainUnit` (`0xf5f1d0`) stops ordering when its general has too many open orders:
`MaxOrders` (plan +58) comes from a table by the number of generals, `[10, 5, 3, 1, 1, 1]`
(`0xf18bb0`), not from the XML; the XML of the plan holds the `SettlerList` only. An order
that lacks a weapon, a horse or a free housing place stays in the book. The book was full in
50 to 88 % of the samples of twelve lab matches (Gold, December 29, 2026).

Every order is an `ELLog::CProductionTask` (`0xf4c74c`) with one `CRequestTask` (`0xf4c684`) per
unit of a good. Queues: `[[gLogic+0x150]+4] + player x 0xe0 + type x 12 + 0x28` (list; type 1
soldiers, 2 clerics, 3 merchants), at most 20 orders each (`0x10999ac`). Request fields: state +4,
player +34, good +4c. States, matched with the stock of coins: 0 and 4 no unit yet, 3, 5 and 6 unit
found and on its way, 1 delivered.

| Soldier | Recipe A | Recipe B |
|---|---|---|
| Pikeman | 3 coins, 1 plain food | 1 coin, 1 weapon |
| Musketeer | 4 coins, 1 fancy food | 2 coins, 2 coal, 1 weapon |

`FindTrainBuilding` (`0xb41190`) takes the recipe with the lowest sum of `Value` when the order is
placed. In five matches most open orders missed coins, then weapons. Orders do hold goods that
others need, but pooling them would have completed hardly more orders, except for Kingfredo. So the
coins decide how fast an army grows, not the length of the order book.

The weights hold only while `<General>SiegeWeaponNeed` is 0. Above 0 (`0xb165f0`) every type with
siege power (entry +28: musketeer 2.5, cannon 5.2, pikeman 0) gets the share `need / power`, which
outweighs the others. Without cannons all new orders go to musketeers, whatever their weight: seen
with weights 8 to 1 for pikemen. An AI without weapons should have no `Musketeer` in its list.

`Config/AI/<strategy>/UnitTrainingPlans/<General>.xml` replaces the shared file of the same
name. The first general of every lab match used the weights of `DefaultGeneral.xml`. Army value per soldier, from a regression over 1,456 telemetry
rows: pikeman 0.96, musketeer 1.48, cavalier 2.02, cannon 2.97.

### Building sites: when a builder comes

Read in `ELLog::CConstructionTask` (`0xf4c7e4`, update `0x950b60`) and measured with the `site`
rows of `match_telemetry.lua`:

1. The site creates one request per missing unit of planks, stone and so on. Every free unit is
   reserved for one request.
2. A builder is assigned only when **all** requests of the site have a unit. A work yard also
   needs its finished base building.
3. So the planks in stock can be spread over many sites while no site is complete and the
   builders are idle. `<Good>Stock` counts the reserved units; `<Good>Requests` is the demand.

Consequences for goals: a stock target below the reserved amount never asks for more
production, and more builders do not help while material is short. Upgrades of the church, the
stronghold and the branch office reserve ten planks and ten stone each. The loose cost rule lets
an AI open any number of sites.

**What limits planks** (22 to 24 hidden matches with style-9, NEO on, December 30, 2026). Every AI, original or ours, makes about
five planks per 1,000 turns in every part of the match, whether half a sawmill or five are staffed:

| Turns | Limit | Seen |
|---|---|---|
| 6,000 to 18,000 | wood | the third woodcutter stands at turn 7,000 to 11,000; wood stock 6 to 16; Queen Marry X and Highpriest Fab get the least wood |
| 24,000 to 36,000 | demand | wood piles up (Kingfredo 58), 4 to 5 staffed sawmills make about one plank each per 1,000 turns |

The woodcutters are ordered in the first 1,500 turns. They wait as building sites: until turn 12,000 our AIs keep 12 to 16
sites open with three builders, the original AIs 6 to 9. A second wood goal then answers `Producer already in planning`.
Within one character our AIs score more with more planks made by turn 12,000 (rank correlation +0.33, 146 players, three packs);
the number of builders and of open sites shows no such link (0.03 to 0.07), and neither does any of this for the original AIs. A
correlation is no proof that more planks help.

Making secondary workshops wait until planks are free does not help (December 31, 2026; two forms, 14 pairs each against style-9 up to
turn 12,000): planks made +1.4 (standard error 2.0) and +1.0 (2.5) of 64, finished buildings -2.3 (0.9) and -4.3 (1.2) of 73. Not used.

**The three builders are the limit of the opening.** In the `site` and `bldgs` rows of 8 hidden matches of the released pack (January 1, 2027)
every AI has three constructors; more came at turn 6,500 at the earliest, for most after 13,000, because the construction building needs the
`Constructor` unlock. From turn 1,000 to 6,000 our AIs keep 2.8 of 3 busy while about four sites lack no material and have no builder (some of
them may wait for their base building, the rows do not tell); the original AIs keep 2.4 busy with two such sites. There is no order among the
sites: each `CConstructionTask` asks again every 30 ticks for a free constructor (`0x950b60`, `0x950400`), and neither the age nor the kind of
the site enters. **Seen in game** (wt3-opn-3-00): two woodcutters ordered before turn 1,000 stood at turn 6,000, with 12 to 19 sites open.
So an early order is no early building; only fewer competing sites make it one.

**What holds back woodcutters and sawmills** (answers of `PlaceWorkshop` in the same matches):

* `previous placement in recent past`: after a gatherer hut was placed its group is refused for three statistics rounds (`0xb30fc0`, `0xb41df0`).
  One order for three huts (`<MultiBuild>3</MultiBuild>`) avoids the pause.
* `Inefficient workshops present`: a second sawmill is refused while the first works below 75 %. It needs wood first, not an earlier order.
* `<Group>Count` includes building sites. `WoodProduction` is the amount of the last statistics round, so it tells that huts really work.

Measured rates (709 spans of about 1,000 turns, ours and originals): a finished woodcutter delivers 1.6 wood, a staffed sawmill uses 1.7 and
makes 4.5 planks per 1,000 turns; with one forester per woodcutter 1.7 wood, without 1.4.

*Trials, lab only, per WePlay AI up to turn 20,000, four maps, difference to the released pack (standard error):*

| Change | Planks (86) | Wood (53) | Meat (56) | Coins (28) |
|---|---|---|---|---|
| one food list, check every 600 turns, no fancy food for wood workshops | +6 (4) | +2 (3) | +4 (15) | -2 (1) |
| the same and stages of woodcutters and sawmills | +13 (7) | +14 (10) | -12 (9) | -6 (3) |
| the same, three woodcutters per order, all side workshops wait for `WoodProduction` 2 | +27 (6) | +37 (17) | -52 (7) | -14 (1) |

The last form is not usable as it is: pig farms and butchers come 6,000 to 8,000 turns later.

On four other maps the last form gave planks +23 (8) of 98, meat -20 (13) of 40, coins -9 (3) of 20 and victory points -0.1 (0.3).
Two milder forms, three matches each, series stopped early on January 1, 2027, so a hint only: meat chain, grain, wells and coins do not
wait, and the brake stays open once a brewery, weaver or smith exists: planks +13 (5) of 89, meat -13 (13) of 57, coins -12 (4) of 30;
the same with the fourth to sixth woodcutter only while fewer than 12 planks are in stock: planks +8 (5), meat -8 (19), coins -8 (4). None is released.

**Big upgrades wait longest.** The upgrades of church, stronghold and branch office need ten planks, ten stones and 2 to 3 iron.
In the matches of December 31, 2026 (12 hidden matches on four maps, `site` rows) such a site of our AIs had no builder in 593 of 761
samples; in 484 of the 593 the player's stock would have covered it, so the units were reserved for other sites. Letting only one
big project start at a time (goals wait while `StoneRequests` is 9 or more) gave no more victory points: 3.5 to 3.25 with it, 3.75 to
2.5 without it, ours to the original AIs, one match on each of four maps. Not used.

**A working meat chain alone gives no victory points either.** Same four maps, mean per AI of ours up to turn 36,000:

| | before | farm for pigs only, butchers in blocks of three, fancy food for the chain first |
|---|---|---|
| animals made | 28 (three maps) | 51 |
| fancy food made | 98 (three maps) | 170 |
| coins, tools, planks made | 52, 56, 226 | 51, 52, 208 |
| victory points, ours to originals | 3.75 to 2.75 | 3.75 to 2.5 |

The additional food did not reach more coins or tools, because our own rule kept it: the other workshops got fancy food only with
six butchers or 30 in stock, which came at turn 9,500 to 36,000 (once not at all), while 31 lay unused on average at turn 24,000.
One match per map says nothing about small differences.

**Fancy food earlier for the other workshops.** The next pack gave them food from three butchers or 20 in stock. Eight matches of December
31, 2026, paired with the state before the chain, six pairs on five maps: 21 to 15 victory points (ours to originals) against 21 to 19. The lead per match is
+0.67 higher, standard error about 1.5, so not proven. Per AI of ours: animals 58 to 33, fancy food made 172 to 117, coins 71 to 63 (difference
+7.6, standard error 11.5), tools 53 to 53, planks 184 to 198. Fancy food still lay unused: 30 on average at turn 24,000.

**How a food boost picks its workshops** (`CPlanFoodBoost`, update function `0xaf6e90`). Every `CheckIntervall` turns (150) it reads the available fancy and
plain food. While there is any, it raises exactly one base building to fancy food, the one with the highest value that has none yet, and one to plain
food. The value of a building is the value in the list plus the demand for what its workshops make (`0xaf7540`), so workshops outside the list
are fed too when their goods are in demand. There is no lower limit for the stock. When food is short the plan raises the need for fancy
food by 2. The food setting is at building `+2b0` (2 plain, 3 fancy).

**One waiting workshop takes the food from all.** If any workshop with fancy food reports at the moment of the check that its food is missing
(`0xaf7780`, task state 5), the plan treats the stock as -1 (`0xaf706c`) and its loop (`0xaf7150`) lowers every building with fancy food, not one.
A delivery on its way is enough. Seen in game (`fed` rows, every 50 turns, January 1, 2027): all or nearly all workshops lose the food while 20 to 36 pieces lie in
stock. A delivery takes 150 turns (median), 450 to 600 in the slowest tenth to quarter. Two consequences for the XML:

- Two food boost goals work against each other: one feeds a building, its workshop waits for the delivery, the other sees that and takes all food away.
  Use one goal with the whole list.
- An interval of 150 turns checks before the delivery has arrived. The original 450 fits the way of the carriers.

Two short matches (turn 14,000, `feeding` rows of the telemetry) show it: up to turn 10,000 the stock is 0 to 12 and most workshops are unfed. From
turn 11,000 the listed workshops are fed and 24 to 39 remain, because mines, grain barns and sawmills are not in the list.

Housing has its own limit: `CPlacementHelperPopulation` (`0xb327f0`) refuses a residence while
three are in progress.

## 7. Clerics and traders

Both priority managers (`+2c`, `+7c` of `CPlayerAI`, same class) hold a list of
requests with up to three unit types each. Requests are ordered by priority
number (smaller first), then by cost. Every run (`0xb37be0`):

1. If the first request lacks units, they are trained for it; clerics already in
   training that nobody needs are cancelled.
2. Otherwise, up to the settler limit, the manager trains the type whose share is
   furthest below its share of `PrefStock`.

A plan with a request that is not first gets its units only if enough remain for
the first one. Garrison duty (priority 4) therefore waits for research.

## 8. The general

Every general has his own goal (`DefaultONE`), created by the analyzer
`CAnalyzeGenerals`. Its `Config` in `Functors.xml` controls the behaviour:

* `AttackMode` is a bit mask of permitted targets: 1 neutral sectors, 2 human
  players, 4 computer players. `AllowHumanAttack = 0` removes bit 2. The check
  (`0xb238a0`) reads the owner's type in the player record (+64): 4 -> bit 1,
  1 -> bit 2, everything else -> bit 4. Type 1 is human (the leaver check uses it),
  2 is AI (set when a player becomes an AI, `0xae7ee0`), 4 is the owner of the
  neutral, defended sectors.
* `Aggressive` lets him attack without a need for expansion.

| State | Leaves to |
|---|---|
| Idle | "check security" after 250 turns, if he has soldiers |
| Find sector that needs to be defended | moving, counter attack, or looking for a target |
| Attack is the best defense | moving to attack a neighbouring sector, or idle |
| Acquire target | moving to attack, or idle |
| Moving to attack | the attack is checked again on the way; retreat if it is no longer possible |
| Fighting | retreat, or idle after the fight |
| Retreat | idle |

**Target choice** (`0xb238a0`). A sector is possible when its conquer value is
above 0, the mask permits its owner, it is reachable, and
`defence / own army <= 1`. Without `Aggressive`, `MilitaryExpansionNeed` must be
above 0.2. Rating = conquer value x general's share x hint of an allied player
(at least 1) x 0.1 if the sector does not border an own sector. A sector to which
another own or allied general is already moving is skipped. The best rated target whose missing
superiority (`defence x SuperiorityPref / army - 1`) is not above
`MilitaryExpansionNeed` is taken; one target is examined per update. An army whose
soldiers all have full health attacks regardless of `MilitaryExpansionNeed`.

`SuperiorityPref` thus has two effects: a high value makes the AI train more
soldiers and wait longer before it attacks.

**Defence** (`0xb23bc0`): only sectors in which the threat is above 0 and the
army has at least 33% of the attacker's strength. A sector that is under attack
counts 1.25 times.

**Retreat** (`0xb268c0`) compares the share of soldiers lost on both sides. He
leaves when his remaining share is lower than the enemy's by the margin 0.25. He
never leaves his capital sector.

If a siege weapon is needed to reach a sector, the general's variable
`<General>SiegeWeaponNeed` is raised, which makes `CPlanTrainUnit` build cannons.

### How a strike is calculated

Read in the code of Gold; the Ubisoft function (`0x720070`) has the same steps. The AI's
ratings above do not contain these factors, but they decide what its armies achieve.

Every strike (`0x70ad20`) takes one number from the synchronised generator:
`damage = random % (max - min + 1) + min`. `0x70a9c0` calculates `min` and `max` from the
table for this attacker and this target, multiplied by:

| Factor | Value |
| --- | --- |
| attacker, target and owner | from a table (`0x669d60`), and a technology if the owner has one (`0x6f1d30`) |
| wounded soldier (unit types with the flag `0x9d3c90`) | x 0.2, 0.4, 0.6 or 0.8 below 20, 40, 60 or 80% health |
| majority in the sector | x (0.8 / ratio + 0.2) as soon as own and allied units outnumber the others (`0x7075b0`) |

The last factor is the one to know for a mod: an army twice as strong strikes with 60%, one
three times as strong with 47%. More soldiers still help, but less than their number suggests,
and a wounded army loses strength before it loses soldiers.

`0x70a670` gives the maximum hit points: table value of the unit type x factor of the owner. It
has 42 callers, some of them in the code of the generals.

## 9. Sector table and military analyzers

`CPlayerAI+1f0` holds one 0x60-byte record per sector (constructor `0xb3fa80`).
It is not saved; the analyzers fill it again after loading.

| Offset | Content | Written by |
|---|---|---|
| +00 / +04 | fortification or centre handle / sector id | table setup |
| +28 | value of the resources in the sector | `CAnalyzeSectorResources` |
| +2c | own buildings in the sector minus one, not below 0 | |
| +34 | hint of an allied player, at most 50, fades | `CSectorHintAI` |
| +38 | building sites | `CAnalyzeBuildingSites` |
| +48 | foreign military strength present | `CAnalyzeSectorMilitary` |
| +4c | threat: enemy strength in range, reduced by distance | `CAnalyzeSectorThreat` |
| +50 | defence, halved with each neighbour step | `CAnalyzeSectorDefense` |
| +54 | sector counts for a victory point | `CAnalyzeSectorVP` |
| +58 | conquer value | `CAnalyzeSectorConquerValue` |

**Conquer value** (`0xb5aa00`). Only sectors that a general can reach get a value,
all others 0. With `a` = value of the variable named in `VPRatio`:

```
value  =  a / d(VP sector)                       d = steps; the VP sector itself: a
        + (1 - a) x resources / best resources
        + (1 - a) / d(trade post sector)         only if TradePostNeed > 0
```

* If no sector has a resource value, `(1 - a) / d(own capital)` replaces the
  second and third term.
* The trade post term disappears as soon as a sector with a trade post borders an
  own sector.

A high `VPRatio` therefore sends the generals towards victory point sectors, a
low one towards resources.

**`EnemyMilitaryValue`** (`0xb792b0`) is the largest total that one foreign army
adds up to in a sector. **It includes allied and neutral generals.** Only the
threat (+4c) leaves them out. In team matches a strong ally therefore raises the
AI's own demand for soldiers (`SuperiorityPref x EnemyMilitaryValue`).

## 10. Analyzer catalogue

Class name = `CAnalyze` + the type in `Functors.xml`.

| Analyzer | `Config` | Result |
|---|---|---|
| StockRequest | | `Stock`, `Requests`, `StockByRequestRatio` = (stock - `PrefStock`) / requests, at most 9999 |
| ProdConsRate | | `ProdRate`, `ConsRate`, `ProdByConsRatio` |
| GoodValue | | `Value` = `PrefValue` (0 counts as 1) x `Need`; `Tool` +999 while the stock is 0 |
| ResourceValue | | `ResourceNeed` = `Need` of the good, but 0.25 when the good is already produced **and** the influence map of the resource has a source, that is a deposit left in an own sector; `ResourceValue` = `ResourcePrefValue` x (1 + `Need` x f), f = 1 or 0.25 in that case |
| AlwaysProduction | | switches permanent production on when `Need` > 0.2 or stock < `PrefStock` + `Need` |
| StartGame | `BoostList/Good`, `InhibitRestValue` | works through the list: the first good whose production is below its number gets a switch modifier on its `Need`; the next follows when it is reached. `InhibitRestValue` *(from its name: holds back the other goods)* |
| Constructors | `Group` | `ConstructorCount`, `ConstructorRatio` |
| ForesterNeed | `Good`, `WorkshopGroup`, `MinTrees` | `ForesterCount`, `ForesterNeed` |
| GathererResources | `Variable`, `GathererInfos/WorkshopGroup` | number of gatherers without resources |
| Population | `Variable` | `PopulationDiff`, free places |
| StorehouseEfficiency | `Variable`, `MinEfficiency` | `StorehouseUpgradeNeed`: highest product of goods handled and efficiency value; storehouses below 0.5 are ignored |
| Workshops | `LowestMineRatio`, `HighestMineRatio` | fill level of the mines, for miner and geologist mode |
| MilitaryLvl | `Variable`, `Producer`, `SettlerList/Info` | building level of the enemies minus own level |
| ExpansionNeed | `VariableName`, `ResourceList`, `TradePostNeed` | number of listed resources that are missing, +1 for a wanted trade post |
| SectorThreat / SectorDefense | `CheckIntervall`, `MaxThreatDist`, `Level` / none | +4c / +50, `MilitaryDefendNeed` |
| SectorConquerValue | `VPRatio`, `TradePostNeed` | +58 |
| SectorResources | `ResourceList` | +28 |
| Technologies | `Variable`, `ChurchCount` | candidates for `CPlanResearchTechnology` |
| TradeBoard | `Variable`, `VPVariable`, `TradePostNeed` | candidates for `CPlanSendExpedition` |
| StatisticVP | | `<VP>NeedCount`, `<VP>DefendCount` |
| VPStatus | | creates and removes the victory point goals (section 11) |
| Generals | `AttackMode`, `Aggressive` | creates one goal per general |
| LogisticPanel | `ConstructionPref`, `WarfarePref`, `SciencePref`, `TradePref` | orders the transport priorities, every 10th run; warfare rises with `MilitaryExpansionNeed` |
| Buildings, Resources, StreetGraph | `MapConfig` | influence maps |

### Influence maps and building sites

`CPlayerAI+cc` holds five sets: 0 resources, 1 building groups, 2 areas, 3 culture
slots, 4 maps that belong to one placement helper *(assignment read from the
users of each set)*.

A map is a grid of cells with `CellSize` x `CellSize` fields. The `MapConfig` in
`Functors.xml` controls how a source spreads (`0xb60bc0`, `0xb60860`):

* value at a cell = source value x `PropagationValue`^d, d = |dx| + |dy| in cells;
* powers down to `MinPropagationValue` are used, everything beyond is 0;
* the area is a square; its half width is half the number of used powers.
  With the original values that is 11 cells (88 fields) for resources
  (0.9 / 0.11) and 4 cells (32 fields) for buildings (0.75 / 0.13);
* `Additive` true adds the sources, false keeps the highest one.

| Map or list | Content |
|---|---|
| Resources (`0xb6b270`) | every deposit, field or tree **in own sectors**, source value = amount left |
| Buildings | own buildings of a group |
| StreetGraph (`0xb6d760`) | 1.0 in a box of half a cell around every point of the roads, no spreading; built again when the road network changes |
| CultureSlotBlocking (`0xb74f50`) | 1.0 at every place where further prestige objects could still be attached to the own ones, several steps ahead; keeps other buildings away |
| AreasOfInterest (`0xb66c30`) | no map: finds the own building with the longest way to its storehouse. The distance is the variable `MaxStorehouseDistance`, which the goal `Storehouse.xml` uses; the building becomes the target of the new storehouse |
| BuildingSites (`0xb6cfe0`) | no map: per own sector the list of possible places, every 4th field with a free size of at least 4, plus a point every 300 units along long roads. Built again when the building grid or the number of own sectors changes |

A placement helper rates a site with a list of criteria (`0xb657c0`). Each one
takes the map value at the site, normally divided by the maximum of the map, and
multiplies it by a weight:

| Type | Effect of a value above the threshold |
|---|---|
| 0 | added; **at or below the threshold the site is rejected** |
| 1 | added |
| 2 | subtracted |
| 3 | rating is multiplied by 1 + value |
| 4 | site is rejected |
| 5 | raw value added, total limited to 1 |

The criteria are fixed in the program. Examples: consumer buildings 0.75 for
their area and a factor 0.25 for a storehouse nearby; constructors 1.0 for a
storehouse and never near another constructor; ornamental objects 0.1 each for
storehouse and castle and 0.8 for the area. XML cannot change them.

## 11. Victory point goals

`CAnalyzeVPStatus` (`0xb71dd0`) creates a goal with policy `Low` for every active
victory point that the player or team does not hold (group seen in game). The factory `0xb501a0` picks
the plan by the type of the victory point:

| Type | Plan | `MinValidity` |
|---|---|---|
| 1 upgrade level | `CPlanUpgradeConsumer` for the building group | 0.25 |
| 3 | fulfils the quest, one plan per camp that offers it | 0.75 |
| 4 | statistic, see below | 0.25; technologies 0 |
| other (town sectors, technology, castle) | none, reached only as a side effect | |

| Statistic | What the AI does |
|---|---|
| Population | `StorehouseUpgradeNeed` +1.0 |
| Realm | `MilitaryExpansionNeed` +1.0 |
| Army | nothing: the validity of the plan is always 0 |
| Culture | `CultureNeed` +1.0, only while the gap is small |
| Stock | sets the good's `Need` to 0.5 until the gap is about 10% |
| Technologies | research, only when at most 2 are missing |

**Quest goals wait for the end of the match.** The significance of every victory point goal is the
variable named in `VPRatio` of `CAnalyzeVPStatus`. That entry is an *output*: `0xb71fe0` writes a
value from the victory point standings into it on every run, just before `0xb71dd0` hands the same
variable to the goals. **Seen in game** (hidden matches c1, December 30, 2026): with 7 points needed it
stood at 0, 0.14, 0.43 and 0.57 at turns 1,500 to 28,500, with 8 needed at 0.25 to 0.38. A quest goal needs
0.75, so its plan was never even asked (`FullfillQuest 0 Unknown`). Naming another variable there does not
raise the value, it overwrites that variable; with `DefaultONE` it spoils the constant that other goals use.

What works is a goal that only calculates: decision variable `VPRatio`, a rule set that always answers
"high" (0.92) and `MinValidity` 2, so that the goal itself never runs. One each in `High`, `Normal` and
`Low`, because a group with all places taken is not evaluated. The analyzer and these goals write in turn,
so a quest goal sees 0.92 only part of the time. **Seen in game** (lab pack vp-2, two hidden matches with
NEO): `FullfillQuest` became valid, and Queen Marry X took Field of Mandrakes at turns 31,241 and 31,848. No
AI held a quest victory point in 147 earlier matches with style-9.

**It does not make the AIs stronger.** Series of December 30, 2026: 23 pairs of hidden matches on the same maps and
seats, two WePlay AIs against two original AIs, NEO on, 36,000 turns, style-9 against vp-2. The WePlay team held nine
quest or special-post points at the end, with style-9 none. The lead over the original team still changed by -0.43 points
(standard error 0.66), averaged over turns 10,000 to 36,000 by -0.42 (0.38). Kingfredo lost most, -0.68 points over time
(0.25; twelve pairs, and the largest of eight such figures, so not certain).

The likely reason is that `VPRatio` has other readers, which also see the forced 0.92:

| Reader | File |
|---|---|
| research plan, `<VPRatio>` (Kingfredo, Highpriest Fab, Queen Marry X) | `Goals/ResearchTech.xml` of the AI |
| `CAnalyzeTradeBoard`, `<VPVariable>` | `Functors.xml` of the AI |
| `CAnalyzeSectorConquerValue` | `Shared/Functors.xml`, also used by the original AIs |

An AI may have variables of its own. The lab pack vp-3 gives the first two readers a calm one, held at 0.35, and keeps the
rest of vp-2. On the same maps and seats (22 usable pairs) the lead changed by +0.41 points at the end (standard error 0.61)
and by +0.18 averaged over turns 10,000 to 36,000 (0.35): no gain shown either. Kingfredo no longer loses (+0.12, 0.22).

**Kept by choice.** The owner wants the AIs to go for quests (December 31, 2026), so `play_styles.py` contains the form of vp-3,
and since the same day a stock target of 30 wool for the three AIs with merchants (lab pack vp-14).

**The wool target brings the wool quest earlier, not more often** (hidden matches of 36,000 turns, two WePlay AIs against two original
ones, NEO on, December 30 and 31, 2026). Field of Mandrakes was taken:

| Packs | Matches | Taken | Turn |
|---|---|---|---|
| without a wool target (vp-1 to vp-6) | 71 | 12 | 17,621 to 33,287, median 29,203 |
| with one (vp-7 to vp-14) | 84 | 18 | 10,075 to 30,688, median 13,335 |

The packs differ in other points too, so this is no clean experiment. The clean pair is vp-14 against vp-3, 23 pairs on the same maps
and seats: six quest points against seven. In the three seat plans where both took Field of Mandrakes vp-14 was 13,100, 4,600 and 18,700
turns earlier. The lead changed by -0.39 points at the end (standard error 0.80) and by +0.35 averaged over turns 10,000 to 36,000
(0.38), planks by -5.7 of 199 (5.7): neither a gain nor a loss shown.

**Tried and left out:**

| Pack | Difference | Result |
|---|---|---|
| vp-8 | the food boost goal holds `VPRatio` for the whole match | plans run longer, no more quests; fewer planks |
| vp-10 | as vp-8, and the generals rate sectors with an own calm variable | first sectors as in style-9 again; two quests in 14 matches |
| vp-11, vp-13 | as vp-10 and vp-12, statistic goals off through `VPGoals` | two and two quests, no gain |
| vp-12 | wool target 60 | three quests in six matches, vp-3 three on the same plans; Lord George II lacks production, not the target |

**Why the quests still fail** (read from the code and from hidden matches of December 31, 2026).

*Which quest gives the point.* Every quest place offers a military, a trade and a science variant, but only one of them gives
the victory point: trade for Cathedral, Dark Fortress, Enchanted Forest, Field of Mandrakes, White Palace and Throne of Tandria,
science for Library, Pilgrimage Route, Volcano and Laboratory, military for Bone Church, Enchanted Tower, Misty Swamp and
Observatory; the Tower of Tandria accepts all three. The goal factory (`0xb4fc70`) makes goals for science and trade only,
so **an AI never plans a military quest**.

*An active goal is aborted when its value falls.* `CGoal_Update` (`0xb5c340`) calculates the significance of a running goal again.
Below `MinValidity` it ends the goal if the plan allows it (method 7; `CPlanFullfillQuest` does), and the goal is blocked for
300 turns. With the alternating value above, started quests were aborted again and again. A `CPlanModifyVariable` on `VPRatio`
does not cure it: each modifier lasts 50 turns and was on in only about half of the samples. What holds the value is **one goal that runs
for the whole match**. The rules of an active goal are calculated every turn after the analyzers. Its plan must never end and must not
be abortable: `CPlanFoodBoost` with a `CheckIntervall` of 2,000,000,000 is both, because its first check never comes. **Seen in
game** (lab pack vp-5, two matches): the four quest goal owners saw a value above 0.75 in 95 to 100 % of the samples, with vp-3 on the
same maps and seats in 13 to 56 %, and plans kept running for up to 13,000 turns. That alone brought no quest point in these two matches,
and it is not needed: see the next paragraph.

*What a trade quest does.* The plan is valid when a trader can be trained, a path exists and each good has free stock
above `PrefStock` or production of 1.2 x consumption. The goods need not be there: the plan starts the quest at once, and from then on
the quest is a production order (`ELLog::CProductionTask`) with one merchant. Goods are reserved for it as they come in, carriers bring
them, then the merchant leaves. **The started quest stays open when the plan of the AI fails** (measured: the same quest from turn 3,600
to 28,800 while its plan failed again and again). So the value of the goal must be high only once, not for the whole match.

*The price follows the player's own victory points.* Price = base x (1 + 0.2 x own victory points) (`0x693650`; read every 600 turns in
two matches: Field of Mandrakes 30, 36, 42, 48, 54 wool). This also holds for a quest that is running: until the merchant leaves,
`0x94f3c0` compares the number of points in every update and orders the goods again at the new price. The plan compares the price too
(`0xafbb10`) and fails. Two consequences: an AI that gathers points runs behind its price (Lord George II had 45 wool when 54 were asked),
and between the last unit and the departure of the merchant 1,500 to 3,000 turns must pass without a change of the own points.

*The way.* Traders pass own, allied and unowned sectors only (`0xafc100`). With a hostile sector on the way the plan is refused without a
text; a running plan does not look again. On the lab maps the start position decides mostly which places stay open.

Base prices on the four lab maps (`global_probe_quests.lua`, turn 3,000):

| Quest | Price |
|---|---|
| Dark Fortress | 21 to 25 weapons (29 seen at turn 30,000) |
| Field of Mandrakes | 30 wool |
| Cathedral | 27 tools |
| Library, Pilgrimage Route, Volcano, Tower of Tandria (science) | 6 to 8 novices, 3 to 4 brothers, 2 to 3 fathers |
| Tower of Tandria (trade) | 9 iron, 12 planks, 12 stone, 6 tools |

*A science quest waits for fathers.* In 23 matches with vp-3 Kingfredo had a father in 3 of 12, Queen Marry X in 2 of 8 and Highpriest
Fab in 1 of 8. The church is upgraded too late: Kingfredo may upgrade it from about turn 3,500 and waits 12,600 turns (median),
in 69 % of the samples with less iron in stock than the 2 units it costs.

**Measuring.** Compare pairs with the same map and seats and use the mean lead over turns 10,000 to 36,000: it varies by
1.8 points from pair to pair, the lead at the end by 3.2. Even so 23 pairs only show a change of about 0.8 points.

**Hook without code:** the factory looks for
`Config\AI\<folder>\VPGoals\<name of the victory point>.xml` (root `VPGoal`, with
`Config` → `MinValidity` and `PlanConfig`). The stock strategies ship no such
folder. The file reaches the statistic plans: with `MinValidity` 2 for
`Realm`, `Population` and `MostCoins` these goals no longer started (seen in game, lab pack vp-11).

**Why a plan is refused.** The placement helpers write a reason as text to plan +0x24, also in the
release build. Read from running matches it answers most questions about a goal that does nothing:

| Text | Meaning |
|---|---|
| `Goods not available` | an ingredient has no free stock and its production is below 1.2 x consumption |
| `Inefficient workshops present` | the workshops of this kind work at less than 75 % on average (`0xb40170`) |
| `Requirements are to expensive`, `Gain to cost ratio insufficient` | needed ingredients cost more than the product, or more than half of it |
| `Producer already in planning` | another plan is about to place the same workshop |
| `Cannot be payed` | building material or tool missing |
| `production rate sufficient`, `to many already in progress`, `Blueprint not available` | as written |
| `Unknown` | never evaluated |

**Rewards** (`CPlanUseReward`): open rewards first, the one with the highest value;
then the prestige unlock whose preference `<Name>BPPrefValue` is highest.
Only unlocks that are available now are compared (`0x6922a0`), so a high preference
does nothing while the prerequisite is missing. The tree, read from a running Gold match
(table `[gProfiles+0x188]+0xa5c`, 20 bytes per unlock, first field = prerequisite):

| Unlock | Needs |
|---|---|
| `Consumers`, `StreetUpgrade`, `Constructor` | nothing |
| `StrongholdUpgrade`, `BranchOfficeUpgrade`, `ChurchUpgrade` | `Consumers` |
| `CathedralUpgrade` | `ChurchUpgrade` |
| `StorehouseUpgrade`, `Geologist` | `StreetUpgrade` |
| `ResidenceUpgrade`, `ForestClearance` | `Constructor` |
| `FortificationUpgrade` | `ResidenceUpgrade` |

To get an unlock early, raise its prerequisite as well. The population goal prefers an
upgrade to a new residence by itself: `CPlanUpgradeBaseBuilding` rates 1.0 while fewer than
two of its upgrades run, `CPlacementHelperPopulation` 0.5 while fewer than three
residences are in progress. What was missing was the unlock.

## 12. Events and Lua

| Event | Class | Effect (`0xae7dc0`) |
|---|---|---|
| `0x4a9928d9` | `CSwitchPlayerToAI`, cheat | player becomes an AI: folder, difficulty, `AllowHumanAttack` |
| `0x96b5acc9` | `CRemoveAIPlayer`, cheat | removes the AI |
| `0xebaab7a9` | `CRemoveAllAIPlayer`, cheat | removes all |
| `0xb7f9d649` | `CPauseAI`, cheat | pause on or off |
| `0x1af081d9` | `CSectorHintAI` | allied AIs value the sector 10 higher |

The dispatcher (`0x8c55a0`) drops every cheat event while the developer flag `evm`
(`0x10e5b79`) is 0, and then accepts other events only from active human players.
Gold sets the flag at startup, Ubisoft starts with 0, and the crossplay adapter
clears it in Gold before a shared match.

| Lua | Path | In a shared match |
|---|---|---|
| `Debug`: `ActivateAIForPlayer`, `RemoveAIPlayer`, `RemoveAllAIPlayers`, `PauseAI`, `ResumeAI` | cheat events | dropped |
| `SendTeamMarker` | `CSectorHintAI` | works |
| `AI`: `PauseAI`, `ResumeAI`, `SetAIDelay`, `SetSectorScriptValueMultiplier`, `DeactivateAllGeneralsForPlayer` | **writes directly, only in this copy** | desync unless every copy runs it on the same turn |
| `AI`: all `Get...` functions, `DrawMap...` | read or draw | see below |

### Inspecting an AI from Lua

The game contains its own inspection functions, in the global table `AI`
(function table at `0x10ad618`). Arguments were read from the code. `GetGoals` and
`GetBuildingSites` were used in lab matches, `GetGoalDetails`, `GetGoodInformation`
and `GetRequiredGoodsToProduceGroup` too (2026-12-28); the others are untested.

| Function | Result |
|---|---|
| `GetGoals(player, kind)` | list goal id -> name and significance in percent. Kinds 0 to 3 are the groups of section 5; **kind 4 crashes the game** |
| `GetGoalDetails(player, goalId)` | text: name, significance and every plan as `(validity) - successes s, failures f`, status, last update. Green = the plan that is running. The quickest answer to "why does this goal do nothing"; **crashes for `Culture.xml`** (below) |
| `GetGoodInformation(goodId)` | which buildings produce and use a good |
| `GetRequiredGoodsToProduceGroup(groupId)` | goods that a building group needs |
| `GetConquerValue`, `GetResourceValue`, `GetMilitaryValue`, `GetMilitaryThread`, `GetMilitaryDefense` | sector table (section 9) |
| `GetTradeSlotValue`, `GetTradeSlotStepsToVP` | rating of a trade post |
| `GetBuildingSites(player)` | list of places `{x, y}` in the unit of the map x 100 |
| `DrawMap(player, set, id)` | draws an influence map on the ground, positive and negative values each scaled to their maximum |
| `DrawMapRefiner(player, group)`, `DrawMapGatherer(player, group, resource)` *(order of the arguments open)* | draws the final rating of a placement helper; it runs a real evaluation, so use it only in a local match |
| `GetLog(channel)`, `GetLogLines`, `GetLogLineCount`, `DeactivateLog()` | the AI log: 4 channels with 100 lines each. `GetLog(2)` switches channel 2 on. The program only writes the profiler list there; the function that would log goals has no caller. That is why the lab saw a single `STOP` line |

**Use it through [global_probe_goals.lua](../tools/ai-modding/global_probe_goals.lua)**
(`run_bot_match.py --hidden --global-script global_probe_goals.lua`): one line per goal
and AI, for example

```
GOAL 1500 1 0 ChurchLvl0.xml 0.85 | PlaceBuilding 0 0/0 Build Materials are not produced [Church]
```

Statuses seen: `Ok`, `Cannot be payed`, `Build Materials are not produced`, `Blueprint not
available`, `Producer already in planning`, `Inefficient workshops present`, `Goods not
available`, `Could not lock Placementhelper`, `to many already in progress`, `Upgrade Cost to
high`, `Gain to cost ratio insufficient`, `No good trade found`, `Good Trade found: <trade>`,
`No Merchants available`, `No valid consumer found`, `Consumer found`. `Unknown` means that
the plan has not been examined yet or gives no reason.

**Trap, seen in two matches:** the text of a placing plan names its building
(`0xb09360`). `Culture.xml` has a plan with the group `InvalidID`; for it the game reads
address 0 and crashes. The probe leaves out goals with `Culture` in the name.

If the Lua table `AITesting` exists on turn 1, the game calls
`AITesting.FirstTurnAITest` and then `UpdateAITest` every turn.

## 13. Multiplayer

**Model.** Every copy calculates every AI. No AI command goes over the network, so
all copies need the same AI files, the same analyzer and goal order and the same
random numbers.

**Creation.** At the start (`0x8b1d60`) each player of type "AI" gets strategy
folder, difficulty and `AllowHumanAttack` from the player record. The AI
controller is created anew for every match and for every load, so its
round-robin counter starts at 1 in all copies. Only players 1 to 8 are updated.

**Randomness.** The AI uses the synchronised generator (`gLogic+10`) and nothing
else: random building type inside a category, random reward, position of
foresters. A search through everything the AI code calls, five levels deep, found
no clock and no local random function. The position of a forester consumes random
numbers *during the evaluation*; a mod that evaluates such a goal in only one copy
therefore already causes a desync.

**The checksum hardly sees the AI.** Its AI part (`0xae8580`) reads the first field
of each goal manager. No function was found that changes this field after the
constructor sets it to 0. AI divergence shows only later, through the count and
seed of the random generator and the numbers of buildings, units and so on. When
looking for a desync, compare AI variables and goals directly; the turn in which
the checksum breaks is later than the cause.

**A player leaves.** The original game replaces a leaver by an AI by itself:

1. The player leaves the active list at the end of a turn (`0x9dfa40`).
2. The turn update (`0x8c7b70`) finds a capital whose owner is human, inactive and
   has not lost.
3. It creates `MilitaryTradeCleric`, difficulty Normal, `AllowHumanAttack` on, and
   hands it straight to the AI controller, past the cheat filter.

Both steps depend only on synchronised state, so all copies should do this on the same
turn. The Ubisoft build contains the same
conditions and the same values (`0x7bfb60`). Someone who has already lost is not
replaced.

**Seen in game** between two Gold copies (lab pair 100,
[record](verification/gold-peer-departure-20261111.json)): after the host went back to
the menu, his player row in the guest's copy changed from type 1 (human) to 2 (AI) and
the guest's match ran on. Which strategy the new AI used was not recorded, and a match
with a third player who stays was not tested.

**How the original decides that a silent player has left** (`CNetwork::CStateEngine`,
`0xa3d570`, Gold): the game stops at the last complete turn and shows "Waiting for other
Players". Who blocks for more than 20 seconds can be voted out; the button unlocks after
45 seconds. A vote is a network event of the class `CNetwork::CConnectionEvent`. With
votes from all remaining players but the one voted on (`0xa3d900`), each copy sends the last
turn it knows of him (`CLastKnownTurnInfoOnPlayerLeaveEvent`, `0xa3e640`), all agree on one
turn, and he leaves the active list there. After that the steps above should follow.

**WePlay Online up to rc4.22 does not get that far.** Seen in game on 2026-12-28, rooms of
three editions (Steam, Ubisoft, Gold) and one AI, all on one PC over loopback: when a guest
or the host leaves, everybody else stops at the same turn (320 and 342), and no AI takes the
seat. Voting does not help, because no vote reaches the others. The broker ended the room for
all, and the adapter dropped the two events the game needs.

**Branch `claude/room-leaver` gives the seat to an AI.** The broker closes only the leaver's
connection, each adapter hands the original departure to its game, and
`CLastKnownTurnInfoOnPlayerLeaveEvent` travels between the editions. Everything after that is
the original code. Seen in game with Steam, Ubisoft and Gold as host: the AI has the seat 2 to
6 s after the guest left, the match goes on with equal turn checksums, and a save made
afterwards can be loaded in a new room. If the host leaves, the room still ends. Mechanism,
results and what was not played: MIXED-ROOMS.md on that branch.

For a mod this means: the seat of a leaver always gets the strategy named in step 3, whatever
AIs the room was set up with.

A mod could choose another strategy here; the name must then be the same in every
edition, and the folder must exist in every copy.

**Two AIs, Gold and a History edition.** Seen in game on 2026-12-29: a match with two AIs broke at
the same turn (1138) every time, although nobody touched it. All random numbers were equal until
then. The first difference was the hit points of one unit in turn 1095: Gold cuts the damage
range from an unrounded product, History from a rounded one (50 x 0.9 gives 44 and 45). A range
that differs by one turns the same random number into another damage. This is not limited to AIs;
any fight in a mixed match can hit it. The branch `claude/room-leaver` corrects it in the Gold adapter
(`native/crossplay_gold_combat_rounding.h`): the same match then ran 8,006 turns with equal
checksums. Places and results: HISTORY-WORLD.md on that branch. Rooms without Gold, or with Gold alone, calculate alike in all copies.

**Saving and loading.** Saved: difficulty, variables, preferences, analyzers,
goals, plans, tasks, cleric and trader requests, influence maps. Not saved: sector
table including ally hints, turn of the last update, round-robin counter, pause
flags. Loading is safe when **all** copies load the same file. A copy that loads
while the others keep running has a different update rhythm and will diverge.

### Rules for AI mods in multiplayer

1. Same files in every copy, byte for byte. Two files with the same name in
   `Shared\Goals` and in the strategy folder are two goals.
2. XML changes add no new source of divergence, as long as rule 1 holds.
3. Native plans and analyzers read simulation state only: no clock, camera,
   selection, local player, pointer values or order of a hash table.
4. Random numbers only from the synchronised generator, and only in code that runs
   in all copies.
5. Every new state must be saved and loaded (vtable entry 3), or be recalculated
   in the same way by all copies after loading.
6. Changes at run time go through a synchronised event, never through the direct
   `AI.*` writers.
7. Floating point: Gold uses x87 instructions, Ubisoft SSE. Avoid decisions that
   depend on the last digits, for example comparing two almost equal ratings, and
   round every step to `float` before cutting to an integer. Exactly this broke
   mixed matches with two fighting AIs, see above.

## 14. Other editions

`native_match.py` maps Gold functions to another edition by class tables, strings
and call order. For the Ubisoft History build (SHA-256 `4ef51632…df64f`) it finds
about 830 of the 8,200 functions in the AI range (many are tiny helpers) and 44 of
the 72 that were named during this work.
The pairs are candidates for reading.

| Function | Gold | Ubisoft |
|---|---|---|
| `CMain::Update` | `0xae7be0` | `0x9a7510` |
| player loop | `0xae84b0` | `0x9a7ea0` |
| `CPlayerAI::Update` | `0xae9ca0` | `0x9a8b90` |
| AI events | `0xae7dc0` | `0x9a76f0` |
| event dispatcher | `0x8c55a0` | `0x7bc1f0` |
| save/load of the AI | `0xae77b0` | `0x9a7150` |
| save/load of one player | `0xae9350` | `0x9a8170` |
| analyzer update | `0xb45870` | `0x9ebd60` |
| new goals / active goals | `0xb4b030` / `0xb4b110` | `0x9ee7d0` / `0x9ee840` |
| state machine of the general | `0xb24140` | `0x9d1b20` |

Objects differ in size: a player record has 0x5c4 bytes in Gold and 0x5a8 in
Ubisoft, and `CMain` fields after +14 are 4 bytes lower. **Do not carry Gold
offsets over.** The Steam executable is encrypted on disk and is not mapped.

## 15. Where to change what

| Goal | Place |
|---|---|
| AI reacts faster | fewer `Normal` goals, or `Policy` `High` for the few important ones; no effect on `DefaultONE` goals (section 5) |
| Replace a shared goal | `MinValidity` 99 in the shared file, original under a new name for the other strategies (section 4) |
| Make a goal more or less important | its `RuleSet`, `MinValidity` or `Policy`; a preference with its name does nothing (section 5) |
| More or earlier attacks | `SuperiorityPref` lower, `Aggressive`, `MilitaryExpansionNeed` |
| Generals go for victory points | `VPRatio` of `SectorConquerValue` |
| AI hoards or lacks a good | `<Good>PrefStock`, `<Good>PrefValue`; look at the strict cost rule first |
| Research order | preference in `VPRatio` of the research plan, clerics' `PrefStock` |
| Other prestige unlocks | `<Name>BPPrefValue` |
| Statistic victory points | `VPGoals\<name>.xml` (seen in game, section 11) |
| Building sites, retreat, defence limits | program only |

## 16. Not settled

* The case that the host leaves a crossplay room (section 13): somebody else would have to run
  the broker.
* Steam addresses: the executable is encrypted on disk.
* How much of the gain of the play styles (WEPLAY-AIS.md) comes from the removed doubled goals (section 4).
* Everything not marked as seen in game still needs a match.
