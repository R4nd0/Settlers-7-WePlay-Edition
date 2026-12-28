# On12: FSR and frame generation on every DirectX 12 graphics card

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). No released package offers the choice of the FSR version yet.

FSR 4.1 (machine learning) runs only where AMD's driver offers it. The On12 mode
therefore also runs FSR 3.1 and 2.3, which are ordinary shaders, and picks the
best version by itself.

## Which version runs

The worker asks the FidelityFX SDK for the versions it offers on this card and
creates them in this order until one really starts:

| Setting `upscaler` | Order |
|---|---|
| `auto` (default) | 4.1, 3.1, 2.3 |
| `fsr41` | 4.1, 3.1, 2.3 |
| `fsr31` | 3.1, 4.1, 2.3 |
| `fsr23` | 2.3, 4.1, 3.1 |

There is no list of vendors or cards. A version that is not offered or whose
creation fails is passed over with its reason. Only when none starts does the game
go on without reconstruction. The policy is `native/on12_fsr_selection.h`, the
creation `native/on12_fsr_backend.cpp`.

**Where the result is shown**

- Live report of the host: `reconstruction_provider`, for example
  `3.1.6 (4.1 not offered)` or `2.3.4 (4.1 failed 1, 3.1 failed 1)`; the number is
  the SDK's return code. `fg_provider` names the frame generation.
- Launcher history: `on12_uses_fsr31`, `on12_missing_fsr41`, `on12_refused_...`,
  `on12_frame_generation_ml` / `_31` / `_none`.
- Support package: `weplay/on12-last-start.json` with the offered versions and the
  card's capabilities (driver, feature level, shader model). This is the file to ask
  for when someone reports a problem on another card.

**Setting.** Launcher: "FSR version" beside the other On12 options. In the file the
key is written only for a manual choice, so settings of older launchers stay valid and
older launchers still read a default setting. A payload whose manifest lacks
`upscaler_choice` has no FSR 2.3; that choice then runs as `auto` and the history says so.

**Not covered:** a crash inside a graphics driver, or a failure at the first
frame instead of at creation, still ends the worker; the game goes on without
reconstruction. The software adapter shows such a case (below).

## Frame generation

| Running upscaler | Frame generation |
|---|---|
| 4.1 | 4.0 (ML); if missing or refused 3.1, with the reason in `fg_provider` |
| 3.1 | 3.1 |
| 2.3 | 3.1 |

Frame generation 3.1 reads the game's depth, motion and finished picture, not the
upscaler's state, so it does not care which upscaler ran. The SDK creates and runs it with
FSR 2.3. The ML version is checked before the window's swap chain is touched.

## Picture

The same recorded game frames and inputs for all three, RX 9070 XT, 1920x1080 output.

GPU time of the upscaler alone (fixture, still frame repeated 600 times, second and third of
three rounds, median in ms) and pixels that alternate by 3 grey levels:

| Version | 1280x720 input | 1920x1080 input | flicker 720p / 1080p |
|---|---:|---:|---:|
| 4.1.2 | .47 to .54 | .53 to .54 | 1.1 % / 1.4 % |
| 3.1.6 | .26 to .27 | .35 to .38 | .005 % / .003 % |
| 2.3.4 | .23 | .28 to .29 | .0003 % / 0 |
| 3.1.6 with the rest pass | .42 to .65 | .62 to .65 | 0 / 0 |
| 2.3.4 with the rest pass | .37 to .40 | .51 to .53 | 0 / 0 |

The rest pass runs only while the camera stands. In the game the host's own hold already
calms FSR 4.1 (next table).

Game, scene town, FSR quality, frame generation off, one start per version (`bench.py`):

| | 4.1.2 | 3.1.6 | 2.3.4 |
|---|---:|---:|---:|
| flicker, still view | .005 % | 0 | 0 |
| GPU per frame, moving camera | 2.13 ms | 1.69 to 1.77 ms | 1.68 to 1.69 ms |
| frame time, moving camera (60 fps limit) | 16.7 ms | 16.7 ms | 16.7 ms |
| edge contrast, still view (grey levels), before the rest pass | 12.5 | 14.5 | 16.5 |
| the same with the rest pass | - | 10.4 | 12.9 |

