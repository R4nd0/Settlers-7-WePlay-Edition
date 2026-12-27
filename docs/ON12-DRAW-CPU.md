# Cheaper draws of the On12 runtime

> **Status: built and checked with fixtures, not measured in the game**, 2026-12-27. Part of the [remaster documentation](REMASTER.md).

The thread of the runtime (D3D9On12 with D3D12TranslationLayer, called by the worker of `d3d9.dll`)
is the busiest one of the remaster. In a far view it needs about 1 microsecond a draw. A sample profile of
4,000 authored draws shows no single large cost: 64 % in the runtime, 16 % in the driver, the rest in
Windows; inside the runtime the state transitions are the largest group (about 14 %), then constants
and their views (about 10 %), then hundreds of small functions.

## What changed

Product variant only. `tools/graphics_lab/on12_draw_patch.py` edits the pinned sources after the
loading patch; `on12_runtime_build.py` holds the compiler options.

- **Settled transitions** (switch 1): every changed binding puts its resource into a list that is worked
  through before the draw. Most of these were used by the same command list before, in the same state;
  the long way then only stores values that are there already. They now leave the list at once. Only for
  a read state, one state for the whole resource, the same command list, no waits pending and a
  resource already noted for residency. Everything else goes the old way.
- **Equal constants** (switch 2): a constant set to the bits it has is no change, and a change behind
  the registers the bound program reads waits until a program reads it. Before, both uploaded all
  registers again and made new views.
- **One program for the compiler**: both libraries are compiled with `/GL /Ob3` and linked with `/LTCG`,
  so small functions are inlined across files. No other option changed, floating point rules included.
  This part has no switch; the comparison is the older DLL.

`WePlayOn12Draws` (`native/on12_draw_control.cpp`) sets the switches and returns those in force; they may
change at any time. All are on by default. In the scene host, bits 6 (64) and 7 (128) of `debug` in the
frame generation command switch one off each, and the live report has `draw_flags` (3 = both on, -1 = a runtime
without them). Older runtimes have no such export and run as before.

## Checked

`tools/remaster/draw_cost_fixture.py --mode picture`: 13 pictures (constants a program does not read,
the same value again, minus zero, states there and back, fixed function, copies and clears between
draws, state blocks, empty slots, whole frames) with all switches off, on and each alone; switched by another thread while
drawing; device reset. 102 checks passed, and the hashes are equal to those of the unpatched runtime,
on the test card, the graphics in the processor and WARP. `loading_fixture.py` passes on the test card. On the graphics in the processor
its memory mode fails seven checks, with the unpatched runtime as well: no ready memory there.

## Measured (fixture, not the game)

Cycles of the runtime's thread for a frame of 4,000 authored draws with changing constants, test card, 9 pairs a round.
Other programs shared the machine; round 2 was disturbed.

| ms a frame | round 1 | round 2 | round 3 |
|---|---:|---:|---:|
| unpatched runtime | 3.87 | 5.93 | 3.64 |
| new, both switches off (compiler only) | 3.66 | 4.95 | 3.42 |
| new, both on | 3.40 | 4.65 | 3.15 |

Compiler about 0.2 ms, settled transitions 0.25 to 0.3 ms, together 0.47 to 0.49 ms or 12 to 14 % in the quiet rounds.
Equal constants save nothing in this frame, because its constants always change.

`--mode parts` repeats one draw with one kind of change. Three constants set to the values they
have cost about 300 ns on top of the draw with the switches off and 70 ns with them on. Per 1,000 such draws that is
0.2 ms. With new values both cost about the same.

`--mode soak` and long `cost` runs can end with a lost device on the graphics in the processor, with the unpatched
runtime as well; the fixture then says so and gives no figure.

## Expected in the game

The same share, 12 to 14 %, would be 1.3 to 1.5 ms of 10.8 ms (far, +400 %) and 0.7 to 0.8 ms of 5.8 ms.
That is an extrapolation: the game's mix of draws differs, and time inside the driver
does not shrink. What equal constants bring depends on how often the game repeats values, which only the
game can tell. The motion draws of the remaster should profit, since they write all constants back
after each draw.

For a comparison let each runtime start twice first: the file of known pipelines belongs to one build.

## Tried and left out

- Only the registers a program names go to upload memory (holes left out): no measurable difference.
- Constant buffer views kept in a heap of their own and copied: no difference to slightly slower.

Not tried: profile guided optimization. It suits such a flat profile, but needs a training run in the
game and a profile file as another pinned input.

## In the game

2026-12-27, test copy, save 69 at +400 % detail, 60 frames per second, remaster Full; the quietest of five rounds per view.
Both builds carry the same worker and generator files. Host and runtime differ: old 6ff8e3f4/01dad212, new 76d29ee3/7a44bfba.

| View | Runtime thread, old | new | Main thread, old | new |
| --- | --- | --- | --- | --- |
| Town | 6.06 ms | 5.28 ms | 8.03 ms | 7.90 ms |
| Far view | 10.12 ms | 8.27 ms | 9.88 ms | 9.81 ms |
| Castle | 8.58 ms | 7.35 ms | 8.89 ms | 8.73 ms |
| Moving camera | 10.59 ms | 9.01 ms | 10.71 ms | 10.59 ms |

The runtime thread needs 13 to 18 % less. The main thread hardly changes and is now the longer one in every view.
Eight still views look the same as before, `failure` 0, no unbalanced frames.
