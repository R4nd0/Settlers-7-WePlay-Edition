# Native AI extensions for Kingfredo

The [AI XML toolkit](AI-XML-TOOLKIT.md) can recombine the game's native
analyzers and plans, but it cannot add new perception or new actions. Kingfredo
needs both, for example a plan that sells surplus goods or an analyzer that
reports enemy territory within two sectors. Lua cannot provide them in
multiplayer games. Native classes registered in the game's own AI factory
would run on every client like the original classes. This page records what
is known about that factory and the steps towards such classes.

## Findings in the Gold executable

The Gold addresses below were read from the verified Gold executable that the
WePlay adapter already pins. Ubisoft and Steam History still need the same
mapping.

- **Class factory.** A global factory singleton (pointer at `0x10E5BC0`,
  created by `0x424EC0`, vtable `0xF266B8`) creates AI objects in two steps.
  The XML loader reads a `Plan`'s `classname` attribute and passes the string
  to vtable offset `0x14` (`0x424E00`), which returns the class identifier.
  Offset `0x10` (`0x424DC0`) then creates the object from the identifier
  through the stored creator's method at offset `0x0C`. Offset `0x18`
  (`0x424D50`) is a second identifier-based method. All three are `stdcall`
  with the factory and one argument.
- **Registration.** Static initializers register each class through the
  factory's method at vtable offset `0x20` (`0x424A00`). It receives a 32-bit
  class identifier, the class's RTTI name (`class EAI::CPlanPlaceWorkshop`; the
  method removes the `class ` prefix) and a creator function. The workshop
  plan uses identifier `0x1B8CB3D9` and creator `0xB0D750`, which allocates
  `0x10C` bytes and calls the constructor `0xB0A0E0`. The identifier is not a
  CRC32, FNV or similar hash of the name. It most likely identifies the class
  in saved games.
- **Plan interface.** The RTTI locates the base class `EAI::CPlan` (vtable
  `0xF60D6C`) with 13 virtual methods. The workshop plan (`0xF5ECCC`) adds two
  more. Comparing `CPlanPlaceWorkshop`, `CPlanUseReward`,
  `CPlanConnectBuildings`, `CPlanUseConsumer` and `CPlanSendExpedition` shows
  that every class replaces entries 0, 1, 3, 4, 10 and 12, all classes share
  entry 2, and entries 5 to 9 and 11 have base defaults that some plans replace.
  Base defaults, overrides and the lab tests give this layout. Entries marked
  *confirmed* were shown in lab matches or by their code; the others are
  corrected in December 2026 from the code that calls them (`CGoal`):

  | Entry | Base behaviour | Meaning |
  | --- | --- | --- |
  | 0 | per class | destructor |
  | 1 | returns a constant (`0x9F888B49` for `CPlan`) | class identifier |
  | 2 | returns 0, two arguments | type query |
  | 3 | writes `PlayerID` through the visitor | save and load |
  | 4 | returns 1 | serialization version |
  | 5 | returns 1 | start of the plan; 2 = cannot start |
  | 6 | empty | reset when the goal ends |
  | 7 | returns 0 | may be aborted when the goal becomes invalid |
  | 8 | builds a text | debug text |
  | 9 | empty | release hook; `CPlanUseConsumer` resets its building's offer here |
  | 10 | per class | validity as a float (*confirmed*) |
  | 11 | empty, one argument | load the XML configuration (*confirmed* in `CPlanUseConsumer`) |
  | 12 | per class, one argument | execution, returns a status code |

  The plan object holds the player at `+0x14` and its validity at `+0x18`. The
  [native reference](AI-NATIVE-REFERENCE.md) describes how goals use the entries.
  [The resumed-workshop correction](MULTIPLAYER-RESUME-WORKSHOP.md) already
  guards the workshop vtable, its constructor and the factory call in multiplayer.
- **Save visitor.** Plans serialize their state through a visitor interface.
  The plan list writer at `0xAF5B10` uses the visitor's methods at offsets `0x0C`
  and `0x10` around a `PlanList` array.

## Victory point goals

Read-only analysis of the Gold executable (December 2026), to find out why
the AIs leave most map victory points unclaimed:

- **One goal per victory point.** The analyzer `CAnalyzeVPStatus` (listed in
  `Shared/Functors.xml`) keeps a `VPToGoalMap` and creates a goal for every
  victory point that is active and not yet held (`0xB71DD0`, goal factory
  `0xB501A0`). The plan depends on the victory point type: upgrade level
  (church upgrade, cathedral) gets `CPlanUpgradeConsumer`, quests (trade posts,
  event locations) get `CPlanFullfillQuest`, statistics get one of the
  `CPlanVPStatistic*` plans. **Sector ownership (town sectors), technology and
  castle domination victory points get no goal.** Those are reached only as
  side effects of expansion and research.
