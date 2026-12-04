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
  The base defaults suggest this working layout, still to be confirmed from
  callers:

  | Entry | Base behaviour | Working interpretation |
  | --- | --- | --- |
  | 0 | per class | destructor |
  | 1 | returns a constant (`0x9F888B49` for `CPlan`) | class identifier |
  | 2 | returns 0, two arguments | type query |
  | 3 | writes `PlayerID` through the visitor | save and load |
  | 4 | returns 1 | serialization version |
  | 5 | returns 1 | validity check |
  | 6, 9, 11 | empty | event hooks |
  | 7 | returns 0 | busy or finished check |
  | 8 | uses the plan's time value | scheduling |
  | 10, 12 | per class | execution and configuration |
  [The resumed-workshop correction](MULTIPLAYER-RESUME-WORKSHOP.md) already
  guards the workshop vtable, its constructor and the factory call in multiplayer.
- **Save visitor.** Plans serialize their state through a visitor interface.
  The plan list writer at `0xAF5B10` uses the visitor's methods at offsets `0x0C`
  and `0x10` around a `PlanList` array.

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
the plan's evaluation count shows when the variable is active.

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

1. Identify the meaning of the 15 plan vtable entries and the analyzer
   interface in Gold, using the workshop plan and a simple plan such as
   `CPlanUseReward` as references.
2. Register a plan that does nothing, use it from a lab goal, and confirm through
   `AI.GetGoals` and `AI.GetGoalDetails` that the AI creates and evaluates it.
3. Implement the first useful plan (selling surplus goods through trade offers)
   and the first analyzer (enemy territory within two sectors). Run lab matches
   with telemetry.
4. Map the same factory and interfaces in Ubisoft and Steam History and build the
   classes for all three editions.
5. Test saving and resuming, then a three-edition crossplay match with each
   edition as host, as for the [multiplayer plan](KINGFREDO.md).

Disassembly and instruction dumps stay local and are not committed.
