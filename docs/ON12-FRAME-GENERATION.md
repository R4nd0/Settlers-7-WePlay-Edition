# AMD FSR frame generation for the On12 lab path (2026-12-02)

Settlers 7 is a 32-bit process; the FidelityFX SDK (2.4.0, pinned commit
`7539ae8`) exists only for x64. Reconstruction already runs in an x64 SDK
worker with shared D3D12 textures. Frame generation must present, so the
worker now also owns the presentation of the finished frames.

## Probes (`native/fg_present_probe_build.ps1`)

| Probe | Result |
|---|---|
| x64 D3D12 flip swap chain on a window of an x86 process | works (400/400 presents, colour on screen) |
| same, window already has its own flip swap chain | `CreateSwapChainForHwnd` = `E_ACCESSDENIED` |
| FFX frame-generation swap chain on a foreign window | FG 4.0.2 (ML), swap chain 4.0.0: 679 presents from 339 frames |
| same on an input-transparent child window while the parent keeps presenting | child shows the FG output, 680 presents from 339 frames |

## Design (since 2026-12-03: single presenter)

The child-window design below ("History") presented every frame twice and
stalled. It was replaced; see `ON12-PRESENTATION-REWORK.md` for the measurements
behind the change.

- **Settings:** `on12-frame-generation.private.command` v4 (36 bytes; v3 with
  28 bytes is still accepted and means queue 2, unbounded swap chain) holds:
  - `generation`: 0 off, 1 on, 2 automatic.
  - `hudless`: 0/1.
  - `pacing`: 0 SDK spin, 1 hybrid sleep (recommended).
  - `debug`: 1 presents only generated frames, for diagnostics.
  - `queue`: frames the game may have in flight to the worker, 1 or 2.
  - `swap_latency`: 0 unbounded FFX swap chain, 1 at most one queued frame
    (frame latency waitable). See "Latency" below.

  Pacing, debug, queue and swap latency apply from the next binding. In the
  lab use `s7_play --frame-generation on|auto [--fg-pacing sdk|sleep]
  [--fg-queue 1|2] [--fg-swap-latency 0|1] [--no-fg-hudless]
  [--fg-generated-only]`; the defaults are hybrid sleep, queue 2 and swap
  latency 1.
- **Host (x86, `on12_worker_presentation.h`):** a state machine Native → Arming
  → Worker → Releasing.
  - **Native → Arming:** marks the top-level game window external in our
    D3D9On12 runtime (`WePlayOn12PresentationControl`). The next D3D9
    `Present` releases the runtime's DXGI swap chain; from then on every D3D9
    `Present` only flushes.
  - **Arming → Worker:** the worker binds the FFX frame-generation swap chain
    to the same window.
  - **Every frame:** the host copies the finished back buffer, plus the
    HUD-less frame captured at the scene/UI boundary, into one of three shared
    slots and sends a `Present` packet.
  - **Back to D3D9:** the window returns to D3D9 only after the worker
    released its swap chain or exited.
- **Worker (x64, `PresentationService`):** runs on its own thread with its own
  queue.
  - Depth, motion and HUD-less colour are copied into private rings.
  - Camera vectors come from the world-to-clip matrix.
  - `WAIT_FOR_PRESENTS` runs before shutdown.
  - The provider is FG 4.0 (ML). If that fails, it falls back to FG 3.1
    (analytic); with `--mode fsr31` it uses FG 3.1 directly.
- **Pacing contract:** a latency semaphore (initial count = `queue`, at most
  2) bounds the frames in flight to the worker; real frames are never dropped.
  With `swap_latency` 1 the worker creates the FFX swap chain with a frame
  latency waitable (maximum latency 1) and waits on it before it records the
  next frame, so the swap chain never holds more than one frame. Every cross-process GPU wait targets a
  signal the other side has already queued. The host watchdog releases fences
  and the semaphore if the worker dies.
- **CPU:** `s7_play` gives the worker the CPUs the game does not use
  (`--worker-cpus separate`). The game is pinned to its own cores, and FFX
  paces on a high-priority thread.
- **Telemetry:** live `fg_*` fields, including `fg_state`,
  `fg_runtime_suppressed` and `fg_hudless_presents`. The worker report has
  `presentation_binds`, `presents`, `generation_enabled`, `refresh_hz` and
  `max_present_queue`.

## Latency and startup (2026-12-03, evening)

