# Graded reactive mask and the cost of On12 TAA (2026-12-01)

## Problem

TAA (FSR reconstruction in the On12 lab) flickered along water shores and
around smoke/fire, and cost too much. A captured reactive mask showed why the
edges flicker: the mask was **binary**. Every visible water pixel and every
pixel of a particle quad (also where the smoke is almost transparent) was 1,
so FSR dropped the history there completely and showed the jittered current
frame. Object edges in front of water or behind smoke therefore did not
accumulate.

Reactive writers by blend state (lab host attribution, one session):

| Draws | Pixel shader | Blend | Handling |
|---:|---|---|---|
| 216,000 | `Water.RiverColor` | none (explicit water) | constant water value |
| 136,468 | `Particle.SoftParticleShader` | SRCALPHA / INVSRCALPHA | alpha |
| 100,800 | `Particle.SoftParticleShader` | SRCALPHA / ONE | brightness × alpha |
| 36,000 | `Entity.Waterfall…` | SRCALPHA / INVSRCALPHA | alpha |
| 7,200 | `Water.BorderColor` | SRCALPHA / INVSRCALPHA (water) | constant water value |

## Change

The reactive coverage program generated per shader in the On12 runtime
(`native/on12_reactive_program.h`, MAX-blended R32F target) gets graded
variants (`ReactiveGrade`):

- `Alpha`: `saturate(|alpha|)` for SRCALPHA/INVSRCALPHA draws,
- `AddRgb` / `AddRgbAlpha`: `saturate(max|rgb|)` (× `|alpha|`) for additive
  ONE or SRCALPHA onto ONE draws (fire, glow),
- water draws write a constant value `water/255` instead of 1.

Non-finite colour still yields 1. Selection happens per draw in
`Renderer::BeginReactive` (`native/on12_native_motion.cpp`) from the draw's
blend state. It is controlled by the formerly reserved `grade` word of the
reactive packet (`On12NativeMotion::GradedReactive | water`); 0 keeps the
original binary programs, which remain byte-identical to the Python reference
(`on12_reactive_program_build.ps1`, 30 game shaders). The lab host switches it
live with `on12-reactive-grade.private.command`; `s7_measure` exposes
`grade:off`, `grade:on` (graded particles, water 1) and `grade:wN`
(N = 1…254). The host's burst capture and `on12_scene_sequence` accept mask
values in [0, 1].

Default stays binary (`grade = 0`) until the water value has been checked
with a moving camera.

## Measurement: edge flicker

Same save, 1080p native, FSR 4.1, static camera, unfocused, four cores,
4-frame bursts (`work/reactive_edge_report_20261201_claude.private.py`).
Edge flicker = share of edge pixels changing by more than 8/255 between
frames, in the ±4 px border band of the binary mask.

| Variant | FPS | Shore edges | Particle borders | Full frame | Water interior |
|---|---:|---:|---:|---:|---:|
| binary (original) | 29.6 | 29.9 % | 41.9 % | 6.2 % | 17.2 % |
| graded particles, water 1 | 29.7 | 27.4 % | 32.4 % | 4.5 % | 16.9 % |
| graded, water 0.5 | 29.4 | 23.3 % | 30.4 % | 5.2 % | 12.7 % |
| graded, water 0.25 | 28.5 | 20.7 % | 26.6 % | 5.1 % | 11.3 % |

Final runtime/host builds (`bc698179…` runtime), one more session:

| Variant | FPS | Shore edges | Particle borders | Full frame | Water interior |
|---|---:|---:|---:|---:|---:|
| binary | 28.8 | 30.1 % | 40.8 % | 6.6 % | 32.2 % |
| graded, water 0.25 | 29.3 | **19.4 %** | **24.1 %** | **3.2 %** | 8.5 % |

Exit code 0, profiles and binaries unchanged. Repeated alternation in one session: binary 29.66 / 29.86 FPS, graded with
water 0.25 29.43 / 29.72 FPS — no measurable cost. Part of the remaining
"flicker" is real wave and smoke animation, which this metric cannot separate
from aliasing. Visual crops show the wave structure retained and much less
frame-to-frame noise on the water. Not yet verified: possible smearing of
water animation with a moving camera.

Open: a dust cloud at a construction site still writes exactly 1 in a
rectangular area with grading on; its writer is not yet identified.
Explained and gone since the difference mask: see REMASTER-PARTICLES.md, section 3.

