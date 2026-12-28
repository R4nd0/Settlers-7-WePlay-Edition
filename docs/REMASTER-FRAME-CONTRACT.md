# Remaster frame contract and pass graph

> **Status: current**, 2026-12-26: contract version 5 and the pass graph are in use. Part of the [remaster documentation](REMASTER.md). Figures marked "first version" or 2026-12-24 are older than the present passes.

What native D3D12 passes in the x64 worker can use per frame, where each value
comes from, what it costs, and how passes are added. Contract version 5.
The launcher switches the passes on with Subtle (511) and Full (32248).

**How sure.** *Observed* = seen in the running game. *Source* = read in the
game's own shader programs (High profile). *Fixture* = our test programs.
*Inferred* = conclusion, not yet seen. The observed frame is one run of a
separate test copy on 2026-12-24: save 68, 1280x720, world open (checked
in the captured image), shipped On12 host with its existing read-only probes.
A second capture the same day adds save 69 at 1920x1080 with eight views
(town, forest, water, far zoom, near zoom, toward the sun, away from it, snow).
Other editions and quality levels were not observed.

## 1. Verdicts

| Input | Verdict | Format today | Cost to add |
|---|---|---|---|
| Depth | **available** | R32F device depth, shared | none |
| Motion | **available** | RG16F render pixels, shared | none |
| Camera, projection, jitter | **available** | `Frame.camera`, `jitter_x/y` | none |
| Normals, geometric | **rebuildable** | from depth in the worker | in "surface", section 6 |
| Normals, smooth or with normal map | **not available** today | – | extra target plus patched shaders, 4.3 |
| Material class per pixel | **rebuildable** | – | extra target in the depth prepass, 4.2 |
| Sun direction and colour | **available in the host** | pixel constants c5–c7 | one read per frame, 4.1 |
| Sky colour, ambient | **available in the host** | c8, c12–c17 | same read |
| Shadow result per pixel | **available in the host** | A8R8G8B8, render size | one copy per frame, 4.4 |
| Shadow maps (cascades) | **not available** as a set | one G16R16F 1024 target, overwritten per cascade | copies and matrices, not recommended |
| Scene before grading and bloom | **available in the host, 8 bit** | A8R8G8B8 | one copy per frame, 4.4 |
| Scene in HDR | **not available** | – | change of the scene target and all material shaders |
| Game's own ambient occlusion | **rebuildable**, only if that option is on | half size (source) | one copy |
| Draw classes (world, sky, water, transparent, UI) | **available in the host** | shader hash pairs | none |

## 2. Order of a frame (observed)

Per frame about 2,619 prepass draws, 2,904 opaque and 923 blended colour draws.

1. Tree billboard atlas (cards of 64 in 1024; with High quality 128 in 2048). All cards when a map opens, then one a frame.
2. **Depth prepass** into R32F at render size: terrain, water bed, half-size
   copy, clutter, trees, entities, cliffs, mountains. 10 pixel and 26 vertex
   programs, plus a clear pass.
3. **Shadow**: G16R16F 1024 map, then its cull and mask pass into an A8R8G8B8
   screen mask; the map is reused for the next part; terrain mask last, added.
4. Sky at half size, clouds, and a 1/4 size world for water reflection.
5. **Main colour** A8R8G8B8 at render size: sky, terrain, blended terrain
   layers, decals, clutter, entities, mountains, cliffs, trees. The opaque
   programs test depth for equality and do not write it (source).
6. Scene copy at half size (R5G6B5), river and ocean, blended effects,
   particles (additive and alpha).
7. **Glow** objects into a separate A8R8G8B8 target (144 draws), then blur
   chain 1/2, 1/4, 1/8.
8. **Composite**: reads depth (s0), scene (s1), glow (s7–s9); writes A8R8G8B8.
9. UI.

Not seen in this frame, so *source* only: the game's ambient occlusion pass
(option off in this copy), depth of field, sun shafts and a
bound colour table (the probe cannot describe volume textures).

With the option `Fog=1` (observed 2026-12-27, map 2-5 "Twin Peaks", every draw of one frame listed) two more passes come
after the ground and before the particles: `ScatteringShader`, one opaque draw over the whole picture into another target,
which mixes mist and air into the finished ground, and `CloudBlendShader`, one blended draw (one, 1 - alpha) with
the drifting banks of mist. `VolumetricFogShader` and `CloudFogShader` exist in the library and were never bound.
Test copies whose `Options.ini` has no `Fog` line show none of this.

Consequences:

- **There is no tone mapper and no exposure step for the scene.** Light is added
  and clipped to 8 bit in each material shader (source; the target is observed).
  Grading is a colour table added at the very end, after bloom (source).
- **The game applies its ambient occlusion to ambient light only**, inside the
  material shaders (source). A worker pass sees the finished sum and can only
  estimate the ambient part. Both together darken twice: switch the game's own
  option off when the remaster pass is on.
- The shadow result multiplies diffuse light only (source); same limit.

## 3. Conventions

**Depth.** The game stores distance along the camera axis divided by the far
distance (c17.w; observed 1,000,000 with near 100). The host sends
`z = a + b/distance`; `a`, `b`, scale, clear value and direction are in
`DepthParameters`. Distance back: `b/(z-a)`. The cleared value means sky or no
data. One unit is treated as 1 cm; the game's own shaders divide by 100 to get
metres (source). Water writes its bed, and blended draws write nothing: under
them depth belongs to the surface behind.

**Camera.** `camera[input*4+output]`, world to clip, row vectors, **without**
jitter. World is z-up. `DeriveCameraBasis` gives position and axes.

**Jitter** is the real shift of the image in render pixels, at most 0.5. The
unshifted position of pixel `p` is `p - jitter`. Pixel centres follow D3D9:
integer `p` lies at clip x `2p/width - 1` (`raster_origin` 0).

**Motion** is previous minus current position, without jitter. Camera motion for
static surfaces, per draw for skinned units. Not covered: particles, blended
water, wind (off by default).

**Colour** is the finished 8-bit composite before UI, stored in RGBA16F and
display encoded. **Sun direction** (c5) points from the surface to the sun,
world space, unit length. Observed (-0.542, -0.542, 0.643), that is 40 degrees
high; sun colour (1.18, 1.06, 0.92). c10 is a second direction for sky effects
at 21 degrees and must not be used for shadows.

### The reactive mask
**It limits every pass.** After the upscaler the host blends its own unprocessed
scene back in by this mask (`lerp(reconstructed, current, mask)` in
`on12_reconstruction_resolve.hlsl`). A pass is invisible where the mask is 1 and
halved at .5. Until 2026-12-24 the
product marked buildings, trees, grass and mountains with .502 in many views,
because a ground decal triggered the particle snapshot before they were drawn.
Now only water, smoke and mist are marked; cause, proof and figures are in
[ON12-REACTIVE-GRADING-TAA-COST.md](ON12-REACTIVE-GRADING-TAA-COST.md).

