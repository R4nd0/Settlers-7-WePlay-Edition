# On12: presentation, frame pacing and frame generation

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). Holds the lasting findings of four older
> documents (frame generation study, presentation rework, vsync finding, quality plan); their full text is in the history of git.

One PC throughout: RX 9070 XT, displays at 180 Hz (once switched to 60 Hz). Other cards, VRR and other real refresh rates are not measured.

## 1. How a frame reaches the screen

Settlers 7 is a 32-bit process; AMD's FidelityFX SDK (2.4.0) exists only for 64 bit. An x64 worker therefore upscales, generates and presents.

- **One presenter per window.** The worker owns the only swap chain, on the game's top-level window. The first design used a child window over
  the game: every frame was presented twice and the game stood still for 2.5 s at a time.
- **State machine of the host** (`native/on12_worker_presentation.h`): Native, Arming, Worker, Releasing. Arming marks the window external in our D3D9On12
  runtime (`WePlayOn12PresentationControl`); the next D3D9 `Present` drops the runtime's swap chain and from then on only flushes. The window
  goes back to D3D9 only after the worker released its chain or exited. A second flip chain on a window that still has one is `E_ACCESSDENIED`.
- **Every frame**: the host copies the finished back buffer and the picture without interface into one of three shared slots.
  With the second one the generator does not interpolate the interface.
- **Backpressure, no drops.** A latency semaphore holds the frames in flight (`queue`, 1 or 2). Every wait across processes targets a signal
  the other side has already queued. A watchdog releases fences and semaphore if the worker dies; the game then shows its own frames within about a second.
- **Worker** (`PresentationService`): own thread, own queue, private rings for depth, motion and the picture without interface. `Stop` waits for the
  presentation **and** the reconstruction queue before it frees the ring.
- Exclusive fullscreen and HDR are excluded by design; the borderless window works.

Command `on12-frame-generation.private.command` v4 (36 bytes; v3 with 28 bytes is still read): `generation` 0 off, 1 on, 2 auto; `hudless`; `pacing` 0 SDK spin,
1 hybrid sleep; `debug` 1 shows only generated frames, bit 1 switches the movers off; `queue`; `swap_latency` 1 = at most one frame queued. Shipped: hybrid
sleep, queue 2, swap latency 1.

- SDK spin costs game frames (39 instead of 52 per second), hybrid sleep none.
- Queue 1 lowers the game's rate without a measurable gain. Without swap latency 1 the chain can build a deep queue in the background (154 ms).
- The provider is FG 4.0 (ML), else 3.1: [ON12-ALL-GPUS.md](ON12-ALL-GPUS.md).

## 2. Frame pacing

- **dxwrapper's windowed vsync must stay off** (`ForceVsyncMode=2`). It waits in `DwmFlush` at every present and halved the rate: 15 to 30 fps in the same scene.
- **Limiter of our own** (`native/on12_frame_limiter.h`): the rate is the divisor of the refresh nearest to 60 and follows the refresh clock: 60 at 120, 180 and
  240 Hz, 72 at 144, 55 at 165. dxwrapper keeps a safety cap of 120. A payload without the limiter keeps the fixed cap of 60.
- **Auto** generates only if the doubled rate divides the refresh (2 % tolerance): 120, 144, 240 Hz yes; 60, 165, 180 Hz no. **On** lowers the real rate where
  needed (45 at 180, 41 at 165). Below 40 real fps it does not generate. Rule: `native/on12_frame_pacing_policy.h`.
- **Too slow for generation** (`GenerationGuard`, same file). The rule above only looks at the planned cap. The limiter therefore also counts the frames really
  made: three seconds in a row below 40 fps (below 92 % of the cap where that is less) and generation pauses, with the cap it would have without it. It comes
  back after five seconds in a row at 48 fps or more (96 % of the cap where that is less). If it has to go again within a minute, the wait doubles, up to a minute. The setting is not
  touched, and the switch is the one of the setting itself: same swap chain, no new device. Off never changes; Auto and On change only while the game is that slow.
  Pauses above 250 ms (loading, a covered window) do not count. Live report: `limiter_fps`, `limiter_held`, `limiter_holds`. *Checked in the fixture, not yet in the game.*
- 60 real frames doubled to 120 cannot be even on 180 Hz: 1 and 2 refreshes alternate.
- The release point matters. Without generation .1 of a refresh is even, .65 and later is not. With generation the limiter releases at `GeneratedPhase` (.62 at 180 Hz),
  half a refresh away from the point where the desktop picks the frame up. `PhaseSearch` tries other quarters when more than 18 % of the intervals are off plan
  (that it helps was seen in the fixture only).
- An uncapped client starves others on the same PC: three clients without a cap stalled a save transfer in a room. Hence the cap.

Displayed frames with the planned duration, 180 Hz (`tools/graphics_lab/s7_fg_cadence.py`):

| | still | moving |
|---|---|---|
| Before, dxwrapper's timer, 60, generation on | 50 % | 50 % |
| Limiter, 45 real to 90 shown | 99.8 to 100 % | 97.5 to 99.8 % |
| Limiter, 60 shown, no generation | 80.4 to 98.3 % | 95.2 to 98.8 % |
| 2560x1440, all effects, generation on | 93 to 97 % | 88 % |