With the pass 3.1 is a little softer than 4.1 at rest, 2.3 about equal.

**In motion** the three look alike at normal viewing distance: 3.1 and 2.3 are slightly
softer in roof tiles and leaves (judged on two captured frames; flicker during a camera
move was not measured).

**At rest since 2026-12-25** the jitter runs on for all three versions and the worker shows the mean
over whole cycles (`ON12-STATIC-VIEW-STABILITY.md`, "Mean over whole jitter cycles"). The rest
of this section describes the fallback that holds one phase.

**At rest** 3.1 and 2.3 needed a correction. The host repeats one jitter phase while the
camera stands (`ON12-STATIC-VIEW-STABILITY.md`). FSR 4 keeps its smooth edges then;
3.1 and 2.3 lose the collected sub-pixel detail within a second and end at the coarse
single frame. Letting the jitter run instead is no way out: in the paused town 2.7 %
(3.1) and 12.8 % (2.3) of the pixels flicker. `native/on12_fsr_rest.hlsl` therefore stores,
per pixel, the difference between the fine picture and the game's picture at the
moment of rest, until the camera moves again (next section). Mean
step between neighbouring pixels (grey levels, 720p recording) while the camera stands:

| Frames after the stop | 0 | 8 | 24 | 48 | 99 |
|---|---:|---:|---:|---:|---:|
| 3.1 without the pass | 15.7 | 16.0 | 16.7 | 17.6 | 18.8 |
| 3.1 with it | 15.7 | 15.8 | 16.0 | 16.1 | 16.2 |
| 2.3 without the pass | 17.3 | 18.0 | 19.4 | 20.7 | 21.8 |
| 2.3 with it | 17.3 | 17.5 | 17.8 | 18.0 | 18.0 |

A higher number here is coarser edges, not more detail.

### Changes in a resting view

The first version of the pass drew a dot grid on one house of the town scene (up to 8 grey
levels with 2.3, 5 with 3.1, repeating every 3 pixels). Cause, found with diagnostic workers:

1. Six frames after the camera stops the game darkens that whole house by about 50 of 255
   levels and leaves it so. This fits its highlight for the building under the mouse
   pointer; the game code behind it was not traced.
2. The pass took this for new content, dropped the stored picture, waited 24 frames and
   stored the upscaler's picture of that moment.
3. By then the upscaler had only samples of the one repeated jitter phase. It draws them
   as the raster of the 2:3 scaling, and the pass froze that picture.

Running the jitter longer after a stop would not cure it: a building can be highlighted at
any time in a resting view. The upscaler loses the detail in the very frame of the change, so
storing its picture sooner does not help either.

**Fix:** a picture stored after a change is held for 48 frames as before and then fades over
24 frames to the game's own picture, interpolated. That is as coarse as one frame, but free of
the raster and closer to the reference (mean error 6.1 grey levels; the upscaler's decayed
picture has 7.3 with 3.1, 8.5 with 2.3). So for about 1.5 s after a change the raster can
still be seen, and a building that changed stays a little softer until the camera moves.
The picture stored at the stop stays as long as the pixel does not change (`BackendFrame::camera_moves` tells a camera move
from a moving object).

Fixture (720p recording, 162 frames after the stop; error against a reference with
running jitter in grey levels / tiles with a grid):

| Event | 3.1 before | 3.1 now | 2.3 before | 2.3 now |
|---|---:|---:|---:|---:|
| brightness x 0.75 | 8.75 / 2 | 5.04 / 0 | 7.24 / 51 | 5.37 / 0 |
| covered for 20 frames, then free | 7.40 / 0 | 6.71 / 0 | 9.44 / 20 | 7.17 / 0 |