**What it marks today** (30 recorded views, five maps): at most .502, on falls, foam, spray,
smoke and fire; the plain surface of rivers and the sea is 0. The light passes therefore end between
.08 and .42 of the mask (until 2026-12-25 only from .55, so never). See "White water" in section 6.

## 4. Taps in the host (patch proposals for the owner of the hook)

All are additions in `native/on12_spatial_hook.cpp`, read from the physical
device inside `Guard`/`Scope`, disabled without the new command, and must leave
every bound state as it was. Only 4.1 is implemented (2026-12-24).

### 4.1 Light constants
In `ReactiveBeforeDraw`, where a draw is accepted as `MainColourAnchor`
(terrain base), once per `presents+1`:
`GetPixelShaderConstantF(0, block, 23)`. Take c2, c5–c8, c11, c12–c17, c22.
Accept only if c3 equals the camera position derived from c12–c15 (tolerance 1
unit) and |c5| is 1 within 1 %; otherwise leave the field bits off. That test is
the proof that the block is the main view.

**Implemented** in `native/on12_scene_light.h` (checks), the hook (read at the
draw), `on12_reconstruction_session.cpp` (sending) and the worker. The sun,
sky, fog and ambient colours go out as `Extras` in the same pipe
write as their `Frame`. Live report: `scene_light_*`, `sun_*`, `fog_colour`,
`ambient_0..5`.

**One pair.** Right after `Bound` the host sends `Extend` and requires `Extended`.
A worker without the contract is refused with `ERROR_REVISION_MISMATCH`; a new
worker refuses the first `Frame` of an old host. Fixture, all four pairings:
old/old and new/new run, both mixed pairs stop before the first picture (the
error code of the game host is by code, the fixture has its own client), and the
picture of new/new equals old/old bit for bit.

**Read at the draw** (game, one start per map; every frame accepted, 0 rejected):

| Constant | save 68 | save 69 |
|---|---|---|
| sun direction c5 | -.5417, -.5417, .6428 | the same |
| sun colour c6 | 1.185, 1.066, .926 | 1.174, 1.056, .900 |
| fog colour c22 | .659, .787, .882 | .672, .784, .869 |

Save 69 and both suns agree with the earlier memory scan within .02. The fog of
save 68 does not (scan: .714, .820, .914). The value at the draw is the one the
shader uses; why they differ was not examined, a fog that depends on the place or
the time is possible.

### 4.2 Material class
372 shader pairs in 15 families of the High profile: **no pair belongs to two
families** (computed from the archive). The class table is the existing
`on12_reactive_sources.py` table with more roles. In the observed frame 3
pairs with 322 draws per frame were unknown, namely programs our own host
replaces (water, shadow mask): the table must also hold replacement hashes.

Tap: the depth prepass (`AutomaticBeforeDraw`, R32F target). It has every
opaque pixel exactly once and only 10 pixel programs. Bind a second target and
replace these with versions that also write a class constant; set the constant
only when the class changes. Cost estimate, not measured: under 0.1 ms GPU, some
tens of constant changes. Check before use: D3D9On12 must accept R32F next to an
8-bit target (`D3DPMISC_MRTINDEPENDENTBITDEPTHS`); otherwise use a second R32F.
Terrain layers (grass, rock, path) share one class; they are blended later.

### 4.3 Shaded normals
Same tap, but the 26 prepass vertex programs do not output normals. Needs
patched vertex and pixel programs and gives smooth vertex normals. Normal maps
are only read in the main colour pass (40 opaque pixel programs, single output).
Not before M or L shows a need: section 6 names what geometric normals lack.

### 4.4 Early colour and shadow mask
- Early colour: `SceneBeforeDraw`, branch `Role::Composite`, before the draw.
  Copy the texture bound at s1 when it is A8R8G8B8 at render size. Contains
  shadows, fog and particles; lacks glow, depth of field, shafts and grading.
  Observed: format and size. If passes work on it, the worker must also do glow
  and grading, and the host composite must be skipped.
- Shadow mask: the A8R8G8B8 texture at the material shadow sampler of the
  terrain base draw (s2 observed); 0 is lit there, so invert.
  Built: `on12_spatial_hook_sun_mask.h` copies it (StretchRect, no device state)
  while `sun_and_shade` is on, `HookFeature::Scene` hands it over, and
  `on12_sun_mask_pass.h` writes 1 - mask into the alpha of the worker's own
  colour texture (field `HasSunMask`). The alpha of the game's scene colour is
  not used: the compose and spatial passes copy it to the back buffer.
  Shadows end where the game's do; the far view has none.
  Observed 2026-12-24 at 1080p: 1,680 frames, none rejected; main thread
  0.0015 ms per copy.

- Cover (2026-12-26, `on12_spatial_hook_cover.h`): smoke, fog, fire and falls multiply the alpha of the scene target by
  1 - alpha while they are drawn, so at the composite it holds the share of the scene that still shows.
  Other draws leave this alpha alone. Since 2026-12-27 the two mist passes of section 2 count as well: the banks (`CloudBlendShader`)
  like smoke, and for `ScatteringShader`, which has no alpha of its own, the same draw is repeated once with a program that
  writes only the alpha (`CoverMist`; the one added draw). It also carries the alpha of the ground's target over into the next one. The host hands it over in the green channel of the sun mask, the worker packs both into the alpha of
  its colour texture: `lit + 2 * round(cover * 63)`. Report: `cover_frames`, `cover_draws`, `cover_kept`, `cover_mists`, `cover_hr`.
  Added light (flames, their glow) covers as far as it is bright (2026-12-28, `FxParticle`): its cards are black but opaque, and a dark
  rectangle stood around every fire. The program moves the brightness into the alpha; colour times alpha, what the game adds, stays.
- The mist pass with finite numbers (2026-12-28, `on12_fog_finite.h`, `FogDraw`): `ScatteringShader` raises two terms of the view and sun
  direction to the power -1.5. In the weather `rainy` a part of the picture behind a straight line was pure black on D3D9On12 (Amber
  Coast, up to 22.6 % of the picture), not on DXVK. The host draws this one pass with the game's program plus the amount of the base (D3D9's
  rule for `pow`) and a limit of 1e6: 0 % in the same ten views. Which of the two steps cures it was not separated. The zero
  products rule of `On12WaterCompat` only covers vertex programs. Report: `fog_finite_draws`, `fog_finite_hr`.

## 5. Protocol extension

`native/remaster_frame_contract.h`. Existing packets keep size, version and
meaning; packet types 32–36 are new, 13–31 stay free for presentation.

| Packet | Bytes | Direction | Use |
|---|---:|---|---|
| `Extend` 32 | 96 | host → worker | offered textures (handles) and fields, after `Bound` |
| `Extended` 33 | 64 | worker → host | accepted subset; may only be smaller |
| `Extras` 34 | 608 | host → worker | light, ambient, fog, previous camera, before its `Frame` |
| `PassControl` 35 | 64 | host → worker | bit per pass, diagnostic view, look (0 default, 1 subtle, 2 strong) |
| `PassReport` 36 | 160 | worker → host | passes that ran, GPU ms each |

