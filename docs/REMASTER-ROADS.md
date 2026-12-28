# Remaster roads, paths and yards

> **Status: current**, 2026-12-26; the figures of 2026-12-24 are of an earlier look. Part of the [remaster documentation](REMASTER.md). In the levels Subtle and Full of the launcher setting; off until a player chooses one.

Off by default. Trodden earth gets grain, small stones, cracks and wheel ruts; paving keeps
the game's painted stones and gives them relief, joints and contrast; yards around buildings
lie in the same ground. Light follows the slopes toward the map's sun. Borders break into the
grass where the ground is high instead of fading evenly. Colours come from the game.

## Which programs

| Program | What it draws | Replaced |
|---|---|---|
| `Decal` Inner, Outer | roads and paths, also the preview of a planned road | yes, not while `g_ColorMark` is set |
| `Entity` `PSDecalMain`, `Bump`, `Parallax` | yards: tiled cobbles and earth around buildings | yes |
| `Entity` `PSDetailDecalBump`, `Parallax` | floors with a picture of their own (graveyard, training ground) | only the relief of the game's normal map |
| `Entity` `PSDetailDecalMain` | flat pictures without normal map | no |
| `Overlay`, `Border` | selection, building marks, borders | no |

A marked road (`g_ColorMark` not 0) gets strength 0 in the program itself.

## How

`native/remaster_roads.hlsl` holds own code; each program runs the game's own with changed
normal, light and tone. The detail lies in the world, 4 m units as in the ground programs, so
it does not move with the camera. It fades out between 0.09 and 0.26 m a pixel, fine parts earlier.
Painted stones are greyer than the sand between them in every road picture: that is their
height. The mean of a picture tells earth from paving; ruts lie on earth, faintly on paving.

Sampler s11 and pixel constants c183 to c185 and c200 to c202 are not used by the game. Sampler s15 is shared with grass
and c186, c187 with ground and grass (`native/remaster_slots.h`).

### Slabs of paving (2026-12-28)

Taking greyness itself as height turned every cloud of colour on a slab into a bump: the slabs drowned in ripples and DXVK
showed them better. Now a **joint** is what differs from its surroundings of 16 texels: yellower, and lighter or darker. Only
joints are low, slabs are flat; sand in a joint stays light, an open joint gets darker, and the differences between slabs are
stronger. The pictures are read at 3 texels a pixel at least, their compressed colours are noisy below that. Grain on paving
.12 instead of .3. Earth keeps the old way. Seen on Blazing Heat and Monhaim Valley; the grey upgraded road and the upgraded
trail only in a calculation with the game's pictures. Cost: at most .05 ms. Joints narrower than two pixels
flicker, so their lines give way to the slabs from 1.4 to 4 cm a pixel. Slow move in steps with the sharpening of motion, share of
pixels that alternate on a road at 50 m: DXVK 5.4 %, without that 7.0, with it 5.4; detail 17.5, 29.0, 23.0. At 90 m DXVK 2.5, now .05 %.

### One colour near and far

The game fades a road out between 230 and 250 m (`Decal.inc`, 23,000 to 25,000). What stays is the road painted in
the colour picture of the map, in another colour: on save 69 pinkish grey becomes orange, all at once. Now a road takes on
the colour of the map at the same place and the ground's own share of sky light and sunlight, evenly between 60 and
210 m, and its border goes over into the painted one between 150 and 245 m. A road that the map does not show, because it was built
in the game, has grass there: its colour differs too much from the map (in a channel more than a factor of 1.25 to
1.55 darker or 1.65 to 2.45 lighter), so it keeps it and only ends over the longer way. Yards are not changed.

The far ground shows the roads the picture and the light. The game draws the ground with three kinds of picture: the whole map
(`PS_MainZero`, group 2 in `farground.bin`; not drawn with `S7_FINE_GROUND`), and parts of 1,024 and 512 m that follow the camera
and wrap around in their texture (`PSMainBase`, group 4). c70 says which part, c71 where it begins. The widest one of the
frame is taken, and a part only in its own frame. Counters: `farground_whole_maps`, `farground_windows`; if both stay 0, the
roads end as in the game. So they do without the far ground (`on12-farground` 0). **A host before this change refuses a
`farground.bin` with these groups: host and data belong together.**

Measured on 2026-12-25 (History Edition, 1080p, zoom from near to high in 20 steps, native): the largest change of a road's colour
per 10 m of distance (Lab), and the pixels of roads that change at once per step:

| Place | game | now, colour | game | now, pixels |
|---|---|---|---|---|
| Save 69, autumn | 3.3 at 230 m (remaster before: 4.2) | 1.5 at 40 m, below 1.05 from 50 m on | 315 (before: 388) | none listed |
| Map 7 | 3.3 | 1.8 at 230 m | 159 | 97 |
| Glacier Vale | 2.0 | 0.7 | 153 | 21 |
| Blazing Heat | 3.4 | 0.65 | 266 | 81 |

The table is without the fine ground. With it (`S7_FINE_GROUND`, +400 %) the same films give 1.5 at 40 m, 1.4, 0.8 and 0.65, and no
road, 48, 13 and 47 pixels a step.

Left: on map 7 some roads are painted much darker in the map than they are, so they keep their colour and only their border goes
over. Where the painted road is narrower, faint lines along it show between 150 and 220 m (Glacier Vale). Not checked: roads built
in the game, all other maps. A full picture of road costs about 0.005 ms more (RX 9070 XT, scattered by more than that).
Class: `native/remaster_roads.h`. Feature: `native/on12_spatial_hook_roads.h`, switch
`on12-roads.private.command`: 0 off, 1 full, 2 light (no fine grain, no small shadows,
less filtering), sequence key `roads_sequence`. Files: `on12-roads-programs.private.bin`
(built from the player's archive) and `on12-roads-detail.private.bin` (own data).

## Commands

    python tools/remaster/roads.py build --archive <Gfx.bba> --output work/roads/build-01
    python tools/remaster/roads.py texture --output work/roads/texture-01
    python tools/remaster/test_roads.py
    python tools/remaster/roads_fixture.py --archive <Gfx.bba> --runtime <On12 folder> --output work/roads/fixture-01

`roads.bin` and the fixture folder contain programs of the game: private, never committed.

## Measured on 2026-12-24

One game start (History Edition test copy, one autumn map, 1920x1080, native, ground and tree
parts on): graphics card 1.93 ms a frame without, 2.20 ms with the full level in the town view
(means of 4 short turns each at 60 fps). By pixel count that is about 0.5 ms at 1440p, not
measured there. The processor figure scattered more than the difference; the fixture has
0.27 to 0.35 us per replaced draw. Not checked in the game: other maps, a road being planned,
upgraded earth roads, the moving camera.
