# Kingfredo

Kingfredo is an experimental skirmish opponent with a separate strategy and
**Hard** as the default difficulty. His strategy keeps the original aggressive
generals and victory-point analysis. He uses the existing Grimhold castle and
has his own portrait for the opponent selector and player displays.

The [economy research and test priorities](KINGFREDO-ECONOMY.md) describe
the production chains and the next balance comparisons.

The **competitive** build gives research and expeditions `High` policy and
keeps the original plan eligibility rules. It keeps the increased science,
trade and church preferences of the first build. It also raises warfare
logistics from `0.75` to `1.25`, encourages stronghold upgrades, and targets
14 planks and 14 stone as building reserves. These settings are intended to
support research and trade while contesting victory-point sectors. The first
build remains available as **balanced**, with `Normal` policy for research
and expeditions and the original military and reserve weights.

## Research, trade and combat

The default **research-first** strategy weights research, trade and warfare
at `2.75`, `1.55` and `0.85`, respectively. The opening rules allow the
church immediately, enable the branch office and trade expeditions once
novice production is available, and enable stronghold construction once
merchant production is available. The earlier build inherited a stronghold
requirement for the branch office and a merchant production requirement for
the church. Those rules explain the opening observed in the Gold bot test.

Church construction, church upgrades and research have `High` policy.
Cleric dispatch to quests stays at `Low`, and trade expeditions have
`Normal` policy. Ornamentation grants 10 extra prestige points and has
the highest explicit technology preference at `6.0`. The separate Victory
Point technology has preference `3.0`. Research still requires accessible
nodes and available clerics. Trade can begin while Ornamentation is in
progress, and existing units use the stock general logic.

The optional **novice-supply** variant adds stock targets of five beer and
ten plain food to **research-first**, enough supplies to train five novices.
Select it with `--strategy novice-supply`. The stock targets guide the AI's
production planning while the supplies remain available to the economy.

## Housing and builders

The default strategy adds a high-priority residence goal that already weighs
housing strongly at 24 free population slots. Its placement plan waits for
the current residence to finish. The original shared housing goal and the
normal residence upgrade plan are also available.

The optional `--strategy smaller-housing-buffer` build applies the novice
stock targets and gives the high-priority housing goal a smaller buffer.
Its high-need curve peaks at 12 free places and its very-high-need curve
peaks at eight. The placement plan still waits for the current house to
finish. The stock residence goal also contributes to the decision.

The optional `--strategy economy` build targets 24 planks, 22 stone
and 16 wood. Its stone goal retains the stock quarry placement plan and
can switch an existing stonecutter to continuous production. The stock
sawmill goal already supports continuous production. These are stock
targets and placement priorities. Site eligibility, supplies and the
engine's construction queue determine when a plan can run.

The Constructor prestige reward has preference `1.0` and its Residence
Upgrade follow-up has preference `0.95`. Below three builders, a separate
high-priority goal calls the original construction-yard upgrade and placement
plans without requiring a low workload ratio. Once there are three builders,
its remaining rules use the game's workload signal. Resources, space and
blueprint requirements still govern construction.

Kingfredo won the 10× Gold growth test on Grassland Mesa, according to the
player observing the result screen. Across 103 native population samples,
Kingfredo never reached the cap. After the opening sample, at least 12
places were free in every observation. The cap peaked at 279, and the
last sample recorded 231 of 274 places used. The client exited normally.
The actual builder count remains unmeasured.

## Fishing grounds

The optional `--strategy fishing` build combines the smaller housing buffer
with a Kingfredo-specific plain-food goal. It puts the fisher's hut first in
the plan list and uses the original gatherer placement helper to select a
workshop location near a usable fishing ground. It requests one hut per plan
and keeps the other plain-food plans, including bakeries, available.

## Sausage production

Both **research-first** and **sausage** target 12 sausages and three units of
raw meat. The additional food-boost goal checks
every 150 simulation turns and gives better food first to the butcher and
hunter, then to the toolmaker, weaponsmith and mint. All of these priorities
apply only to Kingfredo.

The `economy` build includes pig farms in food boosting, between hunters
and toolmakers. Its animal-production goal proposes a group of three
pig farms and retains the hunting plan for other suitable locations.
The placement helper selects farm slots. Exclusive pig-farm attachments
require a placement constraint that has yet to be verified.

With better food, a hunter consumes one sausage and supplies three units of
raw meat. Three butcher runs turn that meat and three more sausages into six
sausages. The chain produces a net surplus of two per hunter cycle when both
workshops are supplied. The stock target encourages the AI to rebuild the
reserve as workshops spend it. The native food allocator can draw below the
target, so 12 is a planning target.

## Depleted mines

The **research-first** strategy raises the prestige preferences for Street
Upgrade and its child reward Geologist. Its additional high-priority goal
uses the original low-deposit rules to switch miners into prospecting. The
original return-to-mining rules and resource discovery chances apply.

