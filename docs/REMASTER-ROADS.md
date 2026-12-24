# Remaster roads, paths and yards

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

Sampler s11 and pixel constants c200 to c202 are not used by the game or another part.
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