## Measurement: what TAA costs

Same scene, frame limit off (`--frame-limit 0`); `taa:off` stops motion
vectors, jitter and reactive inputs and disables the SDK reconstruction (the
host then uses its spatial anti-aliasing):

| State | FPS | Frame time |
|---|---:|---:|
| TAA off | **89.0** / 89.5 | 11.2 ms |
| FSR 4.1 (ML), graded mask | 30.0 | 33.4 ms |
| FSR 3.1 (analytic), graded mask | 30.1 | 33.2 ms |

TAA costs about 22 ms per frame (66 % of the frame rate). FSR 4.1 and 3.1
cost the same, so the upscaler is not the bottleneck. The render-thread input
pipeline is. Per frame (runtime telemetry, ~2,700 motion draws):

| Part | ms/frame |
|---|---:|
| Per-draw motion vectors (re-rendering each draw) | 11.9 |
| Deferred-state resolve for those draws | 2.0 |
| State restore | 0.9 |
| Instance capture | 0.7 |
| Pose upload | 0.4 |
| Reactive draws | 0.2 |

A 10 % budget allows about 1.1 ms. That is not reachable by tuning the
per-draw path: static geometry (terrain, buildings, rocks — almost all of the
~2,700 draws) needs motion from a single camera-reprojection pass from depth
(`on12_temporal_camera.hlsl` already exists), with per-draw motion only for
moving objects (skinned settlers ~72 draws/frame, moving rigid objects).

## Camera motion for static geometry (2026-12-01, evening)

Implemented as a live-switchable host mode (`on12-camera-motion.private.command`,
`s7_measure --variant camera:on|off`; bits: 1 = skip static per-draw motion,
2 = camera reprojection in the prepare pass, `camera:skip|prepare` for each
alone):

- **Host** (`AutomaticBeforeDraw`): only skinned draws and the first depth draw
  of a frame still go through the per-draw motion path; all other depth draws
  are counted as `camera_motion_skipped`.
- **Runtime** (`Renderer::Untracked`): a frame opened with
  `Automatic.reserved = CameraMotionFrame` tolerates untracked depth draws
  instead of invalidating the motion history.
- **Reconstruction prepare** (`on12_reconstruction_resolve.hlsl`): pixels without
  per-draw motion get camera reprojection from depth (same math as
  `on12_temporal_camera.hlsl`, previous-clip matrix from `BuildCamera`). Per-draw
  motion whose expected previous distance (`motion.z`, verified to be view
  distance) differs by more than 5 % from the reprojected surface is stale
  (a later static occluder) and is replaced by camera motion.
- Fixed on the way: a rejected temporal frame with projection jitter fell back
  to the spatial pass with jitter **and** anti-aliasing, which that pass
  rejects (`E_INVALIDARG`, host failure 405). The fallback now drops spatial AA
  when jitter is present. Diagnostics: `temporal_reject_reason` bitmask and
  `invalid_line` in the live state.

Same scene, frame limit off, FSR 4.1, graded mask (water 0.25):

| State | FPS | Frame time | Per-draw motion |
|---|---:|---:|---:|
| TAA off | 89.0 | 11.2 ms | — |
| per-draw motion (before) | 29.4 / 29.4 | 34.0 ms | 12.1 ms |
| **camera motion** | **52.9 / 50.4** | 18.9 / 19.9 ms | 1.4 ms |

Static-camera image quality (4-frame bursts):

| | per-draw | camera |
|---|---:|---:|
| Full-frame edge flicker | 4.4–4.5 % | 2.0–2.2 % |
| Bridge fence flicker | 5.5–7.2 % | 3.5–3.6 % |
| Near trees flicker / sharpness | 10 % / 14.1–14.3 | 4.6–5.5 % / 13.9 |
| Shore / particle borders | 19 % / 28–30 % | 16 % / 20–22 % |

Near trees are ~2 % softer: their wind animation is no longer carried by
motion vectors. **Not verified:** a moving camera. Neither `GUI.SetCamPos` nor
the UI `camera` table moved the camera of the unfocused lab client, so camera
motion errors (sign, reprojection) have not been observed in the game; the
convention is the same as the existing camera pass that feeds the same
geometry-motion input. The mode therefore stays off by default.