The offline bot-match prototype also checks a quota separately for coal,
iron and gold. It targets half the staffed mines, rounded up, and switches
only mines that report missing resources. Its commands are scoped to the
locally selected Kingfredo AI. The archive strategy uses the engine's normal
mine selector.

## Frontier defence

The `frontier-defence` build is intended for the offline four-bot match
launcher, which installs its Lua policy. The policy checks road-linked
sector ownership from each Kingfredo camp. Enemy territory one or two
steps away enables camp upgrades and an eligible cleric garrison quest.
The policy compares the weighted current troop counts of nearby opponents
with Kingfredo's count and can queue an available stronghold unit when
he falls behind. The Lua fixture verifies the distance and identity checks.

In the November 29 Gold test on Grassland Mesa, four Hard bots played at
10× with Windows Direct3D 9. The in-game notifications showed a completed
piggery, Geology research, a sector captured by Kingfredo, and trained
pikemen and musketeers. Kingfredo lost his castle at 1:13:19 of game time.
The last population sample before that event was 103 of 169. The exact
trigger for the recruitment, the use of the two-sector defence policy,
and the placement of a fisher's hut remain unverified in this run.
The other bots continued after Kingfredo's defeat. At simulation turn
136832 the Gold client exited with access violation `0xC0000005`.
Windows reported `Settlers7R.exe` at offset `0x520421`. The original
archives, DXVK and shared profiles were verified after cleanup. The
updated save in the isolated test profile was kept.

## What limits the original AI

The original Gold and Ubisoft History executables have two separate difficulty
mechanisms. One AI update routine uses six times its normal interval on Easy
and the same interval on Normal and Hard. Its Hard-only branch calls the
original `AICheatReward` after more than 1,800 simulation turns have elapsed
since the recorded reward time. The reward profile includes actual goods
prizes. The offline inspection establishes the branch and the prize list.
Which prizes reach a particular player remains a runtime question.

Strategy settings apply independently of those difficulty rules. Marielle,
Rupert and Ramirez use strategy folders with `Aggressive=false`. The strategy
shared by Ludowig and Emilia enables aggressive generals and sets both
research and expedition plans to `Low`. Kingfredo uses the ordinary Hard
rules and competes through his own strategy settings.

## Build and play on Windows

Install [S7Packer 1.2](../tools/s7packer/README.md) and use a prepared WePlay
test copy under `work/` with its own profile. Run the following from the
repository root in a terminal. For Gold, use the copy's `Data/Base/BBA` folder.

```powershell
python tools/ai-modding/build_kingfredo.py work/my-test-copy/Base/BBA outputs/Kingfredo
python tools/ai-modding/play_kingfredo.py work/my-test-copy outputs/Kingfredo work/kingfredo-run-01
```

Use `--strategy sausage` to compare the food changes by themselves,
`--strategy competitive` for the earlier competitive strategy or
`--strategy balanced` for the first strategy. Use a separate output directory
for each build.

Press a key when S7Packer finishes. The build generates a matched pair of
`Shr.bba` and `Interface.bba` from the selected copy. `Shr.bba` contains the
original [Kingfredo portrait texture](../assets/modding/kingfredo_portrait.png).
`Interface.bba` registers portrait index 22 and its three display sizes.
The test launcher
checks that they belong to that copy, keeps its regular startup and profile
guards, and restores the original archives after the game closes. Use **Solo**
and start a fresh skirmish. Select **Kingfredo** in the opponent chooser.
The test uses the game's solo path with the copy's existing Windows network
isolation. The regular WePlay launcher verifies its original archive inventory.

If the test launcher itself is interrupted, close S7 and re-run its command
with `--recover` to restore the archives from that case's backups. The
archives contain data derived from the local game, so distribute the builder
and profile changes as source.

The archive build verifies every existing file in `Shr.bba`, the 16 files in
the research-first strategy, and the portrait texture. The matching Lua scripts
use the stock Ludowig portrait as a fallback if the texture is unavailable.

The isolated Gold test loaded Grassland Mesa with Kingfredo, Field Marshal
Ludowig, Princess Zoe and King Balderus on separate teams. In the portrait
build, the new artwork appeared in the in-game rankings and leader banner.
Kingfredo took the Ascetic victory point in that run. The portrait check
ended normally and restored the original archives and shared profile state.

The revised opening build completed a Gold match on Grassland Mesa with
the native turn duration measured at 10 ms. The end screen showed Ludowig
first with six victory points, Kingfredo second with three, Balderus third
with one and Zoe fourth with zero. The weighted cleric total was 78 for
Kingfredo and eight for Ludowig. This statistic measures cleric production.
The actual research order and completion of Ornamentation still need to
be observed, as do the sausage stock, workshop assignments and half-mine
policy.
The opponent selector, save compatibility and multiplayer compatibility
remain unverified. Compare strategy strength with all opponents on Hard,
rotating starting positions on the same map and recording the first victory
point, points at fixed turns, and the winner.