A player reported two things with FG on (hybrid sleep): anti-aliasing and
filters appeared only some time after the world was loaded, and moving the
camera felt delayed.

### Startup

In the reported game, the settings were applied about 5 s after the scene host
started. `s7_play` waited for FSR, then polled every 2 s. The host also read
commands only every 60 frames. Until then the world was shown without the
graded reactive mask, the camera-motion mode (per-draw motion, about 29
instead of 52 fps) and frame generation.

What changed:
- `s7_play` publishes grade, camera mode and FG commands with sequence 1 as
  soon as the case exists.
- The host reads commands every 10 frames and writes its live report every
  20 frames.

Measured timeline (slot 68), counted from the moment the loaded world is in
map mode:

| Step | Time |
|---|---|
| Water snapshot | +1.3 s |
| Scene host injected; grade and camera mode active from its frame 1 | +3.2 s |
| FSR ready and FG presenting (same frame) | +5.2 s |

The remaining gap comes from the lab chain itself. The host may only be
injected after the read-only water observer has taken its snapshot and
detached, and the worker starts only once the host reports its device. Until
FSR is ready, frames are native.

### Latency tool

`tools/graphics_lab/s7_latency.py` moves the camera to a distant point through
the Lua bridge (40 trials) and polls a 96x96 desktop region with GDI.

- **First change:** time until the region first changes. With FG this can be
  a generated in-between frame.
- **Arrival:** time until the region matches the settled view and stays
  there.

The game animates the camera jump itself, about 350 ms, so arrival is
dominated by that animation; only differences between configurations matter.
Times include the bridge pickup (25 ms polling) and DWM composition. Trials
where the game is not the foreground window are reported but not counted. An
unfocused client throttles itself, and its numbers are not comparable.

### Results (1080p, FSR 4.1.2 native, 180 Hz, game in the foreground)

| Configuration | Game fps | First change, median / p90 | Arrival, median / p90 |
|---|---:|---:|---:|
| FG off | 52 | 38 / 49 ms | 391 / 427 ms |
| FG, queue 2, unbounded swap chain (v3 behaviour) | 52 | 43 / 54 ms | 394 / 417 ms |
| FG, queue 2, swap latency 1 (default) | 52 | 41 / 55 ms | 400 / 444 ms |
| FG, queue 1, unbounded | 44-50 | 38 / 55 ms | 394 / 511 ms |
| FG, queue 1, swap latency 1 (first change only) | 50 | 43 / 54 ms | - |

With the game in the foreground, FG adds only a few milliseconds in this
test, in every configuration. Queue 1 lowers the game frame rate and brings no
measurable gain, so the default stays at queue 2.

The FFX swap chain can still build a deep queue. While the game was not in
the foreground it measured 154 ms (first change, median) with the unbounded
swap chain, against 43 ms with FG off. With swap latency 1 the same situation
measured 62 ms; that run was at 26 fps, so it is not a strict A/B pair.
Swap latency 1 is therefore the default; it removes that failure mode.

Final builds (host -29, worker -20), with `--keep-focus`, so all 40 trials ran
with the game in the foreground:

| Input | Configuration | First change, median / mean | End of movement, median / mean |
|---|---|---:|---:|
| Lua camera jump | FG off | 38 / 43 ms | 394 / 378 ms |
| Lua camera jump | FG default | 43 / 44 ms | 400 / 384 ms |
| Arrow key, held 250 ms | FG off | 27 / 60 ms | 461 / 389 ms |
| Arrow key, held 250 ms | FG default | 27 / 56 ms | 519 / 452 ms |

The first reaction to a key press is the same with and without FG. The
"end of movement" for the keyboard scroll appeared about 60 ms later with FG.
`tools/graphics_lab/s7_scroll_profile.py` resolves this: it records every
desktop update while scrolling and finds the last update that still moves.
Results, 24 scrolls each, all in the foreground, threshold 4 / 8 (idle noise
below 0.7):

| Configuration | Motion starts (median) | Motion ends (median) |
|---|---:|---:|
| FG off | 7 ms | 316 / 286 ms |
| FG default (queue 2, swap latency 1) | 10 ms | 322 / 288 ms |
| FG, queue 2, unbounded | 11 ms | 312 / 287 ms |

The camera starts and stops within 3-6 ms of FG off. The 60 ms came from the
arrival metric. It waits until the region matches the settled view, and after
the camera stops FSR keeps sharpening the image for about a second. That
re-convergence, not camera motion, decided the arrival time of the scroll.
The end of motion above does not depend on it. While moving, the region
changed 180 times per second with FG and 120 without.

