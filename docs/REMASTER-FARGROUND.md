# Remaster H1: the far ground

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
  around it. Flat ground keeps its light.
- **Hollows and ridges** from four wide reads of the same normals: ridges lighter, hollows darker.
- **Hummocks, tufts and broad tone** from one own 512 texture (`farground-land.bin`, 1.3 MiB),
  at 128 m and turned at 611 m. Its small mips are neutral, so nothing fine is left to flicker.
- **Soil and grass**: bare red soil goes at most half way to the olive of the game's meadows. Bright soil
  (roads, sand) is left out, snow and grey rock get no tint, bright ground 30 % of the tone.
- **Map edge**: the land beyond mirrors the map, so its texture coordinate tells how far out a
  point lies. From 80 m on it fades by up to a quarter into the map's own fog colour (c22).
- **With distance**: 30 % strength up to 110 m, full from 300 m. The start moves by up to 35 m from place to
  place, so no circle is seen while zooming. Between 100 and 340 m tufts and hummocks are up to 1.9 times as
  strong: the game's near layers end at 150 to 192 m and take the grain of the ground with them.
- **Dry and moist land** (full level only): forms of 80 to 800 m from a third read of the same texture, turned and bent by
  the smaller forms. Moist land is darker and greener, dry land lighter.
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
and `on12-farground-land.private.bin`. Sampler s11 and constants c196 to c199 and c203 belong to it alone.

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
- Not in the launcher's switch yet. Graphics cards of other makers were not tried.
