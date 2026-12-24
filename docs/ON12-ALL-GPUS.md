# On12: FSR and frame generation on every DirectX 12 graphics card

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
| 3.1.6 with the rest pass | .45 | .58 to .61 | 0 / 0 |
| 2.3.4 with the rest pass | .37 to .40 | .49 to .54 | 0 / 0 |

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

**At rest** 3.1 and 2.3 needed a correction. The host repeats one jitter phase while the
camera stands (`ON12-STATIC-VIEW-STABILITY.md`). FSR 4 keeps its smooth edges then;
3.1 and 2.3 lose the collected sub-pixel detail within a second and end at the coarse
single frame. Letting the jitter run instead is no way out: in the paused town 2.7 %
(3.1) and 12.8 % (2.3) of the pixels flicker. `native/on12_fsr_rest.hlsl` therefore keeps,
per pixel, the difference between the fine picture and the game's picture from the
moment of rest. Changed, moving or particle pixels show the upscaler's output. Mean
step between neighbouring pixels (grey levels, 720p recording) while the camera stands:

| Frames after the stop | 0 | 8 | 24 | 48 | 99 |
|---|---:|---:|---:|---:|---:|
| 3.1 without the pass | 15.7 | 16.0 | 16.7 | 17.6 | 18.8 |
| 3.1 with it | 15.7 | 15.8 | 16.0 | 16.1 | 16.2 |
| 2.3 without the pass | 17.3 | 18.0 | 19.4 | 20.7 | 21.8 |
| 2.3 with it | 17.3 | 17.5 | 17.8 | 18.0 | 18.0 |

A higher number here is coarser edges, not more detail. Limit: where something walked
through a resting view the pixels behind it stay coarse until the camera moves again.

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
| **NVIDIA, Intel, older AMD cards** | **not tested**; none is in the test PC. Its processor graphics has no working driver |

Tools: `native/on12_fsr_replay_gpu.cpp` (built like the other fixtures) with
`tools/graphics_lab/on12_fsr_replay.py`: `--hide`, `--refuse` (bit n = version n),
`--without` (feature mask), `--software`, `--loop`, `--hold`, `--no-rest`. The product
worker has no such switch; a test build sets `WEPLAY_FSR_FIXTURE=hide,refuse`.

## DLSS and XeSS

Both would take the same inputs. DLSS would help owners of RTX cards most: it is the
machine learning counterpart they cannot get from FSR 4. A lab backend exists
(`native/on12_dlss_backend.cpp`); the release leaves it out because NVIDIA's libraries
come under their own licence with conditions on redistribution and naming. XeSS
runs on other vendors' cards too, but there it competes with FSR 3.1 for little gain; it also
has its own Intel licence. Before either is shipped its current licence text must be read;
this paragraph does not replace that. First step with the most value: a test of the present
state on one NVIDIA and one Intel card.