**Tried and withdrawn:** keeping the stored detail through a change, to scale it to a new
brightness or to show it again once a unit has passed. In the fixture both were nearly
perfect (error .3 to .7). In the game all five variants raised flicker: live settlers 15.6 % to
21 to 26 % of the pixels, water 14.2 % to 15.6 to 18.6 %. The cause was not found. On the
house itself only 28 % of the pixels could be scaled, because the highlight clips the colours.
So the pixels behind a unit that crossed a resting view stay coarse until the camera moves.

**Check:** `python tools/remaster/rest_grid.py <bench folder>` compares the still images of a
bench run with FSR 4.1 as A. Per tile of 48x48 pixels it takes the amplitude at the period of
the scaling above its neighbour frequencies, across and down, and fails above 2 grey levels more than A.
A flicker figure cannot see this fault, because the pattern stands still.

Failing tiles of 880, and the largest excess over 4.1 in grey levels:

| Scene | 3.1 before | 3.1 now | 2.3 before | 2.3 now |
|---|---:|---:|---:|---:|
| town | 8 (4.4) | 0 (.9) | 12 (6.4) | 0 (1.0) |
| forest | - | 0 (.8) | - | 0 (.9) |
| settlers | - | 0 (.5) | - | 0 (.4) |

Old and new pass with 3.1 on moving content (`--full`, old measured twice), flicker in % of
pixels: water 14.15 / 14.17 to 14.30, live settlers 15.66 / 15.61 to 15.79, far zoom .47 / .48
to .60. The far zoom is above the bench's limit; not explained.

The SDK's own tuning values (reactivity, shading change, accumulation, sharpening) stay
at their defaults for all versions; the comparison gave no reason to change them.
FSR 4.1.2 reports no use for the reactive mask, 3.1 and 2.3 do.

## What a graphics card needs

| Part | Needs |
|---|---|
| Host, shared textures, remaster passes | feature level 11_0, shader model 5.0, no optional feature: the passes only write to UAVs, never read typed ones |
| FSR 2.3 and 3.1, frame generation 3.1 | their shaders are compiled for shader model 6.2 (frame generation 6.0 and 6.2). Wave operations, 16-bit types and extra typed loads are used when present; there are variants without |
| FSR 4.1, frame generation 4.0 | the AMD driver must offer it |

In plain terms: a DirectX 12 card whose driver knows shader model 6.2, on Windows 10 or
11 with a current driver. These numbers come from the compiled shaders in the SDK's
libraries, not from a test on such a card. The SDK does not refuse a card that reports less;
there the creation of the shaders would fail and the next version is tried.

## What ran where

| Case | Proof |
|---|---|
| 4.1, 3.1, 2.3 chosen by hand, RX 9070 XT | game and fixture |
| Automatic, 4.1 hidden: 3.1 with frame generation 3.1 | game, test build of the worker |
| Automatic, 4.1 refused and 3.1 hidden: 2.3 with frame generation 3.1 | game, test build of the worker, with all remaster passes |
| 4.1 with the ML frame generation hidden: frame generation 3.1, reason shown | game, test build of the worker, with all remaster passes |
| 3.1 at native resolution with all remaster passes | game, release build |
| All refused | fixture: clean "unsupported" |
| Card without wave operations, 16-bit types, typed loads, with shader model 6.2, 6.0, 5.1 | **simulated**: the RX answers the SDK's questions like such a card; 3.1 and 2.3 start and draw. The driver itself still has the features |
| Software adapter (WARP), 2.3 | runs (about 160 ms a frame), so 2.3 needs nothing from AMD's driver |
| Software adapter, 3.1 | Windows' own `d3d10warp.dll` crashes while executing it, also with all optional features hidden. The game never uses this adapter |
| AMD graphics in the processor (no 4.1 offered) | fixture: runs 3.1.6 at 9-11 ms, 2.3.4 at 9 ms, 1280x720 input; frame generation 3.1.6 starts |
| **NVIDIA** | RTX 4070 notebook, see DLSS below |
| **Other NVIDIA cards, Intel, older AMD cards** | **not tested** |

