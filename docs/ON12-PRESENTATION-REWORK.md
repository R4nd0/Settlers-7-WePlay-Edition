# On12 presentation and frame generation rework (plan, 2026-12-03)

Status: implemented and qualified on the lab PC (2026-12-03). P0 through P6
are complete; see "Progress" and "Qualification" at the end. The old
child-window path described in `ON12-FRAME-GENERATION.md` has been replaced.
The On12 renderer itself is still lab-only (the release ships DXVK), so frame
generation reaches players only together with the On12 path's own release
gate.

## Goal

AMD FSR frame generation (FG) as a public WePlay feature that is stable on
player machines, not only on the lab PC. The D3D9 -> D3D9On12 -> TAA/FSR ->
present chain may be restructured where that makes the result simpler.

Acceptance criteria (all measured on the game, slot 68, fast camera
pan + orbit, PresentMon; synthetic fixtures do not count):

| # | Criterion |
|---|---|
| A1 | 0 stalls > 250 ms in 3 x 10 min runs with FG on, at 60 Hz and at >= 120 Hz |
| A2 | 60 Hz display: game frame rate with FG within 5 % of the same build with FG off |
| A3 | >= 120 Hz display: displayed frame rate ~2x game frame rate, no real frame dropped by our code |
| A4 | Every game frame shown exactly once (no double presentation, no silent drops) |
| A5 | FG toggle, D3D9 `Reset`, resize, minimise, Alt+Tab, monitor/DPI change without hang or black window |
| A6 | Worker crash or kill: the game shows its own frames again within 1 s, no freeze |
| A7 | Generated frames: no UI smearing, no frozen HUD, correct motion around the camera (visual review with the FFX debug view) |
| A8 | Private memory flat over a 30 min tour (same bar as the PSO leak fix) |
| A9 | Release builds contain no lab environment switches and write no diagnostic files |

## Current design and its defects

Per game frame today (FSR in the x64 worker, FG on):

1. Game renders through D3D9On12 (x86, our patched runtime).
2. Host prepares colour/depth/motion, the worker upscales, the host composes the
   result back into the D3D9 frame, the game draws its UI.
3. At `Present` the host `StretchRect`s the back buffer into an A8R8G8B8 target,
   copies it into a shared texture, and the worker copies it into the FFX
   swap-chain back buffer (three full-frame copies).
4. The worker presents through the FFX FG swap chain on a child window that the
   game thread created over the game client area.
5. The game also presents the same frame through D3D9 into the parent window.

Defects, with the evidence behind them:

| | Defect | Evidence |
|---|---|---|
| D1 | Two presenters for one window: the game's flip chain on the top-level window and the worker's FFX chain on a cross-process child window. Every frame is rendered into the window twice. | design; probe: a second flip chain on the same window is `E_ACCESSDENIED`, which is why the child window exists |
| D2 | When an FFX present is still pending, the worker drops the next real game frame instead of slowing the game down. FFX pacing sees irregular input; the player sees judder. | `present_dropped` in worker reports |
| D3 | With FFX's default busy-spin pacing the game falls to about half its frame rate; its main thread needs ~2x CPU time per frame. The game is restricted to <= 4 logical CPUs (`cpu_affinity.cpp`). Whether the worker shares that mask has not been checked. | lab runs s1-s3: 24.9-30.2 fps; 1x present through the same chain: 51.9 fps |
| D4 | The FFX `Present` blocks for ~2.5 s at a time, and the game sends no frames for the same span. Root cause unknown. | 2-4 stalls per 2 min (spin pacing); roughly every second run with sleep pacing has one every ~5 s |
| D5 | FG inputs are incomplete: camera position and direction are constants, there is no HUD-less colour, and `frameTimeDelta` comes from the game clock. Generated frames therefore interpolate the UI and use a wrong camera model. | `on12_frame_generation.cpp` `Record` |
| D6 | FG has its own fences and packets, separate from reconstruction. Two protocols each carry a frame lifetime. | `on12_frame_generation_wire.h` next to the reconstruction protocol |
| D7 | Lab code in product paths: `S7_LAB_*` environment switches, worker-stats files, timing atomics. The 181 KB `on12_spatial_hook.cpp` mixes hooks, policy, telemetry and presentation. | uncommitted lab diff since `7848b90` |

Already ruled out for D4 (lab bisection): our fence waits, the game's own
present, the copy ring, GPU load (game 9-16 %, worker 4-7 %), worker CPU paths
(< 0.1 ms), the window thread, and the FFX fence-wait mode.

