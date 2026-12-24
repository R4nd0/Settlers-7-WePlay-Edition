# Remaster T1: textures and asset pipeline

State 2026-12-24. Result of subproject T, first part: what HD textures can
achieve, what they cost and how they reach the screen without changing an archive.
"Observed" means seen in the running game (Ubisoft History test copy),
"fixture" a small stand-alone program, "inferred" neither.

## 1. Recommendation

**No-go, after a run in the game (section 8):** the larger masters that lie unused in the
player's own `Gfx.bba`. 100 textures (80 building, 17 prop and 3 effect files, section 6),
original DXT format, 224 MiB on disk. They load and show correctly, but nobody sees them: at
normal zoom the game does not load its own finest level, so no master is used at all; at the
nearest zoom the difference needs a magnifier.

**No-go:** AI enlargement of the whole texture set, AI for normal and mask maps,
and normal or gloss maps guessed from the colour picture.

**Open, only as an experiment of subproject M:** cliffs and mountains. They are
the really coarse surfaces (12-24 texels per metre), and no master exists. New
own detail textures and normals in the shader promise more than enlargement.

HD textures are therefore not a part of the remaster. The
buildings already have normal and mask maps; light and material shaders
(subprojects L and M) can use far more from the shipped files than they do now.

## 2. Inventory

```
python tools/remaster/assets_inventory.py --archives <folder with Gfx.bba and Shr.bba> --executable <Settlers7R.exe> --output work/assets/inventory --detail --sheets
```

Reads only, takes about 30 s, writes private lists and contact sheets below
`work/`. `--compare <folder>` checks another edition: Gold has the same texture
content as Ubisoft History, no difference.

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

Normal maps are DXT5nm (x in alpha, y in green). Masks carry the specular
strength in green; the use of the other channels depends on the
shader and was not worked out. There is no roughness map; the specular exponent is a material constant.
Main material classes in the models: DiffuseNormalSpecular 741 uses, Roof 265,
DiffuseNormalSpecularAlpha 227, Window 151, Diffuse 147, RoofAlpha 129,
ConstructionSite 80. Units are drawn almost entirely with the plain diffuse class.

## 3. What looks soft

Screen density, observed (save 68, metres to pixels, middle of the picture /
near the lower edge). Level 5 is where a map opens; 13 is the closest.

| Zoom level | 1440p | 4K |
|---|---|---|
| 1 (whole map) | 2 / 3 | 4 / 5 |
| 5 (default) | 14 / 23 | 21 / 35 |
| 7 | 22 / 37 | 34 / 55 |
| 9 | 25 / 40 | 37 / 60 |
| 11 | 50 / 110 | 75 / 166 |
| 13 (closest) | 100 / 191 | 149 / 286 |

Texture density in texels per metre (from the models, 10 % / median / 90 %):
units 217 / 389 / 475, buildings 64 / 102 / 208, props 9 / 100 / 525.

A texture is soft where the screen has more pixels per metre than it has texels.
Ranked by benefit:

1. **Cliffs and mountains** (12-24 texels/m): soft from the default zoom at 4K
   and from level 7 at 1440p, and large in the picture. The cliff shader already
   adds a three-way detail texture, so the visible sharpness is better than the
   number. No master exists.
2. **Coarse buildings** (33-70 texels/m: bone church, farm, enchanted tower,
   bridge church, camp, windmill): soft from level 11. Nearly all have masters.
3. **Median buildings** (about 100): soft only at levels 11-13, mainly at 4K.
4. **Terrain:** a 2048 colour map plus repeated 512 detail textures. The repeat
   length is set at run time and was not determined, so its density is unknown.
   The detail textures are differences around middle grey: a wrong mean tints
   the whole ground.

Do not touch: units (never coarser than the screen up to 4K), UI
(subproject U: text and icons need vector or own art), water and effects
(animated, soft by intent), height maps, snow and emission masks, trees (alpha
edges decide the picture; subproject V).

At default zoom at 1440p **no building texture is the limit**. More detail there
is only more to filter and can shimmer. Extra sharpness at normal zoom has to
come from reconstruction and light, not from textures.

## 4. Memory budget

The executable is large-address aware: 4 GiB of address space.

Observed in the game (1280x720 window, FSR Quality with frame generation,
texture quality 1; saves 30, 68, 69, small to medium settlements). MiB:

| Moment | Free address space | Largest free block |
|---|---|---|
| Main menu | 2541 | - |
| Save 68 open | 2061 | - |
| All zoom levels | 2029-2052 | - |
| After a tour over 16 points of the map | 1937 | 1886 |
| Save 69 loaded as second map | **1796** | 1730 |

Video memory 511-577 MiB dedicated, 70-96 shared. The game streams its textures
through a **fixed set of slots** (`Config\FormatPool.txt`, `Display.ini
StreamTexturePoolSize`). Textures were 346-349 MiB at every zoom level and on both
maps. So the number of simultaneous replacements is bounded too: at most
about 277 MiB if every 1024 slot held a 2x texture, 224 MiB for the whole
recommended pack.

What one more texture costs (fixture, product runtime):

| Kind | Address space per MiB of texture |
|---|---|
| Managed pool (64 textures 2048 DXT1, 171 MiB) | **1.4** (+235 MiB) |
| Default pool, same textures | about 0 (0-2 MiB) |
| Default pool, 341 MiB of 4096 DXT1 | +72 MiB once, for heaps |

D3D9On12 keeps a system copy of managed textures. Replacements must be in
the default pool; then only video memory grows.

