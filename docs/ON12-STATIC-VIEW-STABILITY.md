# On12: static view stability (jitter hold, fixed FSR exposure)

> **Status: current**, 2026-12-26; the first sections describe the state before the mean over whole jitter cycles. Part of the [remaster documentation](REMASTER.md).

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

## Rest hold per pixel (2026-12-24)

**Cause of the remaining noise.** With a still camera the upscaler gets the same
picture and the same jitter in every frame, and FSR still changes single edge
pixels by a few grey levels. The faulty particle mask
(`ON12-REACTIVE-GRADING-TAA-COST.md`) had damped this in many views.

**Change** (`on12_rest_hold.hlsl`). While the jitter repeats, a pass between FSR
and the final composition keeps, per pixel, the running mean of *FSR minus game
picture* and shows game picture plus mean. It never holds an old picture.
FSR's own output is shown unchanged, from the same frame on, where

- the game's picture changed by 6 of 255 within one render pixel (units, water,
  flags, shadows),
- the pixel moves (more than .02 pixels) or is marked as a particle,
- FSR differs from the mean by 32 of 255.

Then 24 frames of plain FSR follow before a new mean starts, so FSR can finish
its own fade. When the camera moves the pass does not run. Switch for tests:
`on12-rest-hold.private.command` (size 16, version 1, sequence, 0 or 1); live
report: `rest_hold_enabled`, `rest_held_frames`.

**Restart at a switch.** The hold only sees changes of the game's own picture. Remaster
passes switched at rest change the upscaler's output alone: pixels that changed by 32 of
255 or more restarted at once, all others kept a slowly fading old mean (up to 240
frames). In a soft sky that drew hard-edged patches along the contour of 32 (change just
outside 1 to 3, inside 23 to 36 of 255). `Session::ControlPasses` therefore restarts the
hold when passes, view or look change. Hard steps per 10,000 sky pixels in the game, view
toward the sun (one start each; the clouds move, so "off" is no fixed value):

| Picture | before | now |
|---|---:|---:|
| off | 119 | 2 to 18 |
| default | 311 | 7 (1 s after the switch), 8 (4 s) |
| strong | 323 | 10 (.5 s), 15 (2 s) |
| game running, passes on, hold on / off | - | 40 to 49 / 34 |

In the running game the slowly moving clouds left no patches (contrast raised six times,
judged by eye).

**Measured** (game, save 69 paused, 1920x1080, one run each, same jitter phase):
share of pixels that alternate by 3 grey levels within 3 s.

| View | faulty mask | mask fixed | mask fixed + hold |
|---|---:|---:|---:|
| town | .45 % | 1.6 % | .010 % |
| near | .23 % | .81 % | .009 % |
| sunward | 13.3 % | 14.7 % | 12.8 % |
| lee (mist) | 16.7 % | 15.5 % | 12.7 % |

What remains in the last two views is in the game's own picture (clouds, mist):
only .002 and .010 % of the pixels change in the output but not in the input.

*Ghosting:* running game, view near, hold on and off. The smoothed difference
between output and game picture on moving pixels is 1.8 in both cases, around them
.9 in both cases. People, their shadows and trees show no trail (seen).

*Moving camera:* the hold is off there. Against the faulty mask the share of
alternating pixels is equal (town, near) or lower (sunward 1.4 -> .9 %, lee
2.0 -> 1.3 %), but fine detail is about 9 % lower in sunward and lee: the faulty
mask had mixed the raw, unsmoothed frame into these surfaces. Town and near lie
within the spread between captures.

*Cost, frame generation, start and stop* (one run each): the pass takes .048 ms
(median) and .19 ms (95 %) at 1920x1080 in the fixture. Frame generation gets the
held picture: at rest .0023 % of the pixels alternate over 240 shown frames, so
generated and real frames look the same. After a camera stop the change from
picture to picture fades the same way with and without the hold; where the
hold takes over it goes .030, .029, .020 grey levels, no jump.

