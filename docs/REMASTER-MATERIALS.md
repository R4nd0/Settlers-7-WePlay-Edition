# Remaster M1: materials for the wave 2 slice

> **Status: current**, 2026-12-26, except where a section names an older state; sections 1 and 2 describe the first step of 2026-12-24. Part of the [remaster documentation](REMASTER.md). In the levels Subtle and Full of the launcher setting; off until a player chooses one.

State 2026-12-24. "Observed" means seen in the running game (test copy, private
lab host), "fixture" the stand-alone program on the product's D3D9On12 runtime,
"inferred" neither. The hook draws the materials (section 5); the launcher builds `materials.bin` (docs/REMASTER-PACKAGE.md).

## 1. Verdict

| Material | Near zoom | Default zoom | Recommendation |
|---|---|---|---|
| Cliffs, boulders | large gain: broken rock instead of a blurred surface | visible, moderate: relief and cracks, no more smooth areas | **Go** |
| Mountains | same programs, not judged from near | small, mostly snow and shadow | Go with the cliffs |
| Buildings | moderate: clearer tiles, joints and mouldings | hardly visible | Go as an option; not a reason for the slice |
| Ground | large gain | clearly visible | see section 7 |

Why cliffs looked soft: the game has a detail texture only in the nearest of its
four cliff programs. In a normal view almost every cliff uses the others.

The sun highlight adds little to buildings. Their mask maps are nearly black
(mean 0 to 0.13), so most of the gain is the
stronger use of the shipped normals. More would need new mask maps.

## 2. How it works

`tools/remaster/materials.py build` runs on the player's PC:

1. It reads the shader source in the player's own `Gfx.bba`.
2. It puts `native/remaster_material.hlsl` (own code) between the helper
   functions and the pixel programs of that source. From there on, the game's
   programs call our light functions instead of the helpers of the same name.
3. An own entry sets the detail for the pixel, then calls the original program.
4. It compiles with the Windows compiler and writes `materials.bin`. The file
   contains game programs: **never commit or ship it.**

Result: 42 vertex/pixel pairs (ATI, ATIx and NV at high quality), 15 programs,
about 30 KB. Vertex programs stay original, so the depth prepass still fits.

- **Detail**: one own 1024 texture (`rock()`, procedural, 5.3 MiB with all
  mips): slope in two channels, brightness and open sky in the others. Drawn at
  two sizes to hide the repeat. Its small mips are flat, which is the fade
  with distance.
- **Mapping**: rock by its texture coordinates (about 5 m per repeat), sediment
  from three sides in world space (6 m), mountains 6 m.
- **Buildings**: normal slope increased; highlight width from the mask, narrower
  where smooth, wider where normals change within a pixel; no highlight in
  shadow (the original keeps a third there); weak sky reflection by the mask.

| Constant | x | y | z | w | Default |
|---|---|---|---|---|---|
| c216 rock | slope | brightness | cavity | second size | 1.1, 0.25, 0.8, 1 |
| c217 stone | normal | highlight (0 to 1) | sky reflection | highlight filter | 0.8, 1, 0.5, 2 |

## 3. Evidence

### Fixture

```
python tools/remaster/lease.py run --holder <agent> -- python tools/remaster/materials_fixture.py \
    --archive <Gfx.bba> --runtime <product On12 folder> --output work/materials/<fresh>
```

All 17 original programs of the table against their replacements at 1707x960, all checks passed:

- Strength 0: at most 1 of 255 levels difference (Sediment3: 2, mean 0.19).
- Default strengths change the picture; rock got 3 to 4 % darker on average (before the
  lift described under "In the product hook").
- Known pixel program with another vertex program, damaged table, damaged
  program, short file, missing file, wrong texture, group off: original drawn.
- The game's textures, samplers, constants and bound program are untouched
  after a draw. Same picture after a device Reset.

`test_materials.py` (6 tests, no game data) covers the table format, the registers
a replacement may use, the texture's repeat and its slope directions.

### Shimmer

- Fixture, quarter-pixel shifts at four distances: the change per shift grows
  with the detail, not faster. Ratio change to detail, original and
  replacement: mountains 0.29–0.35 and 0.31–0.35, buildings 0.25–0.31 and
  0.25–0.34. Rock at 0.26–0.30 and 0.29–0.31, sediment 0.25–0.30 and 0.31–0.32
  from 120 m picture width. At 40 m (near zoom) both rise from 0.16–0.20 to
  0.30–0.32: the original has no fine detail there. No value lies above those
  the game's own textures already reach (0.35).
- Game, one camera move of 0.2 m per frame: in the pixels the effect changes,
  temporal change divided by detail is 2.14 without and 2.17 with it. Both
  measurements used the first or second set of strengths, see limits.

### Game (observed)

Save 69, turn 56440, paused, 1920x1080 with FSR Quality (scene 1280x720), exact
camera, switched at run time in one start. About 170 replaced draws per frame, no
program failed, host failure 0. Fine detail in changed pixels rose from 9.4 to 11.7 and from
6.2 to 7.5 in the two default views. Regular exit, DXVK restored, profile
unchanged. Pictures stay private.