Remaining TAA cost with camera motion: ~7.7 ms per frame (41 % of the frame
rate), still above the 10 % target.

The four reconstruction build scripts used `[IO.Path]::GetRelativePath`
(PowerShell 7 only); they now compute the path below the repository directly
so they run under Windows PowerShell 5.1.

## Player test and fixes on Whitewater Falls (2026-12-01/02)

The user played `tools/graphics_lab/s7_play.py`
(`outputs/On12-TAA-Test-20261201/Start-On12-TAA.cmd`), which switches on
the graded mask and camera motion once the world is loaded.

- **Camera motion:** confirmed by the player while panning (no flicker).
- **Anchor selection:** on Whitewater Falls water and waterfalls are drawn
  before the terrain anchor; the selection rejected every frame (TAA never
  ran, jitter remained: heavy shimmer). Transparency before the anchor is
  now left out of the mask instead of invalidating the frame (`e7e6717`).
  Safety net: after 120 rejected frames the projection jitter stops, with
  a 16-frame retry every 240 frames.
- **Soft particles:** `Particle.SoftParticleShader` (found with the
  per-shader exclusion switch `on12-reactive-exclude.private.command`)
  emits NaN/inf colour over large areas and HDR additive glow. Both made the
  mask fully reactive. Graded particle coverage is now
  `saturate(base) * scale` and non-finite colour counts as `scale` (0 for
  zero alpha); default scale 128/255. Same session, still camera:
  fully reactive 3.1–3.2 % → 0 %, full-frame flicker 8.5–9.6 % → 4.3–4.5 %
  (`a3f47fe`). The player reported smoke, fire and rock shadows calmer.
- Blended tree billboards outside the colour-motion path no longer write
  the mask.
- `on12_motion_gpu.cpp` verifies graded coverage on the GPU (40 cases, with
  and without alpha test, conflicting application constant in `c223`).

Open: wind-moving tree shadows still wobble (real motion).

## TAA cost under 10 % (2026-12-02)

Whitewater Falls (`TAA Whitewater`), 1080p native, FSR 4.1, frame limit off,
same session per table. Starting point: camera motion (`camera:on`)
37.4 ms vs 15.6 ms with TAA off (+140 %).

Decomposition with diagnostic mode bits (camera:N, see the bit list in
`CameraMotionCommand`):

| Part | ms/frame |
|---|---:|
| Per-draw particle coverage (~386 re-rendered draws) | 13.5 |
| Skinned per-draw motion (~540 draws, ~200 moving) | 5.3 |
| Per-draw hook bookkeeping (D3D9 `Get*` per draw, ~6,000 draws) | ~1.1 visible (4.1 CPU) |
| Colour-motion draws (blended tree billboards, ~79) | ~1.0 |
| Water coverage (~215 draws) | ~0.4 |

Changes (host `native/on12_spatial_hook.cpp`, all live-switchable bits):

- **Particle difference mask** (16): the main colour target is copied at the
  first particle draw and at the composite boundary; one full-screen pass
  writes `saturate(max|after-before| * 4) * particle_scale` into the reactive
  mask (MAX blend). Replaces all per-particle coverage draws.
- **Skinned motion** (4): skinned draws use camera reprojection as well. A
  softer variant (32) keeps per-draw motion only for skinned draws whose
  world matrix and bone palette changed since the previous frame (about a
  third repeat exactly), but still costs ~2 ms.
- **State cache** (64): render target, viewport and shaders are re-queried
  only after the hooked `Set*` calls, state-block `Apply`, `Reset` and
  `Present`; unreferenced pointers on the per-draw path and one shared FPU
  state save for the three draw hooks. 99.7 % cache hits; identical image.
- **No colour-motion draws** (128) and **no water coverage** (256).

Result, play default 471 (`tools/graphics_lab/s7_play.py --camera-mode`):

| State | Frame time | Cost |
|---|---:|---:|
| TAA off | 15.58 ms | — |
| camera:on (before) | 36.9 ms | +137 % |
| **471** | 16.52 / 16.54 / 16.64 ms | **+6.1–6.8 %** |

Castle save (`DXW Native 20261126 A`, same build): TAA off 11.35 ms,
471 11.97 / 12.07 / 12.43 ms (+5.4–9.5 %). All frames applied temporally,
no fallbacks, profiles and binaries unchanged.

