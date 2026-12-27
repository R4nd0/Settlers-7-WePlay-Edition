# CPU cost of the On12 hook per draw

> **Status: current**, 2026-12-27. Part of the [remaster documentation](REMASTER.md).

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
| distance step +50 % | 11.1 ms (9.9 to 12.1) | 9.5 ms (9.0 to 10.2) | 22.1 ms (20.1 to 23.9) |

Main thread at +50 %, sampled: the game itself 3.8 ms, our host code 3.3 ms, calls
from the host into the wrapper and `d3d9.dll` 2.4 ms, into the kernel 1.1 ms. The largest
single items of the host:

| item | ms | why |
|---|---:|---|
| `Guard` (all places) | about 1.2 | FXSAVE and FXRSTOR of 512 bytes, over ten thousand times a frame |
| object lookup of skinned draws | 0.7 | three `ReadProcessMemory` per draw; the result was thrown away |
| exchange of programs and back | 0.5 to 1 | two `SetPixelShader` per feature and draw |
| asking every feature for every draw | 0.3 | up to eight hash lookups per program change |

Worker thread at +50 %: 2.1 ms are the locks of `msvcp140.dll`, taken five times per draw by our
own runtime patch (`Pending`, `Safe`, `Untracked`, `End` twice).

## Changed
- **`Guard`** (`on12_spatial_hook.cpp`). The functions of the hook are entered by ordinary x86
  calls, so the caller keeps nothing in x87 or SSE registers. Saved and put back are
  the two control words, the sticky exception flags and the last error, and only what
  changed is written: 20 ns, not 61 (own loop, best of nine). The exports and lab entry points keep the full save. The safe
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

## Held exchange
Material, road, cloth, unit and far ground features exchange only the pixel program of a draw.
`DispatchedFeatures::held` keeps it bound while the game draws on with the same programs to
the same target. It needs two more device slots (59 `CreateStateBlock`, 108 `GetPixelShader`). At
+50 % 1,817 draws of a frame need no exchange, in the town 1,284. A feature must say that it is `idle`
or `possible` (`FeatureHold`); one that says nothing ends the hold after every draw. Without
the draw cache (camera motion mode bit 64) nothing is held.

### Why these five may be held
A draw with the same programs as the last one ran `End` of the last draw and `Again` of this one. A held
draw leaves out exactly these two calls. So it is enough to show that everything they and
the tests before them read is the same, or is asked for a held draw too.

| read by the feature | can it change between two draws of the same programs? | held draw |
|---|---|---|
| the choice and `current`, `saved` | only by the feature's `Begin`, `Frame`, `Set`, `Release` | these run in `Command`, `Rebind`, `Release`, `Stop`; each ends the hold first |
| the game's programs | by `SetVertexShader`, `SetPixelShader`, a state block, Reset | each raises `shader_generation`; compared per draw |
| the colour target and its size | by `SetRenderTarget`, `SetDepthStencilSurface`, a state block, Reset | each raises `target_generation`; compared per draw |
| world draw or not (`SceneGeometryDraw`) | by the start of the interface, suspend, another thread | asked again for every held draw |
| own samplers and constants (`prepared`, who owns 11, 13, 14) | another feature's `Begin` takes them; that needs another program pair | ends with `shader_generation` |
| `broken` | only in `End` | not called, nothing to notice |
| **bound textures, the game's constants, render states, samplers 0 to 10** | **yes, all the time** | **no feature of the five reads them**: `Begin`, `Again` and `End` call only `GetPixelShader` and `SetPixelShader`. The replacement reads them in the draw itself, from the device, as the game's program does |

`Prepare` writes the feature's own samplers and constants once per frame, before and after
this change alike, so a game call that overwrote them had the same effect before.

