# On12: static view stability (jitter hold, fixed FSR exposure)

Problem (rc4.16-dev.5, On12 with FSR): a still or paused view kept
shimmering on trees, rocks and building edges. With the TAA inputs paused
(spatial anti-aliasing fallback) the same view was calm, so the flicker came
from the temporal reconstruction, not from the scene or frame generation.

## Causes

1. **Jitter phase cycle.** 1696x954 is upscaled to 2560x1440, so the host
   cycles 19 Halton phases (`UpscaleJitterPhases`). FSR cannot fully settle
   thin, high-contrast foliage and edges while the phase keeps changing. The
   spectrum of the flickering spot peaked at an 18.4-frame period, which is
   the jitter cycle (about 3 Hz).
2. **FSR auto-exposure.** The FSR context was created with
   `FFX_UPSCALE_ENABLE_AUTO_EXPOSURE` on the game's final LDR composite.
   Animated mist and particles keep running in a paused game and move the
   metered average. The whole image then pulsed: one trace showed a 4.4 grey
   level dip lasting about 1.5 s, followed by a slow drift.

## Changes

- `on12_spatial_hook.cpp`: the host keeps a `jitter_sequence` that advances
  only after a frame whose camera changed (`pacing_camera_still`). With a
  still camera the projection jitter repeats the same phase, so FSR receives
  identical samples and converges to a static image. As soon as the camera
  moves the phase cycles normally. The live JSON reports
  `jitter_held_frames`, `jitter_sequence` and `camera_motion_pixels`.
- "Still" means less than 1 render pixel of screen motion per frame
  (`CameraPixelMotion`: 3x3 pixel grid at five depths), not bit-identical
  matrices. After a move the game camera eases out for about 2 s in ever
  smaller steps (lab trace: 0.46, 0.056, 0.007 ... 0.0001 px/frame). With exact
  equality the jitter kept cycling through that tail and the view shimmered for
  1-2 s after every move. Now the hold engages about 0.3 s after the move.
- `on12_projection_jitter.h` and `on12_temporal.*`: `Begin` and
  `Temporal::Frame` carry the optional `jitter_sequence` (0 means the frame
  number). The history guard checks the jitter against that sequence.
- `on12_fsr_parameters.h`: no auto-exposure. Without an exposure resource FSR
  uses 1.0.

## Lab measurement (2026-12-05)

Setup: user profile copy (save slot 31), paused, 2560x1440 borderless, FSR,
camera mode 2519. The screen was captured as 16 tiles of 640x360, 3 s each,
keeping every distinct presented frame. "Flicker" counts the pixels with
direction reversals of at least 3 grey levels each way. The pause dialog,
chat icon and cursor are excluded.

| Variant | flicker pixels | ≥1 reversal/s |
|---|---|---|
| TAA inputs paused (reference) | 0.092 % | 0.042 % |
| TAA, hold + fixed exposure, FG off | 0.0009 % | 0.0001 % |
| TAA, hold + fixed exposure, FG on | 0.0005 % | 0.0003 % |

At the reported tree spot (400x300 ROI), the old host had a p99
frame-to-frame alternation of 0.66 to 0.81. With the hold it was 0.145. The
15 s brightness trace range fell from 4.4 to 0.26 grey levels.

Camera check: while still, 120 of 120 frames were held. While the camera
moved, the phase advanced on 179 of 200 frames.

After a camera move (400x300 region in 0.5 s windows): 0.195 % while the
camera still visibly moves (0-0.5 s), 0.0017 % at 0.5-1 s, and 0.0000 % from
1 s on.

User check in the lab (2026-12-05): the paused view is calm, and after a
camera move it settles right away.

Trade-off: while the camera is still, units moving inside a still view get
no new sub-pixel samples. FSR still anti-aliases them, but their edges are
not supersampled across phases until the camera moves again.