*FSR sharpening* against the lower detail in motion was tried and left off. In lee
.2 raises detail from 9.3 to 10.0 and the alternating share from 1.3 to 1.6 %, still
below the old 2.0 %. In a fast move over the town the share rises from 11.7
to 13.3 %, and there is no old value for that move.

*On since 2026-12-27, at .8*, because the picture was softer than the game's own beside DXVK. Blazing Heat, 1600x900, full
quality, mean of the second difference in grey levels at rest (trees, town, road) and share of the pixels that go up and
down again by more than 8 of 255 in a slow move (trees, town), one start each:

| | detail at rest | alternating |
|---|---|---|
| DXVK, no smoothing | 29.4, 32.1, 28.9 | 9.0 %, 4.8 % |
| sharpness 0 | 16.0, 20.2, 19.5 | 4.6 %, 1.6 % |
| .25 | 18.4, 23.4, 23.0 | 6.9 %, 2.4 % |
| .5 | 19.7, 25.2, 24.7 | 7.2 %, 2.5 % |
| .8 | 23.2, 29.8, 30.0 | 9.3 %, 3.3 % |
| 1 | 29.1, 36.9, 38.0 | 9.6 %, 4.9 %; leaves look overdrawn |

A part of the detail of DXVK is stair steps.

**Full strength at rest since 2026-12-28** (`FsrSharpness`): the flicker of sharpening exists only while the camera moves, so
a view that moves less than .05 pixels a frame glides to 1 in .4 s and back to .8 in .1 s (since the evening .65: .7 s and .2 s). Same scenes, later foliage:

| | detail at rest | during a real drive | after it (trees, town) |
|---|---|---|---|
| DXVK | 29.4, 32.1, 28.9 | 28.4, 31.2 | 23.9, 28.7 |
| always .8 | 25.3, 30.4, 30.0 | 25.2, 29.1 | 24.5, 29.0 |
| .8 moving, 1 at rest | 31.5, 37.6, 37.9 | 25.3, 29.3 | 28.4, 33.3 |

At rest no pixel alternates in any of the three (paused game). In motion the needles stay softer than the stair steps of DXVK
and alternate as before (10.2 % to 9.0 %). A capture in steps is no measure of motion here: the view rests between the pictures.
With the sharpening fixed at the value of motion, trees and town: .8 detail 26.9, 28.4, alternating 10.4, 3.4 %; .65 detail 24.4, 25.7,
alternating 9.0, 2.8 %; DXVK 29.3, 32.1 and 9.0, 4.8 %.
What DXVK has more of there are pixel stairs. The same pictures at half size, where stairs average out and drawing stays: trees 37.0
(DXVK 31.1), town 36.8 (30.7), near road 29.2 (17.9), far road 26.0 (23.9).
What alternates more in the forest view is rock (9.1 %, DXVK 6.5) and grass (11.0, 7.6), where DXVK has less drawing. Five places
with nothing but trees, taken at full strength like all numbers of this paragraph: 16.3, 15.8, 12.2, 25.2, 19.5 % against 16.4, 14.6, 12.9, 23.0, 19.4 %.

**.65 in motion** (`FsrTuning::sharpness`). At half size .65 still shows more than DXVK and alternates about as much at full size, so
the loss is on the stairs only. Strength fixed at .65, with the lighter shade below, trees and town: alternating 9.3, 2.8 % (DXVK 9.0,
4.8); detail at half size 35.9, 35.5 (31.2, 30.7); at full size 25.1, 26.1 (29.3, 32.1). Not measured during a real drive.

**Large deep shade** (`remaster_look.hlsl`, `Finish`): occlusion and shade made it darker and browner than the game's own. It gets up
to 20 % more light and a little blue of the sky, by the smooth brightness of the surroundings. Shaded meadow on Grassland Mesa:
DXVK 67, 65, 35; before 55, 53, 19; now 67, 65, 30.

## Mean over whole jitter cycles (2026-12-25)

