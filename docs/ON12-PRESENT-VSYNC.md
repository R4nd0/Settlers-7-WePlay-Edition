# On12 frame rate was halved by dxwrapper's windowed vsync emulation

## Finding

At 1080p native with FSR 4.1 the On12 lab path ran at ~15 FPS although the
GPU was busy only ~6 ms per 66 ms frame (PresentMon `GPUBusy`), and the
presenting thread spent only ~27 ms of CPU time per frame. A new read-only
sampler (`tools/graphics_lab/thread_sampler.py`: suspends one owned thread for
a moment, reads its x86 context and stack, attributes return addresses to
modules) showed where the render thread waits:

| Render-thread samples (300) | Share | Chain |
|---|---:|---|
| `ntdll` wait ← `kernelbase` ← `dwmapi.dll+0x649c` | 44 % | DWM composition wait |
| `ntdll` wait ← `kernelbase` ← `d3d9.dll+0x144c2d` | 8 % | |
| `ntdll` wait ← `d3d9on12.dll+0x555b1` / `+0x55637` | 10 % | runtime ↔ worker |

The D3D9On12 translation worker was idle (~58 % waiting for work). The DWM
wait comes from the dxwrapper stub (`d3d9.dll`), which loads `DwmFlush` /
`DwmGetCompositionTimingInfo` dynamically to emulate vsync for windowed
presentation. DXGI itself presents with `SyncInterval 0`, *Composed: Flip*.

## Change (lab)

`tools/graphics_lab/dxwrapper.py` writes `ForceVsyncMode` and
`LimitPerFrameFPS` from `S7_LAB_FORCE_VSYNC` / `S7_LAB_FRAME_LIMIT` (defaults
unchanged: no `ForceVsyncMode`, 60). `s7_measure` exposes `--force-vsync`
(default now 2 = off) and `--frame-limit` (default 60).

## Measurement, 2026-12-01

Same scene and settings, 1080p native, FSR 4.1, four cores, unfocused:

| dxwrapper | FPS | Mean frame | GPU busy |
|---|---:|---:|---:|
| default (vsync emulation, limit 60) | ~15.0–15.2 | 66 ms | 6 ms |
| limit off, vsync emulation on | 15.51 / 15.49 | 64.5 ms | |
| `ForceVsyncMode=2`, limit off | **29.87 / 29.93** | 33.4 ms | 5.7 ms |

Presentation stays *Composed: Flip* (no tearing in windowed mode); the
client exited normally with all restoration checks passing.

## Next bottlenecks

With the DWM wait gone the render thread still waits ~50 % of the time:
inside the system `d3d9.dll` and in `d3d9on12.dll` at `+0x555b1`/`+0x55637`
(handoff to the translation worker). The host's native motion capture costs
~12 ms per frame on the render thread (`automatic_motion_ticks`).

The D3D9On12 renderer is lab-only today; the release uses DXVK. If On12 is
ever shipped through dxwrapper, its configuration must disable this vsync
emulation as well.