Tools: `native/on12_fsr_replay_gpu.cpp` (built like the other fixtures) with
`tools/graphics_lab/on12_fsr_replay.py`: `--hide`, `--refuse` (bit n = version n),
`--without` (feature mask), `--software`, `--loop`, `--hold`, `--no-rest`, `--light`, `--cover`. The product
worker has no such switch; a test build sets `WEPLAY_FSR_FIXTURE=hide,refuse`.

## DLSS

`native/on12_dlss_backend.cpp` runs DLSS Super Resolution and DLAA from NVIDIA's SDK
310.9.16 in the worker. There is one runtime file and no choice of model (owner,
2026-12-27: few models, many devices). With a DLSS payload, "Auto" (wire number 4) takes

- on every RTX card DLSS with NVIDIA's own model per scale: K for native and quality,
  M (DLSS 4.5) for performance;
- on every other card, or when DLSS cannot start, the best FSR version as before. The
  reason is kept, for example `3.1.6 (DLSS not offered, 4.1 not offered)`.

A named FSR version runs FSR on RTX cards too. Wire number 5 (lab) never falls back.

### DLSS Frame Generation

`native/on12_dlss_generation.cpp` uses the same SDK's `nvngx_dlssg.dll` directly through NGX,
without Streamline or Reflex. It runs when DLSS is the upscaler and the card offers it (NVIDIA:
RTX 40 and newer), one generated frame per real one. DLSS only computes the picture; the FFX swap
chain still paces and presents. RTX 20/30 get DLSS upscaling with AMD's frame generation 3.1. AMD's
version also takes over within the same frame if DLSS ever fails.

Measured on an RTX 4070 Laptop with `on12_dlss_generation_gpu.exe` (lab worker build): a moving test
scene at 1920x1080 gives 47.5 dB against the true half frame, its real neighbours 22 dB. With the
motion scale at 0 it is 39.8 dB, so the pixel motion is used. 240 of 240 generated frames reached the
swap chain, and a forced failure halfway switched to AMD. Latency was not measured: without Reflex it is as high as with AMD's frame generation or higher.

A payload has DLSS only when both steps ask for it: `on12_product_worker_build.ps1
-DlssBuild <build>` and `on12_package.py --dlss`. The owner decided on
2026-12-28 that the release carries `nvngx_dlss.dll` and `nvngx_dlssg.dll` (ON12-PRODUCT-INTEGRATION.md).

Tested on an RTX 4070 Laptop (driver 617.71) with the release worker and synthetic frames:
auto (DLSS), FSR 3.1.6 and FSR 2.3.4; on the AMD graphics of the same PC auto
takes FSR 3.1.6.

In the game on the same notebook (commit 503b06f7): loaded maps with DLSS, no errors. Those runs had no generated remaster
parts (`on12_remaster_incomplete`, the copy had been moved). No run is on record of DLSS together with the full remaster, of RTX 20/30/50 or of
long sessions.

In the game with a DLSS payload on an RX 9070 XT (2026-12-28, hidden desktop): the worker asks DLSS first and takes
`4.1.2 (DLSS not offered)`. Two starts of four ran and ended cleanly; one hung before its first picture, while no worker was
connected yet, one gave the lab no answer while loading. Cause unknown. With the
merged state of 2026-12-28 (payload a7be5fa8) nine starts of nine ran and ended cleanly, all with `4.1.2 (DLSS not offered)`.

Not included, and why:

- **Ray Reconstruction** (introduced with DLSS 3.5) replaces the denoisers of a ray tracer. It
  needs noisy ray-traced colour, albedo, normals and roughness; this game traces no rays.
- **DLSS 5** (3D-guided neural rendering): NVIDIA names only RTX 50 cards, and the public SDKs
  (DLSS 310.9.16, Streamline 2.14.16) hold neither its runtime nor a header (checked 2026-12-27).

## XeSS

XeSS would take the same inputs. It
runs on other vendors' cards too, but there it competes with FSR 3.1 for little gain; it also
has its own Intel licence. Before it is shipped its current licence text must be read;
this paragraph does not replace that.