**Fault.** The jitter hold gives the upscaler one sample position while the camera
stands. Its picture ends as the game's single frame drawn larger, with stair steps on roofs,
leaves and fences, although the same view was smooth in motion.

**Change** (`on12_fsr_still.hlsl`, `on12_fsr_still.h`, in the worker after FSR). The jitter
keeps running. The worker takes the small change from phase to phase out of FSR's
picture, so the frame generation and the host both get a calm one.

- *What changes:* the game's picture is compared with the one of the **same phase one cycle
  ago**. The jitter itself is therefore no change. From 3 to 8 of 255 the pixel goes over
  to a short mean; a pixel with motion of its own shows FSR's output.
- *What stands:* per pixel the mean over the first cycle, then one and a half cycles more
  blended in, then constant until the picture changes. FSR 4 answers equal input with a mean
  that wanders by a few levels; without the last step 1.1 % of the pixels still alternated.
- *Moving light* (cloud shadows of the remaster) is not in the game's picture and never stops. Following it
  with the mean showed steps, and FSR 4's own wandering with them. So it is taken out before the mean and put
  back after it: that pass is the last one and a plain factor, `1 - alpha * BackendFrame.drift`, with alpha in the
  upscaler's input. The picture below becomes constant as without clouds; the factor has a mean per whole
  cycle of its own and glides in a straight line from one to the next, at most one and a half cycles late.
  Without such light the factor is 1 and the result is the same as before. Cost: 16 bytes per output pixel.
- *Leaves and grass* change all the time. They show a short mean (newest frame .2), limited to
  the spread of colours around the pixel. Where the mean lies far outside something else has
  come: no share of the mean, and one frame more after it has left. Units have no motion
  vectors in camera mode 2519; before this rule they drew a trail of dots.
- *Particles and pixels without a history* show the current frame. The worker blends them
  before the mean and marks its output with alpha 2, and the host leaves out its own blend.
- A gap in the frame numbers (camera moved, phase repeated) drops the stored pictures.
- *A slow pan out of a view that stood:* the camera counts as nearly still below a quarter of a render pixel per
  frame, but that is measured at 200 m and beyond; nearer things move up to ten times as far. A settled pixel therefore went on
  averaging up to a whole cycle of pictures that no longer lay on each other, and far trees smeared along the movement
  for as long as the pan stayed slow. Such a pixel now goes back at once to the short mean
  of the first cycle, whose length follows the camera. Fixture: a pattern that pans at .05 to .2 px after 1.5 to 5 cycles at rest is
  off by at most .09 (its own jitter is .05), before .40.
  In the game (save 69, FSR Quality, remaster off, pan of 3 view units per frame) the fine detail of things beyond 70 m matches the picture
  that goes into FSR by .52 to .75 before and .88 to .89 now, with and without frame generation; pans without a stand before were at
  .88 to .89 all along, also right after a jump. Campaign map 7: .87 to .88. Flicker at rest is the same with both
  (save 69 .01 to .14 %; map 7 .9 to 2.7 %, mostly clouds in the sky).
- *The game's own camera eases out:* scrolling, rotation and zoom end with a tenth less movement per frame, about 60 frames below a
  quarter of a pixel. Three faults showed there, none of them with the scripted pans above.
  The mean stayed where it was while the picture moved on: up to .4 output pixels late. It now moves with the motion vectors
  (cubic, or it would get soft); this happens only while the camera moves slowly.
  Comparison with the cycle before began at .03 px of movement per cycle. Fine texture changes by more than 3 levels then, was taken for
  a real change and showed FSR's jitter for half a second. The limit is .005 px.
  Texture of single pixels lies outside mean and spread of its surroundings; the short mean is limited to the darkest
  and brightest colour there instead. Fixture: pattern and camera easing out, error at the end .016, limit .02 (before .050, its whole jitter).
  In the game (save 69, Full, 1080p60, FSR Quality; pixels that go back and forth by 3 levels or more within 30 pictures, from .75 s after the
  last fast picture of a scroll and 1 s after that of a zoom; single runs, "first cure" is the moving mean alone):

  | | scroll | zoom in |
  |---|---:|---:|
  | 4.1 before | 4.77 % | 3.70 % |
  | 3.1.6 / 2.3.4, first cure | 4.39 / 4.40 % | 3.79 / 4.34 % |
  | 4.1 now | .17 % | .15 % |
  | 3.1.6 / 2.3.4 now | .09 / .15 % | .07 / .12 % |

  *GPU* of the pass alone, 1280x720 to 1920x1080, RX 9070 XT, median of 200: standing .076 / .088 ms, slow camera .070 / .094 ms.

  Open: with frame generation 2 to 3 % of the pixels, all in tree crowns, still do so in the generated pictures while the camera creeps
  (real pictures .2 to .4 %). It was the same before; it comes from the frame generation, not from this pass.