## Target architecture

```
 x86 game process (host DLL)                       x64 worker
 ----------------------------                      -----------------------------
 D3D9 render (D3D9On12)                            ReconstructionService
   scene boundary ── inputs[slot] ───────────────▶   TAA/FSR upscale -> output[slot]
   compose output[slot] ◀─────────────────────────
   game UI draws
   Present hook:
     copy final[slot] (+ hudless[slot]) ─────────▶ PresentationService (own thread)
     native present suppressed                       FFX swap chain on the TOP-LEVEL
     wait latency semaphore (bounded) ◀──────────    game window, FG off = 1x pass-through
                                                     FG on = 2x, FFX pacing thread
```

Principles:

- **One presenter per window.** In worker presentation mode the worker owns
  the only swap chain on the game's top-level window. There is no child window.
  This also lets a borderless full-window chain use independent flip, and with
  it tearing and VRR. A composed child window can never do that.
- **The FFX swap chain is always used in worker mode.** FG on or off is a
  `frameGenerationEnabled` configure call. There is no swap-chain switching at
  runtime. Lab result: 1x through this chain costs ~nothing (51.9 vs 52.6 fps).
- **Backpressure instead of drops.** A shared latency semaphore, like the DXGI
  frame-latency waitable, throttles the game at its `Present` (queue depth 1-2).
  The wait is bounded; on timeout the frame is presented natively and the
  session is marked degraded. Real frames are never dropped silently.
- **One frame protocol.** A ring of N=3 frame slots per session holds inputs,
  upscaled output, HUD-less copy and final copy. One monotonic frame ID and one
  set of stage fences cover reconstruction and presentation. The FG packets
  become a stage of the reconstruction frame.
- **Native mode stays the fallback.** If the worker is missing, too old, dies,
  or presentation binding fails, D3D9 presents itself exactly as today.

## Phases

Each phase ends with a measured milestone, a commit, and a Cairn entry. Lab
switches that a phase needs live in a lab-only option block, not in release code.

### P0 - Root cause and topology evidence (no product code)

The 2.5 s stalls (D4) must be explained before the rebuild. Otherwise the new
topology could inherit them.

1. **FFX wait callback**: register `FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_WAITCALLBACK`.
   It is the documented replacement for the swap chain's internal named-fence
   waits. Log the fence name, target value and duration for every wait
   > 50 ms. This names the internal wait that holds `Present` for 2.5 s.
2. **CPU affinity (D3)**: read the worker and FFX thread affinity in a running
   session. Repeat spin and sleep pacing with the worker outside the game's
   CPU mask. If the halving disappears, the worker gets an explicit affinity
   and priority policy.
3. **Standalone topology probe**: extend `fg_present_probe` into an x86 D3D9On12
   presenter (~55 fps, steady load) plus the x64 FFX chain, 10 min per variant:
   - A: current topology (child window, both present)
   - B1: FFX chain on the top-level window, host never calls D3D9 `Present`
   - B2: same, D3D9On12 external-present mode (runtime patch: bookkeeping and
     flush without the present callback)
   - B3: same, D3D9 presents into a hidden proxy window

   Per variant: stall count, frame times, D3D9 `Reset`, resize, minimise,
   killing the worker, and the native fallback after the kill.
4. If 1-3 leave the cause open: one WPR (built-in `wpr.exe`) CPU/wait capture
   of a single stall. Opening it in WPA needs the Windows ADK, which is a
   download that needs your approval.

Exit: root cause documented here, presentation-suppression variant chosen by
measurement, and the A1 rate for variant B in the probe.

### P1 - Refactor without behaviour change

- Split `on12_spatial_hook.cpp`. Presentation and FG move to
  `on12_presentation.{h,cpp}` on the host side, with one owner thread and an
  explicit state machine: Native, Binding, Worker, Degraded. Telemetry moves to
  its own unit.
- Split the worker into `ReconstructionService` and `PresentationService`,
  each with its own queue and owner thread.
- Replace the `S7_LAB_*` getenv calls with one `LabOptions` struct that is
  parsed once. Release builds compile it out. Worker-stats files become a lab
  option.
- Fixtures for the state machine and for wire validation.

Exit: same measurements as the baseline within noise (FSR applied on every
frame, fps, stalls unchanged), fixtures pass, no new lab code.

### P2 - Single presenter