One defect was found and solved: with replacements in use the first lab host
ended the game with 0xC0000409 at exit. It kept Direct3D objects past the end of
the device. With the release in step 5 below the exit is regular.

### In the product hook (observed)

Save 69, paused, final strengths, 1920x1080 native unless noted.

- **Brightness.** At first rock was 0 to 2 % darker than the original, because tilted
  normals catch less light. `RemasterSurface` now lifts the albedo by 0.011 times
  the slope. Game picture before FSR (1696x954), blocks with rock: town -0.2 %, castle +0.5 %,
  away from the sun -0.5 %, snow -0.7 %, water +0.1 %. In the finished picture of the water view: +1.9 %.
- **On** (cliffs, bench, water view): GPU +0.14 ms, frame time and flicker the
  same, fine detail 13.0 to 14.4.
- **Off** against the build without the hook, two starts: CPU per frame 17.84 and
  17.87 ms, GPU 1.87 and 1.84 ms, flicker the same. The bench still reported one
  picture figure as changed (3.53, limit 3.48). A further start of the same build
  matched the old build as closely as two starts of the old build match each other, so that start
  was the odd one, not the build. Water and wind never repeat exactly.
- About 110000 replaced draws, no failure. Regular exit with both groups still on.

### Cost

RX 9070 XT, 1707x960, one full picture of the material, difference to the original:
rock and mountains +0.02 ms, sediment +0.14 ms, buildings +0.01 ms. Rock and cliffs
covered 20 to 37 % of the picture, so the GPU cost is **below 0.1 ms** (goal 0.5 ms;
inferred from the fixture, not timed in the game). CPU: about 0.2 us per
replaced draw in the fixture; the added work in the hook for every other
draw is not measured.

### Snow, sunlit rock and wood (2026-12-27)

Compared with DXVK at full quality on Twin Peaks, Glacier Vale, Blazing Heat and Monhaim Valley, both windows 1600x900.

- **Snow.** The game cuts sunlit snow off at white. Every shade that came later turned the flat white into slate grey or
  cream. `RemasterWhite` presses the light above .84 into the last step instead, in the cliffs, the ground and the far
  ground, and the light passes take their share from the value before the press (`SnowLight` in `remaster_ao.hlsl`).
  Only the brightness goes through that curve. Channel by channel a pale rock in full sun turned yellow.
- **Snow on rock** has drifts of its own (`RemasterSnow`). The cracks of the rock below looked like dirt on it.
- **Bare rock** in full sun keeps its colour: the brightest channel goes through the shoulder, the others follow.
- **Shadows on rock.** Hollows of the relief were as dark as the shadow of a tree and ridges in half shade as bright as open rock, so a
  tree's shadow on a boulder could not be read (Blazing Heat; with the materials off it was clear). A hollow keeps at least 62 % of the
  sun of its plain surface, the relief in the sunlight fades out with the shadow, and the sky light follows it by half.
- **Wood.** Boards that face up were bleached by up to 48 % and darkened by up to 19 %, so roofs and palisades were grey
  where the game's glow red brown. Now at most 13 % and 6 %, and a little warmer; weathered wood at most
  18 % and 14 %.

Graphics time per picture, Blazing Heat, three views, 1600x900, full quality, two starts each: before 4.93/5.50, 4.12/4.07, 4.87/4.83 ms,
after 5.07/5.29, 4.04/4.08, 5.02/4.87 ms: no difference beyond the noise (other programs ran on the card). The mist of Monhaim Valley lies differently at every start,
with DXVK too: compare several starts before calling it thicker or thinner.

## 4. Not proven

- Buildings were only looked at in the town view.
- Mountains from near, other maps and seasons, other GPUs. Shader qualities: section "Shader quality".
- Several hours, map changes and device loss in the game. The fixture covers one Reset.
- The compiler version of Windows may give other words on another PC. Inputs are
  therefore checked, not the output: allowed registers, inputs and shader model.
- Rocks at different distances: section "One look at every distance". All three editions.

## 5. Hook

**Implemented** in `native/on12_spatial_hook_materials.h` (`MaterialFeature`): items 1
to 6. Switch: `on12-material.private.command`, four 32-bit values: 16, 1, sequence, groups
(sum of 1 cliffs and mountains, 2 buildings, 4 ground; 0 off). Live report: `material_*`.
The host opens `on12-materials.private.bin` and `on12-material-rock.private.bin` at the
first switch-on; `on12_pipeline.prepare` puts them there
(docs/REMASTER-PACKAGE.md). Item 7 (masters) is still a proposal.

| Item | Value |
|---|---|
| Files | `native/remaster_material.h`; `materials.bin` made on the PC, `rock.bin` own data |
| Pair key | SHA-256 of vertex and of pixel words without comments, as in `on12_reactive_sources.py` |
| Constants | pixel c216, c217 (highest in any game program: c111) |
| Sampler and texture | s12 (highest in any game program: s10), wrap, anisotropic 4, mip bias log2(render/output) |
| Failure | original program: file or table damaged, unknown pair, compile or creation error, wrong target, switch off. If the original cannot be bound back, nothing is replaced again |

