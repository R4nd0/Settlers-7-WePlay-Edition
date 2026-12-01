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

## Tooling

- `s7_measure --variant taa:on|taa:off` (off is final within a session: the
  SDK worker exits), `--variant grade:off|grade:on|grade:wN`; a variant may
  repeat within a round.
- Runtime pin `MAILBOX_GRADED_ON12` in `tools/graphics_lab/on12_spatial.py` and
  in the host's runtime allowlist.
