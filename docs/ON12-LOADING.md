# Loading aids of the On12 runtime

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

RESULTS