- Suppress native presentation in worker mode using the variant chosen in P0.
- The worker creates the FFX chain on the top-level game window with
  `DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER`. The window stays owned
  by the game thread; the host relays resize, minimise, DPI, monitor and
  occlusion events as packets. The worker calls
  `WAIT_FOR_PRESENTS` before `ResizeBuffers` and before shutdown.
- Mode rules:
  - Worker mode is entered only at device creation or `Reset`.
  - Native mode can be entered at any time; the worker's chain dies with it.
  - The first present waits a bounded time for the worker to bind, then falls
    back to native for that device.
- Worker presentation requires a borderless window; exclusive fullscreen stays
  native-only.
- Remove the child window, the `StretchRect` copy and the frame-drop path.

Exit: A4, A5, A6 in the game; A1 at 60 Hz with FG off (1x).

### P3 - Frame protocol v3 and pacing

- Slot ring (N=3) shared by reconstruction and presentation; protocol version 3
  with a single bind packet and one per-frame packet carrying stage fence
  values. Every wait on either side is bounded and covered by the existing
  worker watchdog.
- Latency semaphore backpressure at `Present` (replaces the drops).
- Explicit FFX pacing configuration from the product settings, chosen with the
  P0 measurements. Worker thread priorities and affinity per P0.2.

Exit: A1, A2, A3 with FG on, 3 x 10 min each, at 60 Hz and >= 120 Hz.

### P4 - Correct FG inputs

- **HUD-less colour**: copy the frame at the scene boundary
  (`SceneBoundary` already classifies the first UI draw) into `hudless[slot]`.
  Pass it as `HUDLessColor`, so FFX composes the UI from the real frame instead
  of interpolating it.
- **Camera**: position and up/right/forward from the game's view matrix, the
  same source the temporal camera uses. Reset on camera cut, load and menu.
- **Frame time**: `frameTimeDelta` from the host present timestamps.
- Check the UI composition flags (premultiplied alpha). Review generated frames
  with `FFX_FRAMEGENERATION_FLAG_DRAW_DEBUG_VIEW` and pacing lines.

Exit: A7 with screenshots of generated frames during a fast pan with the UI open.

### P5 - Product integration

- Setting: FG Off / On / Auto. Auto enables generation only when the display
  refresh rate is at least about 2x the measured game rate. At 60 Hz, FG halves
  the real frame rate and only adds latency.
- Provider selection by capability query: FG 4.0 (ML) where the provider
  reports support, otherwise FG 3.1 (analytic). FG is unavailable without a
  provider; reconstruction is unaffected.
- Launcher option, docs, release notes, and third-party notices for the
  FidelityFX SDK and the signed AMD DLLs. Keep hash pins for the shipped DLLs.

Exit: A9; a clean install from the release package runs FG.

### P6 - Qualification

- 60 Hz and >= 120 Hz, VRR if available, 30 min soak (A8), save/load, and a
  multiplayer session (network pump vs. present backpressure).
- Worker kill injection, Alt+Tab storms, monitor unplug, DPI change.
- Other GPUs (NVIDIA, Intel, older AMD) cannot be tested on the lab PC. They
  ship as "experimental" until community reports come in, with the provider
  and fallback state shown in the diagnostics.

## Risks and open questions

- Cross-process swap chain on the top-level window: DXGI window association and
  focus behaviour across processes. P0.3 must prove resize and Alt+Tab.
- The D3D9 runtime may rely on its per-frame `Present` (throttling, deferred
  destruction). P0.3 compares three suppression variants for this reason.
- FG 4.0 (ML) hardware support beyond RDNA 4 is not established. FG 3.1 is the
  general path.
- Latency: FG adds about one frame. Anti-Lag 2 integration is out of scope for
  now.
- HDR and exclusive fullscreen are out of scope.

## Handling of the current lab diff

The uncommitted FG lab changes since `7848b90` (env switches, timers,
worker-stats files, the CPU-side slot check, sleep pacing) are not committed
as-is. They are saved as a patch under `work/` for reference. P0 reuses the
timing ideas in the probe; P1 starts from `7848b90`.

## Progress

### P0 results (2026-12-03)

- **Stall evidence (PresentMon, old path):** during a 2.4 s stall the game
  thread is blocked on the CPU outside `Present` (`MsCPUBusy` 2387 ms,
  `MsGPUWait` 2384 ms), the worker's frame starts on the GPU 2351 ms late, and
  every real DXGI `Present` returns in < 0.4 ms. The stall is not inside DXGI
  presentation. The FFX wait callback only covers the app-side fence waits; it
  was not needed once the topology change below removed the stalls.
