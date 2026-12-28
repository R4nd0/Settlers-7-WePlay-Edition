# Loading aids of the On12 runtime

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md).

A view change used to hold the game for 100 to 220 ms. Pipelines were the suspect; with a warm
driver cache they are not the cause (0.1 to 7 ms per view change, up to 157 pipelines). What takes
the time is memory: the game creates 60 to 480 small static buffers in that one frame, on its own
thread, and each of them cost

- a committed resource (0.15 to 0.2 ms of kernel work, and nearly as much when it is released),
- on its first write lock a copy back from the GPU with a submission and a wait (0.2 ms), although
  nothing had been written to it yet,
- upload blocks, because the pool of idle ones is trimmed to nothing in calm phases (0.3 ms each,
  25 to 210 per view change).

Pipelines do cause the stalls of a cold driver cache: single ones took 180 ms, after a new version
of our programs or of the driver.

## What the runtime does now

`tools/graphics_lab/on12_loading_patch.py` edits D3D9On12 and D3D12TranslationLayer; product
variant only.

- **Ready memory** (`native/on12_buffer_stock.h`): static buffers up to 64 KiB are placed into heaps
  of 16 MiB that a worker thread creates and clears, at most 512 MiB. A place is given out only when
  it is zero, like new committed memory, and comes back when the last reference to its resource is
  gone. No clean place: the old way. Graphics in the processor (shared memory): always the old way.
- **Kept upload blocks** (`native/on12_loading_switches.h`): 20 MiB of 64 KiB blocks and about
  1 MiB of each larger class up to 1 MiB stay for the next burst.
- **First write without reading back**: only for a buffer that no command list ever wrote, the same
  test upstream uses in `SynchronizeForMap`. The memory handed to the game is zeroed.
- **Known pipelines** (`native/on12_pipeline_store.h`): descriptions and programs of all draw
  pipelines, ours included, go to `LocalData/On12/known-pipelines.bin`. At the next start one to
  three threads below normal priority create them while the game loads; the game gets the finished
  object, waits for one that is in work, or creates it itself. The runtime also keeps pipelines it
  used to throw away with their shader object and build again.

The file holds no driver data. It is therefore still right after a driver update or on another
card, which is when it is needed most; the driver keeps its own cache beside it. It belongs to one
build of the runtime, has a checksum over header and content, and every field is checked while
reading. A damaged or foreign file is ignored and replaced. A match compares the whole description
and both programs, never only the hash. Limits: 1536 pipelines, 24 MB; pipelines unused for twelve
starts leave. It is written by the worker thread, four seconds after the last new pipeline, without
holding the lock the game needs.

The first start after new programs is still cold: nothing can know them before. That moment is when
the remaster is switched on.

## Switches and report

The export `WePlayOn12Loading` (`native/on12_loading_control.h`) names the file and switches each
aid. The scene host calls it at its first frame; bits 2 to 5 of `debug` in the frame generation
command switch buffers, uploads, first writes and pipelines off for comparisons. The live report
carries `loading_*`. Older runtimes have no such export and run as before.

## Checked

`tools/remaster/loading_fixture.py` (lease, test card): bytes of 500 buffers read back from the GPU,
new buffers zero in used memory, partial writes, equal pictures with all aids on and off and after a
device reset, store file round trip, 4000 damaged files, a foreign one.
`tools/graphics_lab/test_on12_loading_patch.py`: the edits themselves.

## Measured

Test card, 1920x1080 with frame generation, living world, the same path of views; longest frame of
each view change in ms. "Off" is the same build with the four aids switched off.

| view change | before (g71) | off (g82) | on, first start (g81) | on, second start (g83) |
|---|---|---|---|---|
| start to near | 184 | 177 | 72 | 66 |
| near to units | 189 | 223 | 78 | 83 |
| units to people | 67 | 63 | below 40 | below 40 |
| people to mill | 161 | 161 | 61 | 72 |
| mill to town | 111 | 111 | below 40 | below 40 |
| near again | 100 | 100 | 50 | 61 |
| people again | 117 | 111 | 56 | 56 |
| mill again | 89 | 106 | below 40 | below 40 |