Rules: every frame states which fields it carries; a missing packet or bit turns
off the dependent passes for that frame only. `Extras` must carry the sequence
and epoch of the next `Frame`. New textures share the existing ready and done
fences. An old worker ends the session on an unknown type, so only a host built
with the same worker may send `Extend`. A new field raises
`Remaster::Wire::Version` (3 since the sun mask field, 4 since the valley fog switch, 5 since
`StillView`).

`StillView` (128) is an agreement, no data: the host offers to let the jitter run while the
camera stands, the worker accepts when it can take the jitter out of the picture itself
(`ON12-STATIC-VIEW-STABILITY.md`, "Mean over whole jitter cycles"). Without it the host holds
one phase as before.

The fixture passes 61 checks each as x86 and x64: equal sizes and offsets, and
rejection of foreign sessions, wrong frames, non-finite values, aliased handles
and widened answers.

## 6. Pass graph

`native/remaster_graph.*`. A pass is data: compute stages with the textures they
read and write, a constant block, required inputs, helper passes it needs and
passes it follows. Example: `native/remaster_effects.cpp`. The graph provides

- order, on/off by name, automatic skip when an input is missing;
- transient textures, resize, one-frame history (cleared on reset or a gap);
- states and barriers, descriptors, constants, GPU time per pass;
- **all off: returns the input texture itself and records nothing.**

An error before recording gives the unchanged input. HLSL starts with
`remaster_common.hlsli` (distance, position, world and view space, noise).

All passes are own code; indirect light follows Therrien, Levesque, Gilet, *Screen Space Indirect
Lighting with Visibility Bitmask* (2023), ambient occlusion Jimenez et al., *Practical
Realtime Strategies for Accurate Indirect Occlusion* (2016). No third-party
source, no licence duty. Order as listed; all work on the input colour before
the upscaler.

| Pass | Kind | Content | Default (subtle / strong) |
|---|---|---|---|
| `surface`, `crowns` | helpers | distance 1/1-1/8, normals from depth; where grass, crowns and water are | - |
| `ambient_occlusion` | switch | 2 directions, 2x4 samples, 3.2 m, two filters | strength .85, power 1.9 (.6, 1.4 / 1.1, 2.4) |
| `contact_shadow` | switch, needs sun | 12 steps, 2.4 m, one filter | .7 (.45 / .85) |
| `bounce_light` | switch | one bounce within 9 m from the 1/8 picture | 3 (1.6 / 5) |
| `shade` | helper | one composite for the three above | - |
| `sun_contact` | switch, needs sun; replaces `contact_shadow` | 14 steps, 2.4 m, sun disc of .06, filter and composite in `ground_shade` | large .85, small .7 (.55, .4 / 1, .9) |
| `far_shadows` | switch, needs sun; on in the full level | 16 steps, 22 m towards the sun, filter and composite in `ground_shade` | .9 of the sun; in from 90 to 160 m, out from 900 to 1800 m |
| `foot_shade` | switch, needs no sun; on in the full level | 12 taps on a ring of 1.1 m in the plane of the ground, filter and composite in `ground_shade` | .7 at the foot of what stands 7 cm to 1.6 m high |
| `cloud_shadows` | switch, needs sun; last pass | the pattern once per frame on a grid of 512x512 on the ground, then a lookup per pixel | .25 of the sun (.15 / .25), 40 % of the ground, cell 50 m, wind 5 m/s |
| `indirect_light` | switch; replaces `ambient_occlusion` and `bounce_light` | light and occlusion from nearby surfaces in one trace at half size (visibility bitmask, 2 directions, 2x7 samples, 12 m, occlusion 4 m), own composite | light 12, occlusion 1.1, power 2.8 (6, .7, 2 / 16, 1.25, 3.2) |
| `sun_and_shade` | switch, needs sun | light of the game computed again from the form (normals at 1/4 size): sunward faces brighter and warmer, shade cooler | relief .12 / 1.2 on lit faces, shade .82 .88 .99 (half / one and a half); lit crowns .28 (.14 / .45) |
| `aerial_perspective` | switch | distance and height haze, sun tint | .35, reach 1300 m (.22, 1500 / .55, 950) |
| `valley_fog` | switch, not in the default (511) | thin mist over water, soft up to 22 m beside it, gone 5 m above it; from the land seen so far, 512 x 512 cells of 4 m | at most .32 of the light (.15 / .36) |
| `light_shafts` | switch, needs sun | 1/4 size, two radial blurs, view toward the sun only | .3 (.15 / .6) |
| `tone` | helper | brightness at 1/4 size and its edge-aware smooth base | - |
| `bloom` | switch | five levels, only above .55, none on large bright areas | .25 (.14 / .5) |
| `local_contrast` | switch | structure of several pixels, less in the darks | .1 (.05 / .24) |
| `grading` | switch | contrast, vibrance, warm light and cool shade | .08, .2, .5 (.04, .06, .25 / .18, .16, .6); the contrast also gives sunlit middle tones back what the shade passes take |
| `finish` | helper | one composite for the last three; dither possible | dither 0 |

`Preset(Look::Subtle | Default | Strong)` sets these values; `EffectSettings` may
change between frames.

- **Sun and shade**: the factor is the light a surface gets divided by the light
  of flat sunlit ground, from the game's own sun colour and ambient cube, raised
  to a small power. Flat open ground keeps its colour, so the colour guard holds.
  Only what stands 1.3-2.6 m above its surroundings counts as form; grass and
  gentle slopes do not. Shade is where the game's shadow mask says so, or a
  standing surface faces away from the sun; crowns get a fifth of it. Without the
  mask only the second rule works.
- **Crowns** are the largest dark area of many maps. Where the sun reaches them their
  brightness is lifted by a curve, not by a factor: a factor of the same mean gain raised
  the flicker at rest from 6.06 to 6.85 % of the pixels, the curve stays at 6.10 %.
  What is dark in the game's picture already (below display .06, fully from .24) gets
  neither form shade nor cool shade a second time.
