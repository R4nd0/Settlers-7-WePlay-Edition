# Remaster coverage: what is ours, what is still the game's own

> **Status: current**, 2026-12-26; the counts are those of source `3a85f192`. Part of the [remaster documentation](REMASTER.md).

State 2026-12-25, source `3a85f192`. First survey: K1, 2026-12-24.

**In short.** 153 of 222 visible programs at high shader quality have a replacement (first survey: 57).
Everything seen in normal play on the maps counted has one: ground near and far, cliffs, trees, plants, roads,
buildings, people, water, sky, fire and smoke. What still is the game's own:

1. on purpose: selection, borders, grid and building marks (15 programs), interface, videos;
2. the wet surfaces of rain (12), never counted in a view;
3. 28 programs for small plants that no view has drawn so far;
4. single ones: the slope layer next to the camera, the land border of the map edge, flat ground pictures without a
   normal map, the farthest third cliff form, the small sky picture.

"Has a replacement" says that a program of ours exists for the draw, not how good it looks.
The Remaster is part of the graphics mode "D3D12 Remaster"; no released package contains it yet.

## 1. Make the numbers and the picture again

    python tools/remaster/coverage.py numbers --archive <copy>/Base/BBA --output work/coverage/<fresh>
    python tools/remaster/coverage_picture.py --holder <name> --payload <On12 payload> --output work/coverage/<fresh>

- `numbers` needs no game. It builds the replacements and asks for each visible program
  whether one takes its place. A part added to `PARTS` in `build_data.py` counts by
  itself, if its file has the format of `materials.py`. It takes about three minutes.
- `coverage_picture.py` builds a private host with a marker and starts the test copy
  once for each `--world` (default: three). Use a payload built from the same sources:
  only its host is exchanged, in a copy. Result: `sheet.png` and `draws.json`.
- In the marker **grey has a replacement, every colour is original**: yellow roads,
  brown ground base, light blue plain models, violet plain moving models, green plants,
  red flags, pale yellow windows, white particles, cyan waterfalls.
- The marker paints whole particle quads, so fire and smoke look larger than they are.
- In the pictures of 2026-12-24 rivers are not painted, because their program was missing in the
  table; it is there now. The sky is not painted in the main menu.

The outputs are game pictures and a lab host. They stay in `work/` and are never shipped.

## 2. Coverage by class

Programs: with a replacement / visible programs at high shader quality, counted 2026-12-25. Draws: lowest
and highest number per frame of the game's own draws in 15 world views (save 69, Glacier Vale, Blazing Heat; 1790 to
3137 colour draws in all), counted 2026-12-24 with the remaster off. Menu: the 3D scene of the main menu (1576 draws).

Editions U / S / G (Ubisoft History, Steam History, Gold): **game** = seen or counted in the running game;
**data** = the same programs are built from this edition's archive and pass the fixture, not seen in the game.