Hard budget (defaults in `assets_override.h`):
- all replacements together at most **512 MiB video memory**,
- **no new replacement below 600 MiB free address space**,
- one replacement at most 24 MiB, one in flight,
- managed-pool replacements are forbidden,
- allowance for the process: 100 MiB of address space.

Limits of this evidence: no save with a really large settlement exists in the
test copy. An earlier 10-minute zoom stress reached 2.66 GB of private memory
([ON12-FRAME-GENERATION.md](ON12-FRAME-GENERATION.md)), which would leave roughly
0.8 GiB. Texture quality 2 doubles the pool (270 to 540 MiB, computed from the code,
not measured) and would leave roughly 0.45 GiB; the 600 MiB rule then
keeps the originals. Before release, measure a large late game at quality 2.

## 5. Override by content

`tools/remaster/assets_override.h` is the mechanism, `assets_fixture.cpp` its proof:

```
python tools/remaster/assets_fixture.py --output work/assets/fixture --runtime <product On12 folder> --mode override --mode memory --mode formats
```

- Identity: SHA-256 over width, height, format and the finest level. 1.05 ms for a
  2048 DXT1 (2 MiB), once per upload. Names and archives are not involved.
- Pack: `index.bin` and `pack.bin`; each payload has its own SHA-256. The
  original keeps drawing until the replacement is read, checked and uploaded.
- One reader thread; at most one upload per frame: 1.1 ms for 2048 DXT1, 3.2 / 5.2
  ms for 4096 DXT1 / DXT5, slowest 12 ms.
- Fixture result, all 22 checks passed: replacement drawn including small mips;
  missing pack, impossible size, damaged data, unsupported format, exhausted
  video budget and low address space all leave the original; device reset
  restores the original, then the replacement comes back.

### Formats

| Format | Stock Windows and product runtime | With the proposed edit |
|---|---|---|
| DXT1, DXT5, BC4, BC5 | yes | yes |
| BC7 | no | yes, drawn in the fixture |

BC7 needs five small edits in the mapping layer (`assets_on12_bc7.py`, private
build only). **Not needed now**: the masters are DXT and stay bit for bit. BC5/BC7
mip chains must stop at 4x4, because D3D9 sizes these formats per pixel.

### Hook proposal for the owner of `native/on12_spatial_hook.cpp`

Streamed textures do not pass `Reload`. The game fills fixed slots through
`VTextureObject::UploadDataMipmap(int level, const char* data, int size)` in
`vBase90.dll`, RVA `0x7e590` (thiscall, `ret 0Ch`, first six bytes `83 EC 10 55 8B E9`).
The file is the same in all editions (SHA-256 `adaedb32...2c7c0d`).

1. Accept only the known file hash and the expected first bytes; otherwise the
   feature stays off.
2. Detour `0x7e590`. For level 0, call `Forget(this)` first (slots are reused) and put the
   original pointer back into `+0x54`. Then hash `data` with width `+0x38`, height
   `+0x3a`, format `+0x3f`; accept only a `size` equal to that level; call the original; call
   `Request(this, key)`.
3. In `Present`, after the presentation work: `Pump`, one replacement per frame.
4. Before `Unload` (`0x7faa0`), `OnLostDevice` (`0x7ef20`) and device `Reset`: restore the
   original, then release the replacement. `Unload` releases whatever stands in `+0x54`; a
   replacement left there would be released twice and the original leaked.
5. Switch off by default; off means no detour. Counters go to telemetry.

Two ways to show the replacement: (a) exchange the pointer in `+0x54`, or (b)
exchange it in the existing `SetTexture` hook by a map from original to replacement.
**Prefer (b)**: the engine's object stays untouched, step 4 cannot corrupt a
reference count, and state-block restores must be covered as the hook already does.
It costs one lookup per bind.

Inferred, to be confirmed in the first lab run: upload and draw happen in the
same thread; the finest file always arrives as level 0; texture coordinates and
mip bias depend on nothing but the texture (the shaders read use normalised
coordinates). The detour itself has not run inside the game; section 8 used another way.

## 6. Generators

### The masters

`Gfx.bba` contains 349 `HighRes` files that the game never loads; 120 are
larger than the shipped texture. 100 are the same picture in the same format and
usable. 20 are refused automatically: another version (camp tents,
signposts), another format, or a mask the game cleared.

```
python tools/remaster/assets_generate.py masters --archives <folder> --inventory work/assets/inventory --texconv <texconv.exe> --output work/gen/pack-masters
```

Buildings 23 diffuse, 28 normal, 29 mask; props 6 / 6 / 5; effects 1 / 1 / 1.
The finest level is copied unchanged, texconv only makes missing mips. All 100
payloads read back correctly. Some masters are 2x in width only.

For the product, `texconv` (DirectXTex, MIT) can be replaced by a small mip
encoder of our own or be shipped with its licence text.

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

## 7. For subproject M

- Building and prop materials can start now: normals and specular masks are
  there. Roughness has to be derived from the mask and the material constant, not
  from the colour picture.
- Units have no normal maps. Improve them by light, not by guessed normals.
- Cliffs and mountains: own tiling detail albedo/normal at 1-2 m repeat, applied in the
  replaced shader, is the first candidate. It costs one or two textures in total.
- New own textures use the same pack or a file of our own; count them against
  the 512 MiB.
- A later material map per texture can use the same identity as key.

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

## 9. Next steps

None for the masters. The pack tools stay for textures of our own. The time goes to light and
materials.