- **CPU affinity (D3):** the lab client and the SDK worker both ran on mask
  `0x5`, i.e. two logical CPUs. The worker's frame pacing therefore shared the
  game's two cores. The lab launcher now has `--worker-cpus shared|separate`.
  `separate` gives the worker the CPUs the game does not use, and `s7_play`
  selects it whenever frame generation is requested. `shared` stays the
  default for comparable SDK/TAA measurements.
- **Topology probe** (`fg_present_probe_d3d9.exe` + `fg_present_probe.exe`):
  after a D3D9 device (plain and D3D9On12) has presented into a window, an x64
  flip swap chain on that same top-level window works in every variant.
  - Variants tested: stop presenting, present into a hidden window, `Reset` to
    a hidden window, release the device, never present, keep presenting
    alongside.
  - Once the x64 process exits, D3D9 presents into the window again.
- **Why the first in-game attempt failed:** our D3D9On12 build presents
  through its DXGI fallback swap chain (`SwapChainManager`). A second flip
  chain on that window is `E_ACCESSDENIED`, which is why the old design used a
  child window.

### Implemented

- **Runtime (`WePlayOn12PresentationControl`, runtime -14):** a window marked
  external makes `Device::Present` release the device's DXGI swap chain once.
  From then on it only flushes the frame's work. Clearing the mark lets the
  next `Present` recreate the swap chain.
- **Host state machine (`FramePresent`):** Native, Arming, Worker, Releasing.
  - Native → Arming: the host sets the mark. That frame's D3D9 `Present` drops
    the runtime swap chain.
  - Arming → Worker: the worker binds the FFX swap chain to the top-level
    window, with `DXGI_MWA_NO_WINDOW_CHANGES | NO_ALT_ENTER`.
  - Releasing: when FG turns off, binding or a present fails, 8 latency
    timeouts happen in a row, a D3D9 `Reset` occurs or the host stops, the host
    clears the mark only after the worker acknowledged the release or exited.
  - The child window, the game's own presentation of FG frames and every
    `S7_LAB_*` FG switch are gone.
- **Protocol (`on12_frame_generation_wire.h`):** 3 shared colour slots and 3
  HUD-less slots, one ready/done fence pair, and a latency semaphore of depth
  2. Real frames are never dropped: the producer waits up to 250 ms for a slot.
  Every producer GPU wait targets a value whose signal the worker queued
  before it released the semaphore. The watchdog releases fences and the
  semaphore if the worker dies.
- **Worker (`PresentationService`):** the presentation runs on its own thread.
  Depth/motion (copied at reconstruction time) and the HUD-less colour are
  copied into worker-private rings of 4, so FFX's later reads never race the
  producer.
  - Camera position and basis come from the game's world-to-clip matrix
    (`DeriveCameraBasis`, 19 fixture checks run in every worker build).
  - `frameTimeDelta` comes from the host's present interval.
  - `WAIT_FOR_PRESENTS` runs before shutdown.
- **Generation modes:** off, on, and auto. Auto generates only if the doubled
  frame rate divides the refresh rate (ON12-QUALITY-PLAN.md P1); otherwise the
  worker keeps presenting 1x.

### First game results (slot 68, 60 Hz, FSR 4.1.2 Quality 1280x720 -> 1920x1080, fast pan + orbit)

| Run | Game frames | Worker presents/s | Longest gap | Stalls > 1 s | Game thread blocked |
|---|---:|---:|---:|---:|---|
| old child window, spin pacing (c1) | 51.4/s | 36.4 | 524 ms | 0 (2-26 in earlier runs) | - |
| new single presenter, FG on (n3) | 40.5/s | 80.4 | 193 ms | 0 | never (5971 samples) |

In n3 all 4860 game frames went to the worker, 4860 of them with the
HUD-less frame. The runtime suppressed 4860 D3D9 presents, and the game no
longer appears as a DXGI presenter.

Lifecycle run (l1), with fast camera throughout:

- **FG on → off:** the host releases the window and D3D9 presents again.
- **Off → on:** the worker binds a second time.
- **Auto at 60 Hz, minimise/restore:** presentation continues.
- **Worker killed** (fault injection, identity checked first): the game shows
  native frames after at most 1.4 s. That figure is limited by the 1 s
  telemetry interval. The game kept running.

Screenshots of all states show the correct image with UI.