Static-camera image metrics in one session (4-frame bursts, share of pixels
changing by more than 8/255): camera:on 6.8 / 7.2 %, mode 215 (471 with water
coverage) 4.4 %; luminance identical. Without water coverage the shore band
flickers less (14.7 % vs 23 %) and the water interior is calmer; Whitewater
water covers only 0.8 % of that view. Not verified: ghosting behind walking
settlers and tree billboards with a moving camera (they now carry camera
motion only).

Found on the way:

- A targeted save/restore after the difference pass must restore stream 0:
  `DrawPrimitiveUP` resets it, and the composite then drew nothing (a flat
  brown frame that also looked "cheap"). Fixed; every cost figure above was
  re-measured with image checks.
- A deeper worker command ring (three allocators, two FSR frames in flight)
  changed nothing; the worker round trip is 0.1 ms. Reverted.
- `s7_measure` accepts `camera:<0..4095>`.


## Sky silhouettes and wind-animated leaves (2026-12-02, evening)

Player report: flickering mountain ridges and leaves. Both were measured in the
player's Whitewater Falls autosave with the camera tilted to the horizon via
the Lua bridge (`focalizer.setLookAt`, `focalizer.beta`).

**Sky (mode bit 2048).** Far-plane pixels have no valid depth, so the
reconstruction prepare pass marked them `reactive = current_only = 1`. FSR then
showed the raw jittered frame there, and the composite took the current frame
in a 4x4 neighbourhood of every such pixel: each silhouette against the sky
jumped with the jitter. Far-plane pixels are now reprojected as directions at
infinity (camera rotation only, `PreviousClipFromXyw * (ndc, 1, 0)`) and keep
their history. Static camera, ±3 px band around the sky: 48–53 % of pixels
changing by more than 8/255 → **0.7–0.8 %**; continuous pan through the bridge:
no trails at the ridges; cost not measurable.

**Leaves (bits 512, 1024).** SpeedTree leaf cards sway up to 4 px per frame
with a static camera; block matching against per-draw motion vectors confirms
that motion. Camera reprojection alone treats them as static, so FSR smears the
crowns. Bit 512 keeps per-draw motion for vertex programs with
`g_WindMatrixArray` (c120), bit 1024 limits that to leaf cards
(`g_LeafAngleArray`, c97): about 18 draws per frame. Crowns are visibly
sharper and stable; per-draw motion for all wind programs (also branches)
costs about twice as much.

Cost, sky view, interleaved with the new reversible baseline `taa:pause`
(inputs stopped, SDK session kept), 10 s PresentMon captures:

| Mode | Frame time | vs. pause (12.05–12.25 ms) |
|---|---:|---:|
| 2519 = 471 + sky | 12.89 / 12.92 ms | +6.2 % |
| 4055 = 2519 + leaf cards | 13.14 / 13.29 / 13.56 ms | +8.5–13 % (mean ~10 %) |

Play default is now 2519; leaf motion stays opt-in until it fits the 10 %
budget. Live timers per frame (`scene_unwrap_ticks` 0.16 ms,
`scene_return_ticks` 0.2–0.4 ms, `particle_diff_ticks` 0.007 ms,
`automatic_motion_ticks` 0.15 ms with leaf motion). The live `presents` counter
advances in steps of 60, so FPS from live snapshots is too coarse for cost
comparisons; use PresentMon captures.

**D3D9On12 pin-wait growth (runtime -06).** `scene_return_ticks` grew with
session length (0.19 ms per frame after a few thousand frames, 1.0–1.3 ms after
~30,000) also with TAA paused. `AddDeferredWaitsToResource` appends one pin
wait per `ReturnUnderlyingResource`; the list is pruned only by residency
trimming (not without memory pressure), and `AddPinWaits` reserves to the exact
new size, so every return copied the whole history. The mailbox patch now
calls `IsPinned()` after `UnPin()`, which prunes completed waits: return cost
0.002–0.003 ms per frame for the whole session (runtime `278bcdc3…`). This
speeds up every On12 session over time, with and without TAA.

Interleaved costs with runtime -06 / host -23 (10–12 s PresentMon captures,
neighbouring `taa:pause` as baseline):

