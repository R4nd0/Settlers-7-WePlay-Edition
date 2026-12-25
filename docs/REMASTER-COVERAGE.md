# Remaster coverage: what is still the game's own

Subproject K1, wave 5, 2026-12-24. State of the source: `c7a2b9e`. Parts in progress
are named by their owner (section 5).

**In short.** Rock, ground layers, grass patches, trees, rivers and every model with a
normal map have a replacement. What still shows as original, largest first:

1. the ground beyond about 150 m: the largest area as soon as the camera looks far;
2. roads and yards, in every view of all three maps;
3. models drawn without a normal map: houses, bridges, walls, palisades, bare trees;
4. plants and bushes, then windows, flags, fire and smoke.

"Has a replacement" means that a program of ours exists for the draw. It says nothing
about how good it looks, and every feature is still off by default.

## 1. Make the numbers and the picture again

    python tools/remaster/coverage.py numbers --archive <copy>/Base/BBA --output work/coverage/<fresh>
    python tools/remaster/coverage_picture.py --holder <name> --payload <On12 payload> --output work/coverage/<fresh>

- `numbers` needs no game. It builds the replacements and asks for each visible program
  whether one takes its place. A part added to `PARTS` in `build_data.py` counts by
  itself, if its file has the format of `materials.py`.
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

Programs: with a replacement / visible programs at high shader quality. Draws: lowest
and highest number per frame in 15 world views (save 69, Glacier Vale, Blazing Heat; 1790 to
3137 colour draws in all). Menu: the 3D scene of the main menu (1576 draws).

| Class | Programs | Draws | Menu | State | Why, and what a remaster would be |
|---|---|---|---|---|---|
| Ground layers | 3 / 3 | 0-581 | 328 | remastered | none at the farthest zoom, see next line |
| Ground, base picture | 0 / 1 | 118-790 | 119 | original | carries the ground alone from about 150 to 192 m; needs tone and detail for the far view (**H1**) |
| Ground on slopes | 0 / 3 | not seen | - | original | terrain layers on steep ground; with H1 |
| Cliffs, mountains | 15 / 17 | 128-831 | 43 | remastered | the farthest cliff level is original; relief in progress (R1) |
| Grass patches | 2 / 2 | 0-314 | 111 | remastered | - |
| Trees | 7 / 7 | 61-192 | 49 | remastered | bare trees are plain models, see below |
| Plants, bushes, reeds, flowers | 0 / 30 | 0-632 | 99 | original | in progress (G1): light through leaves, colour |
| Roads, yards, ground decals | 0 / 14 | 46-155 | 154 | original | own stone and soil detail, relief, light (**P3**) |
| Buildings and props with normals, roofs | 25 / 26 | 84-328 | 259 | remastered | relief for walls and roofs in progress (R1) |
| Models without normals | 0 / 10 | 27-148 | 59 | original | bridges, walls, palisades, bare trees, goods; light and highlight like the neighbours (**N1**) |
| Moving models without normals | 0 / 8 | 34-116 | 37 | original | village houses, mills, towers, animals, boats (**N1**) |
| Same in player colour | 0 / 8 | not seen | - | original | with N1 |
| People, soldiers, clerics (skin) | 0 / 16 | 0-17 | 31 | original | in progress (N1): light only, no guessed normals |
| Windows | 0 / 3 | 4-55 | 100 | original | reflection of the sky, warm light at dusk (**C2**) |
| Glowing parts | 2 / 5 | 4-29 | 41 | partly | three programs without roof share are original (C2) |
| Flags and cloth | 0 / 10 | 0-22 | 22 | original | light through cloth, weave (C2) |
| Building sites | 0 / 2 | not seen | - | original | 80 model parts use it; as stone and wood (C2) |
| Burning and ruined buildings | 0 / 6 | not seen | - | original | 39 model parts use it (C2) |
| Crop fields | 0 / 2 | 0-6 | 3 | original | as grass (G1) |
| River, border water | 3 / 3 | rivers 50-309, other water 1-10 | 44 | remastered | - |
| Ocean, ocean floor | 0 / 3 | not seen | - | original | in progress (O1) |
| Fountains and ponds in models | 0 / 2 | with water | - | original | not covered by O1's title; name it there |
| Lava | 0 / 1 | with water | - | original | `Water.Lava`, also drawn in save 69 (O1) |
| Waterfalls | 0 / 2 | 1-34 | 5 | original | in progress (O1) |
| Particles: fire, smoke, dust, snow, mist | 0 / 2 | 26-389 | 65 | original | in progress (E1); soft particles for all were a no-go ([particles](REMASTER-PARTICLES.md)) |
| Sky and clouds | 0 / 2 | not counted | - | original | in progress (E1); the sky picture is 256x256 |
| Rain and lightning | 0 / 16 | not seen | - | original | exists as weather in the game; the wet surfaces have own programs (E1) |
| Map edge | 0 / 3 | 1-5 | 3 | original | small; with H1 |
| Selection, border, grid and building marks | 0 / 15 | not seen | - | original | **leave**: game information must stay readable |

