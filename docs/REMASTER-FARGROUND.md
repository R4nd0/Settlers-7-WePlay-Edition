# Remaster H1: the far ground

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). In the levels Subtle and Full of the launcher setting; off until a player chooses one.

State 2026-12-24. "Observed" means seen in the running game (test copy), "fixture" the
stand-alone program on the product's D3D9On12 runtime, "inferred" neither. Off by default.

## What it replaces

Five pixel programs of the terrain, each in a full and a light form; vertex programs stay the game's.

| Program | Where |
|---|---|
| `PSMainBase` | base ground, bare beyond 150 to 192 m, where the near layers end |
| `PS_MainZero` | the same ground as distant tiles |
| `PSCliffLayerMain`, `PSCliffLowLayerMain` | slope layers |
| `PSBorderMain` | the land beyond the map edge |

`PSCliffBumpLayerMain`, the slope layer next to the camera, stays original: it has no map
normal. The light of a slope therefore changes a little where the next layer takes over.
History pairs cover High and Medium (5 of 5 records per vendor form); Low has none.

## What it draws

- **Relief** from the map's own normals: steeper slopes, more where a place differs from the 30 m
  around it. Meadows (below 8 degrees) keep their light, full effect from 24 degrees.
- **Hollows and ridges** from four wide reads of the same normals, on slopes only: ridges lighter, hollows darker.
- **Grain** from one own 512 texture (`farground-land.bin`, 1.3 MiB, 128 m, noise only): only the part that is about 2 to 3
  pixels wide at the present height. The colour stays the map's: soil is soil, grass is grass.
- **Map edge**: the land beyond mirrors the map, so its texture coordinate tells how far out a
  point lies. From 80 m on it fades by up to a quarter into the map's own fog colour (c22).
- **With distance**: 30 % strength up to 110 m, full from 300 m. The start moves by up to 35 m from place to
  place, so no circle is seen while zooming.
- **Seam at the map edge** (also in the original game): a green line about two pixels wide ran through snow where the map
  meets the land beyond. A map fills only a part of its 1024 or 2048 m textures, and the filter mixed in texels beside that part,
  which were never painted. The host now reads the map's real extent once a frame from the vertex constants of the ground
  (c66, c68, c72) and gives it to the programs in c203: x share of the texture, y metres of the whole texture. Reads stay half a texel
  inside the map; the last 160 m and `FarMist` measure from the true edge. Numbers that do not fit together: the draw stays
  original and `farground_no_extent` rises, no guess. Observed: save 69 .875 of 2048 m, campaign map 10 .75 of 2048 m,
  campaign map 3 the whole 1024 m. In the game (save 69, one spot) the green peak over both sides fell from 18.8 (original) and
  14.8 (before) to 1.5 of 255.