| Class | Programs | Draws | Menu | State | What is ours, what is left | U / S / G |
|---|---|---|---|---|---|---|
| Ground layers | 3 / 3 | 0-581 | 328 | remastered | [materials](REMASTER-MATERIALS.md) | game / game / game |
| Ground, base picture | 1 / 1 | 118-790 | 119 | remastered | tone, relief and grain for the far view ([far ground](REMASTER-FARGROUND.md)) | game / game / game |
| Ground on slopes | 2 / 3 | not seen | - | partly | the layer next to the camera has no map normal and stays original | data / data / data |
| Cliffs, mountains | 15 / 17 | 128-831 | 43 | remastered | with relief and finer meshes; the last form `Rock3` (2 programs) stays original | game / game / game |
| Grass patches | 2 / 2 | 0-314 | 111 | remastered | [foliage](REMASTER-FOLIAGE.md) | game / game / game |
| Trees | 7 / 7 | 61-192 | 49 | remastered | far trees are cards made from their models | game / game / game |
| Plants, bushes, reeds, flowers | 2 / 30 | 0-632 | 99 | remastered as far as seen | the 28 others were in no view | game / game / game |
| Roads, yards, ground decals | 12 / 14 | 46-155 | 154 | remastered | flat pictures without normal map (2) stay original ([roads](REMASTER-ROADS.md)) | game / game / game |
| Buildings and props with normals, roofs | 25 / 26 | 84-328 | 259 | remastered | own surfaces for wall and roof; the one left draws a blank model | game / game / game |
| Models without normals | 8 / 10 | 27-148 | 59 | remastered | [units](REMASTER-UNITS.md); the two left draw blank models | game / game / game |
| Moving models without normals | 8 / 8 | 34-116 | 37 | remastered | village houses, mills, animals, boats | game / game / game |
| Same in player colour | 8 / 8 | not seen | - | remastered | | data / data / data |
| People, soldiers, clerics (skin) | 16 / 16 | 0-17 | 31 | remastered | | game / game / game |
| Windows | 3 / 3 | 4-55 | 100 | remastered | [windows, cloth, ruins](REMASTER-CLOTH.md) | game / game / game |
| Glowing parts | 5 / 5 | 4-29 | 41 | remastered | the glow picture stays original | game / game / game |
| Flags and cloth | 10 / 10 | 0-22 | 22 | remastered | | game / game / game |
| Building sites | 2 / 2 | not seen | - | remastered | | game / data / data |
| Burning and ruined buildings | 6 / 6 | not seen | - | remastered | | game / data / data |
| Crop fields | 2 / 2 | 0-6 | 3 | remastered | with the plants | game / game / game |
| River, border water | 3 / 3 | rivers 50-309, other water 1-10 | 44 | remastered | [water](REMASTER-WATER.md) | game / game / game |
| Ocean | 1 / 3 | not seen | - | remastered | two passes, `OceanColor` and `OceanFloor`, stay original | game / data / data |
| Fountains and ponds in models | 2 / 2 | with water | - | remastered | | data / data / data |
| Lava | 1 / 1 | with water | - | remastered | | data / data / data |
| Waterfalls | 2 / 2 | 1-34 | 5 | remastered | | game / game / game |
| Particles: fire, smoke, dust, snow, mist | 2 / 2 | 26-389 | 65 | remastered | [effects](REMASTER-EFFECTS.md) | game / game / game |
| Sky and clouds | 0 / 2 here | not counted | - | remastered | the two draws that bring the sky to the screen are ours (outside this list, they are full-screen passes); the small sky picture is the game's | game / game / game |
| Rain and lightning | 4 / 16 | not seen | - | partly | falling rain, splashes, rings, bolts are ours; 12 programs for wet surfaces are original | game / data / data |
| Map edge | 1 / 3 | 1-5 | 3 | partly | the ground beyond the edge is ours; `Border` land and water border original, water at the border is in the river row | game / data / data |
| Selection, border, grid and building marks | 0 / 15 | not seen | - | original | **leave**: game information must stay readable | - |

Steam's `Gfx.bba` is the same file as Ubisoft's; Gold's differs only in seven interface pictures. All nine
data files come out byte for byte the same for the three. "Game" for Steam and Gold means save 69 only
(castle, forest, lake, town); the counts are in [package](REMASTER-PACKAGE.md), section 5.

What works on more than single programs:

| What | U / S / G |
|---|---|
| Passes on the finished picture: indirect light, contact and cloud shadows, light shafts | game / game / game |
| Finer rock meshes, tree cards from the models | game / game / game |
| Changes of detail without a visible switch ([LOD](REMASTER-LOD.md)) | game / game / game; approved 2026-12-26, not yet in a published package |

About 50 to 320 draws per frame were outside the counted set: they are the **rivers**, which the
game draws with the program of medium quality (50 to 309 of them, replaced by the water part), plus
at most 14 draws that only prepare glow, lava glow and depth and show nothing themselves.

Not one draw program each, therefore outside the table:

| What | State |
|---|---|
| Shadows, light, ambient occlusion | work on the whole picture, original draws included; tree shadows in the ground are part of it |
| Night and time of day | light settings of the map, not own programs. Two campaign maps were looked at, one of them at night (section 6) |
| Fog of war | no file or program of that name was found; nothing to cover as far as known |
| Interface, icons, fonts | drawn after the scene. Text is sharp at output size; a sharper icon filter was a no-go ([interface](REMASTER-UI.md)). Leave |
| Loading pictures, tech board | sides filled on ultrawide, otherwise original. Leave |
| Main menu, 3D scene | uses the programs of the table, so every part reaches it; counted, not reviewed for look |
| Videos | 193 Bink files. Leave |
| Campaign and add-on maps | 12 campaign, 5 `RotR` and 2 scenario maps draw with the same shader set; campaign maps 4 and 8: section 6 |
| Low and medium shader quality | medium has its own table entries, low stays original |

## 3. What the pictures show

First survey, 2026-12-24, before the parts for far ground, roads and plain models existed. It says where
the classes lie in a picture. 17 pictures: save 69 (six world views and one with the interface), the main menu, four on
Glacier Vale, five on Blazing Heat, each at rest with the remaster off.

- **Far ground.** At the highest zoom of save 69 nearly the whole ground is the base picture.
  In normal views of the other maps it is the upper quarter to third, with a visible change
  in the marker between the layers and the base.
