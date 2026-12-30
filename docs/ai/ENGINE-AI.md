# The game's own AI and logistics

How the native AI of Settlers 7 decides, what its XML can and cannot do, which native addresses are known, and how WePlay changed the transport logistics (NEO).
State: the opponent unlock, the logistics crash fix and NEO6 ship in the release adapters. Native AI plan classes exist only in the Gold bot lab.
The five WePlay opponents built on this are described in [WEPLAY-AIS.md](WEPLAY-AIS.md); the first steps for modders are in [MODDING-AI.md](../MODDING-AI.md).

- [Opponent catalogue](#opponent-catalogue)
- [XML toolkit](#xml-toolkit)
- [Behaviour found in the native code](#behaviour-found-in-the-native-code)
- [Economy facts the AI depends on](#economy-facts-the-ai-depends-on)
- [Native plan classes](#native-plan-classes)
- [Stale entity crash](#stale-entity-crash)
- [NEO Logistics](#neo-logistics)
- [Logistics priority crash](#logistics-priority-crash)

Addresses are virtual addresses at the preferred image base of the supported builds (Gold 1.12.1396, Ubisoft and Steam History 1.12.1395) unless marked RVA.

## Opponent catalogue

The original profile file declares 47 opponents: 14 regular ones (listed in [MODDING-AI.md](../MODDING-AI.md#regular-opponents)) and 33 hidden campaign variants or placeholders. A retired profile-content filter could leave out Maid Marielle, Country Bumpkin Rupert, Princess Loretta, Countess Emilia and Druid Mystizia.

- `native/ai_catalog_unlock.h` changes only the two-byte conditional branch of that filter, after checking the whole original method. The `Visible` filter stays, so hidden entries stay hidden.
- WePlay's own opponents appear through the same catalogue once their profiles are in `ainames.lua`.
- Offline check: `native/build_gold.ps1` builds `ai_catalog_unlock_tests.exe`; `tools/gold/verify_ai_catalog.py --help` executes the original filter instructions in emulation. It needs your own analysis images under `work/`.
- With the unlock, Gold with Steam and Gold with Ubisoft pairs ran with these opponents without checksum differences (2,477 and 2,017 common turns).
- Limit: 28 skirmish and 2 scenario maps are available, but campaign metadata still marks 11 of 12 entries as locked. Do not claim that every unlockable item was checked.

## XML toolkit

The intelligence is native code (`EAI` module of `Settlers7R.exe`). The XML in `Shr.bba` → `Config/AI/` configures a fixed set of building blocks. All three editions contain the same 185 AI files (184 XML), byte for byte. XML runs on every client in the same deterministic way, so XML strategies work in multiplayer as long as every player has the same files. Lua policies on the UI side cannot do that.

```powershell
python tools/ai-modding/xml_inventory.py work/my-gold-copy/Data/Base/BBA/Shr.bba --json work/ai-inventory.json
```

prints this inventory (names, keys and counts only) from a local archive.

### Three layers

1. **Analyzers** (`Functors.xml`, `CAnalyze…`) read the game state and publish named variables such as `PopulationDiff`.
2. **Goals** (`Goals/*.xml`) turn variables into a need between 0 and 1: fuzzy sets, rules, one `DecisionVariable`. `Policy` and `MinValidity` decide whether the goal acts.
3. **Plans** (`EAI::CPlan…` in the goal's `PlanList`) act, often with a placement helper (`EAI::CPlacementHelper…`) that chooses the site.

`Preferences.xml` holds weights and stock targets. A strategy folder is combined with `Shared/`; the opponent's Lua profile selects the folder.

### Goal grammar

| Element | Values |
| --- | --- |
| `Config type` | `Standard` (124 goals) |
| `Config` children | `Policy`, `MinValidity`, `DecisionVariable`, `RuleSet`, `Good` (goods goals) |
| `Policy` | `High` (28), `Normal` (61), `Low` (14) |
| `FLV` / `Set` | `Name`, `Type`, `MinBound`, `Peak`, `MaxBound`; type 1 triangle, 2 left shoulder, 3 right shoulder |
| Rule terms | `CFuzzySetProxy` (a set, written `Variable\\Set`), `CFuzzyOperatorAND`, `CFuzzyOperatorOR`, `CFuzzyHedgeVery`, `CFuzzyHedgeFairly` |
| `DecisionVariable` | a fuzzy variable of the goal, or `DefaultONE` (always 1; only `Policy` and the plan's own checks limit the goal) |

### Analyzers

36 types appear in the XML. Keys are those the XML sets.

| Analyzer | XML keys | Publishes (known) |
| --- | --- | --- |
| `CAnalyzePopulation` | `Variable` | `PopulationDiff` (free places) |
| `CAnalyzeMilitaryLvl` | `Variable`, `Producer`, `SettlerList` | `MilitaryLvlDiff` |
| `CAnalyzeTradeBoard` | `Variable`, `VPVariable` | `TradeLvlDiff`, `VPRatio` |
| `CAnalyzeTechnologies` | `Variable` | `ChurchUpgradeNeed` |
| `CAnalyzeStorehouseEfficiency` | `Variable`, `MinEfficiency` | `StorehouseUpgradeNeed` |
| `CAnalyzeGathererResources` | `Variable`, `GathererInfos` | `IneficientGatherer` |
| `CAnalyzeExpansionNeed` | `VariableName`, `ResourceList` | `MilitaryExpansionNeed` |
| `CAnalyzeWorkshops` | `LowestMineRatio`, `HighestMineRatio` | mine ratios |
| `CAnalyzeConstructors` | `Group` | `ConstructorCount`, `ConstructorRatio` |
| `CAnalyzeForesterNeed` | `Good`, `MinTrees`, `WorkshopGroup` | forester need |
| `CAnalyzeGenerals` | `Aggressive`, `AttackMode` | behaviour of the generals |
| `CAnalyzeLogisticPanel` | `ConstructionPref`, `SciencePref`, `TradePref`, `WarfarePref` | branch weights |
| `CAnalyzeSectorThreat` | `CheckIntervall`, also `MaxThreatDist`, `Level` | sector threat |
| `CAnalyzeSectorDefense` | none | `MilitaryDefendNeed` |
| `CAnalyzeSectorConquerValue`, `CAnalyzeVPStatus` | `VPRatio` | victory point values |
| `CAnalyzeStartGame` | `BoostList`, `InhibitRestValue` | opening boosts |
| `CAnalyzeResources`, `CAnalyzeSectorResources` | `ResourceList`, `MapConfig` | resource maps (no per-sector count for XML) |
| `CAnalyzeBuildings`, `CAnalyzeStreetGraph` | `MapConfig` | building and street maps |

Without configuration: `CAnalyzeAlwaysProduction`, `CAnalyzeAreasOfInterest`, `CAnalyzeBuildingSites`, `CAnalyzeCultureSlotBlocking`, `CAnalyzeGoodValue`, `CAnalyzeProdConsRate`, `CAnalyzeResourceValue`, `CAnalyzeSectorBuildings`, `CAnalyzeSectorMilitary`, `CAnalyzeSectorVP`, `CAnalyzeSettlerProduction`, `CAnalyzeStatisticVP`, `CAnalyzeStockRequest`, `CAnalyzeStreetConnections`, `CAnalyzeUpgradableStreets`. Only in the executable: `CAnalyzeCulture`, `CAnalyzeGoodOpportunities`, `CAnalyzeSettlerOpportunities`.

### Variables

- Decision variables in the original XML: `BranchOfficeNeed`, `BranchOfficeUpgrade`, `BreadNeed`, `ChurchNeed`, `ChurchUpgradeNeed`, `ConstructorNeed`, `CultureNeed`, `DefaultONE` (43 goals), `ForesterNeed`, `IneficientGatherer`, `PopulationNeed`, `StorehouseNeed`, `StorehouseUpgradeNeed`, `StrongholdNeed`, `StrongholdUpgrade`, `SwitchOffGeologist`, `SwitchOnGeologist`.
- Input variables in the original XML: `BakeryCount`, `BranchOfficeCount`, `ChurchCount`, `ConstructorCount`, `ConstructorRatio`, `EnemyVPNeed`, `ForesterCount`, `HighestMineRatio`, `InefficientWoodcutterCount`, `LowestMineRatio`, `MaxStorehouseDistance`, `MerchantProduction`, `MilitaryLvlDiff`, `MyVPNeed`, `NoviceProduction`, `PopulationDiff`, `StoneProduction`, `StoneRequests`, `StoneStock`, `StrongholdCount`, `TradeLvlDiff`, `WindmillCount`.
- `<Good>Stock`, `<Good>Requests` and `<Group>Count` exist for every good and building group and are filled on every evaluation (lab probe).
- Published but unused by the original XML, with ranges from one lab match each (Kingfredo's view, turns up to about 90,000):

| Variable | Observed range |
| --- | --- |
| `MilitaryValue` | mostly 5 to 20; roughly half the number of units |
| `EnemyMilitaryValue` | mostly 50 to 100, briefly above |
| `MilitaryDefendNeed`, `TradePostNeed` | a need between 0 and 1 |
| `SiegeWeaponNeed`, `EnemyAttacking` | never 1 or more, or not published |

### Plans

| Plan | XML keys | Action |
| --- | --- | --- |
| `CPlanPlaceBuilding` | `Category`, `PlacementHelper`, `WaitForConstruction` | place a base building |
| `CPlanPlaceWorkshop` | `PlacementHelper`, `MultiBuild`, `DefaultProductionMode` | place a workshop |
| `CPlanUpgradeBaseBuilding`, `CPlanUpgradeConsumer`, `CPlanUpgradeConstructor`, `CPlanUpgradeStorehouse` | `Group` where needed | upgrade buildings |
| `CPlanUpgradeStreet` | `Good` | pave streets |
| `CPlanTrainUnit` | `SettlerList` (`ProfileGroup`, `PrefValue`) | train soldiers for a general |
| `CPlanTrainGeneral` | `Generals` | hire generals |
| `CPlanBuildFortifications`, `CPlanRepairFortifications` | none | fortify and repair camps |
| `CPlanGarrisonCleric` | `Clerics` | send clerics to camps |
| `CPlanResearchTechnology` | `VPRatio` | research |
| `CPlanSendExpedition` | none | trade expeditions |
| `CPlanUseConsumer` | `ProducedGood` | use an offer that produces a good (tavern, trade) |
| `CPlanUseDeliveryQuest` | `Good` | fulfil delivery quests |
| `CPlanRaisePremiseNeeds` | `NeededGood` | secure inputs for a good |
| `CPlanToggleAlwaysProduction` | `Group`, `ToggleOn` | continuous production |
| `CPlanToggleMinerMode` | `ToggleGeologistOn` | switch miners and geologists |
| `CPlanSwitchToGeologist` | `GathererGroup` | send a geologist |
| `CPlanKockDownGatherer` | `GathererGroup` | demolish inefficient gatherers |
| `CPlanFoodBoost` | `CheckIntervall`, `FoodBoostData` | assign plain or fancy food |
| `CPlanPlaceCultureObject`, `CPlanPlaceDoodad` | `PlacementHelper` | ornaments |
| `CPlanConnectBuildings`, `CPlanUseReward` | none | roads; redeem rewards |

Placement helpers: `Consumer`, `Refiner`, `Gatherer`, `GrainBarn`, `Forester`, `Population`, `Storehouse`, `Constructor`, `CultureObject`, `Ornamental`. Most accept `Group`, `CheckConstructor`, `CheckSpace` and `MapConfigs`.

Untried: `CPlanModifyVariable` (`SourceVariable`, `TargetVariable`) and `CPlanRaise` (`Group`) from commented-out XML; `CPlanCombination`, `CPlanTrainClerics`, `CPlanPlaceObject`, `CPlanGeneralFSM` from the executable.

### Preferences

`Preferences.xml` sets 110 variables: branch weights (`ConstructionPref`, `WarfarePref`, `SciencePref`, `TradePref`, `SuperiorityPref`), stock targets `<Good>PrefStock`, good values `<Good>PrefValue`, prestige choices `…BPPrefValue`, technology, unit and cleric weights `…PrefValue`, and resource values `…ResourcePrefValue`.

- Branch weights act relative to each other, not as absolute amounts.
- **A goal's name can itself be a preference**: its significance is multiplied with that value (see `Shared/Preferences.xml`). This also works for the native victory point goals (`TradePosts`, `MostTechnologies`, `ChurchUpgrade`, `Army`, `MostKilledSoldiers`, `Culture`). Quest victory points have no goal name.
- **A stock target on a good that training consumes blocks the training** while the stock is below the target: beer (novice), books (brother), garments (merchants), jewellery, horses, wheels, weapons. Coins are the exception: a coin target does not hold coins back from soldiers.
- Preferences are fixed for the match. The AI does not change them and the Lua API has no setter.

### What XML can and cannot do

| Behaviour | XML | Notes |
| --- | --- | --- |
| Weights, stock targets, priorities, unit mix | yes | `Preferences.xml`, `UnitTrainingPlans` |
| New decisions from existing variables | yes | fuzzy rules |
| Stock targets that grow during the match | yes | a goal per good on `<Good>Stock` and `<Group>Count` |
| Half of the mines prospecting | yes | geologist goals with the mine ratios |
| Defence only under threat | yes | rule on `MilitaryDefendNeed`; the unit of `MaxThreatDist` is not documented |
| Two goals with `CPlanFoodBoost` | no | they do not work side by side (all five AIs lost about a third of their points); change the single list |
| `CPlanVPStatistic…` in a strategy goal | no | needs a victory point object; `Army` stops the game with "Element not found: MaxDiff" |
| Selling surplus goods | no | `CPlanUseConsumer` only produces a needed good |
| New perception or new actions | no | needs native classes |

## Behaviour found in the native code

**Generals (`CAnalyzeGenerals`).** With `Aggressive` false a general attacks only sectors whose `MilitaryExpansionNeed` is above 0.2; true skips that check. `AttackMode` selects target owners by bit: 1 an owner type that is probably neutral (read from the code only), 2 human players (cleared when the profile does not attack humans), 4 other AIs; 0 disables attacks. Defence moves and counter attacks ignore both.

**Difficulty.** Easy runs one AI update at six times the interval; Normal and Hard are equal there. Only Hard calls `AICheatReward` after more than 1,800 turns since the last reward. Strategy settings apply independently of the difficulty.

**Victory points (Gold).** `CAnalyzeVPStatus` keeps a `VPToGoalMap` and creates one goal for every active victory point that is not yet held (`0xB71DD0`, goal factory `0xB501A0`):

| Victory point type | Plan |
| --- | --- |
| upgrade level (church upgrade, cathedral) | `CPlanUpgradeConsumer` |
| quests (trade posts, event locations) | `CPlanFullfillQuest` |
| statistics | `CPlanVPStatistic…`: `Culture`, `Population`, `Realm` raise `CultureNeed`, `StorehouseUpgradeNeed`, `MilitaryExpansionNeed`; `Army` is a stub with validity 0 |
| sector ownership, technology, castle domination | **none**; reached only as side effects of expansion and research |

The factory first looks for an optional `VPGoals\<victory point name>.xml` with `VPGoal/Config/MinValidity` and `VPGoal/PlanConfig`. No original strategy ships one; not tested.

## Economy facts the AI depends on

Checked against the local profiles `Script/profiles/buildings.lua`, `settlers.lua` and `technologies.lua`, or measured in the lab.

| Unit | Cost |
| --- | --- |
| Novice | 1 beer, 2 plain food |
| Brother | 1 book, beer, plain food; needs the upgraded church |
| Father | books, beer, sausage, jewellery |
| Merchant / prince / lord | 1 garment / garment and jewellery / also a horse and 2 wheels |
| Pikeman / musketeer / standard bearer | 1 / 2 / 10 coins |
| General | 10 coins and 1 weapon; leads at most 35 units |

| Building or point | Fact |
| --- | --- |
| Church, branch office, stronghold | need the `Consumers` blueprint first; maximum levels 3, 2, 2 |
| Upgrade to level 1 | 10 planks, 2 iron, 10 stone; church level 2 takes 3 iron |
| Branch office level 1 | needs prestige level 5 |
| New workshops | normally need a tool; the iron smelter's own worker needs one too, so with no tools in stock no iron is made and no new tools follow |
| `MostTechnologies` / `TradePosts` | count from 3 technologies / 5 trade posts |
| Technologies | each can be researched by one player only: research is a race |

- Sausage: a hunter with better food uses 1 sausage and brings 3 meat; three butcher runs turn them and 3 sausages into 6. Net gain 2 per hunter cycle.
- Gold is only an intermediate good; coins come from the mint. A gold target piles up gold without giving coins.
- Bakeries, mints and smithies share grain, coal and iron with other chains; more of one starves another.

## Native plan classes

Only needed for perception or actions that XML lacks. Found in Gold; Ubisoft and Steam are not mapped.

### Class factory

Singleton pointer `0x10E5BC0`, created by `0x424EC0`, vtable `0xF266B8`. All methods are `stdcall`.

| Vtable offset | Address | Use |
| --- | --- | --- |
| `0x10` | `0x424DC0` | create an object from its identifier (through the stored creator's method at `0x0C`) |
| `0x14` | `0x424E00` | class name from the XML `classname` → identifier |
| `0x18` | `0x424D50` | second identifier-based method |
| `0x20` | `0x424A00` | register: 32-bit identifier, RTTI name (`class ` is removed), creator |

Example: `CPlanPlaceWorkshop` has identifier `0x1B8CB3D9` (not a CRC32 or FNV of the name), creator `0xB0D750` (allocates `0x10C` bytes), constructor `0xB0A0E0`.

### Plan interface

`EAI::CPlan` vtable `0xF60D6C`, 13 methods; `CPlanPlaceWorkshop` (`0xF5ECCC`) adds two. Player at `+0x14`, time at `+0x18`. "Confirmed" was shown in lab matches or by code; the rest are working interpretations.

| Entry | Base behaviour | Meaning |
| --- | --- | --- |
| 0 | per class | destructor |
| 1 | constant (`0x9F888B49` for `CPlan`) | class identifier |
| 2 | returns 0, two arguments | type query |
| 3 | writes `PlayerID` through the visitor | save and load |
| 4 | returns 1 | serialization version |
| 5 | returns 1 | state check |
| 6 | empty | event hook |
| 7 | returns 0 | busy or finished |
| 8 | uses the time value | scheduling |
| 9 | empty | release; `CPlanUseConsumer` resets its offer here |
| 10 | per class | validity as float (confirmed) |
| 11 | empty, one argument | load the XML configuration (confirmed) |
| 12 | per class, one argument | execute, returns a status code 1 or 2 |

The plan list writer `0xAF5B10` calls the save visitor at offsets `0x0C` and `0x10` around the `PlanList` array.

### Lab classes

`native/gold_ai_extensions.h`, built only with `build_gold.ps1 -GoldBotLab`, redirects the three factory methods. Up to 64 lab classes:

| Class name | Use | Strategy of `build_kingfredo.py` |
| --- | --- | --- |
| `EAI::CPlanKingfredoNoop` | proves that a new class is created and evaluated | `native-noop` |
| `EAI::CPlanKingfredoProbe_<Variable>` | counts how often a variable is above a threshold; `KINGFREDO_PROBE_SET=fine` builds 32 thresholds | `variable-probe` |
| `EAI::CPlanKingfredoSurplus_<reserve>` | a `CPlanUseConsumer` that is valid only while the stock of `SurplusGood` is above the reserve | `native-surplus` |

The surplus plan ran without a fault but did not sell: the original plan picks an offer that produces the wanted good, and that offer need not consume the surplus. It needs the layout of an offer (inputs, output, identifier), which is still unknown.

| Gold address | Use |
| --- | --- |
| `[0x10F8354] + 0x74` | entity table |
| `[0x10F8354] + 0x150`, method `0x16C` | set an offer directly in the simulation (building, offer, flag); the way an AI plan must use |
| `0xF39614`, size `0x14` | network event behind Lua `GUI.SetProductionOffer`; a plan must **not** use it, because every client would send it |
| `[0x10F8404] + 0x16E0`, method `8` | statistics: count of a good (good, player, 0, round offset), unsigned |
| `[0x10F835C] + 0x188` | goods table; XML nodes are read through node vtable `+0x60` |
| `0x480500` | Lua `Profiles_ConsumerBldg.GetOffers` |

### Rules for a class that may ship

It needs its own name and identifier, a creator, the full vtable, and save and load of its state (otherwise resumed multiplayer matches diverge). It may read only simulation state that is equal on every client and must act through the AI's own path. Open: entries 5 and 8, the analyzer interface, the offer layout, and the mapping for both History builds.

## Stale entity crash

A game logic function (Gold RVA `0x520130`) walks a list, looks up each entry's entity and reads through the result even when the entity no longer exists. Seen as access violation `0xC0000005` in long AI matches, also with offset `0x520421`. The guard (two two-byte jumps in `gold_ai_extensions.h` that skip such entries) exists **only in the Gold bot lab adapter**, not in any release adapter. A crash at these offsets in a player's report is this fault.

## NEO Logistics

An optional transport order for both History editions and mixed rooms, off by default. The host chooses it in the map setup; changing the map resets the choice; it is fixed for the match and starts with a fresh world at turn 0 or 1.

### What it changes

| Part | Rule |
| --- | --- |
| Order | requests are served by their creation turn (FIFO); equal turns keep the native order |
| Individual priorities | those set by a player or the AI stay effective, inherited through the parent chain; automatic initialization does not count |
| Group priorities | disabled; panels stay visible, drag controls are off, reorder commands are suppressed |
| Warehouse handoff | among intermediate warehouses that passed all native checks, the shortest total road distance wins; ties by entity handle |
| Workshop pickup | a production task with unfinished inputs can no longer block the pickup of those inputs |
| Unchanged | production scheduling, detailed carrier movement, choice of the source warehouse, existing cargo |

With NEO off the hooks resume the native comparator. Even then every player in a room needs the same protocol revision.

**Why FIFO without groups.** The native scheduler prefers a younger request when its production root is older. The same recorded match, four runs, turns 60,000 to 110,000 (three workshops, one player):

| Measurement | Native | FIFO with group priorities | FIFO without |
| --- | ---: | ---: | ---: |
| Worker time waiting for goods | 75.50 % | 72.26 % | 50.08 % |
| Mean age of pending requests (minutes) | 15.85 | 7.00 | 3.91 |
| Oldest pending request (minutes) | 51.81 | 30.44 | 24.43 |
| Goods produced, 80 one-minute buckets | 2664 | 2677 | 2989 (+12.20 %) |

One scenario with the laboratory build, not a promise for every map.

### Revisions

The room compares the wire revision; saves use their own payload version.

| Wire | Adds |
| --- | --- |
| NEO3 | host choice and saved priorities in the start data |
| NEO4 | distance handoff |
| NEO5 | workshop pickup fix |
| NEO6 (up to rc4.22) | read-only road handoffs and deterministic consumer preselection |
| NEO7 (`native/neo_logistics_wire.inc`) | scarce goods go to the workyard that lacks least (`native/neo_scarce_goods.h`) |

Mixed Gold/History rooms agree through `native/crossplay_neo_agreement.h`: magic `S7NEOA\0\1`, 152-byte frame, feature bits Fifo 1, Intent 2, Distance 4, Pickup 8, PriorityCommands 16 (needs Intent), ScarceGoods 32.

### Saved state

- Key `weplay_neo_logistics_v1` in the save's Lua cache: enabled flag and the individual priorities (task handle, creation turn, intent), at most 65,536 entries. NEO1 payloads hold the replay turn, NEO2 also the logic turn, which is one lower.
- The multiplayer load path does not provide that Lua cache. Resume therefore reads `SaveGameCache.s7` and `SavegameInfo.xml` from the selected numbered save itself, checks directory CRC, gzip CRC and sizes, and parses the small data grammar **without executing Lua**. The producer's compressed-CRC field is stale and is not used.
- A missing cache is an error; an empty priority list is never invented.

### Native sites

| Site | Ubisoft | Steam |
| --- | --- | --- |
| Consumer sort | `0x7A28E0` | `0x7A26B0` |
| Consumer compare | `0x78F380` | `0x78F150` |
| Consumer preselection | `0x78FF2A` | `0x78FCFA` |

| Ubisoft site | Role |
| --- | --- |
| `0x7A7B10`, `0x7A7020`, `0x7A74D0` | offer selector, available stock search, reservation search |
| `0x99FC60`, `0x6F0310`, `0x99F380` | shared path search, edge cost (distance / speed / edge class), heuristic (also uses speed) |
| `0x79EAD0`, `0x79ED92` | handoff selector (cached per source/destination pair), its comparator (native: shortest first leg) |
| `0x787BB0` | route query used for both legs |

Low-resolution street graph, 16-byte adjacency record: byte 0 first detailed neighbour, 4 street handle, 8 **compressed successor**, 12 accumulated length. Taking byte 0 as the successor makes reachable targets look unreachable. Native searches convert detailed nodes, so a reader must not call them in a running match.

Why only the handoff was changed: the edge callback alone is not enough, since heuristic, offer comparison, carrier routing and handoffs must use the same objective. In the measured case the route 21,416.890 became 18,829.788 (12.1 % shorter) and one book delivery arrived 66 turns earlier; another did not change. A shorter road can still take longer on slow streets.

**Pickup deadlock, how to recognise it:** a workshop's inputs lie ready at the warehouse, the worker cycles between idle and pickup, and a production task is in native state 4 while its input request is unfinished. Production waits for the input and the pickup waits for the task. The fix clears only the temporary selector result; work resumed after 97 turns, against none in 1,500. How the saved state became inconsistent is not known.

### Build and test

```powershell
./native/build.ps1 -OutputDirectory work/neo-candidate -NeoLogistics -MaximumPhysicalCores 2
python tools/neo-logistics/test_runtime.py
python tools/neo-logistics/verify_interface.py <prepared Interface.bba>
python tools/neo-logistics/probe_interface.py <prepared Interface.bba> work/neo-probe.bba   # --off for the control
```

- `-MaximumPhysicalCores` accepts 2 or 4 (default 4). Add `-LocalPairLab` for the isolated two-client lab, `-ResumeCatchup` for resumed worlds; both give the `neo_*_tests.exe`.
- `-NeoFifoLab` is the older comparison build: excludes `-NeoLogistics`, needs `-LocalPairLab`, controlled by `S7_NEO_FIFO_ENABLE` and `S7_NEO_FIFO_GROUPS`, acts from turn 58,000 and does not support saves.
- Extra `pcall` wrappers around engine lifecycle calls in a test driver stop world creation. It looks like a hang in DXVK, but is not a graphics fault.
- Two clients on a separate inactive Windows desktop stall in DXVK presentation. Use the normal desktop with windows that do not take the focus.

Open: a general gain in speed on other maps, nearest-source selection, and individual priority buttons checked by a human in the game.

## Logistics priority crash

Long matches in History ended with a read through a null pointer in a logistics query on both clients at once; no desync. The query looks up a transfer's priority by slot and generation. If the slot is outside the table or the generation is old, the original sets the result to null and calls through it.

The fix redirects those two rejection branches to the query's own "next entry" loop. A ten-byte guard covers the destination; unknown executables are refused. Tests: `native/logistics_priority_tests.cpp`. The unchanged recording of the crashed match played through with all 17,987 shared checksums equal. A replay that starts from an autosave made during a replay does not reproduce the original random state; always replay from the beginning.