Start times vary between runs (10 ms here, 25 ms in a later run of the same
configuration), so only configurations measured in one series are compared.

Final series with the committed tool: one series, 24 undisturbed trials per
row, idle noise below 0.6. Edge scrolling puts the mouse cursor on the
client's left or right edge for 250 ms.

| Input | FG off: start / stop | FG default: start / stop |
|---|---:|---:|
| Arrow keys | 22 / 316 ms | 25 / 320 ms |
| Mouse edge scrolling | 18 / 276 ms | 21 / 282 ms |

On both input paths FG starts and stops the camera within 3-6 ms of FG off.

Camera rotation by middle-button drag (240 px over 250 ms, 24 trials each,
another series). Idle noise reaches 5 here, so only threshold 8 counts: FG
off starts at 65 ms and stops at 316 ms; the FG default starts at 70 ms and
stops at 324 ms.

### Stability (10 min fast camera, PresentMon on the worker, focus not verified)

| Configuration | Displayed per s | Gaps > 50 ms | Longest gap |
|---|---:|---:|---:|
| Swap latency 1 | 96 | 6 | 164 ms |
| Unbounded | 111 | 33 | 189 ms |

With swap latency 1 the worker waited on the swap chain 31,118 times in a
10-minute run, with no timeout (100 ms limit, `swap_latency_timeouts` in the
worker result). The game thread was never blocked in either run.

### 60 Hz (final builds, owner's permission)

The primary display ran temporarily at 60 Hz instead of 180 Hz; the change
was not saved, and the display was restored to 180 Hz afterwards. The game
was in the foreground in every trial; vsync stays off.

| Configuration | Game fps | First change, median / p90 | Arrival, median |
|---|---:|---:|---:|
| FG off | 52 | 49 / 60 ms | 402 ms |
| FG on (default) | 52 | 44 / 55 ms | 388 ms |
| FG auto | 52 | 38 / 55 ms | 388 ms |

- **FG on:** 9,400 of 9,430 presents had generation enabled. The worker waited
  on the swap chain with no timeout.
- **FG auto:** the worker read 60 Hz and generated nothing (0 of 9,646
  presents). It presents every real frame once.
- **5 min fast camera, FG on:** 111 worker presents per second (tearing
  allowed, so above the refresh rate). 9 gaps above 100 ms, none above
  250 ms, the longest 185 ms. The game thread was never blocked.

Not verified: other GPUs and a longer 60 Hz soak (5 min instead of 3 x 10 min). AMD Anti-Lag 2
was not integrated: its SDK expects input, rendering and `Present` on one
device in one 64-bit process, while here the game is a 32-bit D3D9On12 process
and a separate x64 worker presents.

## History: child-window design (2026-12-02, replaced)