- **Roads** cross every view, also near ones, and end hard against remastered ground.
- **The same building changes class with distance.** On Glacier Vale the player's castle is
  grey near and partly violet from far; a stone wall is grey near and light blue from far.
  So the plain programs are at least partly the game's far form of models with normals.
  Consequence for N1: the plain look must match the remastered one, or it jumps with
  zoom. Village houses are violet in near views too.
- **One program pair, many things.** Sheep, village houses and boats share the plain moving
  programs; bridges, walls and bare trees share the plain ones. A look for "animals" by
  program alone would also change houses.

## 4. Textures of the classes

Files of the game without the unused `HighRes` ones, all levels, as stored:

| Group | Files | Size | Common sizes |
|---|---|---|---|
| Buildings | 1344 | 826 MiB | 1024, 512 |
| Props | 286 | 131 MiB | 1024, 512 |
| Terrain | 287 | 105 MiB | 512, 256 |
| Units | 400 | 74 MiB | 1024 |
| Trees, vegetation, clutter | 57 | 36 MiB | 512, up to 2048 |
| Decals | 29 | 7 MiB | 512 |
| Animals | 56 | 3 MiB | 512 |

**Can the game's own textures be made sharper on the player's PC?** Technically yes, but it
is not worth it, and nothing has changed since the no-go. All colour textures of buildings,
props and terrain are 344 million texels: 4 to 5 minutes of model time on the test PC's
graphics card (computed), compression on top, and more than a gigabyte on disk. Without a fast
card it would take much longer; that was not measured. The memory limit is not the graphics
card but the game: it is a 32-bit process at about 1.65 GB. Replacements outside the managed
pool cost it little (224 MiB of masters: +5 MiB), but recognising them cost 7 seconds of
loading. The textures are already compressed (DXT), so compression frees nothing; BC7 has the
same size as DXT5. What decides is the picture: the artists' own larger masters showed no
difference at any zoom the game allows, and an upscaler scored against them invents about two
thirds of its detail and turns compression blocks into lines ([assets](REMASTER-ASSETS.md),
sections 6 and 8). Only cliffs, terrain and roads are coarse enough on screen to gain, and there
tiling detail of our own is better: it costs one or two textures in all and ships no game data.

## 5. What is left to build

The tasks of the first survey (roads, plain models, far ground, windows, cloth, crops, lava, rain, night) are done, except:

| What | Gain | Note |
|---|---|---|
| Wet surfaces in rain, 12 programs | small to medium, only in rain | copies of the building programs with another highlight; rain is weather of single maps |
| Slope layer next to the camera, 1 program | small | needs a normal the program does not get |
| A look at lightning, lava, fountains and models in player colour in the game | proof, no new program | so far fixture only |

## 6. First look at a campaign map

One start on campaign map 8 (the foggy swamp), 1920x1080, 2026-12-24, with all parts of commit
`524ee40` except the valley fog and the interface part. Roads were not merged yet. The weather was
switched by script; a map made for night was not opened. The opening scene kept moving the camera,
so only two views (swamp by day, volcano light from above) can be compared directly.

| What looks wrong with the remaster on | Seen in | Belongs to |
|---|---|---|
| Still swamp water gets surf: white foam sheets cover most of the dark water round the jetty, and bright lines run round every pool | day, near | water; corrected (still water has no surf) |
| The same shore lines and bright pebbled ground from above; pools that were hidden in haze stand out as white outlines | rain and volcano light, far | water (O1) |
| Swamp haze is thinner, with pale patches with hard edges in it. **Separated 2026-12-25:** the haze is mist sprites, which the smoke part made white and thinner (corrected); the pale patches are the pools of the water part, brighter than the mist | day | effects (done), water (O1) |

Not judged: rain on surfaces, dusk. No part reported a failure.

### Night (campaign map 4, made for night, 2026-12-25)

One start per change, 1920x1080, opening scene ended by script, camera held, all parts on.
The sun of this map has luminance .23 (clear day 1.07) and is blue.

| What was wrong | State |
|---|---|
| Tree crowns stood out bright green: factors of the leaf programs and of the sun pass suited the day | corrected: they follow the strength of the sun, without warm tint under a moon |
| Light shafts were scaled to full strength for any sun, the sun side of walls was always warm | corrected |
| Rivers lost the path of moonlight and showed blue streaks along the flow instead | corrected: broken silver path (wave 6) |

The haze the game itself lays over far surfaces was looked for as a cause and is none: the
passes on the finished picture alone leave the swamp haze as it is.
