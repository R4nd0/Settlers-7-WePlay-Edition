# New multiplayer maps

Goal: new multiplayer maps that ship with the game. The tool is `tools/mapsmith` (Rust). It is made for
agents and scripts: every command prints one JSON object, and there is no window.

- [Decision](#decision) · [What exists already](#what-exists-already) · [Using mapsmith](#using-mapsmith)
- [Mirroring](#mirroring) · [File formats](#file-formats) · [Rules a map must keep](#rules-a-map-must-keep) · [Next steps](#next-steps)

## Decision

**A generator, not an editor.** Reasons:

- Nearly everything in a map follows from a few inputs: neighbours, border lines, region lists, castle slots, victory
  points and script numbers can be computed. A person with an editor would have to keep all of that in step by hand.
- Multiplayer maps have to be fair. Symmetry gives that for free, and a program does it exactly.
- The expensive part, hand-made land that looks good, exists 28 times in the shipped maps. It can be reused by the sector.

An editor stays possible later. It would use the same library as the commands.

Order of work: mirror a half → take sectors out of several maps and join them anew → choose by parameters.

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
mapsmith render <map> <out.png>                      overview picture
mapsmith survey <map>...                             mirror cuts that work, best first
mapsmith mirror <map> <new map> <x|y> <low|high>     keep one half, mirror it into the other
mapsmith settle <map> <new map> <sector>...          make neutral sectors to starts of further players
python tools/mapsmith/pack.py Maps.bba new-Maps.bba <new map>...
```

A map is an unpacked folder `Maps/Skirmish/<name>` of `Maps.bba`. Unpacked and new maps belong below `work/`: they contain
game data and are never committed. Names of new maps start with `w` (`w01_m01_…`); the shipped ones start with `s`.

Tests against the shipped maps need them unpacked; without the variable they pass without checking anything:
`MAPSMITH_MAPS=work/maps/Skirmish cargo test --release --manifest-path tools/mapsmith/Cargo.toml`

## Mirroring

`mirror` keeps the low or high half along x or y and fills the other with its image.

- A sector whose camp stands more than 14 cells inside the kept half exists twice.
- A sector whose camp stands closer to the axis stays one sector across it.
- Land cut off from its camp joins the neighbour with the longest common border. `survey` sorts by this share.
- Castles double: one castle in the kept half gives a map for 2, two give a map for 4. A castle on the axis is refused.
- `Global.lua` knows three monasteries. They are chosen from both halves in turn. A fourth to sixth monastery building
  can stand on the map without a subject of its own.
- Roads across the axis run straight to their own image.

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
| Colours | 6 and grey; players 7 and 8 are both grey | `PlayerColors.xml`, seen in game |
| Lobby | row height is made for up to 5 players; more rows leave the frame | interface script, not seen |
| WePlay rooms | transport 8 seats; several checks accept 2–4 only | our code |

Choose sectors for `settle` that do not touch another start: two AIs whose new start lay next to an old one were conquered
within 2,500 turns. Not every sector works: on one with hardly any blocked cells (2 of 15,000) the AI failed to connect
a single building to the roads and stood still. So let AIs play every new start and compare the population per seat;
pictures and `check` do not show this.

Checks to widen for rooms with 5 to 8 seats: `CrossplayDiag::PlayerCount`, `ReadSelected` in `crossplay_room_ai.h`,
`crossplay_preparation_positions.h`, `crossplay_production_context.cpp`, and the published room record in
`tools/gold/local_gatherings.py`. Trade board, colours and lobby need a change of `Interface.bba` and `Shr.bba`, so new pins.

## Next steps

1. **Sector kit.** Cut single sectors out of several maps, turn or mirror them and join them. Needed for it: one common
   material table (possible: the 28 maps use 34 different materials together, a table has 36 places), a union of the
   model lists, and blending of heights and ground along the seam.
2. **Parameters.** Players, sectors per player, deposits, towns, climate; rate results by distances and deposits per castle.
3. **Delivery.** Ship the recipe, not the map: the launcher can build the map from the player's own `Maps.bba`, because the
   same input gives the same bytes. Then no game data is distributed. 26 of the 28 skirmish maps are equal in Gold and
   Ubisoft (not Battle of Tanholm and Throne of Tandria). All players of a match need the same map. Names in the menu, the
   content check of mixed rooms and the package builder need changes, and a release needs its own decision.