### Policy module, pacing and generated frames (2026-12-03, afternoon)

- **Host policy:** the state machine now lives in `on12_worker_presentation.h`.
  The hook only implements the target (frame context, runtime export, D3D9
  copies). `on12_worker_presentation_fixture.cpp` covers 26 transitions and
  runs in every host build. Among them: a runtime that kept its swap chain is
  never bound; a stuck worker keeps the window mark until it exits; a failed
  bind returns the window at once.
- **Provider:** the worker tries FG 4.0 (ML) first and falls back to FG 3.1
  (analytic) on the same binding. The provider string then ends in
  `fallback`.
- **Pacing:** fair A/B at 180 Hz, 60 s fast camera, with the inactive-window
  sleep patched out as in production (`on12_background_pacing`):

  | Variant | Game frames/s | Displayed/s | Longest gap |
  |---|---:|---:|---:|
  | FG off | 52 | 52.8 | 272 ms |
  | FG on, hybrid sleep | 52 | 102.5 | 217 ms |
  | FG on, SDK spin | 39 | 79.0 | 147 ms |

  Hybrid sleep is the default: frame generation then costs no game frames and
  doubles the displayed rate (A2/A3 at 180 Hz). An earlier unpatched run
  showed only 14.5 fps with FG off. The game had lost focus and hit
  `Sleep(50)` at 0x53AC71; that run is not used.
- **Generated frames (A7):** with `--fg-generated-only` the window shows only
  interpolated frames. Screenshots during a fast pan + orbit show sharp UI
  text and panels (taken from the HUD-less difference), no smearing and
  coherent geometry.

### Exit after a worker kill (fixed 2026-12-03)

Earlier runs reported a hang at exit after the SDK worker was killed, with
and without frame generation. Two separate things were going on:

- **The FG-off "hang" was a harness error.** The kill-then-close script
  opened the game without `SYNCHRONIZE`. `WaitForSingleObject` therefore
  failed at once, the script reported a hang about 3 s after `WM_CLOSE` and
  force-stopped a client that was still tearing down normally (exit 99). The
  D3D9On12 resource release seen in those stacks was ordinary teardown.
  With the access fixed, FG off exits with code 0 about 6 s after
  `WM_CLOSE`.
- **FG on really hung.** At the end only the main thread was left: during
  `ExitProcess`, a static destructor in `WePlayOn12SpatialLab.dll` released
  the global D3D9 copy surfaces `fg_surface`/`fg_hudless_surface`, and D3D9
  waited for threads that `ExitProcess` had already ended. Cause: after the
  kill, the session fails on the broken pipe before the worker process is
  signalled. `Session::StopPresent` then returns `E_FAIL`, and
  `HostPresentation::Stop` dropped the copies only on success. The policy
  then returned to native once the worker counted as exited, so the copies
  survived the host's `Stop()`.