About 50 to 320 draws per frame were outside the counted set: they are the **rivers**, which the
game draws with the program of medium quality (50 to 309 of them, replaced by the water part), plus
at most 14 draws that only prepare glow, lava glow and depth and show nothing themselves.

Not one draw program each, therefore outside the table:

| What | State |
|---|---|
| Shadows, light, ambient occlusion | work on the whole picture, original draws included; tree shadows in the ground are part of it |
| Night and time of day | light settings of the map, not own programs. Campaign and scenario maps use dusk, night, rain and volcano settings; **not looked at with the remaster on** |
| Fog of war | no file or program of that name was found; nothing to cover as far as known |
| Interface, icons, fonts | drawn after the scene. Text is sharp at output size; a sharper icon filter was a no-go ([interface](REMASTER-UI.md)). Leave |
| Loading pictures, tech board | sides filled on ultrawide, otherwise original. Leave |
| Main menu, 3D scene | uses the programs of the table, so every part reaches it; counted, not reviewed for look |
| Videos | 193 Bink files. Leave |
| Campaign and add-on maps | 12 campaign, 5 `RotR` and 2 scenario maps draw with the same shader set; **not started in this task** |
| Low and medium shader quality | medium has its own table entries, low stays original |

## 3. What the pictures show

17 pictures: save 69 (six world views and one with the interface), the main menu, four on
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

## 5. Building tasks, by visible gain against effort

Gain and effort (S, M, L) are estimates. Each task has its own files; the only shared places
are the feature list in `on12_spatial_hook_features.h`, `PARTS` in `build_data.py` and the build lists.

| # | Task | Owner | Effort | Files |
|---|---|---|---|---|
| 1 | Roads, paths, yards, ground decals | P3 | M | new `tools/remaster/roads.py`, `native/remaster_roads.*`, `native/on12_spatial_hook_roads.h` |
| 2 | Models without normals, together with people and animals | N1 | M | `tools/remaster/units.py`, `native/remaster_units.*`, `native/on12_spatial_hook_units.h` |
| 3 | Far ground, slopes, map edge | H1 | M | new `tools/remaster/farground.py`, `native/remaster_farground.*`, its hook file |
| 4 | Windows and glowing parts | C2 | S | new `tools/remaster/windows.py`, `native/remaster_windows.*`, its hook file |
| 5 | Flags, cloth, building sites, burning and ruined houses | C2 | S-M | new `tools/remaster/cloth.py`, `native/remaster_cloth.*`, its hook file |
| 6 | Crop fields | G1 | S | `tools/remaster/foliage.py`, `native/remaster_foliage.*` |
| 7 | Lava, fountains and ponds in models | O1 | S | its water files |
| 8 | Rain, wet surfaces, lightning | E1 | M | its effects files |
| 9 | Campaign and night maps: first look done (section 6); fix the swamp, look at a real night map | open | S | none of its own |

Also in progress: relief (R1), grass and plants (G1), ocean, waterfalls and shores (O1), sky, fire,
smoke, snow and particles (E1).

For H1: the base program also marks the main colour pass for the reactive mask. Test that the
mask still works when it is replaced.

## 6. First look at a campaign map

One start on campaign map 8 (the foggy swamp), 1920x1080, 2026-12-24, with all parts of commit
`524ee40` except the valley fog and the interface part. Roads were not merged yet. The weather was
switched by script; a map made for night was not opened. The opening scene kept moving the camera,
so only two views (swamp by day, volcano light from above) can be compared directly.

| What looks wrong with the remaster on | Seen in | Belongs to |
|---|---|---|
| Still swamp water gets surf: white foam sheets cover most of the dark water round the jetty, and bright lines run round every pool | day, near | water (O1) |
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