- Host (x86): `on12-frame-generation.private.command` enables it. The host
  creates a disabled, `HTTRANSPARENT` child window over the game client area
  (only from the window's own thread), `StretchRect`s the finished back buffer
  (with UI) into an A8R8G8B8 target at Present, copies it into a shared
  B8G8R8A8 texture and sends a `Present` packet (`on12_frame_generation_wire.h`).
  The game keeps presenting into its own window underneath.
- Worker (x64, `on12_frame_generation.cpp`): `PresentBind` creates the FFX
  frame-generation swap chain on the child window; each `Present` copies the
  frame into the back buffer, runs `PrepareV2` with the reconstruction depth
  and motion of the matching frame and presents (2x).
- The next frame's preparation and the next copy wait on the GPU for the
  worker's `done` fence, so the inputs are never overwritten early.
- `s7_play --frame-generation`, `s7_measure --variant fg:on|fg:off`;
  live state `fg_*`. The worker build pins the FG DLL
  (`reconstruction_sdk --fetch-amd-fg`, `-FgSdk`).

## First game run (TAA Whitewater, 1080p, FSR 4.1.2 native, mode 2519)

PresentMon, 6 s: game swap chain 55.6 presents/s, worker FG swap chain
111.0 presents/s (exactly 2x). The lab display runs at 60 Hz: the composed
child-window presents show a median display interval of 16.68 ms, so above
60 Hz the extra frames are dropped by DWM. Image including UI correct; exit
code 0, profiles restored; worker report: 4728 frames reconstructed, 3769
presents with generation enabled, no failures.

## Quality upscaling + 2x frame generation (Whitewater, 1280x720 -> 1920x1080)

`--mode fsr31` now pairs the FSR 3.1 upscaler with FG 3.1 (provider and swap
chain selected by version override); `fsr41` uses FG 4.0 (ML).

| Mode | Upscaler | FG / swap chain | Game presents/s | Worker presents/s | Exit |
|---|---|---|---:|---:|---|
| `fsr41 --upscale quality` | 4.1.2 | 4.0.2 / 4.0.0 | 59.3 | 118.6 | 0 |
| `fsr31 --upscale quality` | 3.1.6 | 3.1.6 / 3.1.7 | 59.3 | 118.3 | 0 |

No FG failures or skipped copies; image and UI correct in both. Game frame
time with Quality upscaling: TAA paused 15.43 ms, TAA 16.33-16.61 ms. The game
is CPU-bound, so the lower render resolution hardly changes its frame rate.

## Focused play on a 60 Hz display: presentation off the reconstruction path

First player session (focused window, 60 Hz display): with 2x frame generation
the game fell to 16.5 frames/s (median 49.5 ms, stalls up to 2.6 s) and the
worker presented only 32.6 frames/s. The FG swap chain blocks in `Present`
for display pacing (two displayed frames per game frame do not fit into
60 Hz), and the worker presented inside its pipe loop, so reconstruction -
which the game waits for every frame - waited for the display.
Worker -04 presents on its own thread; while a present is still pending, the
next game frame is not passed to frame generation (its texture/fence slot is
released immediately, `present_dropped` in the worker report). Fence values
stay monotonic: a drop waits until the pending job has signalled its fence.

## Worker crash, hang protection and the memory investigation (2026-12-02, night)

- The first threaded worker (-04) crashed without a message in the player
  session; the game then waited forever on its fence and froze. Worker -05
  gives the frame-generation swap chain its own D3D12 queue that only the
  presentation thread uses; dropped frames are released by a CPU fence signal
  once the pending job's GPU signal has landed (monotonic values).
- Host -04 adds a watchdog per SDK session: if the worker process exits, it
  signals the shared fences far ahead from the CPU so no queue wait can hang
  D3D9; the next pipe read fails and reconstruction falls back.
- The Python parent treats a `PermissionError` on the live telemetry (file
  being replaced or read by another diagnostic) as a retry, not a failure.

Memory (32-bit game, private committed address space, 3-5 min each, player
autosave unless noted): TAA off 1.83 GB; TAA 2519 1.80 GB; Quality 1.80 GB;
FG 1.80 GB; TAA + pan 1.99 GB; FG + pan 1.95 GB; Quality + FG + pan 1.97 GB,
also with the window focused 1.96 GB; `s7_play` Quality + FG, focused, 5 min
pan 1.77 GB, plus 60 s PresentMon 1.77 GB; 10 min zoom/pan stress: one-time
+0.88 GB when zooming out over the whole map (16-64 MiB blocks), then flat at
2.66 GB for 9 min with 48,961 FG frames, no FG failures; exact repeat of the
earlier stress command 1.97 GB. No configuration grows.
Earlier the same binaries and saves grew by about 1.5 GB per minute until
the address space was exhausted. Switching AMD Software features off only
appeared to help; the growth is in our On12 path, see below.

## The memory leak: D3D9On12 shader/PSO explosion (2026-12-03)

Reproduction: named save "TAA Whitewater" (slot 68, the autosave is
overwritten by every session), camera orbit + map sweep + zoom
(`tour_stress`). Native D3D9 stays flat at 1.82 GB; the D3D9On12 path grows
to 3.38 GB and crashes, with TAA off too. The growth is private RW memory.

- Pin waits were never pruned in D3D9On12 (`9on12Device.cpp`); fixed earlier.
- The PSO cache is unbounded: `PSOCacheTrimLimitSize/Age` default to
  `MAXDWORD` and Windows app compat sets no entry for S7. Telemetry (runtime
  query cases 11-20, `pso_*` in the live file) showed 41,643 PSOs after a
  3 min tour (private 1.83 -> 3.07 GB), of which 24,927 distinct D3D12
  vertex shaders but only 425 pixel shaders, 2 depth-bias pairs and 175
  fixed-function states.
- Root cause: D3D9 passes the instance count in stream 0's
  `D3DSTREAMSOURCE_INDEXEDDATA` frequency, and `DerivedVertexShaderKey`
  copied all stream frequencies into the key. Every new instance count made a
  new D3D12 vertex shader and a new PSO. Only `INSTANCEDATA` step rates change
  the converted input layout, so the key now keeps only those (mailbox patch,
  `include/9on12Shader.h`; the old hash also only covered 4 bytes).
- Safety net: above 8192 cached PSOs, PSOs unused for 60000 graphics command
  lists are released (`S7_LAB_PSO_TRIM=0` disables it for A/B). With the key
  fix it never triggers in the tour.

Results, runtime -13 / host -12, 5 min tour, slot 68:

| run | PSOs | D3D12 VS | private start -> end |
| --- | --- | --- | --- |
| before (trim off, 3 min) | 41,643 | 24,927 | 1.83 -> 3.07 GB |
| key fix, trim off | 1,588 | 540 | 1.66 -> 1.74 GB |
| key fix, trim off (repeat) | 1,592 | 542 | -> 1.75 GB |
| key fix, trim on (default) | 1,590 | 541 | -> 1.74 GB, 0 trimmed |
| key fix, trim on, 10 min | 1,595 | 540 | 1.66 -> 1.74 GB, 0 trimmed |

Frame rate in the 60 s PresentMon windows of this moving tour varies a lot
between runs (47-85 fps, also before the fix); total presents over the run
are equal within ~10 %, so no frame-rate change is claimed.

Not yet verified: generated-frame quality with a moving camera and around the
UI (no HUD-less colour is passed yet), latency, a high-refresh display, and
Quality upscaling + FG. (A D3D9 Reset: see "New window size" below.)

## Input ring freed under a running copy (2026-12-25)

Turning frame generation off, and a normal worker stop, freed the depth and motion
ring after waiting for the presentation queue only. The last copy into that ring
runs on the reconstruction queue, so it could still be running. `Stop` now waits for
both queues. Found by reading the code after a system crash; frame generation was
off in that run, so this was not its cause. The gap was never seen to fail.

## New window size (2026-12-25)

A changed window size is a D3D9 Reset. The host always drained its queues, released
the worker presentation and computed a new scene size, but the launcher's worker
session refused every size other than the first one, so upscaler, remaster passes and
frame generation stayed off until the next start. The session now starts a worker for
the size the host reports. It waits .3 s after the last change, so dragging a window
edge starts one worker, not one per step. Sizes without a smaller scene of exactly the
same aspect (1366x768, 1921x1081) are reconstructed 1:1.

Seen in the game with all effects and generation on: 1920x1080 to 1600x900, 1366x768
and, dragged in 12 steps, back to 1920x1080; minimise and restore twice. Generation
resumed each time, failures 0, always one worker, memory of the game 1665 to 1627 MB.

## Two pipeline builds that stalled the game (2026-12-25)

The render thread waits up to 10 s for the worker's answers. The compute pipelines of
the remaster passes were built inside the answer to PassControl; with a cold shader
cache on a slow computer that can exceed the limit, and upscaling is lost. They are now
built on a thread of their own and start with the first frame after they are ready.
The same mistake in the first version of the mover passes below showed the effect on a
fast computer: a cold build took longer than 10 s and the session failed.
The two answers that wait for SDK creation (Bound, PresentBound) may take 60 s; a worker
that ends is noticed at once. If a wait for the graphics card times out while the worker
stops, the process ends instead of freeing what a list may still use.

## People and animals shown twice (2026-12-25)

Every generated frame showed a moving person as two half transparent copies, one from
each neighbour; real frames were sharp. At 45 real frames per second this alternation
looks like trembling. Checked by recording depth, motion and picture of consecutive
frames in the worker and running the generator offline: every second frame was left out
and the generated frame compared with it.

- With exact vectors both generators (4.0.2 and 3.1.6) follow moving cut-outs of a game
  picture almost perfectly, down to 30 pixels. Depth, units and scale are right.
- With the camera's motion only, both blend. This is the state the game was in: vectors
  for skinned draws are off because they cost the game thread 1.4 ms.
- Turning them on does not cure it: the runner in the test view had no vector at all in
  mode 2515, and the people who had one were matched only in part.

Fix: the worker finds the displacement in the finished picture
(`on12_frame_generation_movers.hlsl`). It shrinks the picture to render size, searches
every 8x8 tile that the known motion does not explain (up to 14x8 render pixels), and
lets each pixel choose among the tiles around it. It writes into the worker's private
copy of the motion texture, so the upscaler is not affected, and costs the game thread
nothing.

Measured offline on one recording at 1280x720 render size (RX 9070 XT), error against
the frame left out, inside the moving people: 4.0.2 8.1 -> 7.4, 3.1.6 7.9 -> 6.7. The
passes take .27 to .36 ms on the graphics card. The runner becomes one figure with both
generators. The numbers stay above zero mainly because the test doubles the time step
and limbs turn. Bit 1 of `debug` in the frame generation command switches the passes off.
  Seen on a man running across the picture (4 px per shown frame, two starts of the same save):
  without the passes arms and hands fade or double in every generated frame, with them they stay
  solid; the change of sharpness from frame to frame falls from .90 to .41. One scene, and the two
  recordings catch different steps of the run.
In the game: ran with failures 0; the recording with the passes on did not contain
the runner, so the direct comparison of the same person is the offline one.

## Pacing at 2560x1440 (2026-12-25)

Measured with time stamps only (host, worker, the real swap chain's Present and its
frame statistics), borderless client area, 179.84 Hz, generation on, running world.

- **What was uneven.** The worker presents evenly (11.1 ms, sd .1 to .9). The desktop
  picks a window's frame up about .6 of a refresh after the last one. The host released
  frames at .1, the worker presented 2.7 ms later, at .55 to .6: on that edge. Chance
  decided whether a frame was shown one refresh earlier or later. Only 72 to 73 % of the
  shown frames lasted the planned two refreshes.
- **Correction.** With generation the limiter releases at `GeneratedPhase` (.62 at
  180 Hz), so presents land half a refresh away from the edge. The worker returns the
  counters of its swap chain with each `Complete` (`Status::shown`, asked for by the
  binding flag `ShownFeedback`). `PhaseSearch` tries the other quarters of the refresh
  when more than 18 % of the intervals stay off plan, and keeps one only for a clear gain.
  The command's `phase` still holds unchanged without generation.
- **Result**, all effects on: 97 % on plan (26 s, still), 93 and 95 % (12 to 13 s, still),
  88 % with a moving camera, where the game itself missed 31 of 524 releases.
- **88 instead of 90.** The target is a steady divisor: 179.84 / 4 = 44.96 game frames,
  89.9 shown. Each frame the game finishes too late costs one more refresh. Without late
  frames 89.99 were measured, with 25 of 980 late 89.0.
- **Waits of ours:** the limiter overshoots its target by .02 ms on average, the handover
  to the worker takes .25 ms, the worker's waits are 0, its Present call .15 ms.
- **Long gaps.** Two (534 and 2495 ms) were caught in one run without a picture recording.
  Both lie in the game thread between our handover and the next frame's reconstruction;
  limiter, worker and presentation were idle. The same views in later runs had none above
  50 ms. The cause is open; the first compilation of new shaders by the driver is only a guess.
  A picture recording of 4 s alone gave no gap (worst 16.7 ms).
- Live report: `limiter_phase`, `limiter_uneven`, `limiter_phase_moves`.
- Not tested: other refresh rates, other graphics cards, a real move by `PhaseSearch` to a
  better place (fixture only).

`fg_failures` was 1 after every start because the first marked Present found no swap chain
in the runtime yet, which the policy took for one that was kept. A Present that was
flushed without a release now counts as nothing to release: 0 failures and no wait of 120
frames.

Movers in the game (lab worker that changes the switch every 8 frames, so both states show
the same object): the sails of a mill are single and sharp instead of soft or double
(sharpness against the real neighbours .85 to 1.01 and .87 to 1.07). A woman at work gains
little. With a moving camera there is no measurable difference. Walking people were not in
the pictures. Cost at 1696x954 render size: .41 ms, moving camera .5 ms (RX 9070 XT).

## Black pause after a new window size (2026-12-25)

After a Reset the game shows no frame for 10.4 s, with and without the remaster effects.
It is not a hang: the main thread uses 6.3 s of processor time in 9 s. The game reloads
its resources. Stack samples of the main thread: 31 % game code, 26 % D3DX (reading and
converting textures), 28 % waiting in D3D9On12 (`CommandListManager`: submit the list and
wait for the graphics card) and 5 % with our host on the stack. Only the waiting part,
about 2.5 to 3 s, could be saved, and only by a change of the D3D9On12 runtime. Which
lock causes it is not proven. The start of the worker adds 1 s.
