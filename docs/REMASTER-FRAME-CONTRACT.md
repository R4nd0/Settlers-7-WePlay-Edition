# Remaster frame contract and pass graph

What native D3D12 passes in the x64 worker can use per frame, where each value
comes from, what it costs, and how passes are added. Contract version 1,
2026-12-24. Nothing here is switched on in the product.

**How sure.** *Observed* = seen in the running game. *Source* = read in the
game's own shader programs (High profile). *Fixture* = our test programs.
*Inferred* = conclusion, not yet seen. The observed frame is one run of a
separate test copy on 2026-12-24: save 68, 1280x720, world open (checked
in the captured image), shipped On12 host with its existing read-only probes.
Other maps, weather, editions and quality levels were not observed.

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

1. Tree billboard atlas (64 and 1024).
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
(option off in this copy), volumetric fog, depth of field, sun shafts and a
bound colour table (the probe cannot describe volume textures).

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

**The reactive mask limits every pass.** After the upscaler the host blends its
own unprocessed scene back in by this mask. A pass is invisible where the mask
is 1 and weakened between 0 and 1. In the observed product path 98 % of the
pixels are 0 and none are 1; older recordings with the ungraded mask have up to
44 % at 1. Water shading in the worker therefore needs a change of that final
blend first.

## 4. Taps in the host (patch proposals for the owner of the hook)

All are additions in `native/on12_spatial_hook.cpp`, read from the physical
device inside `Guard`/`Scope`, disabled without the new command, and must leave
every bound state as it was. None is implemented.

### 4.1 Light constants
In `ReactiveBeforeDraw`, where a draw is accepted as `MainColourAnchor`
(terrain base), once per `presents+1`:
`GetPixelShaderConstantF(0, block, 23)`. Take c2, c5–c8, c11, c12–c17, c22.
Accept only if c3 equals the camera position derived from c12–c15 (tolerance 1
unit) and |c5| is 1 within 1 %; otherwise leave the field bits off. That test is
the proof that the block is the main view. The observed values were found that
way, by a read-only scan of the test process for the camera position, not yet
by a read at the draw.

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

Each copy is about 0.03 ms at 1440p (inferred from size, not measured).

## 5. Protocol extension

`native/remaster_frame_contract.h`. Existing packets keep size, version and
meaning; packet types 32–36 are new, 13–31 stay free for presentation.

| Packet | Bytes | Direction | Use |
|---|---:|---|---|
| `Extend` 32 | 96 | host → worker | offered textures (handles) and fields, after `Bound` |
| `Extended` 33 | 64 | worker → host | accepted subset; may only be smaller |
| `Extras` 34 | 608 | host → worker | light, ambient, fog, previous camera, before its `Frame` |
| `PassControl` 35 | 56 | host → worker | bit per pass, diagnostic view |
| `PassReport` 36 | 160 | worker → host | passes that ran, GPU ms each |

Rules: every frame states which fields it carries; a missing packet or bit turns
off the dependent passes for that frame only. `Extras` must carry the sequence
and epoch of the next `Frame`. New textures share the existing ready and done
fences. An old worker ends the session on an unknown type, so only a host built
with the same worker may send `Extend`. A new field raises
`Remaster::Wire::Version`.

The fixture passes 55 checks each as x86 and x64: equal sizes and offsets, and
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

Passes so far, own code after Jimenez et al., *Practical Realtime Strategies for
Accurate Indirect Occlusion* (2016). No third-party source, no licence duty.

| Pass | Kind | Content |
|---|---|---|
| `surface` | helper | distance at 1/1–1/8, world normals from depth |
| `ambient_occlusion` | switch | 2 directions, 2x4 samples, 2.5 m radius, two edge-aware filters |
| `contact_shadow` | switch, needs sun | 12 steps, 1.6 m, one filter |
| `shade` | helper | one composite for both |

Limits seen in the real images: normals from depth show the flat faces of
low-poly rocks and are noisy in tree crowns; contact shadows mostly hit leaves.
Both need the material class. Ambient occlusion is weakened on bright pixels as
a stand-in for the missing ambient/direct split.

### Insertion in the worker
In `Run()` of `native/on12_reconstruction_worker.cpp`; a copy with exactly this
change passes the compiler's syntax check at `/W4 /WX`; it was not linked or run.
**Declare before `Provider backend`**: `Guard` then drains the queue before the
graph frees its textures. The other order loses the device (seen in our own
timing fixture, section 7):

```cpp
Remaster::Graph remaster;Remaster::AmbientSettings ambient;
const bool remaster_ready=SUCCEEDED(remaster.Initialize(device.Get()))&&SUCCEEDED(Remaster::AddAmbient(remaster,&ambient));
if(remaster_ready)remaster.Profile(queue.queue.Get());
```

Then between the barrier loop and `backend.Record`:

```cpp
if(remaster_ready){Remaster::Frame scene;scene.inputs={frame.color,frame.depth,frame.motion,frame.reactive};scene.width=bind.width;scene.height=bind.height;
    scene.depth=frame.projection.parameters;scene.camera=packet.camera;scene.jitter_x=frame.jitter_x;scene.jitter_y=frame.jitter_y;
    scene.sequence=frame.sequence;scene.reset=frame.reset;  // scene.sun from the Extras packet
    L::HR(remaster.Record(queue.list.Get(),scene,&frame.color),"remaster passes");}
```

plus `#include "remaster_effects.h"` and `namespace Remaster=On12Graphics::Remaster;`.
Build with `remaster_graph.cpp`, `remaster_effects.cpp` and the generated
`remaster_shaders.h`. The shared input stays in its state for the barriers
afterwards. The worker has one command list in flight, the graph's default.

## 7. Build and checks

```
pwsh native/remaster_build.ps1 -OutputDirectory work/<fresh>          # -SkipGpu: software adapter only
python native/remaster_replay.py replay --build work/<build> --case <capture> --sequence N --frame N --output work/<fresh> --sun X Y Z
python tools/remaster/lease.py run --holder <id> -- python native/remaster_replay.py time ... --size 1707 960
```

**Results** (*fixture*, RX 9070 XT, 2026-12-24). GPU time median / p95 in ms, 600
frames each, a recorded real frame resampled to the size, no game running:

| Passes on | 1707x960 (Quality for 1440p) | 2560x1440 |
|---|---:|---:|
| ambient occlusion, everything included | 0.162 / 0.173 | 0.415 / 0.423 |
| contact shadow, everything included | 0.114 / 0.115 | 0.292 / 0.295 |
| both | 0.228 / 0.232 | 0.557 / 0.565 |
| texture memory | 38 MB | 83 MB |

The limit was 1.0 ms at 1707x960. Cost inside the running worker, next to the
game and frame generation, is not measured.

- All off: same resource returned; output bit-identical on three recorded frames.
- Synthetic corner: open floor 0.995, corner 0.60, normal error 0.001; resize,
  history, two lists in flight, missing sun or camera, timestamps. The hardware
  and the software adapter both pass.
- Recorded frames: two older captures (sun estimated from the picture) and the
  one of section 2 (sun as read from the game).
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
- **S**: depth, camera and sun suffice for height fog and light shafts in the
  worker. Turn off the game's own fog where both would apply. Sky is the
  cleared depth value.