- **Indirect light** (wave 6). Sunlit ground and walls colour the shade beside them: plaster and
  castle walls away from the sun turn from blue grey to the warm or green tone of the ground
  in front, and eaves and wall feet get a softer, wider occlusion.
  - What a surface sends out is the game's picture in linear light; what lies in shade (sun mask, or
    turned away from the sun) counts 15 %. The receiver's own colour is the picture divided by the light the
    game gave it (ambient cube and sun, in the game's display space), so white walls take more than dark roofs.
    Sunlit receivers take 60 %, crowns half, water and other blended pixels none.
  - Occlusion takes from the ambient share only: full in shade, about half in the sun.
  - Samples have a thickness of 1.2 m, light passes behind trunks and masts; grass
    stays below the same clearance as in the occlusion.
  - **No memory.** The noise is a fixed 4x4 tile and one 4x4 filter takes it out; two wide
    filters smooth the light alone. Nothing can trail behind a unit, and a picture at rest gives the same result
    every frame.
  - The strength of 12 is a matter of look, not physics: the game lights in display space, so its shade is
    much brighter than real shade and a physical bounce disappears in it. Under a moon 30 % of it remains.
  - With this switch on, `shade` leaves out the two older passes even when their bits are set, but they still cost
    time: use 3576 (511 without 1, 2 and 4, with 1024 and 2048) instead of 511; 7672 with cloud shadows.
- **Sun contact** (wave 6). The clearance rule of `contact_shadow` keeps meadows clean, but takes the
  shadow from everything low. Here low and thin things count within the first part of the ray when they
  differ in colour from what they shade and neither side lies in leaves or grass: a tuft has the colour
  of its meadow, a foot, a post or a wall base has not. The ray is dense near the surface and aims
  at a point of an enlarged sun disc, so a shadow is sharp at the foot and soft further out. The composite takes the sun out of the light the game
  gave: the shadow has the tone of the game's own and takes no sun where those lie already; there 35 % of it stays, because the foot of a wall sees less sky. Fixed noise tile, no memory.
- **Foot of low things** (`foot_shade`, 16384, on in the full level). `sun_contact` shades only where the sun is and
  `indirect_light` leaves out what is lower than .6 m, so crates, barrels, benches and kerbs seemed to float. This
  pass asks around each point of the ground whether something of another colour rises from it within 1.1 m. The
  colour rule is the one of `sun_contact`: hills and steps of the same ground stay clean. Leaves give no shade here,
  dark ground takes less. Recorded town at the usual zoom: 22 % darker at the foot of 1 % of the picture, the whole
  picture 1.5 % darker. View 16 shows the share. Since 2026-12-27 the rise is measured above the plane of the point as well:
  on a rounded rock the next point uphill counted as a thing, and the sunlit side of a near rock went dull.
- **Shadows from afar** (`far_shadows`, 8192, on in the full level). A tree that is a card casts no shadow in the game:
  the shadow of its leaves thins out over 143 to 187 m or 200 to 247 m, then the trunk's goes too, and nothing has one behind
  the end of the shadow range. This ray looks for blockers in the picture, up to 5 m thick, from 1.2 m above the ground, and
  takes sun only where the game left some, so its own shadows go over into these and no place is shaded twice.
  Limits: only what is in the picture can shade (a shadow fades near the edge of the picture and is missing
  behind a rock), a card is as thick as assumed, crowns get none, and the sun is never taken lower than 40 degrees.
  Observed at 2560x1440, FSR Quality, frame generation on: .19 ms by day (save 69), .13 ms on a night map (campaign map 4, where it takes
  5 of 255 from 1 % of the picture). At rest 16 pictures in a row are the same; in a moving camera the change of change from picture to
  picture is no higher than without (.81 against .83 by day, .47 and .47 at night).
- **Haze** starts at 1.8 times the viewing distance, taken from the camera alone:
  foreground and middle distance stay clear at every zoom and nothing pumps. Its
  colour is `Frame.haze`, half way to a warm neutral of the same brightness; the
  pure fog colour turned forests and meadows blue grey. Dark pixels get less than
  half of it, so mountains toward the sun keep their drawing. Haze and shafts lift the same
  dark mountains; at .6 each they turned grey, so both are lower since the new light. The game's own fog colour is
  pixel constant c22 and differs per map: (.714, .820, .914) on save 68,
  (.669, .785, .872) on save 69. It must come from `Extras`; without it the first
  value is used.
- **Valley fog** lies over water only. The first version looked for hollows between higher ground within
  75 m and put grey patches on sand, meadows and roads. Water is found by its colour (clearly less red
  than blue, not as blue as shaded snow) on ground that lies flat; the reactive mask does not mark water. A cell
  counts when most of its neighbourhood is wet. The mist is full there and ends softly 22 m beside it;
  between close banks it reaches twice as far at half strength. Depth is measured per pixel, so
  rocks, bridges and roofs rise out of it. Dry maps get none away from their rivers, without a list of maps.
  Height and water are kept on a grid of the world, not of the picture, so the mist does not
  depend on the view. The grid is cleared by a reset or a gap in the frames; new land fades in over
  20 frames. It covers 2 km and wraps around. The colour is the map's own fog colour, a third
  tinted by its sun.
  **It stays off by default**: from the usual height it mostly reads as paler water and takes
  depth from the water shading; only along quiet, flat stretches does it look like mist.
- **White water** (2026-12-25). Falls, foam, spray, smoke and fire are blended over the ground and leave their own
  distance nowhere. The light passes shaded them with the ground behind: the shade tint of `sun_and_shade` made white
  water in a cliff's shade blue, and `indirect_light` and `sun_contact` drew the line where cliff and river bed meet as a dark seam.
  `Ground()` in `remaster_ao.hlsl` now fades all three where the mask of blended things says so, and where a
  pixel in shade is brighter than the brightest side of the ambient light could make a white wall. Snow in shade
  stays below that limit and keeps its shade.
- **What stands behind smoke, fog and falls** (2026-12-26). The mask above is the difference of two pictures and grows with
  their contrast: behind thin mist the shadows of trees and houses came through in patches. The light passes now use the
  cover (4.4): they may change only the share of the scene that still shows.
  The mist of a map itself was missing in it until 2026-12-27: through it the shade of the ground stood as a blue patch with a hard
  edge, and trees as dark outlines. Local contrast, bloom and grading (`Finish`) keep to the same share.
- **Cloud shadows** (wave 6, off in the subtle level). Patches of 25 to 120 m (noise cell 50 m) with a rather clear edge follow the ground
  along the direction of the sun, on land, water and far mountains alike. Four layers of noise turned against
  each other move at different speeds, so nothing repeats and a cloud changes its form; the seed has no period.
  - They take at most .25 of the *sun's* share, in the tone of the game: `colour * lerp(1, ambient/(ambient+sun), taken)`.
    What the shadow mask or the form has in shade stays. On open ground that is about an eighth of the brightness.
  - Only under a full sun (`CloudLight`): brightness of the sun colour 1.07 on the sunny maps seen, .72 on the map of
    fogs, .23 for the moon; they begin at .75. Rain on a
    sunny map sets the sun to the same .72 (map 7, *observed*), so rain ends them by itself.
  - The pattern is computed once per frame on a grid of 512x512 around the point looked at, in cells of 1.25 m and,
    around those, of 5 m; both lie fixed in the world, so a moving camera moves no cloud. The comparison with
    the shade stays per pixel. From 800 m on the patches go slowly to their mean, without an edge.
  - The pass is the last one, after tone and bloom, and leaves the share it took in alpha: a plain factor on the
    finished picture, which the still view can take out and put back.
  - **Clock.** Contract 5 has a field for a clock, but no host fills it: the only time in the game's shaders
    (water, c80) runs on in a pause. So this is real time, like the game's own water and mist; a gap in the pictures moves no cloud.
  - **At rest** `on12_fsr_still.hlsl` holds the picture without the clouds and lets them glide over it
    (ON12-STATIC-VIEW-STABILITY.md, "Moving light").
  - The first try (commit 6e21fc8) was taken out for its steps at rest and because the terrain guard judges a cloud as a fault.
    The guard now leaves this one pass out: darker ground is what it is for.
- **Clearance**: grass cards are mostly 30-70 cm high, some about 1 m (measured in
  recorded depth). Occluders below .6 m above the receiving surface shade nothing, full effect
  from 1.5 m; a contact shadow needs an object that goes on .84 m upwards at the
  hit. Low props such as barrels lose their small shadow with it. The clearance is
  measured along the normal, and normals inside grass point anywhere; an occluder must
  therefore also lie 6-21 cm higher or lower than the receiver.
- **Dark pixels** lie in the game's own shadow already: no contact shadow there and
  only 40 % of the occlusion, so shaded walls and crowns keep detail.
- **Grading** reads its contrast curve at the smooth base brightness, not per pixel,
  so it does not raise pixel noise. It turns around display brightness .42, about a sunlit meadow, and tints
  only weakly saturated surfaces (stone, plaster, snow). The first version darkened
  all terrain and turned green into olive.
- **Dark surfaces under added light** (haze, shafts, bloom): the brightening is taken at
  no less than linear .05 and added to the display colour. Added in linear light it
  pushed all dark tones to one grey, because the display curve is steep there.
- **Bright sky**: bloom, contrast, vibrance and tint fade out where the *smooth base*
  is bright (bloom .55 to .85, grading .65 to .9), so clouds keep their steps and the
  limit draws no edge. Shafts add nothing to sky above .8.
- **Shafts** are exactly zero in the normal game view, because the sun stands
  behind the camera (forward x sun about -.79). They fade in continuously from the
  projected sun direction, also when the sun is off-screen.
- **Crowns** is a stand-in for the material class (4.2): depth jumps at most
  pixels, or a strong blue for water. Occlusion and contact shadow are off there,
  received and cast.
- **Dither** is off. Banding was looked for in the smooth part of the sky toward the sun: the game
  uses 74 of 76 levels there, all passes without dither 70 of 71, and jumps of two levels stay rare
  (.21 to .28 % of the pixels). With dither they are 3.4 %, and motion change rises from 2.948 to 2.994. A dither
  after the upscaler (`ComposePS`) is not needed at these strengths.
- 8 bit in, 8 bit range out. This is no HDR. **HDR display output: no-go** for now. Sun, snow and fire
  arrive clipped at display white, the pass chain cannot know how bright they were, and the
  composed picture returns through an 8-bit game target. An HDR screen would show the same picture with
  a guessed expansion: brighter highlights, more visible steps, colours the original never had. It becomes worth a
  look only with a scene copy in float before the game's own tone curve, a float path to the presentation and
  an interface composed separately.

### Calm tree crowns in `sun_and_shade`

While the camera panned, whole patches of tree crowns pulsed. The form came from one picked pixel in 4x4,
and under leaves that is a leaf in one frame and the gap beside it in the next. Now `FormStart`
takes the front surface of all 16 pixels, and `FormKeep` carries the form along by its place in the world
(a tenth of the new frame each time; new where it was hidden, after a reset, a camera cut or another size).

Second difference in time of the picture, frames brought to one camera, areas of trees
(*observed*, History test copy, 1920x1080, FSR Quality, game paused, slow pan, one start before and one after):

| | Remaster off | Full before | Full now | Pixels above 12 levels: off / before / now |
|---|---:|---:|---:|---:|
| Forest | 0.92 | 1.29 | 1.12 | 0.09 / 0.40 / 0.14 % |
| Near trees | 1.86 to 1.89 | 2.27 | 2.11 | 2.5 / 2.9 / 2.5 % |

What is left comes from the higher contrast of foliage and ground at Full. The same recorded frames through this pass
alone: tree area with patches that jump by more than 4 levels 14.8 to 0.25 % (forest), 6.6 to 0.5 % (near);
mean brightness the same within 0.1 level. Time of the pass 0.046 to 0.048 ms before, 0.049 to 0.062 ms now
(1280x720, RX 9070 XT). In play with wind the pass was run over four recorded sequences of the forest: 14 to
16 % of the tree area with such patches before, 0.3 to 0.5 % now.

The far trees that smeared in a slow pan had another cause, the still view of the worker
([ON12-STATIC-VIEW-STABILITY.md](ON12-STATIC-VIEW-STABILITY.md)).

### Insertion in the worker

**Implemented** (2026-12-24), **off by default**: `native/on12_remaster_worker.h`
(`WorkerPasses`, before FSR) and `native/on12_remaster_passes.h` (switch, timers).
`WorkerPasses` is declared before the FSR provider: the queue is then drained
before the graph frees its textures. The other order loses the device. Textures
and pipelines are made at the first switch-on, which may cost one hitch.

- Switch: `on12-remaster.private.command`, six 32-bit values: 24, 1, sequence,
  passes (0 off, 8191 all: 1 ambient occlusion, 2 contact shadow, 4 bounce, 8 haze, 16 shafts,
  32 bloom, 64 local contrast, 128 grading, 256 sun and shade, 512 valley fog, 1024 indirect light, 2048 sun contact, 4096 cloud shadows, 8192 shadows from afar, 16384 foot of low things), view (0 to 3), look
  (0 default, 1 subtle, 2 strong). A change restarts the rest hold.
- Live report: `remaster_*` (look: `remaster_look`) and `remaster_ms` with one time per pass. A new pass
  or helper in `AddEffects` also needs its name in `TimerNames`, in graph order. `gpu_wait` is no pass:
  the time a frame waited in the worker for the card to finish the frame before.

**Relief for a weak card** (`native/on12_remaster_relief.h`, 2026-12-27). While the game runs for six
seconds below 90 % of its rate (the limiter's cap, 60 at most) **and** the card is the reason
(`gpu_wait` at least 1 ms, passes at least 5 % of the frame), the host asks the worker for fewer passes:

| Step | full level loses | subtle level loses |
|---|---|---|
| 1 | `sun_contact`, `far_shadows` | `contact_shadow`, `bounce_light` |
| 2 | `foot_shade` | `ambient_occlusion` |
| 3 | `indirect_light` | - |

Haze, shafts, bloom, contrast, grading, form and cloud shadows always stay: they make the look and cost
little. Between two changes lie at least 14 seconds. A step comes back after two minutes at the full rate
with an idle card, each step once only; after that it stays away until the player changes the setting or
the game starts again. So there are at most nine changes in a session. The setting on disk is never
touched. A slow processor triggers nothing. Live report: `remaster_wanted` (the setting),
`remaster_enabled` (what runs), `remaster_relief` (step), `remaster_relief_changes`, `remaster_fps`.
Tests: `on12-remaster-relief.private.command`, four 32-bit values: 16, 1, sequence, mode
(0 automatic, 1 never, 2 to 4 step 1 to 3 for good). *Checked in the fixture `on12_frame_pacing_fixture.cpp`
with whole simulated sessions; in the game the forced steps 1 to 3 switch the
passes as in the table and the river view stays alike (2026-12-27). The automatic change is not yet seen on a weak card.*

**Version 4 in the game** (*observed*, 2560x1440, FSR Quality, 1696x954 rendered, ground and water
replacements on, save 69, paused): all passes 1.13 ms in the town, 0.86 at the river, 1.17 in the forest;
valley fog .056, .046, .066 of it in its first form; tied to water it takes .090 in the town and .121 at the river. At 1920x1080 Quality, camera moving, off against on: GPU 2.03 to 2.77 ms
(town), 2.27 to 3.26 ms (water), frame time unchanged at the 60 fps limit; flicker at rest .006 to .004 %
(town), 14.8 to 12.6 % (moving water).

**Measured in the game, first version** (*observed*, RX 9070 XT, save 69, paused, one start each):

| Figure | off | all passes on |
|---|---:|---:|
| GPU, 1696x954 to 2560x1440: town / castle | 0 | 0.94 / 0.88 ms |
| GPU, 1920x1080 native: town | 0 | 1.11 to 1.13 ms |
| uncapped frame time | 10.0 ms | 9.1 ms (limited by the CPU) |
| flicker at rest, share of pixels | 0.008 % | 0.006 % |
| even frames, frame generation off | 98.3 % | 96.6 % |
| even frames, frame generation on | 94.1 % | 95.2 % |

The evenness comes from single 4 s captures; differences of 2 points between two of
them are normal. Without the passes the SDK picture is bit-identical to the
worker before the change (fixture).
Keep the game's own ambient occlusion off with ours on; it is off in the test copy.
The Direct3D debug layer was not available: API misuse is unchecked.

### Shadow cascades

The game draws one shadow map per cascade into the same texture and lays it over its shadow result
(MaskShader, stencil value = number of the cascade) before the next. A pixel belongs to the first cascade
whose unit box holds it. TerrainMaskShader then adds the shade of the terrain.

- **Border, all casters in every map** (`S7_SHADOW_CASTERS=1`, graphics/ENGINE.md). Over the outer 22 % of a box, along the light .8 %, the result of
  the next cascade is laid over it, with a share that reaches 1 at the face (`native/remaster_shadow_mix.h`): the game's program with the
  share as alpha, drawn also over the cascade before it. States, program and constants c200 to c203 go back after the draw.
- **Border, casters as the game has them.** The two results cannot be mixed: a map leaves out what an earlier one has drawn
  (tried; house shadows went missing). The next box is three times as wide, its edges 2.7 times as soft, so the edges of a
  cascade grow softer over the outer 30 % of its box, up to the softness of the next (`native/remaster_shadow.h`).
  The patch scales the step between two samples (PS c57) by the place in the box; PS c203, c204 are free in all variants.
- **End of the range.** The fade (PS c47, linear) starts at 55 % of its end distance; the end stays.
- Medium and High programs take the patch (6 of 9); the Low ones have no soft edge and get only the wider fade.
- Switch `on12-shadow.private.command` (16, 1, sequence, 0 to 2), off by default; off leaves the draw alone. 1 mixes when the game was
  started with `S7_SHADOW_CASTERS=1` and softens otherwise, 2 only softens.
  Report `shadow_softened`, `shadow_ratio`, `shadow_ranges`, `shadow_lone` (last cascade), `shadow_failed`,
  `shadow_mixed` and the same counters as `shadow_mix_*`.
- LOD film, path `pan`, save 69, ultra shadows, all casters: ground whose brightness changes by more than 4 of 100 in a step of 3 m, per
  mille at 28 to 34, 34 to 40, 52 to 58 m, two adapters, one start each: off 8.7, 8.6, 6.4 and 9.2, 8.6, 6.8; mixed 7.7, 7.5, 5.8 and
  6.9, 7.3, 5.8; softened 9.0, 8.6, 6.6 (one adapter). From 64 m on no difference. The large fault was the missing casters; mixing takes 10 to 25 %
  off the rest. Graphics time at 2560x1440, FSR Quality, two views, off / mixed / softened: 5.50 / 5.47 / 5.39 and 5.67 / 5.67 / 5.68 ms,
  no difference beyond the noise.
- Along the light (2026-12-27): the box ends just below the ground, so with 22 % there whole meadows lay in the band and the thin
  shadows of branches and leaves went soft, far from any border. A ninth of the width there gives the shadows of the game without
  mixing (Blazing Heat, dead tree beside the road); the sideways width stays.
  Since 2026-12-28 a 27th (.8 %): in a near view the ground still took most of the coarse map, and the leaves of an oak and the
  spots of light between them became one soft patch. Leaving that face out loses shadows: the game relies on it.
  A move over a flat meadow, share of the picture that changes by more than 10 of 255: mixed 132, not mixed 152 per mille (one start).
  Fixture: largest step 27 of 255 against 153; it tests the sideways faces, not the one along the light.

## 7. Build and checks

```
pwsh native/remaster_build.ps1 -OutputDirectory work/<fresh>          # -SkipGpu: software adapter only; -Quick: while tuning
python native/remaster_replay.py replay --build work/<build> --case <capture> --sequence N --frame N --output work/<fresh> --sun X Y Z   # images; --configs looks|all
python native/remaster_flicker.py --build work/<build> --case <capture> --output work/<fresh> --sun X Y Z --bursts N N N   # --still: view at rest
python native/remaster_tone.py --build work/<build> --case <capture> --output work/<fresh> --sun X Y Z --frames N:N   # exit 1 = terrain changed
python native/remaster_sky.py --build work/<build> --case <capture> --output work/<fresh> --sun X Y Z --frames N:N    # exit 1 = sky or dark mountains lost
python tools/remaster/lease.py run --holder <id> -- python native/remaster_replay.py time ... --size 1707 960
```

**Results** (*fixture*, RX 9070 XT, 2026-12-24). GPU time median in ms, 600
frames each, mean of two runs, default look, a recorded real frame resampled to the size, no game
running. A single pass includes the helpers it needs, so rows do not add up:

| Passes on (town view) | 1707x960 (Quality for 1440p) |
|---|---:|
| ambient occlusion | 0.282 |
| contact shadow | 0.232 |
| bounce light | 0.233 |
| aerial perspective | 0.053 |
| light shafts | 0.063 |
| bloom (now with `tone`) | 0.070 |
| local contrast | 0.040 |
| grading | 0.043 |
| sun and shade | 0.204 |
| **all, with sun and shade** | **0.657** (0.574 without it, before) |
| **all, with valley fog (.068 of it) and the values of section 6** | **0.736** (1.573 at 2560x1440) |
| texture memory | 84 MB (161 MB at 2560x1440) |

The limit was 2.0 ms at 1707x960. The first version took 0.531 there and 1.190 ms
at 2560x1440 (139 MB); the larger size was not measured again. Inside the running
worker, next to the game, the same passes take longer: see section 6.

**Cheaper passes** (*fixture*, 2026-12-27, RX 9070 XT, 1707x960, full level, medians of 400 frames,
recorded views town / forest / castle; the shadow mask was made from the picture, not recorded;
`remaster_replay.py time-stages` gives one time per stage):

| ms | before | now |
|---|---:|---:|
| **full level** | 1.262 / 1.227 / 1.226 | 0.755 / 0.725 / 0.733 |
| **subtle level** | .643 / .651 / .647 | .573 / .578 / .577 |
| `indirect_light` | .51 / .51 / .50 | .203 / .201 / .202 |
| `sun_contact`, `far_shadows`, `foot_shade`, now with `ground_shade` | .376 / .339 / .347 | .260 / .230 / .239 |
| `crowns` | .098 / .102 / .100 | .023 / .024 / .024 |
| full level, relief step 1 / 2 / 3 (town) | - | .657 / .486 / .277 |

- `indirect_light` traces and filters at half size; `Found` takes the four half pixels around that lie on
  the pixel's own surface. `Spread` no longer mixes light across an edge between wall and ground.
- The three shades on the ground share one filter (four gathers, done at once where nothing is shaded)
  and one composite. `FootRay` asks for colour and leaves only where something rises.
- `crowns` marks every pixel once (`Jumps`) instead of once per neighbour.
- `idle` of a pass: `light_shafts` with the sun behind the camera and `cloud_shadows` without cloud light
  are not run at all. They did not change the picture before either.
- Picture, new against old, full level, seven views: mean difference .7 to 1.05 of 255, 99 % of the pixels within 8,
  brightness within .06. Moving camera (six bursts): what the passes add changes by 1.22 instead of 1.19 levels
  a frame, the finished picture by 3.76 instead of 3.74. Still view: flicker 5.70 instead of 5.69 % of the pixels.

*Not measured*: the game itself and weaker cards. Expected there is the same share, about 40 % of the
time of the passes in the full level.

**Open terrain guard** (`native/remaster_tone.py`; how terrain is found and why these
limits: see its header). Default look against off, in CIELAB; limits: lightness
1.0, hue 2 degrees, 5 % dark specks:

| View | first version: lightness, hue, specks | now |
|---|---|---|
| town | -3.4, -1.4, 36 % | -0.0, -0.9, 0.7 % |
| water | -2.8, -1.3, 33 % | +0.3, -0.9, 0.9 % |
| near zoom | -1.9, -0.8, 27 % | -0.0, -0.6, 1.7 % |
| toward the sun | -2.7, -2.1, 32 % | +0.2, -0.9, 0.9 % |
| away from the sun | -1.7, -1.7, 24 % | +0.9, -0.9, 0.8 % |
| castle (5 blocks) | not measured | +0.1, -0.9, 1.1 % |
| autumn (5 blocks) | not measured | +0.3, -0.6, 0.5 % |
| rocks (5 blocks) | not measured | +0.3, -0.7, 2.1 % |

A view counts from 5 blocks on. The other five recorded views hold fewer (ridge, fall,
forest, snow, far zoom) and are judged by eye only. Castle and autumn failed before the
height rule of the clearance, with 8.0 % and 5.4 % specks: occlusion alone caused them, on
tufted grass, almost all in one block. Five blocks are 0.6 % of the picture, so these three rows
say little about the whole view.

**Sky and dark mountains** (`native/remaster_sky.py`; measures and limits: see its header).
Default look on recorded frames, limits: new edges .02 %, cloud structure .85, clipped +1
point, dark structure .6:

| View | version | new edges | cloud structure kept | more clipped sky | dark structure kept |
|---|---|---:|---:|---:|---:|
| toward the sun | before | 0 % | .96 | +10.2 points | .58 |
| | now | 0 % | 1.07 | -0.2 points | .80 |
| away from the sun | before | 0 % | 1.10 | +0.4 points | .72 |
| | now | 0 % | 1.02 | 0 | .88 |

Strong, toward the sun: clipped from +25.3 to -0.2 points, dark structure from .51 to .75.
The hard-edged patches once seen in the game's sky are absent in both versions here: no pass
draws them. The rest hold did, see `ON12-STATIC-VIEW-STABILITY.md`.

**Flicker** (`native/remaster_flicker.py`, recorded frames, hardware adapter):

| View | off | all on | Largest single pass |
|---|---:|---:|---|
| rest with jitter running (16 frames, 12 phases): pixels that flicker | 6.14 % | **5.91 %** (first version 6.00 %) | local contrast 6.23 % |
| rest as the product does it, jitter held | 0 % | 0.002 % | contact shadow 0.001 % |
| moving, town: change per frame in grey levels | 3.30 | adds 1.67 | ambient occlusion 0.85 |
| moving, water | 4.07 | adds 1.52 | local contrast 0.75 |
| moving, far zoom | 6.14 | adds 1.72 | haze 1.09 |
| moving, near zoom | 2.40 | adds 1.28 | ambient occlusion 0.64 |
| slow move, snow | 2.52 | adds 0.92 | local contrast 0.50 |

"adds" is the frame to frame change of the added layer alone, on matched
surfaces; resampling fine detail is part of it, as in "off". Only the first row is
of the current version, the others are of the first one. The first row step by step, on
the same recorded sequence:

| Step | all on | local contrast alone | grading alone |
|---|---:|---:|---:|
| before | 7.12 % | 6.88 % | 6.74 % |
| local contrast without its full-size share | 6.62 % | 6.41 % | 6.74 % |
| grading curve read at the smooth base | 5.68 % | 6.41 % | 5.85 % |
| height rule in the occlusion | 5.69 % | 6.41 % | 5.85 % |
| less added light on dark tones and sky | 5.92 % | 6.41 % | 5.85 % |
| light on crowns, lower local contrast and grading (now) | 5.91 % | 6.23 % | 5.94 % |

Local contrast alone still lies above "off"; haze, bloom and grading make up for it, so
switching those off brings flicker back. At rest the product holds the jitter. In motion they add change, and whether that is
visible after FSR is **unproven**: the measure only stands in for FSR. The world was paused, so walking units are untested.

**Version 4**, same recorded frames: at rest off 6.14, all **5.84** %; in motion off 2.819, all **2.871** (+1.8 %, before
+5.5 %), sun and shade alone 2.892, valley fog alone 2.817. The gain comes from a shadow mask averaged over
its neighbours at the same distance, less light on crowns and faces, less local contrast and no dither. `remaster_flicker.py`
gives every configuration its own graph now, so what a pass remembers counts. The sky guard passes in every view and so does the terrain guard,
near zoom on settlers (frame 10:2141) included. Its 8.8 % dark pixels are the shaded sides and cast shadows
of houses, connected and wanted. The guard now counts isolated pixels as specks (.3 % there, limit 5 %)
and reports the shade as `shaded_percent`.

**Wave 6: indirect light and sun contact** (2026-12-25, RX 9070 XT). "Old" is 511, "new" 3576.

| Figure | old | new |
|---|---:|---:|
| GPU in the game, 1920x1080 FSR Quality, all passes: town / settlers / night / storm / swamp | .79 / .63 / .62 / .61 / .63 ms | .93 / .90 / .92 / .90 / .95 ms |
| of it indirect light, sun contact | - | .48 to .53, .12 to .14 ms |
| GPU in the fixture, 1707x960, pass alone without helpers | occlusion .132, bounce .085, contact .082 | .495, .127 |
| rest in the game, pixels that flicker: town / settlers | .0006 / .0006 % | .0004 / 0 % |
| rest, night map paused, two captures each | .094, .069 % | .067, .089 % |
| rest with jitter running (recorded) | 5.83 % (off 6.14) | 5.91 % |
| moving (recorded): what the passes add; whole picture | .870; 3.500 | .976; 3.547 |
| mean brightness, night map | 27.81 | 27.80 |
| pixels changed by 6 of 255 or more: town / settlers / storm / swamp | - | 5.4 / 4.7 / 5.3 / .9 % |

The terrain guard (9 views) and the sky guard (2 views) pass. The gain is plain at castles and houses seen from near, on walls in
shade; from the usual town height it is small, in the forest and at night hardly there. Not measured at 2560x1440
in the game (the window with its frame does not fit the screen), and no map with falling rain.

**Cloud shadows** (2026-12-25, RX 9070 XT, 1920x1080, FSR Quality with frame generation, about 90 pictures a
second in the capture, save 69 paused; one film of 5 to 7 s per value, one start).

| Figure | off (3576): town / far view | with clouds (7672): town / far view |
|---|---:|---:|
| GPU, pass alone at 1280x720, in the game | - | .046 / .055 ms |
| GPU, pass alone at 1920x1080, recorded frames | - | .048 / .048 ms (first version .082 / .081, which was .140 / .120 in the game; so about .08 there, *derived*) |
| rest, ups and downs of 3 grey levels within 1 s | .034 / .040 % | .133 / .281 % |
| the same films, smoothed over .5 s and rounded once (even drift) | .002 / .002 % | .027 / .059 % |
| largest step from picture to picture (99.9 % of the pixels stay below) | 1 / 1 level | 1 / 1 level |
| distance from the smoothed film above 3 levels | .009 / .016 % | .035 / .086 % |
| moving camera, second difference over time / brightness | .0429 / .0149 | .0436 / .0151 |
| moving camera, second difference above 16 levels | 5.35 / .88 % | 5.33 / .80 % |

The measure of ups and downs is not 0 for an even drift: where a narrow gap or tip passes, the light goes up and
down within the second. The first version followed the clouds with the held mean and gave .84 / 1.68 %, at 60 pictures
a second. In 5 s the light changes by 13 / 15 grey levels at 5 % of the pixels. With a moving camera the picture
with clouds divided by the one without is .87 under a cloud and 1 beside it, without a trail behind trees or the edge of a cloud.
The falls of map 6 (three places) show neutral white water and no seam. Not measured: 2560x1440, other cards, a real match.

**Shadows from afar** (2026-12-25, RX 9070 XT, 1920x1080, FSR Quality without frame generation, save 69 paused, seen
from high up; one start, off / on / off).

| Figure | off (3576) | on (3576 with 8192) |
|---|---:|---:|
| GPU, pass alone; all passes | -; .90, .92 ms | .118; 1.04 ms |
| rest, mean step from picture to picture (99.9 % stay below) | .0024, .0009 (.7, .3) levels | .0009 (.3) levels |
| moving camera, second difference; share above 16 levels | 5.47; 7.6 % | 5.30; 7.2 % |
| pixels darker by 6 levels or more; mean brightness | .08 % (off against off); -.08 | 9.9 %; -2.3 levels |
| recorded frames, moving: what the passes add | 1.136 (all without it) | 1.215; .125 alone |

The two moving films are not frame for frame the same path, so they show no added noise, not a gain. Off gives the same
picture (fixture). Not measured: with frame generation, 2560x1440, other cards, a map at night.

**Still wrong in the pictures**

- A cloud takes an eighth of the brightness of open ground: clear while it moves, quiet in a still picture. More than
  a quarter of the sun would cost sight of units. In the nearest views often only one edge is in the picture, or none.
- White water without a mark in the mask (foam that belongs to the river surface) keeps the shade tint until it is brighter than the shade allows.

- Indirect light sees only what is in the picture: a wall gets nothing from ground behind the camera or hidden by a
  roof, and light fades at the picture edge. From the usual and far height most visible faces look at the
  sun; there the change is small.

- Valley fog appears when water comes into the picture for the first time, over 20 frames.
  A map change without a reset would keep old water until the place is seen again.
- Rapids and waterfalls are white, not blue: they get no mist, so it can end in the middle of a river.
- Fog takes up to a third of the contrast of what lies in it (share up to .40 at flat view angles).
- Haze still reads an absolute ground height of 40 m and is therefore weaker or stronger on other maps.

- Local contrast alone still amplifies leaf flicker a little; it is down to .1 for that reason.
- Low props lose their contact shadow together with the grass; occlusion on
  buildings is weaker than in the first version, again a little by the height rule.
- Tree crowns next to open ground change from shaded to unshaded within a few
  pixels; masts and fences are partly taken for foliage.
- Water is found by its colour. Pale, brown or shaded water keeps some occlusion
  from the bed, and blue objects lose theirs.
- The largest mountain toward the sun is readable again, but still pale in "strong".
- Shafts are a soft glow rather than beams, and absent in the normal view.
- Bounce light is hardly noticeable on its own.

- All off: same resource returned; output bit-identical on every recorded frame
  replayed.
- Synthetic corner: open floor 0.995, corner 0.64, normal error 0.001; resize,
  history, two lists in flight, missing sun or camera, timestamps. The hardware
  and the software adapter both pass.
- Recorded frames: two older captures, the one of section 2 and the eight views of
  save 69; the sun direction as read from the game.
- **Not checked: D3D12 debug layer.** The Windows feature Graphics Tools is not
  installed on the test PC. The program turns the layer on by itself where it
  exists and then fails on any warning; until then a report says
  `"debug_layer":false`. Run the build once on a PC that has it.
- Found and fixed: the first timing runs lost the device at 2560x1440, every
  time. The device's own crash record showed the output texture freed under the
  last running list: the fixture destroyed the graph before waiting. After the
  fix 10 of 10 runs passed. `check`, `replay` and `time-dred` now print that
  record if a device is lost.

## 8. What follows for other subprojects

- **L**: ambient occlusion and contact shadows run in the worker once the light
  constants are sent. Correct ambient-only occlusion would have to replace the
  game's occlusion texture before the colour pass, in the game process. Cascades
  stay in the game; use the mask, not the maps.
- **M**: the worker has no albedo, gloss or normal maps. Material work belongs in
  the guarded shader replacements (layer 1); the class target helps selection.
- **W**: water pixels hold the depth of the bed and are blended back from the
  host. Water shading stays layer 1; a worker reflection needs class, a water
  surface depth and a change of the final blend.
- **H**: the input is clipped 8 bit. Worker bloom and tone curve can start from
  the early colour copy, but real highlight range is not there. HDR output from
  it would be an expansion, not recovered light. The composed output also
  returns through an 8-bit game target.
- **S**: height fog and light shafts exist (section 6). Turn off the game's own fog where both would apply. Sky is the
  cleared depth value.