- **Optional goal files.** Before creating the goal the factory looks for
  `VPGoals\<victory point name>.xml` under a path from the player's AI
  configuration (presumably the strategy folder; not yet tested). Its
  `VPGoal/Config/MinValidity` (default 0) and `VPGoal/PlanConfig` (passed to
  the plan's XML loader) override the defaults. No original strategy ships
  such a file.
- **Statistic plans.** `CPlanVPStatisticCulture`, `Population` and `Realm`
  raise `CultureNeed`, `StorehouseUpgradeNeed` and `MilitaryExpansionNeed`.
  `Stock` and `Technologies` need the victory point object that only the
  factory passes to their constructor; `Army` is a stub whose validity is
  always 0 and whose loader requires `MaxDiff`. Placed directly in a strategy
  goal (lab strategy `vp-statistic`, removed again) the `Army` plan stopped
  the game with "Element not found: MaxDiff", and the others would lack their
  victory point. They are not usable from strategy XML.

## First native classes in the lab

[gold_ai_extensions.h](../native/gold_ai_extensions.h), built only into the
Gold bot lab adapter (`build_gold.ps1 -GoldBotLab`), redirects the three
factory methods after checking their original addresses and the
`CPlanUseReward` vtable. Lab class names get their own identifiers. Creating
one builds an original `CPlanUseReward` and gives it a copy of its vtable in
which entry 10 counts its calls, reports them through the lab memory channel
and returns 0, so the plan never acts.

In match 36 Kingfredo's strategy used `EAI::CPlanKingfredoNoop` in an always
valid goal (`--strategy native-noop`). The AI looked up the name, created the
object through offset `0x10` and evaluated it for Kingfredo about every 117
turns (256 evaluations in 30,000 turns at 20×). The game ran normally. This
confirms that entry 10 is the plan's validity and that new plan classes can
be added at runtime.

`EAI::CPlanKingfredoProbe_<Variable>` plans serve the variable probes of the
`variable-probe` strategy. Each probe goal maps its variable onto a validity
and acts only above 0.5, which corresponds to a value of about 1 or more, so
the plan's evaluation count shows when the variable is active. The adapter
accepts any class name that starts with `EAI::CPlanKingfredoProbe_` (up to 64
lab classes), so probes need no adapter change.

Match 37 (20×, Gold, about 88,000 turns) created all eight probe plans. The
counts below are reported in steps of 32 evaluations:

| Variable | Evaluations | Reading |
| --- | --- | --- |
| `EnemyMilitaryValue` | 2,176 | at least 1 throughout |
| `MilitaryValue` | 2,176 | at least 1 throughout |
| `MilitaryDefendNeed` | 2,176 | at least 1 throughout |
| `VPRatio` (control) | 1,856 | mostly at least 1 |
| `TradePostNeed` | 352 | at least 1 at times |
| `MilitaryLvlDiff` (control) | 0 | never 1 or more |
| `SiegeWeaponNeed`, `EnemyAttacking` | 0 | never 1 or more, or not published |

The three identical counts suggest goals that were valid in every evaluation
pass. `TradePostNeed` changes during a match and is a usable input for
Kingfredo's trade decisions. A variable that does not exist cannot be told
apart from one that stays below 1. The next probe should use finer bands for
the three constantly active variables to find their ranges.

### Value ranges

`KINGFREDO_PROBE_SET=fine` builds 32 threshold probes instead: for
`EnemyMilitaryValue`, `MilitaryValue`, `MilitaryDefendNeed` and
`TradePostNeed`, one probe each at 1, 2, 5, 10, 20, 50, 100 and 500. A probe
goal is valid (0.9) above its threshold and invalid (0.1) below it, with a
5 percent transition. The highest threshold that a variable's probes still
pass gives its range. Match 38 (20×, Gold, about 90,000 turns) created all 32
probes. Evaluations above each threshold, reported in steps of 32:

| Variable | ≥1 | ≥2 | ≥5 | ≥10 | ≥20 | ≥50 | ≥100 | ≥500 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `EnemyMilitaryValue` | 1,056 | 1,056 | 1,056 | 1,056 | 1,056 | 1,056 | 64 | 0 |
| `MilitaryValue` | 960 | 960 | 928 | 352 | 1 | 0 | 0 | 0 |
| `MilitaryDefendNeed` | 352 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| `TradePostNeed` | 704 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

`MilitaryValue` stayed mostly between 5 and 20, `EnemyMilitaryValue` between
50 and 100 and briefly above. Kingfredo's own military value was therefore
about a fifth to a tenth of the value he faced. `MilitaryDefendNeed` and
`TradePostNeed` behave like needs between 0 and 1 that reach 1 at times.

These inputs make a military goal in XML possible: for example, raise
Kingfredo's training need when `EnemyMilitaryValue` is high and
`MilitaryValue` is low, and when `MilitaryDefendNeed` approaches 1. The probes
measure only Kingfredo's view, and only one match each.

## Towards a first acting plan

The first acting plan should sell surplus goods through trade offers, which
the original AI cannot do. These findings in Gold prepare it:

- **Execution.** In `CPlanUseReward`, entry 12 takes one argument, calls the
  action (redeeming rewards) and returns a status code (1 or 2). Entry 11 loads
  the plan's XML configuration; `CPlanUseConsumer` reads `ProducedGood` there.
- **Setting an offer as the AI.** `CPlanUseConsumer` looks up its building in
  the entity table (`[0x10F8354] + 0x74`), checks the building's state and
  calls the logic interface at `[0x10F8354] + 0x150`, method offset `0x16C`,
  with the building, the offer and a flag. This acts directly on the
  simulation, without a network event, so it runs identically on every client.
- **The player command is different.** Lua `GUI.SetProductionOffer` builds a
  network event (vtable `0xF39614`, size `0x14`, player at `+8`, building at
  `+0x0C`, offer at `+0x10`) for the local player and queues it. A plan must
  not use it, because every client runs the AI and would send the command once
  each.
- **Reading stock.** Lua `LogicStats.GetGoodCount` calls the statistics
  object at `[0x10F8404] + 0x16E0`, method offset `8` (`thiscall`), with the
  good, the player, 0 and the round offset. The result is an unsigned count,
  which also explains the wrapped values seen in `GetGoodLoss`.
- **Offers of a building type.** Lua `Profiles_ConsumerBldg.GetOffers` is
  implemented at `0x480500` and lists a consumer building profile's offers.

## The surplus plan

`EAI::CPlanKingfredoSurplus_<reserve>` is the first acting lab class. Instead
of rebuilding the offer logic, it builds an original `CPlanUseConsumer` and
gates it:

- Entry 11 loads the original configuration (`ProducedGood`) and then reads
  `SurplusGood` with the same reader call (node vtable `+0x60`, the goods
  table at `[0x10F835C] + 0x188`) that the original uses for `ProducedGood`.
- Entry 10 reads the player's stock of the surplus good through the statistics
  object (`[0x10F8404] + 0x16E0`, vtable `+8`, arguments good, player, 0, 0).
  It returns 0 while the stock is at or below the reserve from the class name,
  and otherwise the original validity, which picks a consumer building whose
  offer produces `ProducedGood`.
- Entry 12 runs the original execution and reports its status codes.

The plan reads simulation state only and sets offers through the AI's own
path, so the same code would behave identically on every client. The
`native-surplus` lab strategy adds one goal per good that Kingfredo hoarded in
revision 3 matches: wood, coal and grain above 150 and stone and iron ore
above 120, each producing coins. Match 47 also had a gold goal above 60;
revision 8 removed it, because gold becomes coins only in the mint. Which offer the original plan
picks still depends on its own choice among the offers producing coins; the
gate does not force the surplus good as the input.

Lab results:

- Match 44 created the six surplus plans, loaded their goods and read
  plausible stocks. It ended at turn 9,500 with an access violation; match 45,
  without surplus plans, ended the same way at turn 50,211.
- The adapter now runs the original validity and execution inside a
  structured exception guard and reports access violations anywhere in the
  process (code, faulting address and return addresses into the executable)
  through the lab channel, then waits seven seconds so the runner reads the
  report. Match 47 ran to Kingfredo's win with no fault.
- In match 47 only the gold plan passed its reserve (60). It was valid with
  1.0 and executed 64 times with status 1, yet gold rose to 282 while coins
  stayed between 1 and 18. The coin offer the original plan picks does not
  consume gold, and gold becomes coins only in the mint. Selling a surplus
  therefore needs the offer whose input is the surplus good, which requires
  the offer layout.

Still open: the native layout of an offer (inputs, output, identifier) and the
exact contract of the entries 5 and 8.

## What a native class needs

A new plan or analyzer would be registered with a new name, a new identifier
that does not collide with the original ones, and a creator in the WePlay
adapter. Its object would implement the same vtable as the original base class:
evaluation, execution, the save and load visitor, and destruction. Its decisions
may read only simulation state that is identical on every client and must issue
commands through the AI's normal command path, so that multiplayer checksums
stay equal. Its state must be saved and restored like the original plans,
otherwise resumed multiplayer games diverge, as with the workshop rotations.

## Steps

1. Identify the meaning of the plan vtable entries and the analyzer
   interface in Gold. Done, see the [native reference](AI-NATIVE-REFERENCE.md).
2. Register a plan that does nothing, use it from a lab goal, and confirm that
   the AI creates and evaluates it. Done in match 36. `AI.GetGoals` returns
   nothing outside the developer panel, so the plan reports through the lab
   memory channel instead.
3. Implement the first useful plan (selling surplus goods through trade offers)
   and the first analyzer (enemy territory within two sectors). Run lab matches
   with telemetry.
4. Map the same factory and interfaces in Ubisoft and Steam History and build the
   classes for all three editions.
5. Test saving and resuming, then a three-edition crossplay match with each
   edition as host, as for the [multiplayer plan](KINGFREDO.md).

Disassembly and instruction dumps stay local and are not committed.