Of what is left, 17 to 46 ms are in the runtime, most of it recording 4000 to 5000 draws; the rest
is the game's own work.

Pipelines, all 405 of that session: 3.8 s on one thread for a program the driver does not know
(longest 188 ms), 1.5 s on three threads, 45 and 20 ms when the driver has them. In the second start
they were ready after 100 ms; the game's thread spent 6 ms on 681 requests and never waited.

500 small buffers made and filled: 255 to 70..145 ms; released: 78 to 7 ms.

Not cured: while the world loads the game reads 3136 textures back one by one (1.2 s of waiting for
the GPU in one frame).

## The first seconds of a world

Measured with the build of rc4.21-dev.3 (save 69, 1600x900, frame generation on, about 40 frames/s; the live report comes
every 20 frames). The world opened near frame 638.

| after the world is visible | what changed in the picture | cause |
|---|---|---|
| 0 to 1.7 s | 30 of 46 rocks change shape one after another | one mesh was read and one uploaded per frame |
| about 3 s, in one frame | upscaler, antialiasing, all worker effects and generated frames begin | the jitter rule below |

**The jitter rule.** A scene that is refused 120 frames in a row gets no jitter, or it would only shimmer; it is tried again in 16
of every 240 frames. Loading pictures were counted as refused scenes. After one that lasted longer than two
seconds the world therefore waited for the next multiple of 240: 82 to 84 frames in 26 of 28 stored starts, up to 224. Worker,
shaders and inputs were ready: in its second frame the only reason for refusal was the missing jitter (256). Frames
without a scene now end the count (`RejectedScene`, `native/on12_projection_jitter.h`). A scene is a composite or a depth camera.

**Switched on in the menu.** The launcher sent the scene command only after the first composite. Where the menu draws no world
that cost the first 20 to 25 frames of the map (two stored starts). The first interface draw is enough now.

**Rocks.** In the first 90 frames of a world, counted anew after 30 frames without one, meshes are read and uploaded until
8 ms are used, with 16 in work at most. Later it is one of each per frame as before. `geometry_start_frames` tells after how many
frames the last one was waiting.

**Smaller, left as they are.** Season tint and extent of the far ground: known after one frame. Histories of upscaler and
light: they fill during the first frames. Own programs: made at the first draw that needs them, which costs time but shows no wrong
picture. Far tree cards are complete before the world opens. The castle under the mouse pointer turns bright in the
first pictures: that comes from the game (the dissolve of `REMASTER-LOD.md` changed no draw there).

**Frame rate of the first seconds.** With the jump gone (film a10) the first 90 frames still run at about 25 a second, later 41.
From frame 640 on the counters show no new pipeline, program or static buffer, and the start without upscaler and effects was as
slow; the cause is open. `native/on12_spatial_hook_start.h` measures it: every moment of the game's render thread belongs to one part.
In the live report `start_first` (frames 1 to 3), `start_early` (4 to 120) and `start_later` (241 to 360, to compare) give for each part
`[sum ms, longest ms, calls]`:

| part | what |
|---|---|
| `game` | everything outside the parts below: simulation, state calls, locks of buffers and textures |
| `draw`, `draw_d3d` | our work around a draw; the draw in the runtime, with uploads of managed textures |
| `scene` | end of the scene: handing it to the worker and taking the result |
| `worker`, `limiter`, `present` | handing the finished picture over, with waits for the worker; the frame limiter; Present of the runtime |
| `make`, `upload`, `readback` | the game makes textures and buffers, updates textures and surfaces, reads targets back |
| `frame`, `report` | our work between two frames; this report |

`threads_own` and `threads_all` say how many processors the render thread and the whole process kept busy: a slow part with
`threads_own` well under 1 waits, for the graphics card for example. `page_faults` and `read_kb` show new memory and files.
`start_frames_us` lists `[frame, game, draws]` for the first 120 frames. After 360 frames the timers rest.