Not holdable, and therefore without a line: water (copies and waves per draw), effects (one kind per
draw), foliage (exchanges the vertex program too, counts plants per draw, depends on the
ground's choice). The other four are `idle`: sun mask (a frame in which it is due ends the hold),
remaster passes, rock geometry (`GeometryDraw` stands around the exchange and touches streams and
indices only; the build checks that both have no `Draw` of their own) and interface (leaves world draws at once).

### Who else could see a held program
- The game: `GetPixelShader`, `CreateStateBlock`, `BeginStateBlock`, `Capture` and `Apply` take the exchange back first.
- `DrawPrimitiveUP` and `DrawIndexedPrimitiveUP` are drawn by the game's program as before: taken back first.
- The draw hooks run before the exchange and find their roles by the host's cached pointers of the game's programs. The
  reactive probe reads the device; while it is active the hold ends before it. The probes of
  the depth pass read after a draw to another target, where nothing is held.
- The runtime looks at the bound program inside the draw, after the exchange, as before. Passes of the
  host that draw themselves put back what they found.

`on12_feature_hold_gpu.h` runs all this through the installed hooks on the D3D9On12 runtime, for each of the
five classes with own programs: textures, constant, sampler and render state changed between held draws
(same pixels as with the exchange taken back at once), features that share a sampler after each other,
`GetPixelShader`, blocks created, captured, recorded and applied, draws from memory, another target,
the switch, the start of the interface, Present and Reset. Left out one of the calls on purpose, it fails.

Seen there, older than this change and not changed: a block made with `CreateStateBlock(D3DSBT_ALL)`
inside the scene keeps the scaled viewport and halves it when applied. `Capture` and recorded blocks are right.
No game picture shows it.

## Runtime locks
`on12_native_motion.cpp`, `on12_native_mailbox.cpp` and `.h`: the four checks every draw passes read an atomic flag
first and lock only when there is work. Product runtime `9d26fadf...`; the host and the lab tools still
accept `82229291...`, so older payloads and a new host beside the old runtime start.
Two builds of the same source differ in four bytes (link times): the pin names one file, not the source.
Later savings per draw in the runtime: [ON12-DRAW-CPU](ON12-DRAW-CPU.md).

## Worker answer
The host sent the frame to the worker and then asked the pipe until the answer came, before
it recorded the composition. Now it records the composition in between (`Session::Submit`, `Acknowledge`), so
part of the wait is used. Nothing is executed before the answer. The answer still belongs to the same
frame: a worker that ended is seen in that frame, and the 10 s limit runs from the moment the frame was sent.

No use: skipping a program the game binds twice. It never does (counter 0).

## Result against the state before all changes
One game start, distance step +50 %, a lab host that switches between old and new
while the picture stands still, 1.0 s per sample. New has everything above except the worker answer. Five pairs per view, each old sample taken directly after a new one:

| old minus new | far view | town |
|---|---:|---:|
| main | 2.65 ms (2.0 to 4.5) | 1.65 ms (0.3 to 2.3) |
| D3D9 worker | 1.2 ms (0.7 to 2.1) | 1.0 ms (-0.3 to 1.1) |
| game process | 3.7 ms (2.6 to 7.0) | 2.6 ms (-0.3 to 3.3) |

Medians far: main 10.3 to 7.8 ms, process 20.2 to 17.0 ms. Other programs shared the
machine, so single samples reach 17 ms; only the pairs count. The share of each change was
sampled once and is below that noise.

Pictures: new against old differs less than two pictures of the same state (mean 0.0045
against 0.0071 of 255 far, 0.0018 against 0.0026 town; the rest is temporal noise). All draw counters
are equal; only `draw_cache_hits` falls, because fewer features ask.

Correction: these figures and the table "Before" were first labelled +400 %. The adapter of the test copy was
older than the distance steps and knew only on (+50 %) and off. They are +50 %.

## Result of held exchange, runtime and worker answer alone
Shipped host builds, one game start each, 6 samples of 1 s per view. "Old" is the merged state with
the cheaper `Guard`, object lookup and dispatch, runtime `82229291`; "new" adds the last three sections, runtime
`9d26fadf`. +400 % with the adapter of rc4.20-remaster.1. Median ms per frame, old to new:

| | main | D3D9 worker | game process |
|---|---:|---:|---:|
| normal distance, far | 6.32 to 6.28 | 6.72 to 5.82 | 13.87 to 13.30 |
| normal distance, town | 6.13 to 6.09 | 5.79 to 5.09 | 13.33 to 12.57 |
| +400 %, far | 9.34 to 9.54 | 11.87 to 10.78 | 22.90 to 22.08 |
| +400 %, town | 7.08 to 7.17 | 7.14 to 6.50 | 16.75 to 16.21 |

So the main thread gains nothing that can be measured; the D3D9 worker gains 0.6 to 1.1 ms, and at +400 % that is the longest thread.
3,270 draws of a frame are held at +400 % far, 1,550 in the town. Draw counts are equal; pictures differ in moving leaves
and lamp flames only. Left out: a first old start at +400 % under load from other programs (main 16.1 and 8.6 ms, and the
worker process, which is the same program, cost twice as much far), and an old start whose effect files were missing.

New host, also seen: a new window size 1920x1080 to 1600x900 at +400 % brings the upscaler back after 13.1 s (the pause is explained
in `ON12-FRAME-GENERATION.md`; not timed with the old host). With the worker process ended from outside, the game
went on without it: one fallback, longest time between two reported frames 0.34 s, 120 frames in 2 s. Failure 0 in every start.

Frame generation on (merged state, normal distance, town and far, then 1600x900): 9 effects active, no failure, timeout or
fallback, the worker bound again after the new size (17.4 s). Its cost was not compared with the old host.

## Dissolve while the camera moves
An object that changes its version is drawn twice, each time with a program that keeps a part of the pixels
(`REMASTER-LOD.md`): 700 to 1,400 such draws a frame at +400 % while zooming. Changed in the host:

- The test has a constant pair of its own (c156, c157). Game programs end at c111, ours begin at c160, so it is written and
  never read or put back. A program that uses the pair itself gets another one, and that is put back.
- The thinned program stays bound for the next draw under the rules of the held exchange; another range is one constant call. In the
  depth pass and the shadow maps it stays without an exchange below it too.
- A draw with the depth test EQUAL needs no test and no longer ends the held exchange; draws into the depth pass and the shadow maps
  are not asked for the test at all.

The dissolve is taken off before the exchange below it (`Restore`, `Overwritten`). `on12_feature_hold_gpu.h`, section 10,
compares pictures with the same draws taken back one by one, for changing ranges, both kinds of target, state blocks, getters, `Present` and `Reset`.

In the adapter, changes begin together every 100 ms, so what began together has one range and one batch, and the engine's
instanced call for 8 and more objects takes part (`lod_dissolve.inc`). The depth pass has no instanced call.

Measured at +400 %, save 69, main thread ms per frame. The camera jumps between two views and the change takes 60 s
(`S7_LOD_DISSOLVE_MS`), so 512 models, the limit, are in mid-change under a resting camera. Each pair is on, then off, at the same place; one start
per state, 10 or 11 pairs a view, other programs at 20 to 50 % load in the old and about 20 % in the new start:

| on minus off, lower quarter / median / upper quarter | town | zoomed out |
|---|---:|---:|
| old host and adapter | 1.30 / 1.67 / 2.61 | 0.83 / 1.58 / 2.82 |
| both changed | 0.44 / 0.79 / 1.24 | 0.54 / 0.92 / 0.96 |
| thinned draws a frame, old to new | 1160 to 984 | 1071 to 730 |

So at the limit it is half, not yet below 0.5 ms. During real zooms of 1.5 s the average is 490 to 550 thinned draws a frame; scaled by draws
that is about 0.45 to 0.65 ms (an estimate, not measured). What is left is mainly the draws of the second version: only fewer objects
in change, or no change for objects of a few pixels, would lower it further.

`presents` in the live report moves in steps of 20 frames. A short window has to begin and end when it changes; without that,
single values are off by up to a third.

## Calls of the game that need no work
2026-12-27. The timers of the live report cover about 1 ms of the 9.5 ms main thread time at +400 %, and they overlap:
`scene_render_ticks` (0.45 ms a frame) contains `scene_unwrap` (0.20, it waits for the worker of `d3d9.dll`) and the submit (0.15 to 0.22).
The cost per constant set, program change and draw has no timer. `on12_hook_cost_gpu.h` measures it.

| call | before | now |
|---|---|---|
| set of vertex constants | `Guard`, then the search for a shifted bank | without `Guard` when it does not touch the applied bank: only registers are compared and the values go on as they are |
| set of the camera (applied bank) | `VirtualQuery` over the caller's pages, then a copy | the copy itself, under an exception handler. Memory that cannot be read still gives `D3DERR_INVALIDCALL` and sets nothing |
| `SetVertexShader`, `SetPixelShader` | a walk over up to 512 programs; the next draw asked the device for the pair | a table by address, checked; the pair follows the game's own binds |
| draw, projection | `Guard` and `BeforeDraw` for every draw | not entered when `Settled` says that it would change nothing |
| draw to a target that is neither depth pass nor scene colour | `Guard`, two hooks that leave at their first test | the same test before the `Guard` |
| depth draw | c12 to c17 read from the device | read once, then kept until something may have changed them |

What ends the remembered values:

- **Pair of programs**: a state block, `Present`, Reset, recording or suspend, a failed bind, a program the boundary holds no reference to, any
  other bind in between (`shader_generation` must be exactly one further). Then the device is asked, as before.
- **c12 to c17**: every set that touches one of them, from any thread, a state block, `Present`, Reset.
- Without the draw cache (camera motion mode bit 64) neither is used.

The table of programs has 4,096 rows, not 512. A program without a row was read anew at every bind.

### Measured in the fixture
Thread cycles of the main thread, ns per call, best of 15 batches, two runs each, real wrapper and D3D9On12 runtime. Only
the calls are measured, with cached memory and small pictures. It is no frame time of the game.

| call | without hook | before | now |
|---|---:|---:|---:|
| world matrix | 39 to 62 | 80 to 88 | 53 to 56 |
| camera | 45 to 52 | 477 to 495 | 97 to 135 |
| pair of programs | 59 to 77 | 188 to 204 | 94 to 97 |
| world matrix, pair and colour draw | | 650 to 688 | 353 to 363 |
| colour draw, held | 17 | 138 to 143 | 129 to 130 |
| colour draw, exchanged each time | 17 | 175 to 181 | 141 to 147 |
| depth draw | 17 | 169 to 170 | 135 |
| shadow draw | 17 | 135 to 141 | 92 to 94 |
| bones | | 217 to 223 | 201 to 209 |

### Expected in the game, not measured
About 0.5 ms of the main thread at +400 %, between 0.3 and 1.0. The calls per frame are an estimate, so this is uncertain. The live report now
counts them: `constant_sets`, `constant_translations`, `program_binds` (all since the start), `program_objects` (rows in use).

### Proof
- `on12_projection_jitter_fixture.cpp`: 200,000 random calls against a model of the constants. Whenever `Settled` or `Untouched` says yes, the full call
  changes nothing, or sends what it was given. Unreadable memory, wholly or in part, and guard pages set nothing.
- `Trace` in `on12_hook_cost_gpu.h`: 18,000 random calls through the installed hooks (programs, constants, targets, blocks recorded, created and applied, draws).
  After each one outside a recording the pair, its roles, c12 to c17 and all constants are compared with the device and a model, and each depth draw is classified once. With
  the invalidation of c12 to c17 or the test for recording and suspend left out on purpose, it fails.

`S7_ON12_HOOK_COST=1` makes the GPU fixture print the costs; `Trace` always runs.

### No use, left out
- A bit filter for `SetTexture` with 24 scene targets: 2 ns per call.
- `SetRenderTarget` and `SetDepthStencilSurface` with a render size below the output cost 1.1 us each. About 34 changes a frame are under 0.1 ms, and
  at native size the path is not used.

### Seen, older than this change and not changed
- `CreateStateBlock` inside the scene keeps the shifted camera of the applied bank, because it does not suspend the shift. `Capture` and recorded blocks do.
- A block of everything (`D3DSBT_ALL`) does not bring back c128 to c255 when applied. The bare device of the runtime does the same.
- `on12_scene_targets_build.ps1` does not link: `on12_rest_hold.cpp` is missing in its list.