1. Global, on purpose never destroyed:
   `RemasterMaterial::Materials& materials = *new RemasterMaterial::Materials;`
   A static object would release Direct3D objects while Windows unloads the DLL.
2. Around the original call in `SceneDraw` and `SceneDrawIndexed`, **after**
   `DrawHooks` and `NativeMailboxBeforeDraw`, because those find their roles by
   the original pixel program:

   ```cpp
   HRESULT hr; { const RemasterDraw remaster(d); hr = SceneOriginal<...>(82)(...); }
   ```

   `RemasterDraw` first checks, before any `Scope`: `materials.Ready()`, `SceneOwn(d)`,
   `scene->Active()`, not `Suspended()`, not `Ui()`, `boundary->Geometry()`. Inside `Scope`
   `SceneOwn` is false. Then: `CachedTarget` is A8R8G8B8 or X8R8G8B8 of the render size,
   `CachedShaders` gives the pair, and `RemasterMaterial::Draw(&materials, context->NativeDevice(), vs, ps)`
   replaces it. Its destructor binds the original again.
   Cheaper: put the key check into the shared `Guard` of `DrawHooks`.
3. `materials.Frame()` in `HookPresent` and at the start of `SceneApply`: sampler,
   texture and constants are set again at the next replaced draw.
4. `HookReset`, before the existing work: `materials.Release(context->NativeDevice())`.
5. The host's stop path, directly before `ReleaseAutomatic()`: the same `Release`,
   and no new replacement after it.
6. Switch and strengths: `Settings.groups` (1 cliffs and mountains, 2 buildings,
   0 off), polled like the other `.private.command` files. Counters go to the live report.
7. **Masters** (not run in the game yet): in the `SetTexture` hook replace
   the pointer by `Overrides::Replacement(original)`; `Pump` in `HookPresent`; the detour of
   `VTextureObject::UploadDataMipmap` (`vBase90.dll` RVA `0x7e590`, first bytes `83 EC 10 55 8B E9`,
   only with the known file hash) calls `Forget` and `Request`; `Lost` beside step 4 and 5.
   Materials use sampler 12 only and masters the game's samplers only, so
   the two do not touch each other. Give each its own switch.

Installation: docs/REMASTER-PACKAGE.md.

## 6. For other subprojects

- **L**: `RemasterAmbient` and `RemasterDiffuse` are one place where cliffs and buildings
  get their light. Other light terms can be added there without new hook work.
- **B**: `--b "command:..."` can switch the groups once the hook has a live counter.
- **T**: judge buildings again together with the 100 masters; sharper textures
  probably show more than this material does (inferred).

## 7. Ground (group 4)

### How the game draws it (observed in recorded frames)

- An opaque base pass shows only the colour map of the landscape, which is soft.
- Up to a dozen layers per 32 m tile are blended over it, one draw per material.
  All take their colour from the same soft map and add a small detail texture
  (512 texels, 4 m repeat). At normal zoom that texture is read three mip levels
  down, where its contrast is averaged away. Only layers within 32 m have
  normals; grass and snow never do.
- Most of a meadow is covered by flat grass patches of another program
  (`PSGrassMain` in `Clutter.inc`), which take their colour from the same map.
  With new terrain layers alone the meadow stays flat and the detail shows only in
  the gaps between the patches. Both have to change together.

### What group 4 does

`RemasterGround` (three layer programs) and `RemasterTuft` (grass patches) use the
same detail at the same world position, so patch and ground join.

- Two own 1024 textures, drawn by code: `grass()` (tufts, dark root, light tip) and
  `soil()` (clods, hollows, small stones): slope, tone, height. 8 m repeat, plus the
  same turned to 14 m. All mappings repeat a whole number of times per tile: no seams.
- The next smaller mip levels get part of the lost contrast back; from 64 texels
  down they fade to flat. The mean of every level is .5: brightness stays.
- The material is recognised by its highlight exponent: 60 grass and forest, 7 snow,
  100 paving, the rest soil. Colour would fail: autumn grass is orange.
- Sun light on the slope, tone on the colour, higher parts win at layer borders, the
  soft border of the colour map is moved by up to 0.3 m, and the detail of the game gets
  up to 1.8 times its contrast where mips have averaged it.

| Constant | x | y | z | w | Default |
|---|---|---|---|---|---|
| c218 grass | slope | tone | height blend | colour border (m) | 0.5, 0.32, 0.6, 0.3 |
| c219 soil | slope | tone | height blend | colour border (m) | 0.55, 0.28, 0.6, 0.3 |
| c220 | gain of the game's detail | second size | share for snow | warm tips (off) | 0.8, 0.7, 0.15, 0 |

Tone changes lightness, not colourfulness: chroma is taken back by the tone to the power of -0.6.
Bright ground (snow, sand) gets up to 60 % less tone, or it looks dirty.

