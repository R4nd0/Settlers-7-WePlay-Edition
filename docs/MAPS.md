# New multiplayer maps

Goal: new multiplayer maps that ship with the game. The tool is `tools/mapsmith` (Rust). It is made for
agents and scripts: every command prints one JSON object, and there is no window.

- [The maps](#the-maps) · [Decision](#decision) · [What exists already](#what-exists-already) · [Using mapsmith](#using-mapsmith)
- [Recipes](#recipes) · [Making a new map](#making-a-new-map) · [Edits](#edits) · [Rating](#rating)
- [Mirroring](#mirroring) · [File formats](#file-formats) · [Rules a map must keep](#rules-a-map-must-keep) · [Facts for later](#facts-for-later)

## The maps

Six maps, each as a recipe in `tools/mapsmith/recipes/`. The catalogue with titles and descriptions in English and German is
`maps.json` there: `{"maps": [{folder, recipe, players, game, title {EN, DE}, description {EN, DE}}]}`.

| Map | Players | Recommended | Made from | Form |
|---|---|---|---|---|
| `WP_Fifth_Crown` | 5 | FFA | Crushed Mirror | mirror, fifth start in the middle |
| `WP_Sand_Harbour` | 5 | FFA | Sandbeken | mirror, fifth start on the axis |
| `WP_Twin_Coast` | 6 | 3vs3 | Amber Coast | half turn |
| `WP_Two_Mesas` | 6 | 3vs3 | Grassland Mesa | half turn |
| `WP_Four_Volcanoes` | 8 | 4vs4, 2vs2vs2vs2 | Moorach | four quarters |
| `WP_Monastery_Ridge` | 8 | 4vs4, 2vs2vs2vs2 | Drakenau | four quarters |

Teams: the first half of the castle slots is one side. With four pairs these are 1+2, 3+4, 5+6 and 7+8.

## Decision

**A generator, not an editor.** Reasons:

- Nearly everything in a map follows from a few inputs: neighbours, border lines, region lists, castle slots, victory
  points and script numbers can be computed. A person with an editor would have to keep all of that in step by hand.
- Multiplayer maps have to be fair. Symmetry gives that for free, and a program does it exactly.
- The expensive part, hand-made land that looks good, exists 28 times in the shipped maps. It can be reused by the sector.

An editor stays possible later. It would use the same library as the commands.

**Large parts, not single sectors.** A kit of single sectors was planned and dropped. Shipped sectors have free shapes, and rivers,
cliffs and roads run across their borders. Put next to foreign sectors they leave gaps or have to be bent, and the hand-made
look is gone at every border. So a map takes one or two large pieces of shipped maps and repeats them by symmetry. Two pieces meet along
a line that `join.rs` searches: it follows cliffs and empty land and keeps away from camps and roads. Pieces are mirrored and
turned by half a turn, but not by 90°: that would mean encoding all DXT textures anew.

## What exists already

| Source | What it does | Use for us |
|---|---|---|
| The game's own Map Forge | Variants of a shipped map: victory points, resources, start. No new land ([players' view](https://www.mobygames.com/game/45949/the-settlers-7-paths-to-a-kingdom/), [our notes](network/SAVED-GAMES.md)) | none for land |
| [S7Packer](../tools/s7packer/README.md), `tools/lan/bba.py` | Unpack and pack `.bba` | used for packing |
| [S6Packer](https://github.com/Eisenmonoxid/S6Packer), [bbaToolS5](https://github.com/mcb5637/bbaToolS5) | The same for Settlers 6 and 5 | none; other formats |
| [SettlersDev](https://github.com/SettlersDev) | Script and patch tools for Settlers 5 and 6 | none found for Settlers 7 maps |
| Editors of other games with Lua | Lua only starts the match here; land, sectors and objects are the engine's own binary files | none |

No public editor and no description of the Settlers 7 map files was found (searched December 2026).

## Using mapsmith

```
cargo build --release --manifest-path tools/mapsmith/Cargo.toml

mapsmith inspect <map>                               sectors, camps, deposits, neighbours
mapsmith objects <map> <sector>                      everything that stands in a sector
mapsmith check <map>...                              rules below, and an unchanged round trip
mapsmith rate <map>...                               how fair the starts are
mapsmith render <map> <out.png>                      overview picture
mapsmith view <map> <out.png> <layer> [x y cells]    cut-out with a grid; layers: ground, height, slope,
                                                     blocked, owner, deposits, plan
mapsmith survey <map>...                             mirror cuts that work, best first
mapsmith mirror <map> <new map> <x|y> <low|high>     keep one half, mirror it into the other
mapsmith settle <map> <new map> <sector>...          make neutral sectors to starts of further players

mapsmith layout <maps> <players> <seed> <count>      searches layouts, gives recipes with ratings
mapsmith build <recipe> <maps> [<new map>]           builds a recipe; without a target it only reports
mapsmith freeze <recipe> <maps>                      writes the hash of the result into the recipe

python tools/mapsmith/pack.py Maps.bba new-Maps.bba <new map>...
```

`<maps>` is the folder with the unpacked shipped maps. `x y` of `view` is the low corner in cells, `cells` the side.
`build` ends with exit code 0 only if the map keeps all rules and its hash is the one in the recipe. With a wrong hash it writes
nothing, and it does not write into a folder that exists. It needs no network and no Visual C++ runtime, so the players' PCs can
build the maps from their own `Maps.bba`.

For a release build the program with `python tools/mapsmith/build_release.py <folder>`. It links the C runtime in, removes the paths of the
building PC from the program and stops if one is left. The program itself is never committed.

A map is an unpacked folder `Maps/Skirmish/<name>` of `Maps.bba`. Unpacked and new maps belong below `work/`: they contain
game data and are never committed. Names of new maps start with `WP_` and are plain ASCII with less than 32 characters. The recommended
game stands in brackets in the title only.

Tests against the shipped maps need them unpacked; without the variable they pass without checking anything:
`MAPSMITH_MAPS=work/maps/Skirmish cargo test --release --manifest-path tools/mapsmith/Cargo.toml`

## Recipes

A recipe is a JSON file without game data. The same recipe and the same shipped maps give the same bytes on every PC: sine and
cosine come from a library in the program instead of the CPU, and nothing depends on time or on the order of threads.

| Field | Meaning |
|---|---|
| `map`, `players`, `side` | folder name, number of starts, side in cells (a multiple of 128, up to 2048) |
| `sources` | the shipped maps that `build` needs |
| `parts` | one or two placed maps: `source`, `flip` [x, y], `shift` in cells (multiples of 32). The second one has a `seam`: `axis`, `at`, `reach` |
| `symmetry` | `mirror` (with `axis`), `quarter`, `half turn` or `none` |
| `teams` | starts that play together; monasteries are chosen so that all teams have the same way |
| `part_edits`, `edits` | changes by hand before and after the symmetry |
| `quiet` | ground farther than this from every sector keeps only the coarse picture. This halves the texture data in the archive |
| `sha256` | hash over names and contents of all files |

Only the three fairest monasteries stay, because `Global.lua` has three subjects. The others become neutral sectors.
`Info.xml` gets the description text `<map>_MapDescription`, category `Skirmish` and status `DevShow`.

## Making a new map

1. `layout` with about 20 seeds. Take the best ratings, but look at the reason for every deduction: mines and land can be edited, distances hardly.
2. `view … plan` and `view … ground`: one road network, no start in a corner without neighbours, natural lines at the axes.
3. Edits for fairness: land, mines, monasteries. Then `rate` again.
4. A match with an AI on every seat. **Every start must grow.** Pictures and `check` do not show a start on which the AI stands still.
5. A camera tour in the game over all starts and axes, from places a player can reach.
6. `freeze`, and an entry in `maps.json`. The tests build every map of the catalogue and compare its hash.

## Edits

Places are in cells, heights and object sizes in world units. An edit applies to its place and all images of it;
`"once": true` keeps it to one place. An edit that finds nothing is listed under `lost_edits` in the report.

| Edit | Effect |
|---|---|
| `raise` h, `flatten` (`height`), `smooth` times | form of the ground within `radius` |
| `paint` material (`colour`) | ground material and colour |
| `block` true/false | blocked cells |
| `clear` | removes trees, rocks and plants |
| `trees` count (`kind`) | more of the trees that stand around |
| `add`, `remove`, `move` … `to`, `copy` … `to` | objects by name |
| `amount` name `of` n | content of a deposit |
| `road` [points], `link` [a, b], `unroad` | road by points, road between two sectors, remove roads |
| `give` … `to` | land within `radius` goes to the sector at `to` |
| `merge` into, at | two sectors become one |
| `like` model, `neutral` | the sector gets owner, camp and garrison of another one |
| `start` | the sector becomes the start of a further player, with the houses of the nearest shipped start |
| `garrison` {unit: n}, `town` true/false, `points` n | garrison, victory point for holding it, points needed to win |

Mines are called `GoldMine`, `IronMine`, `CoalMine` in edits. `rate` lists those within two steps of every start.

## Rating

`rate` gives numbers per start and a score; 0 is perfect, and most shipped maps stay below 15. A step is one sector border with a road across.

- Level ground in the start sector itself (`own_ground`), and together with its neighbours (`ground`).
- Sectors that a start reaches before the others (`reach`).
- Deposits within two steps; steps to the next start, trading post, monastery and victory point sector.

**The start sector itself matters most.** All shipped maps give a start at least 11,000 level cells. A neutral
sector made into a start often has only 4,000 to 8,000; `give` or `merge` cures that.

`build` also makes the starts equal after all edits: every start gets one road network of its own, and houses that some
start lacks are taken from all. Loose pieces of road are joined, because no army reaches a camp that stands on one and the
AI then gives the sector no value.

## Mirroring

`mirror` keeps the low or high half along x or y and fills the other with its image.

- A sector whose camp stands more than 14 cells inside the kept half exists twice.
- A sector whose camp stands closer to the axis stays one sector across it.
- Land cut off from its camp joins the neighbour with the longest common border. `survey` sorts by this share.
- Castles double: one castle in the kept half gives a map for 2, two give a map for 4. A castle on the axis is refused.
- `Global.lua` knows three monasteries. The three that are fairest for all starts keep a subject.
- Roads across the axis run straight to their own image.
- A slope that meets the axis would form a sharp edge there. The ground within 12 cells of the axis is therefore rounded.

55 of the 112 possible cuts of the 28 shipped maps work. Most others keep fewer than two monasteries.

## File formats

All files lie in `Maps/Skirmish/<name>/`. `.bin.gz` is a name only: they begin with `bin1` and are not compressed.
There is no checksum in them. N is the side in cells (`MapSize`, a multiple of 128); 100 world units are one cell;
there are (N+1)² corner points. mapsmith writes the files marked ✓ back byte for byte.

| File | Content |
|---|---|
| `TerrainData.bin.gz` ✓ | version 8, see below |
| `MapData.bin.gz` ✓ | version 3: 18 lists of objects, in fixed order (`KINDS` in `objects.rs`) |
| `SectorData.xml` ✓ | sector of every corner point, neighbours, owner, border lines |
| `BlockingData.bin.gz` ✓ | version 2: one byte per cell, 1 = blocked |
| `Clutter.bin.gz` ✓ | ground plants per 32×32 cells |
| `Mountains.bin.gz` ✓ | background models: name, scale, rotation, position |
| `Clouds.bin.gz` | cloud models, only copied |
| `Info.xml` | size, description, castles, menu category |
| `MapConfigData.xml` | victory points, garrison per sector, default players |
| `Global.lua`, `Local.lua` | start of the match; `Global.lua` names the monastery sectors |
| `MapTextureAtlas.xml` | up to 36 ground materials of this map, **different on every map** |
| `MapDataSettings.xml` | camera limit and the models to load, different on every map |
| `Minimap.dds` | 1024² DXT1 |

**TerrainData.** Header (16 bytes), ocean flag (1 byte), heights (f32 per corner point), water (8 bytes per corner point: flow
x and y around 127, kind, level, f32 height), four water levels (f32), blend weights in three detail levels, ground colours
in two detail levels and one 2048² picture, four materials per cell. Textures are DXT1 blocks in tiles of 32×32 blocks. A tile
covers 32×32 cells; in the second ground colour level it covers 64×64. The two smaller weight levels hold equal weights
outside their low corner in the shipped maps; new maps get equal weights everywhere.
The picture has one texel per cell; smaller maps use its low corner. The material table has the next power of two as its side.
The size is `33 + 12(N+1)² + 20.5N² + 2 MiB + 4P²`.

- Materials of a cell belong to its corners in the order low x/high y, high/high, high/low, low/low.
- Weights: red belongs to material 2, green to 1, blue to 0, the rest to material 3.
- Blocks of equal weights use an end colour *outside* the valid weights (189, 189, 189). Changing end colours alone breaks
  them, and the wrong material shows on that half. Compare the decoded texels, not the end colours.
- Mirroring therefore swaps materials *and* colour channels, not only positions.

**MapData.** A record holds: version, name, position, rotation in degrees, height, scale, amount, script name, owner, rest.
Roads hold two positions and have no owner. Mirroring turns an object to 360° − r (x) or 180° − r (y).
Script names carry the castle slot (`StartStoreHousePlayer1`) and must follow it.

**Clutter.** Four 32-bit masks per region say which of the up to 128 plant kinds occur; then one list per kind. Positions are in
8 world units, size in 1/256, rotation in degrees.

**SectorData.** Border lines are closed walks around a sector through the cells between inside and outside. The shipped lines
have no common direction. The region lists of the shipped maps are partly stale, so the game cannot depend on them.

## Rules a map must keep

`check` tests these; all complete shipped skirmish maps pass.

- At most 63 sectors. Every sector has exactly one camp inside it, with the same owner as the sector.
- Owner 0: nobody, 1–8: castle slot, 11: monastery, 12: trading post, 13: neutral, 10 and 14–17: special places.
- Every castle in `Info.xml` stands in a starting sector of its slot (`AssignedCastleSlot`).
- Town victory points and monasteries name existing sectors.
- Storehouse and construction yard of a start face a road node: the door points to 270° minus the rotation, the node is 406
  to 659 units away on all shipped maps (castle: 900 to 1,562). On a start whose houses stood farther off the road, the AI
  did not build anything for a whole match. `settle` places houses by this rule and `check`
  tests the distance.
- **The roads of a start sector form one network inside the sector.** Settlers do not use the way through a neutral
  neighbour. Where a start had two or three separate pieces of road, the AI built little or nothing.
- Every start has a tavern if the first one has it; soldiers are hired there.

## More than four players

The shipped maps have at most four castles. The game itself is built for eight.

| Part | Limit | Source |
| --- | --- | --- |
| Map (`CampOwners`) | list without a fixed length; `PlayerSlotCount` is 8 in all 50 shipped maps | map files, code |
| Owner numbers | 1–8 are castle slots; from 10 on they mean special places | map files |
| Player table of the core | 25 entries | code |
| Network session | **8**: creating a session with more slots is refused, the session message has 8 places | code (Gold and Ubisoft) |
| Computer players | **8**: with 10 and 12 castles the match runs offline, but the AIs on seats 9 to 12 never build. The same sectors work on seats 5 to 8 | seen in game |
| Trade board | 5 places for flags. With more players a check fails and the **loading screen never closes** | seen in game |
| Trade board, places | A template may have more places than trade routes: `tutorial` 12 for 10, `tutorial2` 45 for 44 (campaign maps 4 to 9). Every route needs a place, spare places stay unused. Until rc4.23-dev.2 our check in `tools/multiplayer-resume/interface_patch.py` wanted equal numbers and kept the board shut there (Ubisoft and Steam, not Gold) | counted in the game files |
| Loading screen | with 8 players the list covers the tip and the progress bar | seen in game |
| Colours | 6 and grey; players 7 and 8 are both grey | `PlayerColors.xml`, seen in game |
| Lobby | row height is made for up to 5 players; more rows leave the frame | interface script, not seen |
| WePlay rooms | transport 8 seats; about 40 places above it accept 2–4 only | our code |

Choose sectors for `settle` that do not touch another start: two AIs whose new start lay next to an old one were conquered
within 2,500 turns. Let AIs play every new start for some 6,000 turns and compare population and sectors per seat;
pictures and `check` do not show everything.

What has to change for rooms with 5 to 8 seats, and in which order, is in [EIGHT-PLAYERS-PLAN.md](EIGHT-PLAYERS-PLAN.md).

## Facts for later

- One common material table for all maps is possible: they use 34 different materials together, a table has 36 places. `join` merges the tables of two maps.
- 26 of the 28 skirmish maps are equal in Gold and Ubisoft (not Battle of Tanholm and Throne of Tandria); Steam has the same `Maps.bba` as Ubisoft.
- The game does not find a map that lies in loose folders below `Base/`. Its list of archives is fixed in the program.
- Names of maps are texts such as `s00_m03_MapName` in `Shr.bba`, once per language.