Host and worker agree on it with the contract field `StillView`. A worker that cannot run the
pass (no memory, older build) declines, and the host holds one phase as before. Then, and in
switch position 1, `on12_rest_hold.hlsl` and `on12_fsr_rest.hlsl` work as described above; with
the running jitter neither of them runs. Switch `on12-rest-hold.private.command`: 0 off, 1 hold
one phase, 2 running jitter (default). Report: `rest_hold_mode`, `rest_cycles`.

**Measured in the game** (save 69, 1920x1080, FSR 4.1 Quality, single runs). Share of pixels
alternating by 3 grey levels, old = one phase held, new = running jitter:

| Case | old | new |
|---|---:|---:|
| paused, .5 to 1.2 s after a stop | .001 to .003 % | .016 to .065 % |
| paused, 1.2 to 3 s after a stop | .002 to .004 % | .009 to .011 % |
| paused, 1.2 to 3 s after a jump | .001 to .013 % | .011 to .18 % |
| running, once a second or more, view units | 8.1 % | 5.0 % |
| the same with the remaster (moving grass) | 17.2 % | 9.1 % |
| the same with frame generation, remaster and camera mode 6615 | 9.2 % | 3.5 % |

After a jump the higher share is a fade: on the counted pixels the mean step per picture
falls from .79 levels at 1.2 s to .02 from 2.4 s on. One jump right after a device reset gave .84 %;
its course was not looked at. *Seen:* roofs, leaves and fence are smooth from .1 s on where
the old way ends in stair steps; a running settler and his shadow leave no trail.

*GPU*, recorded frames, 2560x1440 output, RX 9070 XT, median without / with the pass: 4.1
.92 / 1.13 ms, 3.1 .66 / .76 ms, 2.3 .46 / .71 ms.
*Game thread*, submit time per frame, six alternating blocks each: median 92 us old, 93 us new.

*Device reset* at the same size: worker and still view came back by themselves. A lasting
**size change** ended the upscaler until the next start when this was measured; since
2026-12-25 the launcher starts a worker for the new size ([ON12-FRAME-GENERATION.md](ON12-FRAME-GENERATION.md)).

### Flicker or detail that moves past (2026-12-28)

The share of alternating pixels also counts fine detail that moves through a pixel. The forest view of Blazing Heat gave 9.3 to 9.5 % against
9.0 % with DXVK, but the surplus lies on the near rock with its added cracks; the trees alone have 9.9 against 11.3 %. With the motion between
two pictures taken out (sub-pixel shift of a small crop), what is left is the real flicker, in levels of 255:

| Crop | DXVK | Remaster |
|---|---|---|
| Tree | 10.67 | 4.52 |
| Meadow | 3.74 | 2.31 |
| Near rock | 1.31 | 1.35 |
| Middle rock | 1.48 | 1.86 |

Camera moved in steps of 3 units, sharpness as in motion, 13 pairs of pictures per crop, one view. Not a recorded drive. The river of the
same map (alternating pixels): dusk 2.2 % against 13.4 %, night 5.3 % against 12.1 %.