Samplers s13 (grass) and s14 (soil), mip bias +0.4. With the bias of the other
materials (-0.58) the ground shimmered up to 29 % more than the original, relative to
its contrast. Files: `on12-material-grass.private.bin`, `on12-material-soil.private.bin`
(`materials.py texture`). If one is missing or wrong, the ground stays original.

### Evidence

Fixture (all checks passed): strength 0 equals the original within 1 of 255 levels for
the three layer programs and the grass; missing or wrong textures leave the ground original.

Game (observed; one save, paused, 1920x1080 with FSR Quality, switched in one start, six views):

- Lightness +0.29 to +0.89, hue at most +0.38 degrees: inside the limits (1.0 and 2).
- **The speck guard fails**: 12 to 22 % of the ground is darker than 90 % of the
  original, limit 5 %. The guard was made for darkening effects; here lighter and darker
  marks are the effect itself. The limit was not changed.
- Fine detail of the ground: town 2.62 to 4.33, near 2.56 to 4.53, soil 3.41 to 4.32,
  shore 2.62 to 3.39, snow view 3.10 to 5.28, units 2.47 to 4.44.
- Camera move, temporal change divided by contrast: 4.17 without, 4.00 with it.
- Off against the build without group 4, two starts, town: no measure differs.
- Flicker at rest: same in town, units and far (far in the second of two runs; the first gave 0.08 to 0.14 at 1 Hz).
- The figures above are from before the tone rule. Recorded frames after it: town 4.05 to 6.18,
  near 3.94 to 6.69, snow view 5.07 to 7.84, units 3.98 to 6.74 (without FSR, so higher in total).
- Normal and near zoom: visible at once. Far zoom: no gain, the layers fade out at 150 to 192 m.

Other landscapes (observed; seven places each, the last one almost without ground):

| Map | Ground | Mean chroma | Largest place | Lightness, largest |
|---|---|---|---|---|
| Forest Realm | autumn | -0.3 % | -1.5 % | +0.63 |
| Whitewater Falls | summer | -0.1 % | -1.3 % | +0.91 |
| Glacier Vale | snow, autumn | +1.0 % | +2.5 % | +1.01 |
| Blazing Heat | desert | -0.2 % | -1.1 % | +0.73 |

- No wrong colour, seam or tiling seen. Whitewater Falls ran just before the rule for bright ground.
- Fine detail with ground divided by without, all but Forest Realm: 1.52 at 36 to 48 m, 1.35 at 72 to 84 m, 1.20 at
  84 to 96 m (another mix of views), 1.43 at 108 to 120 m, 1.26 at 120 to 132 m, 1.11 to 144 m, 1.02 to 168 m, then 1.00: no visible edge.

### Cost

- GPU: fixture +0.001 ms (layers) and +0.015 ms (grass) per full 1707x960 picture;
  game at most +0.21 ms.
- **Game thread, processor cycles, on and off in turn: +0.33 to +0.45 ms in the town view, above
  the limit of 0.3 ms.** The near view gave +0.58 ms before and 0.0 ms after the
  decision for consecutive draws was kept; another thread still pays 0.6 ms there.
- Cause: D3D9On12 pays for the first draw after every change of program
  (replay of recorded frames: +0.46 ms when changed per draw, +0.04 ms when kept bound).
- Keeping the replacement bound until the game changes programs measured +0.24 ms (town) and
  +0.25 ms (near) in a lab build. **Not in this source**: it needs calls in
  `on12_spatial_hook_device.h`, and whatever reads the bound pixel program after a draw
  (`ObserveMotionPose`) would see the replacement. The owner of those modules has to decide.

### Not proven

The other maps, other GPUs, long sessions, the change of layers while zooming.

## Relief (bit 8 of the material switch)

Rock, walls, roofs, paving and earth get depth: parts nearer to the eye cover others, and
they throw a small shadow away from the sun. It works only together with the bits 1, 2 and
4 and is off unless asked for: `15` = everything, `31` = everything with fewer relief
samples (bit 16), for the subtle look and weaker cards. Roads and yards have their own part
(REMASTER-ROADS.md).

**How.** The game ships normal maps, which hold slopes, not heights. The height along a
line is the sum of the slopes on it. Each place is as high as it stands above eight places
round it, always the same ones, and is shifted by that height; a line from there toward the
sun gives the shadow. Until 2026-12-26 heights counted from their mean along the line of
sight. That line turns with the camera, so near rock crept and swelled under a moving view. Lengths are
world units: screen derivatives of the view vector turn them into texture steps, whatever
way the texture lies on the model. Earth uses the height channel of our soil texture,
paving the game's own normal map, which the game drops beyond 32 m and the relief keeps.

**Limits built in.**
- It fades out where a pixel is as large as the relief, and where a surface is seen from
  its edge. From afar the picture is the one without relief.
- A way in the texture has a longest length. Buildings share one texture and small stones
  a small one; a longer way would show the neighbour's colours.
- The slopes are read as coarse as the steps are long. Read finer, neighbouring pixels meet
  different bumps between the same steps and near rock tears into a comb (campaign map 6 at
  the waterfall). Fixture mode `streaks` guards it: near, from the side, texture drawn out.