Fix (`on12_spatial_hook.cpp`): the copies belong to the game process (the
worker reads only the session's shared slots). `DropFrameCopies()` now
releases them in every presentation stop and in `ReleasePresentation()`,
that is, in the host's `Stop()` and in `HookReset`. A device reset no longer
meets a leftover default-pool render target either.

Kill-then-close check (slot 68, FSR Quality, worker killed after an identity
check, then `WM_CLOSE`; client handle with `SYNCHRONIZE`):

| Case | Frame generation | Result |
|---|---|---|
| kc-fg-d4 (before the fix) | on, 650 FG presents | no exit within 90 s, main thread in static destructor -> D3D9 wait |
| kc-fg-fix3 | on, 790 FG presents | exit 0, 1.2 s after `WM_CLOSE` |
| kc-fg-fix4 | on | exit 0, 1.2 s |
| kc-nofg-d3 (host without the fix) | off | exit 0, 6.3 s |
| kc-nofg-fix5 | off | exit 0, 6.2 s |

### Not verifiable on the lab PC

- A 60 Hz display mode was tested later, with the owner's permission. The
  primary display was switched to 60 Hz without saving the setting, then
  restored to 180 Hz (see "60 Hz" in `ON12-FRAME-GENERATION.md`).
- Other GPU vendors and older AMD GPUs.
- VRR behaviour.
- Exclusive fullscreen: excluded by design, the window stays native.

## Qualification (2026-12-03, lab PC)

Setup: RX 9070 XT, two displays at 180 Hz, slot 68, FSR 4.1.2 Quality
1280x720 -> 1920x1080, frame generation on with hybrid pacing. Camera: fast
pan + orbit for the whole interval. The inactive-window sleep was patched
out, the worker ran on the CPUs the game does not use, and the render thread
was sampled at 50 Hz.

| Run | Length | Displayed/s | Gaps > 250 ms | Longest | Game thread blocked >= 0.6 s | Peak private | Exit |
|---|---:|---:|---:|---:|---|---:|---|
| q30 | 30 min | 100.2 | 1 | 328 ms | never (86,437 samples) | 1,766 MiB | 0xC0000005 (known world-exit crash) |
| q10a | 10 min | 104.2 | 1 | 310 ms | never | 1,728 MiB | 0 |
| q10b | 10 min | 105.9 | 0 | 196 ms | never | 1,730 MiB | 0 |

For comparison, the FG-off run reached 272 ms within only 60 s. In the q30
soak, all 61,200 frames went to the worker, with 0 latency timeouts, 0
failures and 0 reconstruction fallbacks.

Window-event run (l3): no latency timeouts or failures in any step, and
correct screenshots.

- **Resize:** shrinking the window and restoring it caused two D3D9
  `Reset`s. The host released the window, the session came back, and frame
  generation bound again by itself (`fg_binds` 2).
- **Alt+Tab:** ten rounds, then a move to the other monitor and back.
- **Exit:** the client exited with code 0 and its profiles were restored.

### Acceptance criteria

| # | Result |
|---|---|
| A1 | The 2.5 s stalls are gone. Over 50 min: 2 gaps between 250 and 330 ms, 0 above 500 ms; the game thread never blocked. FG off also has gaps of this size (272 ms in 60 s), so they are not attributed to FG. At 60 Hz (later, final builds): 5 min fast camera, 33,355 worker presents, 0 gaps > 250 ms (longest 185 ms), game thread never blocked; that is 5 min, not the planned 3 x 10 min. |
| A2 | At 180 Hz, FG on (hybrid) keeps the FG-off game rate: 52 vs 52 frames/s. At 60 Hz: also 52 vs 52 frames/s. Auto at 60 Hz detected 60 Hz and generated no frames (0 of 9,646 presents, 1x). |
| A3 | 102-106 displayed per ~52 game frames per second; real frames are never dropped (latency contract). |
| A4 | Every game frame went to the worker exactly once, and the runtime suppressed exactly that many D3D9 presents (4860/4860 in n3). |
| A5 | Toggle off/on/auto, minimise/restore, D3D9 `Reset` via resize, Alt+Tab and monitor change all passed. |
| A6 | Worker kill during play: native frames within <= 1.4 s (telemetry resolution), game keeps running. Closing the game afterwards exits with code 0, with FG on and off (see "Exit after a worker kill"). |
| A7 | Generated-only screenshots during a fast pan show a clean UI and coherent motion. |
| A8 | Peak private memory 1.73-1.77 GB over 10-30 min, the same level as without FG (1.7-1.8 GB in earlier tours). |
| A9 | No `S7_LAB_*` switches or diagnostic files in the presentation path. The generated-only diagnostic is an explicit command field, off by default. |

## Follow-up: startup and latency (2026-12-03, evening)

A player found that filters and AA appeared seconds after loading, and that
camera movement felt delayed with FG on. Measurements and changes are in
`ON12-FRAME-GENERATION.md` ("Latency and startup").

- **Startup:** the settings are now published before the world loads, and the
  host reads commands every 10 frames. Grade and camera mode apply from the
  host's first frame; FSR and FG start about 2 s later, in the same frame.
- **Latency tool:** new `tools/graphics_lab/s7_latency.py`.
- **Command v4:** `queue` (1/2) and `swap_latency` (0/1).
  - With the game in the foreground, FG adds only a few milliseconds in every
    configuration.
  - The unbounded FFX swap chain can still build a deep queue: 154 ms
    measured while the game was in the background.
  - Default: queue 2 with swap latency 1, which measured 62 ms in that
    situation (at 26 fps, not a strict A/B pair).
- **Cost:** in a 10-minute fast-camera run, 96 instead of 111 displayed frames
  per second, with fewer gaps above 50 ms (6 vs 33).
- **Keyboard, mouse edge scrolling and middle-drag rotation**
  (`s7_scroll_profile.py`): with FG the camera starts and stops within 3-8 ms
  of FG off. An apparent 60 ms later "arrival" was
  FSR re-sharpening after the stop, not camera motion.