Switch: `on12-farground.private.command`, four 32-bit values 16, 1, sequence, level (0 off, 1 light,
2 full). Light leaves out the wide reads. Live report: `farground_*`. Files beside the host:
`on12-farground-programs.private.bin` (made on the player's PC, contains game programs: never commit)
and `on12-farground-land.private.bin`. Sampler s11 and constants c196 to c199 and c203 belong to it alone; c186 and c187 (season) are shared with ground and grass.

## One colour near and far

The game ends its near ground layers between 150 and 192 m. In autumn a ring travelled with the camera there: brown
meadow inside, green outside. A second, dark ring at 60 to 105 m was the remaster's own.

- **Cause of the outer ring:** the season. Layers of grass, forest and ivy get a tint (season colour minus 0.5, halved);
  the base ground below never does. The mean colour of the detail pictures, the first guess, is nearly neutral.
- **Cure:** `SeasonTint` gives layers, base ground and the last grass the same tint at the same place. How much of the
  grass tint a place gets follows from the hue of the ground colour map. The host reads the season at the first
  layer draw of a frame (`RemasterSeason` in `remaster_slots.h`) and binds c186 (bare ground) and c187 (grass).
  The mean of the detail picture and the highlight leave the layers between 40 and 150 m, so only fine detail fades.
- **Cause of the dark ring:** the grass ends between 70 and 120 m, thin parts first. The dense middle stays longest, and
  the remaster's shade inside a tuft made just that dark.
- **Cure:** that shade fades between 30 and 75 m; between 60 and 100 m the grass takes the colour of the ground below it.
- **Switch:** level bit 4 of the far ground (`farground_level` 2 + 4) is the game's way. It is also used while the
  season is not known yet. With the materials off, layers keep the game's tint.

Measured in the game (2026-12-25) by the same ground places seen from neighbouring camera heights of a zoom, original /
Full before / Full now. The first figure is the largest change of colour (Lab) per 10 m of distance, target below 1:

| Map | Largest per 10 m | Lightness, range 50 to 120 m | a and b, sum 130 to 200 m |
|---|---|---|---|
| save 69, autumn | 1.30 / 1.94 / 0.83 | 0.9 / 2.1 / 0.4 | -3.8 -3.3 / -4.4 -3.8 / -1.3 -0.2 |
| campaign 7, green | - / 1.31 / 0.31 (now: first setting of the grass) | - / 2.6 / 0.4 | - / 0.3 -0.2 / -0.4 0.3 |
| Glacier Vale, snow and autumn colours | - / 2.64 / 0.92 | - / 2.5 / 0.4 | - / -0.4 -0.8 / -0.9 0.1 |
| Blazing Heat, desert | - / 0.70 / 0.62 (first setting) | - / 2.3 / 1.4 | - / 0.2 0.8 / 0.0 1.2 |

The two skirmish maps and campaign 7 had a neutral season at their start: only save 69 shows the tint.
In a pan the angle of view changes too and the figures scatter more (beyond 200 m to 2.2 in the original, 1.2 before, 1.9 now). No ring seen
in either. Strength 0 stays the original in the fixtures of materials, far ground and foliage.
Cost in the fixtures, one full 1707 x 960 picture, RX 9070 XT, before to now: a layer +0.004 to +0.007 ms, grass +0.005 ms, far ground
+0.001 ms. Processor time per replaced draw 0.33 to 0.36 us, no difference; not measured in the game.

## Slopes in the sun

The steeper form of the far ground turned whole flanks of snow out of the sun that the map leaves in it: hard slate grey
patches on Glacier Vale. `FarSun` keeps at least 66 % of the sunlight that the map's own slope gets (2026-12-27).

## Steep flanks from the side (2026-12-28)

The game lays every ground picture on from above, so a steep flank of snow or soil is one long smear. DXVK shows the same.
Now the base ground and the near layers (`RemasterFlank` in `remaster_material.hlsl`) take their picture from three sides, by the
shares of the slope: nothing above 0.88 of the normal's height, all below 0.70.

- **Height.** The near layers take it from the view and the camera's height (w of c187, read once a frame from c16). The
  base ground has only its place and its depth: `Heights` solves the camera's depth line for z (zw of c199 and c203). Below
  a tenth of a downward look it is off.
- **Strength.** On bright snow 38 % of the relief and a quarter of the tone; full forms were black and white speckle on ice.
- **Observed**, Twin Peaks, two flanks, slow move: fine drawing 7.7 and 14.2 (DXVK 3.0 and 5.7), alternating pixels 0.00 and
  0.22 % (DXVK 0.01 and 0.56 %); measured before the snow was calmed. The pattern stays in place with zoom, tilt and turn.
- **Cost**: Blazing Heat +0.03 to +0.06 ms, Twin Peaks +0.17 to +0.25 ms with the near soil. The light form has none of it.
- **Near soil** (`PSBumpLayerMain`, `PSParallaxLayerMain`) has neither the world view nor the map's normals: its height comes from
  the depth as well (c199, c203, set by the base ground of the same frame), its slope from the surface itself.

## Calm from above

Until 2026-12-25 the far ground also had own tufts, hummocks of 1 to 25 m, broad light and dark patches, dry and moist land of 80 to
800 m, and red soil that went half way to olive. Seen from 200 m up, a meadow (campaign map 7) showed dark blobs and
small rings like pits, and soil turned green. The near ground of the same place has none of it, so all of it also came and went with
the distance. The rings were the painted shrubs of the own texture: 1 to 3 m, dark at the foot, 3 to 11 pixels there.

All of these forms are gone. The grain is the difference of two mip levels of the texture, 1.5 levels apart: it has the same
size in pixels at every height and an even mean. Ridges, hollows and the added steepness count on slopes only.

Measured in the game at the highest stop of a zoom (22,000 up, 26,000 back), contrast of the ground in forms of 6 to 12 pixels
(rms of lightness), original / before / now, and the colour a (red) of red soil:

| Map | 6 to 12 pixels | a of soil |
|---|---|---|
| save 69, autumn | 2.87 / 3.48 / 2.95 | 14.9 / 16.7 / 19.5 (the season tint, which the original lacks there) |
| campaign 7, green | 2.31 / 3.08 / 2.54 (before: camera a few metres beside) | 14.4 / 9.5 / 14.5 |
| Glacier Vale, snow | 3.08 / 3.89 / 3.36 | 14.1 / 11.1 / 13.8 |
| Blazing Heat, desert | 2.88 / 3.39 / 3.00 | 13.5 / 12.5 / 13.2 |

Largest change of colour of the same place per 10 m of distance in the same zooms: 0.84, 0.63, 0.92, 0.53.
Cost in the fixture, RX 9070 XT, full picture: 0.067 ms, before 0.072. The evidence below from before that day (Wave 6, Weave,
cost in the game) belongs to the older look.

## The main pass anchor

`PSMainBase` is also the draw by which the host finds the main colour pass and reads the sun
(REMASTER-FRAME-CONTRACT.md, 4.1). It does so in `DrawHooks`, by the game's own shader objects,
before any feature draws. The replacement is bound on the device below only while the draw call
runs and is taken back after it, so the hooked device never reports another pair.
`test_farground.py` holds the order in the source.

## Evidence

- **Fixture**, 46 checks passed for the shipped values: each program replaced, alpha untouched, strength 0 within
  1 of 255 of the original, off byte-identical, foreign pairs and damaged or missing files give the original, reset.
- **Cost, fixture**, one covered picture at 1707 x 960 (1440p, quality): full adds 0.045 to 0.049 ms per
  layer, light 0.021 to 0.025 ms. 0.29 us of processor time per replaced draw, about 0.23 ms at 796 draws.
- **Observed**, save 69 at 1080p, FSR quality, other remaster parts on: 796 draws far, 237 town. In every view, off,
  light and full, FSR rebuilt every frame, the sun mask was made every frame without a reject, and
  the count of mask draws was the same. `farground_failed` 0.
- **Wave 6, game**, 2560x720, everything else at full: campaign maps 10 (snow), 3 and 7 (green), save 69, far to near;
  no ring, no repeat, nothing like a road seen in stills; not tried while zooming. `farground_failed` 0.
- **Wave 6, cost in the game**, save 69 far, still, 965 draws, four turns each: graphics 2.238 ms off, 2.261 before, 2.299 now;
  so about 0.06 ms in all, 0.04 ms of it new. Processor time 12.5, 12.6 and 12.2 ms: spread 11 to 15 ms, no statement possible.
- **Weave**: the patches of the 128 m picture came back as a weave on open land. Calculated from the texture: the part of the tone that
  repeats after 128 m went from 0.67 and 0.81 (two directions) to 0, with about the same contrast (0.114 to 0.125).
- **Memory**: a texture that cannot be made is tried once until the next reset; its picture leaves memory once the texture exists
  and is read from the file again after a reset (fixture).
- **Observed**, moving camera, one run with one pair per scene: graphics time 2.60 to 2.53 ms far and 2.74 to 2.62 ms town,
  no difference beyond noise (0.10 to 0.11 ms). Flicker far 0.302 to 0.303 %, town 0.005 to 0.004 %.
- **Observed**, full level, still pictures on the skirmish maps Blazing Heat and Glacier Vale, near, mid and far: desert stays desert,
  snow stays white, roads stay clear.

## Limits

- The land beyond the edge keeps the game's shape, and its colour step in snow at the seam remains in places.
- The game itself changes its tree and shrub detail with distance; this part does not touch that.
- Graphics cards of other makers were not tried.