- The shift follows one height per place, so it moves smoothly over the picture. The price: parts no longer hide
  others with a hard edge.
- Ground (2026-12-26): the paving layers also hold single light pebbles in soil. As high as paving stones they threw
  hard black shadows, seen as dark patches that came and went with the distance. Their relief is now flatter, its
  shadow has under half the strength, and it is gone before a stone is as small as a pixel.
- Where the texture is drawn out over the surface it has no true heights: relief whole up to
  2 : 1, gone at 4 : 1.
- Cut-out textures (fences, holes in roofs) get the shadow only; their outline stays.
- No relief without a view direction: the far cliff levels, mountains, models without a
  highlight. Grass has none either.

**Depth, motion, FSR.** The replaced programs write no depth and move no vertex. Depth and
motion stay those of the surface, exactly as without relief. The shift inside the texture
is therefore invisible to FSR and frame generation; it is bounded by the height range and
changes slowly with the view. No draw, pass, texture or render state is added; the frame
sets two more constants (c221, c222).

**Settings** (`Settings` in `native/remaster_material.h`): `relief` = height range in cm of
rock, stone and ground, and the strength of the shadow; `steps` = samples along the view
and toward the sun, slope gain of rock and stone. The loops read the step count from the
constant: bit 16 sets 5 instead of 12 steps toward the sun, with the same programs.

**Measured.** Fixture, one full 1707x960 picture: rock 0.06 ms without, 0.29 with bit 16, 0.50
full; roof 0.06, 0.16, 0.25. Since the cure against torn near rock:
rock 0.07, 0.37, 0.76; roof 0.06, 0.21, 0.35. The game figures that follow are from before it. Game (one start, 1920x1080, FSR Quality, everything else on, 7 against 15):
graphics card +0.52 ms town, +0.50 ms water, +0.19 ms far. By pixel count about 0.9 ms at 1440p,
not measured there. Flicker at rest: same. Game thread: same within a noise of 1 to 2 ms, so a
small cost would not show; no draw or pass is added. `materials.bin` grows from 44 to 81 KB.

**Seen.** Near: rock, window reveals, shutters and wall joints look modelled. Normal zoom: roof
tiles and rocks are crisper side by side. Town zoom and earth: hardly any difference. Bit 16
looks almost like the full level. Seen on one autumn map, paused; not judged in motion.

**Real tessellation.** See the next section: it is done with denser meshes.

## Carts and ships

`PSDiffuseNormal*` draws about 1200 materials: every house, the castle, stone piles, tents,
deer, and also the merchant's cart, the carriage with its horse and the big ship. Only
these get a near view of wood grain, iron and sail cloth, at the full level (bit 8, relief).

- **Recognition:** the texture itself. Cart and ship are told by the colour of four flat
  places of their base texture. Checked against all 3061
  textures of `Gfx.bba`: the cart's files differ by .02 at most, the next texture by .118;
  the ship's next by twenty times its limit.
- **Look:** grain along the drawn planks, deeper joints, a dull shine on wood, a narrow
  light and a horizon on iron, light through the sail. Player colours and strongly coloured
  places keep their tone. Full up to 2.2 cm per pixel, gone at 5 cm.
- **Everything else:** unchanged to the last bit. The fixture's picture with one of the four
  places painted over is identical (0 of 255) with the programs before and after, six programs, both textures.
- **Not covered:** small rowing boats and the broken carts of the landscape; they share
  their textures with piers and other doodads.
- **Cost for all other models:** one full 1707x960 picture on an RX 9070 XT, full relief: .25 to
  .26 ms before, .26 to .27 ms with the recognition; the two programs without a mask .03 and
  .05 ms. The cost of a picture full of ship was not measured.
- **Seen in the game:** the ship of Amber Coast from three near sides and from afar
  (2026-12-25). The cart only in the fixture: no save at hand has a merchant on the road.
