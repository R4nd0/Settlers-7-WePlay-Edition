# CPU cost of the On12 hook per draw

How the render thread spends its time with the remaster on, what was changed on
2026-12-25, and what is still open. Test copy, save 69, turn 56440, paused still
views, 1920x1080, frame limit 60, all effects "full".

## How it is measured
Thread cycles per presented frame of the window thread ("main") and of the busiest
other thread. That one is the worker of the system `d3d9.dll`: it runs our
D3D9On12 runtime. `main` waits for it when the queue is full, so a D3D9 call that is
not made helps both. Shares come from sampling a thread every 0.4 ms (about 5,000
samples), with the link maps of the host and the runtime. A sampled share has an
error of about 0.05 ms, and waits do not count as cycles.

## Before
| far view | main | D3D9 worker | whole game process |
|---|---:|---:|---:|
| normal distance | 8.5 ms (8.2 to 9.6) | | 16.7 ms (15.7 to 18.7) |
| distance step +400 % | 11.1 ms (9.9 to 12.1) | 9.5 ms (9.0 to 10.2) | 22.1 ms (20.1 to 23.9) |

Main thread at +400 %, sampled: the game itself 3.8 ms, our host code 3.3 ms, calls
from the host into the wrapper and `d3d9.dll` 2.4 ms, into the kernel 1.1 ms. The largest
single items of the host:

| item | ms | why |
|---|---:|---|
| `Guard` (all places) | about 1.2 | FXSAVE and FXRSTOR of 512 bytes, over ten thousand times a frame |
| object lookup of skinned draws | 0.7 | three `ReadProcessMemory` per draw; the result was thrown away |
| exchange of programs and back | 0.5 to 1 | two `SetPixelShader` per feature and draw |
| asking every feature for every draw | 0.3 | up to eight hash lookups per program change |

Worker thread at +400 %: 2.1 ms are the locks of `msvcp140.dll`, taken five times per draw by our
own runtime patch (`Pending`, `Safe`, `Untracked`, `End` twice).

## Changed
- **`Guard`** (`on12_spatial_hook.cpp`). The functions of the hook are entered by ordinary x86
  calls, so the caller keeps nothing in x87 or SSE registers. Saved and put back are
  the two control words, the sticky exception flags and the last error, and only what
  changed is written. The exports and lab entry points keep the full save. The safe
  control state inside (exceptions masked, round to nearest) is set as before.
- **Object lookup** (`AutomaticBeforeDraw`): only when the draw has loaded the world
  matrix (c68). Without it the comparison could never match.
- **Pose buffer**: one buffer, not 4.4 KB cleared per draw.
- **Reactive pass**: the entry of a program pair and its attribution row stay until the
  game binds another program; the camera is read only for the two roles that use it; an
  accepted depth camera is not checked again while it is the same.
- **Feature dispatch** (`on12_spatial_hook_features.h`): a table of 512 rows says per
  program pair which features may replace it. The others are not entered. A row holds
  for one frame at most and ends with every switch, Reset and stop. Draws to other
  targets (depth pass, shadow map) enter no feature that names its programs there.
  A new feature works without an entry; with one line `S7_FEATURE_PROGRAMS` it takes part.
