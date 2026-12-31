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

The [four-bot match](#four-bot-match-in-the-gold-bot-lab) also checks a
quota separately for coal, iron and gold. It targets half the staffed mines, rounded up, and switches
only mines that report missing resources. Its commands are scoped to the
locally selected Kingfredo AI. The archive strategy uses the engine's normal
mine selector.

## Frontier defence

The `frontier-defence` build is intended for the
[four-bot match](#four-bot-match-in-the-gold-bot-lab), which installs its
Lua policy. The policy checks road-linked
sector ownership from each Kingfredo camp. Enemy territory one or two
steps away enables camp upgrades and an eligible cleric garrison quest.
The policy compares the weighted current troop counts of nearby opponents
with Kingfredo's count and can queue an available stronghold unit when
he falls behind. The repository has no automated Lua test for the distance
and identity checks yet.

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

## Four-bot match in the Gold bot lab

The four-bot match plays Kingfredo, Field Marshal Ludowig, Princess Zoe and
King Balderus on Grassland Mesa, all on Hard and each on its own team.
Nobody needs to operate the game. It runs only on Gold, in the network-denied
bot lab client. The lab needs three things under `work/`: a Gold test copy,
a Kingfredo build of that copy, and a bot adapter build. The adapter only
starts inside the AppContainer recorded in its private pin file. There it
confirms that Windows refuses TCP connections to public and private IPv4 and
IPv6 addresses. A plain AppContainer still lets the game connect to a
listener in its own process over loopback, so the adapter does not test that.
Every Gold start also installs the game's in-process offline network guard.
[lab_container.py](../tools/ai-modding/lab_container.py) creates WePlay's own
`WePlay.GoldBotLab` container for the current Windows user. The container has
one custom capability and no network capability. The tool writes the pin and
grants the container access to the lab folders. The runner starts the game
directly in that container. Set it up once, then build the adapter with that
pin:

```powershell
python tools/ai-modding/lab_container.py create work/gold-bot-build
./native/build_gold.ps1 -OutputDirectory work/gold-bot-build -PlatformIndependent -LocalSimulation -GoldBotLab
python tools/ai-modding/lab_container.py grant work/my-gold-copy work/gold-bot-build work/kingfredo-matches
```

`lab_container.py remove` with the same folders revokes the access and deletes
the container. The earlier lab builds pinned the AppContainer of the
controlling Codex session, which
[capture_container_pin.py](../tools/ai-modding/capture_container_pin.py)
still records for that case.

Then build Kingfredo for the same copy and start the match:

```powershell
python tools/ai-modding/build_kingfredo.py work/my-gold-copy/Data/Base/BBA work/kingfredo-builds/research-first
python tools/ai-modding/run_bot_match.py work/my-gold-copy work/gold-bot-build work/kingfredo-builds/research-first work/kingfredo-matches/match-01 --speed 20 --native-renderer
```

[bot_match.py](../tools/ai-modding/bot_match.py) stages the build's archive
pair with an automatic match setup ([match_setup.lua](../tools/ai-modding/match_setup.lua))
and an observer ([observe_match.lua](../tools/ai-modding/observe_match.lua)).
It also adds Kingfredo's offline policies for the strategy recorded in the
build receipt. The half-mine policy ([mine_policy.lua](../tools/ai-modding/mine_policy.lua))
is added to every strategy that has the geologist goal. The
[frontier defence](../tools/ai-modding/frontier_defence.lua) is added only to
`frontier-defence`. These policies act only for an AI named Kingfredo with
portrait 22, and only outside network games. Running `bot_match.py` by itself
stages the archive pair without touching a game copy.

The observer sets the turn duration to 20 ms (5×), 10 ms (10×) or 5 ms (20×).
It goes to 5 ms in two steps, 10 ms first and the target from turn 3. The game's clock (`CReplayManager`, Gold `0x5a24e0`) treats
more than 15 elapsed turns in one frame as a late clock and starts it again at now minus one turn. Until the next turn begins, it
counts with the requested duration but goes back by the old one. From 100 ms straight to 5 ms that is 20 turns, so after one frame
above 75 ms the match stood at turn 1 for ever while the picture went on. This stopped 11 of 31 starts on December 31, 2026, more
often on a busy computer. With the two steps 16 of 16 short starts ran. The same limit means that at 5 ms every frame above 75 ms loses game time, and at 2 ms (50×) every frame
above 30 ms.
At 20×, a complete Grassland Mesa match takes about 5 to 15 minutes. Every
1,000 turns it records a score row with the victory points of all four players.
The retail game gives its Lua no working file output: `G.Game.WriteToFile`
writes nothing, and the `io` library is missing. The observer therefore
keeps its rows in memory ([match_sink.lua](../tools/ai-modding/match_sink.lua)),
and the runner reads them from the game process every three seconds
([lab_channel.py](../tools/ai-modding/lab_channel.py)). After the result, the
game waits 1,200 frames before closing so the runner can read the final rows.

In this game's Lua, `pcall` and `xpcall` do not return. A failure inside one of
them stopped the rest of the menu script, so `startGame` was missing and the
loading screen stayed up. The game world kept running behind it. The match
scripts therefore catch errors with `coroutine.resume`, through
`KingfredoProtect` in `match_sink.lua`, and never use `pcall`. Each module is
built and run under that protection. A failing module only reports its first
error on the `debug` stream (`debug.private.log`) and cannot stop the game. The
observer runs from the game's default systems update and the policies after
the game's own turn update. `startGame` itself is unchanged apart from queuing
the requested turn duration. Wrapping `system.setUpdateFunctions` or the global
`update` function in `core.lua` broke map loading, because the game resumes
that function as a coroutine.

At the end it records the winner reported by the game. Without
`--user-stop`, the client closes after the result. The runner stops it if
no score row arrives for 105 seconds. For research-oriented strategies, the
runner also reads Kingfredo's population and population limit from the Gold
client every 1,000 turns. The case directory receives the scores, the
population samples, a lifecycle log and the result. The runner restores the
copy's archives and verifies its profiles and binaries afterwards. Use
`--native-renderer` for Windows Direct3D 9 instead of DXVK.
To end a running match early, create `stop.request` in its case directory.
The runner then ends the game and restores the copy as usual.

### Economy telemetry and analysis

The runner also records telemetry for all four AIs, unless you pass
`--no-telemetry`. Every 500 turns
[match_telemetry.lua](../tools/ai-modding/match_telemetry.lua) writes each
AI's stock, production and losses for every good, using the counters of the
in-game statistics screen. It also logs every change of a research slot
(started, completed, owner), every change of trade post owner, and the start
of each expedition. It records each AI's military strength with the weighted
soldier count of the statistics screen. It also records the number of military
units, generals, strongholds and camps, and for pikemen, musketeers,
cavaliers, cannons and standard bearers how many are alive and how many have
been trained in total. It records each AI's sector count and every change of
a sector's owner, including the previous owner. The game offers no sector
list, so the telemetry follows road and passage links from every castle and
camp. Sectors that are reachable only otherwise are missing. The case directory
receives this as `telemetry.private.csv`. The telemetry only reads game state.

[analyze_match.py](../tools/ai-modding/analyze_match.py) evaluates one or
more case directories:

```powershell
python tools/ai-modding/analyze_match.py work/kingfredo-matches/match-01 work/kingfredo-matches/match-02 --output work/kingfredo-matches/report.md --json work/kingfredo-matches/report.json
```

For each AI the report shows final and first victory points, the order of
completed research with start and finish turns, and trade posts gained and
lost. It also lists the number of expeditions and, for selected goods, units
produced, production per 1,000 turns, losses and stock every 10,000 turns.
For the military, it shows peak and final weighted strength, the units by
type, and the trained units that are no longer alive. For territory, it
shows the sector count over time and each captured or lost sector with the
other party. The telemetry cannot tell a captured sector from one gained by
other means.
`--goods all` includes every good. With several cases, it ends with a
milestone table for Kingfredo (`--focus` selects another AI), including peak army, peak sector count and
sectors gained and lost. The tests in
[test_analyze_match.py](../tools/ai-modding/test_analyze_match.py) use
synthetic files.

The game keeps production per statistics round. The analysis counts a round
as complete when the stored round count grows or the running value drops.
In matches 20 and 21 the stored round count reached 98 and kept growing. The
game reports technology names such as `Ornamentation`, and the statuses
`Researched` (in progress) and `Assigned` (completed). Sector changes named
the conquering opponent. `GetGoodLoss` sometimes returns wrapped 32-bit
values, and the analysis ignores them. The castle is a fortified camp from the
first sample, so the fortification timing counts only an increase over the
first sample. Wooden wall segments themselves do not appear in the
`Fortification` building count, which stays 0.

Matches 20 and 21 ran completely at 20× with telemetry in the WePlay
container and restored the copy afterwards. In match 21 the game returned to
the menu after the result, so the end row with the winner is missing there.

## Strategy update of December 4

These changes apply to `research-first` and every variant built on it. They
follow observations from lab matches and the community guides on build order,
food boosting, trade, technology and warfare.

- **Defence only under threat.** `FortificationUpgradeBPPrefValue` drops from
  0.7 to 0.2, and the fortification goal gets policy `Low`. A
  `CAnalyzeSectorThreat` functor with `MaxThreatDist` 2 limits threats to
  enemy territory within two sectors. The exact distance unit of
  `MaxThreatDist` is not documented.
- **Housing buffer of about 10 percent.** The housing goal now loses its need
  above about 12 to 16 free places, instead of 24 to 32. It is named
  `Population.xml`, like the shared goal it should replace. Residence upgrades
  have preference 0.8 instead of 0.95.
- **Military.** `WarfarePref` rises from 0.85 to 1.3.
- **Surplus goods.** Stock targets of 12 coins and 12 gold make the AI use
  trade offers that produce coins or gold. The original AI has no plan that
  sells goods, only `CPlanUseConsumer` for goods it needs.
- **Food boosting.** In addition to the butcher, the priorities now include
  the brewery and the goldsmith, then the mint, blacksmith and toolmaker.

`build_kingfredo.py` now runs S7Packer in its own minimized console and closes
it once the archive is complete, so builds no longer wait for a keypress.

The first matches at 20× with telemetry used `research-first-v2` against
Ludowig, Zoe and Balderus on Grassland Mesa. Zoe won match 20 and led match 21
with 12 and 16 completed research projects respectively. Kingfredo completed
only Forced March, Geology and Animal Husbandry. In match 21 he claimed five
neutral sectors by turn 10,022 and six trade posts by turn 44,178. Balderus
then took all of his sectors between turns 45,186 and 56,263. Kingfredo's
weighted army peaked at 22 against Balderus's 71. In match 20 he held 130
coal, 59 gold, 35 fancy food and 35 meat in stock while his army stayed at most
16. The stock opponents use relative weights: Balderus has warfare 1.25 with
science 0.2 and trade 0.5, while Kingfredo has 1.3 against 2.75 and 1.55. The
next comparison should therefore raise warfare relative to science and trade,
and turn idle stock into units or trade.

## Strategy revision 3

Revision 3 shifts weight from science to warfare: `SciencePref` 1.75 (was
2.75) and `WarfarePref` 1.6 (was 1.3), with `TradePref` unchanged at 1.55.
Stock targets of 8 weapons and 20 coins turn idle stock into soldiers. The build
receipt records `strategy_revision`. All changes are XML only, so they apply in
multiplayer games as well.

`run_bot_match.py --no-lab-policies` leaves out the lab-only Lua policies
(half-mine quota and frontier defence), so a lab match shows what a multiplayer
game gets. Earlier matches ran with the mine policy.

Three matches at 20× without lab policies (23 to 25), compared with revision 2
(20, 21) and the November build (22):

| Build | Matches | Kingfredo's points | Peak weighted army | Peak sectors |
| --- | --- | --- | --- | --- |
| November | 22 | 0 | 39 | 5 |
| Revision 2 | 20, 21 | 0, 0 | 16, 22 | 1, 5 |
| Revision 3 | 23, 24, 25 | 0, 3, 1 | 41, 110, 50 | 6, 19, 5 |

In match 24 Kingfredo took 19 sectors and lost one; Zoe won on victory points.
Ludowig won match 25. Kingfredo still completed at most two research projects,
while Zoe completed between 10 and 16. Each build has only one to three
matches, so these are early indications rather than measured averages.

The telemetry now also reads the AI's own view through the game's `AI` debug
interface: military value, threat, defence and conquest value for each of the
player's sectors (`aisector` rows). `AI.GetGoals` returned no goals in lab
matches. The lab variant `variable-probe` adds non-acting probe goals for
variables that the executable names but no original goal reads
(`EnemyMilitaryValue`, `MilitaryValue`, `MilitaryDefendNeed`,
`TradePostNeed`, `SiegeWeaponNeed`, `EnemyAttacking`), with `MilitaryLvlDiff`
and `VPRatio` as controls. Its probe plans are native lab classes, so it needs the
Gold bot lab adapter. [Native AI extensions](KINGFREDO-NATIVE-AI.md) records the
factory, the plan interface, the first native lab classes and the probe results.

## Strategy revision 4

Revision 4 adds `Goals/KingfredoArmament.xml`, a military goal built from the
variables the lab probes measured. Its fuzzy rules raise the goal's
`KingfredoArmamentNeed` when `EnemyMilitaryValue` is high and Kingfredo's
`MilitaryValue` is low or medium, or when `MilitaryDefendNeed` is high, and
lower it when his own value is high. The goal places and runs blacksmiths, raises
the weapon need, uses weapon offers, upgrades the stronghold and trains generals
with original plans only.

Three matches at 20× without lab policies (39 to 41):

| Build | Matches | Kingfredo's points | Peak weighted army | Research done | Trade posts |
| --- | --- | --- | --- | --- | --- |
| Revision 3 | 23, 24, 25 | 0, 3, 1 | 41, 110, 50 | 0, 2, 2 | 4, 7, 2 |
| Revision 4 | 39, 40, 41 | 0, 0, 1 | 33, 31, 84 | 0, 0, 1 | 1, 1, 4 |

Princess Zoe won match 40 on research and Ludowig won match 41. In match 39
Kingfredo took two of Ludowig's sectors, lost two others to Balderus and from
turn 57,774 held none. The armament goal did not help: Kingfredo still fell
behind in research and trade, and he attacked and wore out his army.

## Strategy revision 5

Observations from revision 4 matches, and the cost profiles in the game's
`settlers.lua`, explain the weak research and trade:

- A merchant costs one garment. Kingfredo produced no garments and trained no
  merchants, because his branch office waited for novice production. He sent
  two expeditions per match against 25 to 33 by Ludowig and Zoe, and his first
  trade post came 10,000 to 20,000 turns after Zoe's.
- Expeditions were tied to novice production with normal policy.
- A novice costs one beer and two plain food. Kingfredo's beer stock stayed at
  about one.
- The ornamentation weight of 6.0 pinned research on one technology; Zoe
  researches ten or more with 0.9.
- The fortification goal was always valid, so wooden walls used wood in the
  first minutes without any threat.
- The aggressive attack mode inherited from `MilitaryTradeCleric` sent his army
  into early attacks and left other borders open.

Revision 5 changes, all XML only:

| Area | Revision 4 | Revision 5 |
| --- | --- | --- |
| Branch office | waits for novice production | built at once (rule of `TradeCleric`), policy high |
| Expeditions | decided by `NoviceProduction`, normal policy | always valid, high policy |
| Beer and garment stock targets | 0 | 6 beer, 4 garments |
| `OrnamentationPrefValue` | 6.0 | 1.0 |
| Armament goal policy | high | normal |
| Wooden walls | always valid, low policy | only while `MilitaryDefendNeed` is high (new `Goals/KingfredoFortify.xml`); repairs stay always valid |
| `CAnalyzeGenerals` `Aggressive` | true | false, as in the original non-aggressive profiles (on again in revision 7) |

The telemetry adds `civil` rows (churches, branch offices, novices, brothers,
fathers and the three merchant ranks), and the analysis reports when the first
church, branch office, novice and merchant appeared. The analysis no longer
counts the castle, which is a fortified camp from the start, as an early wall.

Match 42 (revision 5) measured the opening for the first time:

| | Kingfredo | Princess Zoe | Field Marshal Ludowig |
| --- | --- | --- | --- |
| First church | 7,524 | 2,508 | 4,515 |
| First branch office | 9,031 | 503 | 503 |
| First novice | 12,544 | 7,024 | 11,043 |
| Research done | 1 | 6 | 1 |
| Trade posts | 2 | 14 | 29 |

Each technology can be researched by one player only, so research is a race:
Zoe starts at turn 7,524 and takes the early technologies. Kingfredo kept 13
novices and 9 merchants idle from turn 25,000 and never had a brother.

## Strategy revision 6

Church, branch office and stronghold each need the `Consumers` blueprint first
(`buildings.lua` cost profiles). Revisions 3 to 5 weighted the street,
geologist and constructor blueprints at 1.0 as well, so `Consumers` competed
with three others; Zoe has it alone at the top. Brothers need the upgraded
church, which waited behind them too.

| Blueprint weight | Revision 5 | Revision 6 |
| --- | --- | --- |
| `ConsumersBPPrefValue` | 1.0 | 1.0 |
| `StreetUpgradeBPPrefValue` | 1.0 | 0.9 |
| `GeologistBPPrefValue` | 1.0 | 0.9 |
| `ConstructorBPPrefValue` | 1.0 | 0.85 |
| `ChurchUpgradeBPPrefValue` | 0.85 | 0.97 |

## Strategy revision 7

A fully passive Kingfredo (revisions 5 and 6) gives up attacks and counter
attacks. Revision 7 keeps `Aggressive` on, as in `MilitaryTradeCleric`, and
instead restores the high policy of the armament goal, whose rules act only
while his military value is far below his opponents' or a sector needs
defence. The general analysis (`CAnalyzeGenerals`) in the Gold code, read while
building Lady Ute, shows what the two settings do. With `Aggressive` false a
general attacks only sectors whose `MilitaryExpansionNeed` (from
`CAnalyzeExpansionNeed`) is above 0.2; true skips that check. `AttackMode`
selects target owners by bit: 2 human players (cleared when the profile does
not attack humans), 1 an owner type that is probably neutral (read from the
code only) and 4 the other AI players; 0 disables attacks. Defence moves and
counter attacks ignore both settings. Revision 5 was therefore not fully
passive, but attacked only land it needed.

Revision 7 results at 20× without lab policies. Match 44 ended at turn 9,500
and match 45 at turn 50,211 with an access violation and no crash report;
match 47 used an adapter that reports access violations and recorded none.
Matches 44 and 47 also used the native surplus plan.

| Match | Kingfredo's points | Winner | First church | Research done | Trade posts | Peak army | Sectors at the end |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 45 (ended at 50,211) | 2 | none | 1,508 | 5 | 4 | 31 | 0 |
| 46 | 7 | Kingfredo | 1,506 | 11 | 8 | 48 | 12 |
| 47 | 6 | Kingfredo | 1,504 | 16 | 3 | 62 | 7 |

Kingfredo now builds his church about 3,000 turns before his opponents, has
his first novice at turn 2,500 to 3,000 and wins the research race:
ornamentation at about turn 4,500 and victory point technology later. In
matches 46 and 47 he won, the first wins in the lab. His branch office still
comes late (turns 6,017 to 11,539 against 500 for Zoe and Ludowig), and he
held fewer trade posts than Zoe.

In match 47 Kingfredo's gold rose to 282 while he held between 1 and 18
coins. The surplus plan for gold was valid and set coin offers 64 times
without reducing the gold stock (see [native AI](KINGFREDO-NATIVE-AI.md)).

## Strategy revision 8

Gold is only an intermediate good: the mint turns it into coins, and every
unit needs coins (one per pikeman, two per musketeer, ten per standard
bearer). The gold stock target of 12 from revision 3 made Kingfredo mine gold
that piled up while his coins ran short. Revision 8, XML only:

| Area | Revision 7 | Revision 8 |
| --- | --- | --- |
| `GoldPrefStock` | 12 | 0 (default) |
| `CoinPrefStock` | 20 | 30 |
| Coin goal | shared goal, one mint | strategy copy `Goals/GoodCoin.xml`: two mints (`MultiBuild` 2), running constantly as before |
| Mint in food boosting | 15 (after brewery and goldsmith) | 19 (before them) |
| Branch office opening rule | normal need | high need, like the church |

The native `native-surplus` lab strategy no longer has a gold goal.

Match 49 (revision 8) showed that without any gold target Kingfredo mined only
15 gold, so the mints stood idle, and the branch office came at turn 15,056
despite the high need. Revision 9 sets `GoldPrefStock` to 6 and replaces the
branch office placement with Princess Zoe's (`CheckSpace` true, forester map),
which places hers at turn 500.

## Strategy revision 10

Iron smelters get better food while iron is short. `Goals/KingfredoIronBoost.xml`
copies the configuration of the shared iron goal (a standard goal for the good
`Iron`, valid while the iron stock is below its need) and has a single food
boost plan for the group `IronSmelt` (weight 30, checked every 150 turns). The
always-valid food boost goal keeps its own priorities. Whether two food boost
plans combine as intended still has to show in the lab.

## Strategy revision 11

In the first 15 tournament matches with a result (matches 53 to 68, four maps, against the other WePlay AIs)
Kingfredo won once and scored 16 points in 8 matches; Queen Marry X won 5.
On Grassland Mesa Kingfredo builds church and branch office at about turn
1,500, but he sent only 8 to 18 expeditions per match against up to 127 for
Queen Marry X, who held up to 46 trade posts. Her stock targets cover the
higher merchant ranks: a merchant prince costs a garment and jewellery, a
lord also a horse and two wheels. Revision 11 adds stock targets of 6
garments, 3 jewellery, 3 horses and 4 wheels for the merchant ranks, 6 books
and 4 paper for brothers, and 10 coal for mints and musketeers.

## Strategy revision 13: the conqueror

The owner's verdict on revisions 11 and 12: Kingfredo tries too much and
achieves nothing. He had about a dozen goals at high policy (church, church
upgrade, branch office, expeditions, research, armament, food boost,
constructor, geologist, housing, two coin goals, iron boost) and stock targets
for almost every good, so "high" meant nothing and resources went everywhere.
The other WePlay AIs each have a clear focus and won more.

Revision 13 makes Kingfredo a **conqueror with a strong economy**, the new
default strategy `conqueror`:

| Area | Revision 12 | Revision 13 |
| --- | --- | --- |
| Goal weights | warfare 1.6, science 1.75, trade 1.55 | warfare 2.4, science 0.8, trade 0.5 |
| Research | ornamentation 1.0, victory point 3.0 | Drill 2.0, Forced March 1.8, Charge Attack 2.0, Ballistics 2.0, Reinforcement 1.5; ornamentation 0.2, victory point 1.5 |
| Stronghold | waits for merchants, normal policy | at once with high need (original rule), high policy; upgrade blueprint 0.97 |
| Armament goal | stops when ahead | keeps arming while ahead |
| War economy | one smith goal | a second smith goal (`KingfredoSmiths.xml`), two mint goals, weapons 16, coal 16, iron 6 |
| Food boost | butcher and hunter first | mint, smith and iron smelter first, then butcher and hunter |
| Trade | branch office and expeditions at high policy, merchant rank targets | normal policy, no garment or jewellery targets |
| Church | high | high (clerics for the military technologies); church upgrade normal |

The tournament builds Kingfredo with `--strategy conqueror` from match 73.

### Stale entity crash

Matches 44, 45 and 48 ended with an access violation. The lab adapter's fault
report located it: a game logic function (Gold RVA `0x520130`) walks a list,
looks up each entry's entity and a second one, and reads through the lookup
result even when the entity no longer exists. The Gold bot lab adapter now
skips such entries (two two-byte jumps after checking the original bytes).
Release adapters for all editions would need the same change before a
multiplayer game can rely on it.
