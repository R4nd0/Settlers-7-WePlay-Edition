# Remaster: the game's textures, and why they are not enlarged

> **Status: current as a finding**, 2026-12-26; the study itself is of 2026-12-24 and finished. Part of the [remaster documentation](REMASTER.md).
> Condensed; the hook proposal and the memory study in full are in the history of git.

## 1. Result

- **No-go: enlarging the textures by AI**, and guessing normal, gloss or mask maps from the colour picture (section 6).
- **No-go: the 100 larger textures** that lie unused in the player's own `Gfx.bba`. They load and show correctly, but nobody sees them (section 8).
- What came instead: fine surfaces of our own per material, added while drawing ([materials](REMASTER-MATERIALS.md)). That ships no game data.

## 2. Inventory

```
python tools/remaster/assets_inventory.py --archives <folder with Gfx.bba and Shr.bba> --executable <Settlers7R.exe> --output work/assets/inventory --detail --sheets
```

Reads only, about 30 s, writes private lists below `work/`. Gold has the same textures as Ubisoft History.

A texture is a family: a 64-texel base file and `_l0` to `_l3` with the finer
sizes. Counts below are families / files. "Used" means a model, material, tree,
shader list or the executable names it.

| Class | Families / files | MiB (used) | Formats | Normal + mask of the diffuse textures |
|---|---|---|---|---|
| Buildings | 347 / 1344 | 681.8 (612.7) | DXT1, DXT5 | 108 of 122 have both |
| Units | 112 / 469 | 65.9 (62.5) | DXT1 | 1 normal; 27 masks |
| Props, cliffs, mountains | 158 / 352 | 127.7 (121.0) | DXT1, DXT5 | 28 of 53 have both |
| Terrain | 359 / 359 | 117.6 (41.2) | DXT5, DXT1, L8 | 67 of 81 have a normal; 65 height maps |
| Vegetation | 46 / 57 | 35.5 (29.6) | DXT5, DXT1 | few |
| Effects | 84 | 40.2 (10.7) | RGB, DXT5 | - |
| Water | 13 | 8.5 (4.9) | mixed | 1 normal |
| UI (DDS) | 61 | 31.4 | DXT | - |
| UI (PNG) | 678 | 654 uncompressed | RGBA | - |
| Unused `HighRes` masters | 349 | 589.1 | DXT1, DXT5 | 120 larger than the shipped file |

Normal maps are DXT5nm (x in alpha, y in green, y inverted). Masks carry the specular strength in green. There is no roughness map; the exponent is a
constant of the material. Units have no normal maps.

## 3. What looks soft

Screen density at the normal zoom (level 5): 14 to 23 pixels per metre at 1440p, 21 to 35 at 4K; at the nearest zoom 100 to 191 and 149 to 286.
Texture density, median: units 389 texels per metre, buildings 102, props 100; **cliffs and mountains only 12 to 24**.

- At normal zoom **no building texture is the limit**. More detail there can only shimmer.
- Cliffs and mountains are the really coarse surfaces and have no larger version: they got detail of our own.

## 4. Memory

- 4 GiB of address space. Free: 2,541 MiB in the main menu, 1,796 MiB after a second map. Video memory 511 to 577 MiB (1280x720, small to medium towns).
- The game streams textures through a fixed set of slots, 346 to 349 MiB at every zoom.
- D3D9On12 keeps a system copy of managed textures (1.4 MiB of address space per MiB). **Own textures belong in the default pool**: about 0.
- Budget: 512 MiB video memory for everything of ours, nothing new below 600 MiB of free address space. A really large town was not measured.

## 5. Exchange by content

`tools/remaster/assets_override.h` exchanges a texture by the SHA-256 of its finest level; `assets_fixture.cpp` proves it, damaged and missing packs and a device
reset included. It is not in the product. The slots are in the default pool and cannot be read when bound; the source of each
`UpdateSurface` or `UpdateTexture` must be hashed instead.

## 6. Generators

`assets_generate.py masters` collects the unused larger textures; `score` compares an enlargement with the 54 textures that exist in both sizes.

### AI enlargement, judged against the masters

The masters are the truth here: 54 textures exist in both sizes. `score` enlarges
the shipped file and compares it with what the artists painted.

"Match" is the correlation of the added detail with the real detail (1 = real,
0 = invented). "Gain" is the error removed against plain bicubic enlargement.
Medians:

| Generator (licence, size) | Seconds per million texels | Diffuse match / gain | Mask | Normal |
|---|---|---|---|---|
| Lanczos | - | 0.15 / +1 % | 0.19 / +2 % | 0.23 / +3 % |
| realesr-general-x4v3 (BSD-3, 5 MB) | 0.75 | **0.34 / +3 %** | 0.36 / +6 % | 0.28 / **-2 %** |
| RealESRGAN x2plus (BSD-3, 67 MB) | 0.57 | 0.26 / -2 % | 0.18 / 0 % | 0.13 / **-10 %** |
| RealESRGAN x4plus (BSD-3, 67 MB) | 2.16 | 0.32 / +2 % | 0.31 / +4 % | 0.23 / **-7 %** |

GPU through DirectML on the test PC (RX 9070 XT). All used building, prop and terrain
diffuse textures are 344 million texels: about 4-5 minutes of pure model time with
general-x4v3 (computed), plus compression, and more than a gigabyte on disk. CPU speed was
not measured.

The best model removes 3 % of the error. About two thirds of the added detail
does not correspond to what was painted. Seen in the side-by-side pictures
(17 textures, all classes):

- Good: outlines of stones, roof edges, stained glass and leaves get cleaner;
  tiling stays intact, because the tiles wrap around.
- DXT block steps become **drawn lines** (sediment cliff, windows): the model
  takes compression errors for edges.
- x4plus puts a **woven grid** into noisy rock; x2plus and x4plus put a grain over
  smooth stone and shingles that was not there.
- Dots on small plants and animals turn into squiggles.
- Units become smooth and lose the brush strokes; they are never magnified anyway.
- Normal maps get noise that is not a surface. Light makes it visible.

### Normal and roughness from the colour picture

`assets_generate.py derive` compares the usual guesses with the maps the artists
made (correlation, median over 102-169 textures; 1 = same):

| Guess | Correlation, median | 10 % / 90 % |
|---|---|---|
| Normal x from brightness as height | 0.34 | -0.04 / 0.66 |
| Normal y from brightness as height | 0.31 (stored y is inverted) | -0.28 / 0.66 |
| Gloss from brightness | 0.22 | -0.09 / 0.60 |
| Gloss from smoothness (little fine grain) | -0.19 | -0.39 / -0.05 |

Guessed normals agree weakly and for some textures point the wrong way; guessed gloss
is close to useless. Keep the shipped maps. Only these simple methods were
scored; no neural material estimator was tried.

## 7. For new parts

Buildings and props have normals and masks: derive roughness from the mask and the constant, never from the colour. Own detail repeats after 1 to 2 m and costs one
or two textures in all.

## 8. The masters in the game (observed)

Lab build, not in this source. Save 69, 1920x1080 with FSR Quality, paused, masters off and on
in one start, three starts, exit code 0 each time. The game fills its texture slots
with `UpdateSurface` and `UpdateTexture`, all on the thread that draws. The lab build hashed the
source of each copy and exchanged the texture for the draw. Hashing at bind time finds
nothing: the slots are in the default pool and cannot be read.

| Camera distance | Zoom level | Masters used (town, near, soil, units, mill) | Seen | Verdict |
|---|---|---|---|---|
| 79 m | 7, normal | 0, 0, 0, 0, not run | nothing | **no-go** |
| 35 m | 11 | 1, 1, 0, 4, 2 | nothing | **no-go** |
| 17 m | 13, nearest | 1, 1, 0, 2, 4 | finer grain only when enlarged | **no-go** |
| 12 m | closer than the game allows | -, 1, -, -, 2 | one crack in a window sill | **no-go** |

- Used in all views together: 5 of the 100 (branch office colour; windmill and shepherd's hut colour
  and normal). The other 95 were loaded, but never seen on a building.
- All 100 loaded: 1.86 s at one per frame, 224 MiB, 0 failed, 0 rejected. Longest upload 5.0 ms.
- Address space: free 1969 MiB before and after, lowest 1968 MiB; private memory +5 MiB. The reserve
  of 600 MiB is far away.
- **Cost of recognising the content: 7.2 to 7.3 s of the game thread while a save loads**, longest
  single copy 12.3 ms. The atlas slots are copied thousands of times. A product
  would have to skip these first.

Not proven: a real 4K picture (12 m at 1080p shows about the density of 17 m at 4K with a third
less detail), other saves, a large late game, the other 95 textures on their buildings.