- **Fixture:** mode `craft` (near a different picture with the same brightness, far and
  without relief the house's own look).

## Surfaces (bit 32 of the material switch)

Walls, plaster, boards, tiles, thatch, dressed stone, metal and cloth of the houses, the castle
and small objects get a fine structure of their own, drawn by us, on top of the game's picture.
The picture itself stays: no enlarged and no exchanged textures.

- **Class map** (`tools/remaster/material_classes.py`, on the player's PC, standard library only):
  one cell per 4 texels, about 4 to 10 cm on the house, says which material is painted there and how the
  grain runs. A general rule reads colour, contrast and direction from the compressed blocks;
  `material_regions.py` (houses) and `props.py` (small objects) hold the metres per picture
  width, corrections per texture and rectangles for places the rule gets wrong. Ornament, leaves,
  blue and violet things: "keep", nothing is added. The second byte of a cell names the drawn stone, tile or
  plank it belongs to: every cell climbs to the brightest one near it, so the dark painted joints part
  the pieces (planks are taken long along the grain); 1 to 255 at random per piece, 128 for none.
  Statues and white stone have none: grain and hollows only, no patches. File `S7CLAS01`, layout in the head of the module.
- **Drawings** (`surfaces.py`, `props.py`, own part, numpy): one 2048 x 1536 picture with 12 squares of
  2 m each: slope, tone, height. Smaller levels get part of their lost contrast back.
- **Recognition:** in the pixel program, by four places of the last level of the bound file. The game binds each
  file `_l0` to `_l3` as a picture of its own, so each has its own key.
  No work per draw on the processor. Unknown picture: the look without this part.
- **Restraint** (after dev.3): the drawn relief, tone and cavity of rock run at about half strength and plaster at .45, because fine cracks at full
  strength broke the painted planes into an even dark net. The chips in the red plaster of the warehouse are the game's own picture.
- **Middle scale** (`RemasterSurfaces`, 0.1 to 3 m, what the normal zoom shows): tone, warmth and a small tilt
  per stone, tile and plank; the painted forms of 3 to 30 pixels clearer (two rings of reads around the place);
  hollows darker and edges lighter, from the curvature of the normal map; the picture read
  crisper than the sampler does. All of it is measured with the player's colour mixed in as the game
  does it: cloth in player colours is black in the picture, and counted as a hollow it made pale
  stripes nearly black (the round tent, 2026-12-26). Folds and hollows on pale cloth have about a third of
  their strength on brown canvas. `SurfaceAge`: streaks of rain down walls, olive moss in the
  joints of stone, tile and board the sun does not reach, bleached boards. Whole up to 16 cm per pixel, gone at 45 cm.
  Small objects have `PropMiddle` (`remaster_material_props.hlsl`) on top.
- **Fine drawing**: two sizes (2 m and 6.9 m) turned along the grain; steps back in painted joints.
  Whole up to 5 cm per pixel, gone at 13 cm.
- **Fades** go by metres per pixel, never by the level of a model, so a change of level brings no step.
- **Light** (`SurfaceLight`): metal, cloth, straw, tile, wood and leather answer in their own way; plaster is matt.
- **Not there:** darker feet at the ground and soot by height. The program does not know the height above the
  ground, and all free constants (c216 to c223) are taken.
- **Window glass** (`PSWindowMain`): the sky, more at a flat angle, and a small reflection of the sun. Each pane lies a
  little differently. The amount is taken back where the game lights the window at night.
- **Files:** `on12-material-classes.private.bin` (14 MiB, archive part) and
  `on12-material-surfaces.private.bin` (16 MiB, own part), read strip by strip into video memory
  when the bit is first used. Samplers 13 and 14 are shared with the ground: the two take turns.
- **Fixture:** `materials_fixture.py --mode surfaces`; tests `test_surfaces.py`, `test_props.py`.
- **Figures:** contrast of the forms of 3 to 30 pixels at normal zoom, fixture: +31 to +68 % on houses and castle, mean
  brightness 0.97 to 1.02. RX 9070 XT, a whole 1707 x 960 picture (1440p with FSR quality) of one house: +0.16 to
  +0.20 ms, 15 m and 55 m across. The processor sets two samplers when houses and ground take turns, nothing per draw.
  Bit off: bit-identical picture.

- **Calmer since 2026-12-26** (the owner found stone, wood and houses too rich in contrast and colour): the added contrast of the painted
  forms is halved and bent (`.5 x / (1 + .8 |x|)`), strong colours of stone, plaster, wood and tiles step back by 10 to
  26 %, and the normal maps of stone are sharpened less (.5 instead of .8). The figures in this section are from before.

### Light stone in the sun

The game's own program cuts `colour * (ambient + sun) + highlight` at white, so light stone in the sun lost its
drawing before any later pass (with every pass off as well). With surfaces on, `SurfaceLit` bends stone and plaster
softly towards white instead: the drawing is taken out, the light under it is bent from 0.86 on, the drawing is put
back, and the sum ends just below white. Nothing below that is darkened. The indirect light of `remaster_units.hlsl` uses the uncut light for the same
reason. White and rose stone may be darkened but hardly lightened, or ledges and window stones become lamps.

A castle under the mouse cursor is brightened by the game and burns out far more (38.7 % of a lit wall at white against
3 to 4 % without the cursor). The highlight stays as it is; compare castle pictures only with the cursor elsewhere.

Measured in the game, surfaces on against off, contrast between 3 and 30 pixels: castle without the cursor at 23 to
35 m brightness 1.04 to 1.06, contrast +25 to +44 %; at 15 m the lit wall 0.97 and +29 %, a wall in the shade 1.03 and
+92 %; pixels at white in the whole picture 2.6 to 1.7 % (15 m) and 0.8 to 0.5 % (23 m). Gable of the trade office 1.04.
In the dissolve between the near and coarse house model brightness moves by about 1 %, contrast by about 2 %.

## One look at every distance

Rocks and cliffs changed in brightness and sharpness while zooming. Two separate causes, both in the
engine itself, so the original does it too. Neither lies in "single rock or group": both use the same programs.

**1. Fewer pictures with each level** (`S7_ROCK_SHADING=1`, `native/rock_shading.inc`). When the engine sets up a mesh of
a rock (0x970960), it picks one of three branches by the level of detail:

| Level | Lost against the level before |
|---|---|
| 1 | detail picture (it darkens and sharpens) |
| 2 and more | cover of grass or snow, shine, light at the edge, direction of the view; so our relief too |

A shader alone cannot cure that: a program only gets what it declares, so at level 2 cover, detail and their constants
are left over from the draw before (seen in a probe of the draws). The levels do carry the same pictures and parameters,
so the hook sends every level through the engine's branch for level 0. A mesh without all four pictures and its
parameters keeps the program of its level. The sorting key is as before. The number of the level goes to the host in the
unused fourth part of c33, because the denser meshes choose their edge length by it.

**2. No shadow in far cells** (cured in `lod_dissolve.inc`). Beyond 350 m of distance (about 245 to 270 m of depth when
looking down) a map cell goes into its group with the colour pass only (AND DL,1 at 0x971C6E). None of its rocks
cast a shadow from there on, although the shadow maps reach 512 m: shaded cliff sides turned sunlit, whole cells at once.
The patch puts those rocks into the shadow maps one by one, with the mesh of their group.

**Measured** (films of `lodfilm.py`, save 69, zoom, 1920x1080 native; rock pixels that change by themselves):

| | Cures off | Cures on |
|---|---|---|
| +400 % detail, steps 4, 5, 6 (the jump) | 697, 1047, 1872 | 0, 0, 0 |
| Normal detail, sum of 19 steps | 7640 (plain original: 29702, other look) | 2487 |

At +400 % only cause 2 counts: rocks keep their near mesh there, and the shading alone changed nothing. At normal
detail the film at +400 % serves as the reference (near mesh, near program). Mean light of the rocks from 120 to 180 m:
117.4 there, 111.1 without the cures, 118.8 with them; 180 to 240 m: 95.6, 88.4, 96.7. Sharpness 180 to 240 m: 16.6, 14.7, 15.9.

**Cost** (map 7, 1920x1080 native, three stops of the zoom, card shared with other work). Far shadows, switched eight times
within one start: 2000 to 3000 more rocks for the shadow maps, GPU +0.2 to +0.7 ms, main thread +0.2 to +0.8 ms at normal detail
and 0 to +1.3 ms at +400 % (spread there up to 3 ms, so only an estimate). Shading, two starts at normal detail: GPU -0.3 to +0.7 ms, main thread not separable from the spread.

**State.** Both parts are in the adapter since 5410a502 (`rock_shading.inc`, switches `S7_ROCK_SHADING` and `S7_LOD_DISSOLVE`);
final films and cost: docs/REMASTER-LOD.md, "Final state before the release". With the final adapter far shadows alone cost GPU
+0.4 to +0.7 ms, main thread up to +0.3 ms at +400 %. Addresses: Ubisoft History here, Steam `native/steam_lod.h`, Gold `native/rock_shading.inc`. Films on
save 69 only; snow and other seasons were not looked at. That the level arrives in c33 was tested on synthetic memory, not read in the game.

**What is left.** Some rocks of the game have another *shape* at level 1: an upright boulder becomes a flat one at about
126 m on save 69. The plain original does the same, it is the mesh itself. It dissolves, and with more detail it moves
further away. Mountains need nothing: their renderer holds one program for all levels (0x96D64B and the three after it).

## Rock geometry

Rocks and cliffs get more triangles: rounder outlines instead of corners several metres
apart, clefts between blocks and slow waves in the surface. Switch
`on12-geometry.private.command`: 0 off, 1 fewer triangles, 2 all. It needs no data file and
does not depend on the material switch. Files: `native/on12_spatial_hook_geometry_mesh.h` (the mesh work, no Direct3D),
`native/on12_spatial_hook_geometry.h` (host part), `native/on12_spatial_hook_geometry_test.cpp`.

**Why not hull and domain stages.** D3D9 has none, and D3D9On12 builds its pipelines from the
D3D9 programs. Own pipelines would need the game's 20 cliff vertex programs as domain
programs and the draws of three passes taken out of On12, for a gain that the way below has too:
no level depends on the camera within a mesh, so nothing is lost by making it once.

**What the game has** (recorded frames, three views). Every rock mesh has its own small buffers, filled
once, 24 bytes per vertex, eight copies for batches. 28 to 320 triangles for a rock of 5 to
23 m, edges of 3 to 11 m. All passes (depth, shadow map, colour) draw the same buffers.

**How.**
1. The first draw in the colour pass names the mesh. Between two frames the host reads its
   two buffers (system memory, no wait) and a pool thread makes the denser mesh.
2. Every triangle becomes up to 8 x 8. The new points lie on a curve through the game's
   own normals (PN triangle), at most 70 cm from the flat triangle, then clefts and waves
   are added along the normal. Small rocks get a share by their height. Normals and tangents follow.
3. Points on an edge are computed from that edge alone, so both sides get the same bits: no
   cracks. An edge without exactly two sides keeps its line.
4. Between two frames the new buffers take the place of the old ones in every pass at once.
   Shadows, depth, SSAO and camera motion fit without further work.
   One mesh per frame; in the first frames of a world as many as fit into 8 ms (`ON12-LOADING.md`).

The four distance steps of a rock are four meshes of the game. The three nearer ones get
edges of about 70, 110 and 200 cm (switch value 1: 110, 170, 300), the farthest stays.
Pebbles (edges under 60 cm) and mountains stay. A mesh not drawn for 1800 frames goes;
one mesh every 16 frames is compared with the game's buffer and dropped when the game has refilled it.

**Streaks.** The first version drew the texture of some rocks out into streaks. Not the
mapping of the game's meshes was at fault: colour and detail of the light rock are projected
from three sides by world position, and the side is chosen by the vertex normal.
Two things made that normal lean away from the surface:
- The new mesh itself. The capped curve and the clefts changed the surface more than the
  normals. Over all meshes of a view 4.5 % of the area was drawn out more than threefold
  (in most of the game's own meshes under 1 %). `Follow()` now takes the real normal at each point and lets the
  shading normal lean 22 degrees from it at most: 1.5 %. The test holds that limit.
- The game's own program. Rocks are scaled unevenly in the world and their normals follow
  wrongly, so whole triangles are projected edge on, without the new mesh too.
  `RemasterSides()` in `native/remaster_material.hlsl` takes the real surface from the
  screen derivatives of the world position. A side loses its share as the surface
  turns edge on to it. The change is slow on purpose: a threshold showed the single
  triangles. It covers colour, detail and own relief alike, at all four distances of the
  light rock and for the detail of the near dark one, about 30 instructions, no sampler.

Not covered: the dark rock's colour and the normal map of both lie on texture coordinates.
Their texture is an atlas of separate patches with empty space between them. It does not repeat, so it
cannot be projected by world position. About 4 % of the area is stretched more than
threefold there, in the original as well.

**Limits.** The game's own buffers are only read. Collision, placement and simulation use
other data and are untouched. The new buffers lie in the default pool, at most 48 MB (24 MB
with value 1), and go before a device reset. When they are full, meshes not seen for 120
frames go first; a mesh without room stays as it is and is tried again after 300 frames.

**Cost** (value 2, 1920x1080, card shared with other work, four pairs each). Rock view of
map 5: 1021 draws per frame, 12.7 MB, GPU 2.4 to 3.3 ms per frame (spread 0.4). Forest: 818
draws, 11.5 MB, 2.6 to 2.9 ms (spread 0.3). Main thread: no difference above the spread of 0.6
to 1.6 ms. Private memory of the game: +2.5 MB. Reading and uploading takes about 2 ms of the
render thread per mesh, once; building takes up to 28 ms on a pool thread.

**Terrain: no.** Its grid already has a point every metre (33 x 33 per 32 m tile), and units,
buildings, roads and plants stand on exactly that surface. More points add nothing without
a new height, and a new height would lift the ground over feet and doorsteps.
Its relief stays in the pixel program (previous section).

## Shader quality

`python tools/remaster/quality.py --archive Gfx.bba materials.bin water.bin foliage.bin`
counts, per quality, the draw programs the files replace, and fails if a quality is
covered only in part. History and Gold give the same result (2026-12-24):

| Shader quality | Rock, stone, ground, water, foliage | Why |
|---|---|---|
| High | covered, 168 of 168 records | |
| Medium | covered, 168 of 168 records | Same programs as High; only the river has its own, and `water.py` builds it |
| Low | original, 0 of 168 records | Another renderer, see below |

Medium therefore adds no bytes and no build time.

Low has no scene depth, no deferred shadow, and fog inside each program. The upscaler and
the frame effects get no input there. A trial compile with `LOW` fits for rock, ground
and grass (about 100 KB and 4.6 s with stone), but seven of the nine stone programs need a
texture, constants or inputs that Low does not supply, and the water needs the depth. That
would put new ground beside old buildings and water, so Low has no pairs.

**What a player can reach.** The launcher saves and starts On12 only with lighting
(`ShaderQuality`) High and the game's antialiasing off. Lighting alone selects the shader
library, for the water too: with a water file that holds only the High programs every
water draw is replaced at `WaterQuality` 0, 1 and 2.

Game (observed 2026-12-24; save 69, paused, 1920x1080, one start per row, 4 or 5 views):

| Lighting | Textures, objects, distance, shadows, water, clutter | Effects (shadows, SSAO, depth of field, sun shafts, parallax) | Result |
|---|---|---|---|
| High | all 0 | all off | all parts draw, none fails |
| High | all 1 | all on | all parts draw, none fails |
| High | all 2 | all on | all parts draw, none fails |
| Medium (lab only) | all 1 | game default | all parts draw, none fails, FSR runs |
| Low (lab only) | game default | game default | no draw replaced, no FSR, no frame effect |

At Medium the river is still replaced with only its Medium program loaded, so the game does
use that library. At Low the host tells it by `material_pairs`, `water_pairs` and
`foliage_pairs` 0 and `temporal_reject_reason` not 0; the `*_active` fields stay 1.
Mixed levels, a change of level in a running game and other maps were not tried.