First result (a11, with film, busy PC): per frame 45 ms in frames 4 to 120 and 23 ms later. 20 of the 22 ms more are in `game`,
where the thread waits for about half of the time; draws, scene, worker and limiter hardly differ. `tools/graphics_lab/start_sampler.py`
names the calls in which it waits, the same way under On12 and DXVK.

**Why the frames stay long (runs r1 full, r2 `--remaster off`, r3 DXVK).** Frames per second in the first half second and in
seconds 1, 2, 3 to 4: r1 22/24/34/55, r2 31/30/44/55, r3 107/171/177/178. In r1 and r2 the game's thread sleeps in 34 and
29 % of the samples of the first 3 s, in r3 in 6 %. It waits for no thread, lock or loader: this is the game's own evening
out of the frame time. It keeps a running average (the new frame and its last seven averages), plus 2 % per frame of the time it still
lags behind. A frame that took between 30 and 80 % of the average waits until it has 80 %; a shorter or longer one does not
wait. Loading and the first frames (52, 103, 75, 90 ms in r1) raise the average, which then falls by only a few percent per
frame. DXVK's frames of about 6 ms drop below 30 % and leave the wait at once; the 16 to 20 ms of On12 lie inside the band
until the average has come down. In r2 the held frames 10 to 69 lie 0.2 ms on average (spread 2.3 ms) from the 80 % that this
rule, read from the game file, predicts from the frames before them.

The wait goes in steps of `Sleep(1)`. r2 speaks for steps of 1 to 2 ms, r1 leaves 15.6 ms possible. To settle it, the host
asks for a timer step of 1 ms (`timeBeginPeriod`, this process only) and reports `timer_sleep_us` (one `Sleep(1)` before,
after, and at the start of the world) and `timer_result` (0 = granted). If the first value is already below about 2 ms, the
request gains nothing and can go again. What remains is the game's rule: only shorter frames end it earlier. By the model,
a frame of 10 instead of 17.5 ms would shorten the first 89 frames from 2.7 to 1.5 s, first frames of at most 20 ms only
to 2.5 s (r1). The game's code and its average are not touched.

No picture is held or faded over the start. The host cannot tell a multiplayer match, where the view must not be covered.

**To check:** in the live report `scene_light_frames` - `reconstruction_submitted` (was 82, a few frames expected),
`jitter_suspended_frames` (was 274, 0 expected), `geometry_start_frames`. Tested so far by fixtures only, not in the game.

### The first three seconds of a world

`tools/graphics_lab/start_sampler.py` samples the game's main thread from the start of a world, the same way under On12 and DXVK.

**Why the frames stay long (runs r1 full, r2 `--remaster off`, r3 DXVK).** Frames per second in the first half second and in
seconds 1, 2, 3 to 4: r1 22/24/34/55, r2 31/30/44/55, r3 107/171/177/178 (r3 without frame limit and without longer distances).
In r1 and r2 the game's thread sleeps in 34 and 29 % of the samples of the first 3 s, in r3 in 6 %. It waits for no thread,
lock or loader: this is the game's own evening out of the frame time. It keeps a running average; a frame that took between 30
and 80 % of it waits until it has 80 %, a shorter or longer one does not wait. Loading and the first frames (52, 103, 75, 90 ms
in r1) raise the average, which then falls by only a few percent per frame. DXVK's frames of about 6 ms drop below 30 % and
leave the wait at once; the 16 to 20 ms of On12 lie inside the band until the average has come down.

**Timer step: no cause.** One `Sleep(1)` takes 1.88 ms before and 1.94 ms after `timeBeginPeriod(1)` (run r6), so the request
gains nothing and is not in the host. What remains is the game's rule: only shorter frames end it earlier. By the model, frames
of 10 instead of 17.5 ms would shorten the first 89 frames from 2.7 to 1.5 s. The game's code and its average are not touched.
