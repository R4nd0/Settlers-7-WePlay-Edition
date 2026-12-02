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

## Design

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

Not yet verified: generated-frame quality with a moving camera and around the
UI (no HUD-less colour is passed yet), latency, a high-refresh display, a
D3D9 Reset while frame generation is active, and Quality upscaling + FG.