What is left is the game's main thread missing its time. It is the limit in heavy views (84 to 92 fps without a cap in a castle view), not the graphics card.

## 3. Delay

Camera jump and key press to the first changed pixel (`s7_latency.py`, `s7_scroll_profile.py`), game in the foreground: generation adds 3 to 6 ms.
At 45 real fps the camera needs about 100 ms longer to settle, probably because the game eases it per frame. AMD Anti-Lag 2 cannot be
used: it expects input, rendering and present in one 64-bit process.

## 4. Moving people in generated frames

Camera motion alone shows a walking person as two half transparent copies in every generated frame. Vectors for all people cost the game thread 1.4 to 2 ms and
did not cure it. The worker therefore looks for the displacement in the finished picture (`on12_frame_generation_movers.hlsl`), per 8x8 tile,
and writes it into its private copy of the motion texture. The upscaler is not affected.

- Error against a frame that was left out: 4.0.2 from 8.1 to 7.4, 3.1.6 from 7.9 to 6.7 (offline, one recording).
- In the game: the sails of a mill are single and sharp instead of double. .41 to .5 ms GPU at 1696x954.
- Turning machines have vectors of their own: [REMASTER-PARTICLES.md](REMASTER-PARTICLES.md).

Goods drawn over carriers belong to the interface but move with the world: [REMASTER-UI.md](REMASTER-UI.md), "Goods over carriers".

## 5. Window, reset, exit

- **New window size**: the session starts a worker for the size the host reports, .3 s after the last change. A size without a smaller scene of the
  same aspect (1366x768) is reconstructed 1:1.
- After a reset the game shows no frame for about 10 s, with and without the remaster: it reloads its resources. Only 2.5 to 3 s of that wait in D3D9On12.
- **Slow builds must not run inside an answer to the host**: the render thread waits at most 10 s. Pipelines of the passes and movers are built on
  their own thread; answers that wait for the SDK may take 60 s.
- `DropFrameCopies()` runs in every stop. D3D9 surfaces left to a static destructor hang the exit.

## 6. Memory: one vertex shader per instance count

D3D9On12 put all stream frequencies into the key of a vertex shader. Every new instance count made a new shader and pipeline: 41,643 pipelines and 1.2 GB
after three minutes. The key now keeps only the step rates (`include/9on12Shader.h` of our build): 1,590 pipelines, 1.66 to 1.74 GB over 10 minutes. Above 8,192 pipelines
unused ones are released.

A second one: `ReturnUnderlyingResource` appended waits that were never pruned; a frame got slower with the length of the session (0.2 to 1.3 ms). `IsPinned()` after `UnPin()` cures it.

## 7. Proven over time

30 and 2 x 10 minutes of fast camera with generation: two gaps between 250 and 330 ms, none longer, game thread never blocked, memory 1.73 to 1.77 GB.
Toggle, minimise, resize, Alt+Tab, other monitor, killed worker: passed. Two gaps of .5 and 2.5 s were caught once at 2560x1440; both lie in the game's own thread, the cause is open.

## 8. Open

- `GenerationGuard` works in the game (2026-12-27, 180 Hz, artificial load): held at 32 fps with the cap going from 45 to 60, back at 45 about 8 s after the load ended.
  Open: does a player see the switch in motion? The slow first seconds of a world can also hold it once.
- VRR, borderless with tearing, AMD's driver-assisted pacing; refresh rates other than 60 and 180 Hz.
- Known limits of the generator at screen edges and behind objects: FidelityFX issues
  [190](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/190), [197](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/197),
  [213](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/213).
- Upstream: newer D3D9On12 commits than our pins `9543ac63` / `4b9c8f8a`, among them a row pitch fix (`63715894`). dxwrapper 1.10.8800.25 adds a periodic
  `DwmFlush`; do not adopt it for pacing.
- An unfocused client in a game of three on one PC showed about 5 fps; not compared with DXVK.

**Measuring again** (separate test copies with their network filter only):

```powershell
python -B -m tools.graphics_lab.s7_fg_cadence --work <checkout>/work --bundle <test copy> --payload <package>/Payload/On12 --refresh 180 --size 1920 1080 --output <fresh folder>
```

## Notebooks where D3D9 refuses the Present (NVIDIA GPU, display on the integrated GPU)

Measured 2026-12-27 on an RTX 4070 Laptop (display on a Radeon 610M): every Present of a D3D9On12 device on the
RTX returns `E_INVALIDARG`, with Microsoft's own `d3d9on12.dll` as with ours, in every swap effect tried. The window
stays white, and as the host begins a scene only after a successful Present, neither FSR nor frame generation ever
started. Plain D3D9 on the RTX and D3D9On12 on the Radeon both show their picture.

`native/on12_own_present.h` then shows the back buffer through a D3D12 swap chain on the same device, and the host
goes on as after a successful Present. The host gives this swap chain up before the worker binds the window
(`GiveUpOwnPresent`), before Reset and on stop; when D3D9 accepts a Present again, D3D9 shows the picture.
Live report: `own_present`, `own_present_refused`, `own_presents`, `own_present_failures`, `own_present_hr`.
In the game copy the worker took over after one frame; FSR 3.1.6 and DLSS 310.9.16 then ran in a loaded map without
errors. Not tested: a display attached to the RTX, AMD/Intel hybrids, moving the window between displays.