| Scene | 2519 | 4055 (leaf motion) |
|---|---:|---:|
| Autosave, sky view | +6.2 / +7.4 % (one outlier +13.6 %) | +9.4 / +9.9 / +10.3 % |
| TAA Whitewater | +4.8 to +10 %, typ. +6 % | +8.6 / +11 / +13 % |

Leaf motion therefore stays opt-in; the play default 2519 is within budget.

**Measured again with the remaster at Full, 2026-12-25** (History test copy, RX 9070 XT, 1920x1080,
FSR Quality, camera still, game paused, modes in turns of 1 s, five each, median per frame; other work
kept 26 to 96 % of the processor busy, and the frame rate was capped, so frame times say nothing):

| Scene | GPU 2519 / 4055 | Window thread | Whole game, all threads |
|---|---:|---:|---:|
| Near trees | 3.64 / 3.71 ms (+1.9 %) | 8.89 / 8.45 ms | 19.2 / 18.6 ms |
| Forest | 4.03 / 4.09 ms (+1.5 %) | 8.82 / 8.71 ms | 22.5 / 22.5 ms |
| Near trees, frame generation (6615 / 8151) | 5.76 / 5.81 ms (+0.8 %) | 9.24 / 8.98 ms | 20.0 / 19.7 ms |
| Forest, frame generation (6615 / 8151) | 6.16 / 6.23 ms (+1.1 %) | 10.27 / 10.61 ms | 24.6 / 25.6 ms |

The processor figures differ by up to 5 % in both directions, which is the noise of that run. 16 to 20
draws per frame get the motion. In the wind the fine detail of near crowns matches the current picture
better: 0.82 and 0.84 against 0.78 and 0.79. Full of the remaster therefore uses leaf motion;
Subtle and Off keep 2519.

## Tooling

- `s7_measure --variant taa:on|taa:off|taa:pause` (off is final within a session: the
  SDK worker exits; pause only stops the inputs and is reversible), `--variant grade:off|grade:on|grade:wN`; a variant may
  repeat within a round.
- Runtime pin `MAILBOX_GRADED_ON12` in `tools/graphics_lab/on12_spatial.py` and
  in the host's runtime allowlist.

## Particle mask on opaque surfaces (fixed 2026-12-24)

**Fault.** The particle mask compares the scene colour at the composite with a
snapshot. The snapshot was taken at the first unclassified blended draw. On save
69 that is not a particle but a ground decal of the entities, drawn right after
the terrain and before every building, plant, tree and cliff. All of them then
counted as particles: mask .502, half of the reconstructed picture replaced by
the current frame.

**Proof** (game, save 69 paused, 1920x1080): draw list decals 3438-3506, opaque
scene 3539-4595, particles from 4695. Leaving only `Entity.DecalBumpShader` out
of the mask lowered the share in the town from 67.5 to .4 %.

**Fix.** An opaque draw into the scene colour discards an earlier snapshot; the
next unclassified blended draw takes a new one. No list of programs, no asset
change. Cost: one more copy per frame where such decals are visible
(`particle_snapshot_discards` 1 per frame there, 0 elsewhere) and one compare per
draw. `particle_diff_ticks` unchanged (6-7 us per frame).

| View (save 69) | mask > 0 before | after | mask >= .45 before | after |
|---|---:|---:|---:|---:|
| town | 67.5 % | .4 % | 57.5 % | .07 % |
| near | 76.0 % | 1.1 % | 61.5 % | .11 % |
| sunward | 54.0 % | .1 % | 48.6 % | .05 % |
| lee (mist) | 53.5 % | 4.8 % | 43.9 % | 1.2 % |
| forest, water (not affected) | .6, .5 % | .4, .4 % | .04, .12 % | .04, .12 % |

What stays marked is the fountain water and the mist; moving camera likewise.
Frames of the moving camera show no trail behind them (seen, one run).

**Side effect.** The wrong mask had also damped the upscaler at rest. With a
still camera the input is bit-steady, yet FSR changes single edge pixels by a few
grey levels. Pixels that alternate within 3 s: town .45 -> 1.6 %, near .23 -> .81 %,
sunward 11.9 -> 14.7 %, lee 16.7 -> 15.5 % (moving mist), forest 1.67 -> 1.71 %.
Affected views now behave like the views that never had the fault. One run each;
the values before the fix were confirmed by a second run. The rest hold in
`ON12-STATIC-VIEW-STABILITY.md` removes it.
