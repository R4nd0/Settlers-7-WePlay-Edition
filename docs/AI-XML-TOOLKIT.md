# AI XML toolkit

The AI of the Settlers 7 opponents runs in the native `EAI` module of
`Settlers7R.exe`. The XML under `Shr.bba` → `Config/AI/` does not contain the
intelligence itself; it configures a fixed set of native building blocks. This
page lists those blocks so that new strategies, such as
[Kingfredo](KINGFREDO.md), can be written in XML alone. XML changes run on
every client in the same deterministic way as the original opponents, so they
also work in multiplayer games, provided every player has the same files. Lua
policies cannot do that (see [Kingfredo's lab policies](KINGFREDO.md)).

[xml_inventory.py](../tools/ai-modding/xml_inventory.py) produces the inventory
below from a local `Shr.bba`. It prints names, keys and counts only. The
numbers here come from the Gold archive. Ubisoft and Steam History contain the
same 185 AI files (see [Modding AI opponents](MODDING-AI.md)).

```powershell
python tools/ai-modding/xml_inventory.py work/my-gold-copy/Data/Base/BBA/Shr.bba --json work/ai-inventory.json
```

## How the AI decides

The AI has three layers:

1. **Analyzers** (`Functors.xml`, type `CAnalyze…`) read the game state and
   publish named variables such as `PopulationDiff` or `MilitaryLvlDiff`.
2. **Goals** (`Goals/*.xml`) turn variables into a need between 0 and 1. A
   goal declares fuzzy variables with sets, combines them with rules, and names
   the resulting `DecisionVariable`. `Policy` (`Low`, `Normal`, `High`) and
   `MinValidity` decide whether the goal acts.
3. **Plans** (`EAI::CPlan…` inside a goal's `PlanList`) carry out the action,
   often with a **placement helper** (`EAI::CPlacementHelper…`) that chooses
   the site.

`Preferences.xml` holds weights and stock targets that analyzers and plans
read. A strategy folder (for example `Kingfredo/`) is combined with `Shared/`.
Each opponent's Lua profile selects its folder.

## Goal grammar

| Element | Values seen |
| --- | --- |
| `Config type` | `Standard` (124 goals) |
| `Config` children | `Policy`, `MinValidity`, `DecisionVariable`, `RuleSet`, `Good` (goods goals) |
| `Policy` | `High` (28), `Normal` (61), `Low` (14) |
| `FLV` / `Set` | `Name`, `Type`, `MinBound`, `Peak`, `MaxBound`. Type 1 is a triangle, 2 a left shoulder, 3 a right shoulder. |
| Rule terms | `CFuzzySetProxy` (a set, written `Variable\\Set`), `CFuzzyOperatorAND`, `CFuzzyOperatorOR`, `CFuzzyHedgeVery`, `CFuzzyHedgeFairly` |
| `DecisionVariable` | a fuzzy variable of the goal, or `DefaultONE` (always 1) |

A goal that uses `DefaultONE` is always fully valid; only its `Policy` and
the plan's own checks limit it.

## Analyzers

36 analyzer types appear in the XML; most need no configuration. Keys in the
right column are those the XML sets.

| Analyzer | XML keys | Publishes (known) |
| --- | --- | --- |
| `CAnalyzePopulation` | `Variable` | `PopulationDiff` (free places) |
| `CAnalyzeMilitaryLvl` | `Variable`, `Producer`, `SettlerList` (unit, level) | `MilitaryLvlDiff` |
| `CAnalyzeTradeBoard` | `Variable`, `VPVariable` | `TradeLvlDiff`, `VPRatio` |
| `CAnalyzeTechnologies` | `Variable` | `ChurchUpgradeNeed` |
| `CAnalyzeStorehouseEfficiency` | `Variable`, `MinEfficiency` | `StorehouseUpgradeNeed` |
| `CAnalyzeGathererResources` | `Variable`, `GathererInfos` | `IneficientGatherer` |
| `CAnalyzeExpansionNeed` | `VariableName`, `ResourceList` | `MilitaryExpansionNeed` |
| `CAnalyzeWorkshops` | `LowestMineRatio`, `HighestMineRatio` | mine ratios |
| `CAnalyzeConstructors` | `Group` | `ConstructorCount`, `ConstructorRatio` |
| `CAnalyzeForesterNeed` | `Good`, `MinTrees`, `WorkshopGroup` | forester need |
| `CAnalyzeGenerals` | `Aggressive`, `AttackMode` | general behaviour |
| `CAnalyzeLogisticPanel` | `ConstructionPref`, `SciencePref`, `TradePref`, `WarfarePref` | branch weights |
| `CAnalyzeSectorThreat` | `CheckIntervall` (also accepts `MaxThreatDist`, `Level`) | sector threat |
| `CAnalyzeSectorDefense` | none | `MilitaryDefendNeed` (name from the executable) |
| `CAnalyzeSectorConquerValue`, `CAnalyzeVPStatus` | `VPRatio` | victory point values |
| `CAnalyzeStartGame` | `BoostList`, `InhibitRestValue` | opening boosts |
| `CAnalyzeResources`, `CAnalyzeSectorResources` | `ResourceList`, `MapConfig` | resource maps |
| `CAnalyzeBuildings`, `CAnalyzeStreetGraph` | `MapConfig` | building and street maps |

Analyzers without configuration: `CAnalyzeAlwaysProduction`,
`CAnalyzeAreasOfInterest`, `CAnalyzeBuildingSites`, `CAnalyzeCultureSlotBlocking`,
`CAnalyzeGoodValue`, `CAnalyzeProdConsRate`, `CAnalyzeResourceValue`,
`CAnalyzeSectorBuildings`, `CAnalyzeSectorMilitary`, `CAnalyzeSectorVP`,
`CAnalyzeSettlerProduction`, `CAnalyzeStatisticVP`, `CAnalyzeStockRequest`,
`CAnalyzeStreetConnections` and `CAnalyzeUpgradableStreets`. Some of them
publish the fuzzy inputs that goals use, such as `NoviceProduction`,
`MerchantProduction`, `StrongholdCount`, `StoneProduction`, `StoneRequests`
and `StoneStock`. The
[native reference](AI-NATIVE-REFERENCE.md) lists what each analyzer calculates and
from which formula.

The executable contains three more analyzers that no original XML uses:
`CAnalyzeCulture`, `CAnalyzeGoodOpportunities` and
`CAnalyzeSettlerOpportunities`. Near the analyzer code it also names
configuration identifiers that the XML never sets, among them
`OwnMilitaryValueVarID`, `EnemyMilitaryValueVarID`, `TradePostNeedID`,
`ExpansionNeedID`, `DefCountID`, `NeedCountID` and `MaxThreadSector`. They
are candidates for further variables, for example own and enemy military value
as separate inputs. Their behaviour is unverified.

## Goals' variables

Decision variables in the original XML: `BranchOfficeNeed`,
`BranchOfficeUpgrade`, `BreadNeed`, `ChurchNeed`, `ChurchUpgradeNeed`,
`ConstructorNeed`, `CultureNeed`, `DefaultONE` (43 goals), `ForesterNeed`,
`IneficientGatherer`, `PopulationNeed`, `StorehouseNeed`,
`StorehouseUpgradeNeed`, `StrongholdNeed`, `StrongholdUpgrade`,
`SwitchOffGeologist` and `SwitchOnGeologist`.

Fuzzy input variables: `BakeryCount`, `BranchOfficeCount`, `ChurchCount`,
`ConstructorCount`, `ConstructorRatio`, `EnemyVPNeed`, `ForesterCount`,
`HighestMineRatio`, `InefficientWoodcutterCount`, `LowestMineRatio`,
`MaxStorehouseDistance`, `MerchantProduction`, `MilitaryLvlDiff`, `MyVPNeed`,
`NoviceProduction`, `PopulationDiff`, `StoneProduction`, `StoneRequests`,
`StoneStock`, `StrongholdCount`, `TradeLvlDiff` and `WindmillCount`.

## Plans

26 plan types appear in the XML:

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
| `CPlanToggleAlwaysProduction` | `Group`, `ToggleOn` | switch workshops to continuous production |
| `CPlanToggleMinerMode` | `ToggleGeologistOn` | switch miners and geologists |
| `CPlanSwitchToGeologist` | `GathererGroup` | send a geologist |
| `CPlanKockDownGatherer` | `GathererGroup` | demolish inefficient gatherers |
| `CPlanFoodBoost` | `CheckIntervall`, `FoodBoostData` | assign plain or fancy food |
| `CPlanPlaceCultureObject`, `CPlanPlaceDoodad` | `PlacementHelper` | ornaments |
| `CPlanConnectBuildings` | none | connect buildings by road |
| `CPlanUseReward` | none | use rewards |

Commented-out original XML also shows `CPlanModifyVariable` (`SourceVariable`,
`TargetVariable`) and `CPlanRaise` (`Group`). The executable additionally
contains `CPlanCombination`, `CPlanTrainClerics`, `CPlanFullfillQuest`,
`CPlanPlaceObject`, `CPlanGeneralFSM` and several `CPlanVPStatistic…` plans.
`CPlanModifyVariable` and `CPlanCombination` would allow goals to raise other
goals' variables and to chain plans, a form of state across goals. None of
these has been tried yet.

Placement helpers: `Consumer`, `Refiner`, `Gatherer`, `GrainBarn`, `Forester`,
`Population`, `Storehouse`, `Constructor`, `CultureObject` and `Ornamental`.
Most accept `Group`, `CheckConstructor`, `CheckSpace` and `MapConfigs`.

## Preferences

`Preferences.xml` sets 110 variables. They fall into these groups:

- branch weights: `ConstructionPref`, `WarfarePref`, `SciencePref`,
  `TradePref`, `SuperiorityPref`;
- stock targets `…PrefStock` and good values `…PrefValue` for every good;
- prestige choices `…BPPrefValue` (for example `FortificationUpgradeBPPrefValue`);
- technology choices `…PrefValue` (for example `OrnamentationPrefValue`);
- unit and cleric weights (`PikemanPrefValue`, `NovicePrefValue`, …);
- resource values `…ResourcePrefValue`.

The branch weights act relative to each other. In lab matches, Kingfredo with
science 2.75 and warfare 1.3 trained far fewer soldiers than King Balderus with
the shared weights (warfare 1.25, science 0.2, trade 0.5).

## What XML can and cannot express

| Behaviour | XML | Notes |
| --- | --- | --- |
| Weights, stock targets, priorities, unit mix | yes | `Preferences.xml`, `UnitTrainingPlans` |
| New decisions from existing variables | yes | fuzzy rules, e.g. train or upgrade when `MilitaryLvlDiff` is low |
| Half of the mines prospecting | yes | geologist goals with `LowestMineRatio`/`HighestMineRatio` |
| Defence only under threat | partly | `CAnalyzeSectorThreat` with `MaxThreatDist`; `MilitaryDefendNeed` untested |
| Selling surplus goods | no | no plan sells goods; `CPlanUseConsumer` only produces a needed good |
| Own perception or new actions | no | needs native analyzers or plans |

New native analyzers or plans would have to be added to the AI factory in the
WePlay adapter for all three editions. They would only read simulation state and
act through the AI's normal command path, so they would stay deterministic in
multiplayer games. That is a larger project and needs a study of the factory first.
