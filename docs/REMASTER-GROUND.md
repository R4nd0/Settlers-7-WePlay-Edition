# Ground mesh without level changes

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). Approved by the owner on 2026-12-26 and switched on with level Full in the development state; not yet in a published package ([LOD](REMASTER-LOD.md), section 5).

Part of the order "no visible LOD change" (docs/REMASTER-LOD.md). Switch `S7_FINE_GROUND=1`, off by default, for
all three editions. Addresses below are those of the Ubisoft image; Steam: `native/steam_lod.h`, Gold: `native/ground_level.inc`.

## What the game does

- The ground is drawn in blocks of 32 m, each with one full set of 33 x 33 heights (stream 1, 4 bytes per vertex:
  16 bit height, two bytes normal). A level is nothing but another range of one large static index buffer: grid step
  32, 16, 8, 4, 2 or 1 m. Ready-made ranges for every combination of coarser neighbours close the edges.
- Level choice (`0x938c70`, every frame, every visible block): one of 32 distance classes, a fixed table at
  `renderer+0x10b44` (`5 x11, 4 x4, 3 x4, 2 x4, 1 x4, 0 x5`), plus a fixed bonus of the block for its height range
  (`0x938b00`: more than 25, 50, 100 m give 1, 2, 3; a hole in the ground gives 2), at most 5. Step = 32 >> level.
- So blocks change at about 60, 110, 220, 440 and 890 m, twice as far for each step of bonus. The shape error does not
  count.
- The material layers over the ground take their triangles from the same level, through a dynamic index buffer of 4 MiB
  that is filled anew in every frame. When it is full, the engine leaves out a layer. A second list (`0x93c200`) reads
  the same table and draws one level coarser.

## Cure

A hook on the one call of the level choice writes the finest entry into the whole table. Every block then keeps its own
heights at every distance: nothing changes, no edge between levels has to be closed, and ground, layers, depth and
shadow go on using the same vertices. Setting the table back gives the engine's picture in the same process.

Why no geomorph: it needs the coarse heights in every ground, layer, decal and depth program. Why no dissolve: it draws
ground and layers twice, and two surfaces with different heights cut through roads and houses while it runs.

Only a table that holds exactly the engine's or our 32 values is written. Guards: call, choice, both readers, the 32
constants and the limit of the index buffer. Heights for picking, building and the simulation come from the map and are
not touched.

## The index buffer of the layers cannot run over

- Before the first draw of a frame the hook adds up the indices that the layers of the blocks in view will take, by the
  engine's own rule: materials 0 to 35 up to distance class 17, only 32 to 35 in the classes 18 to 23, detail 5 - level,
  at most 3. If the sum leaves less than 128 KiB free, the farthest classes go back one level each, never below the
  engine's own table, until it fits. Steps are taken back only with 384 KiB more room, so that nothing toggles.
- In the game the sum was right to 0.1 % and never too small (save 69: 2 140 130 counted, 2 139 012 used).
- Largest need in 147 camera poses over each map, detail +400 %: save 69 2.14 MB, map 12 (one of the four largest)
  1.44 MB, of 4.19 MB. The step back was never needed. If it ever is, the far classes change by one level at once: that
  would be a visible change, small and far away, in place of a missing layer.

## Cost

One start each, original and fine grid in turns, detail +400 %, 1920x1080, upscaling "quality". Smallest of four samples
in ms per frame, original -> fine; other programs used 0 to 0.3 of the graphics card.

| view | main thread | graphics card | index bytes used |
|---|---|---|---|
| save 69, far | 8.00 -> 7.65 | 3.34 -> 4.77 | 0 -> 0 |
| save 69, town | 6.47 -> 6.91 | 2.56 -> 2.96 | 0.47 -> 1.73 MB |
| save 69, zoomed out | 7.87 -> 7.61 | 3.03 -> 4.01 | 0 -> 0 |
| save 69, snow | 6.87 -> 6.70 | 2.82 -> 3.16 | 0.74 -> 1.96 MB |
| map 12, town | 8.05 -> 7.61 | 4.08 -> 4.64 | 0.42 -> 1.23 MB |
| map 12, high | 5.04 -> 4.96 | 3.39 -> 3.92 | 0.41 -> 1.05 MB |
| map 12, zoomed out | 5.70 -> 5.45 | 3.66 -> 5.35 | 0 -> 0 |

The main thread stays the same within the noise; the graphics card pays 0.3 to 1.7 ms, most in wide views. Weaker cards
are not measured.

## Films

`lodfilm.py`, the same path in one start, changed pixels per step (original -> fine):

| film | ground vanishes or appears | ground looks different | everything |
|---|---|---|---|
| map 7, zoom, original first | 169 -> 0 | 1306 -> 651 | 6892 -> 4849 |
| map 7, zoom, fine first | 190 -> 0 | 1411 -> 643 | 8505 -> 6337 |
| save 69 | 0 -> 0 | 1693 -> 1070 | 6486 -> 6462 |

The order does not matter for the ground. Beyond 450 m nearly nothing changes any more on map 7. The rest of "looks
different" is mostly shadow; water, rocks and trees are not part of this cure.

Steam and Gold: turn checksums equal over about 3,000 turns ([LOD](REMASTER-LOD.md), section 5). Not proven: weaker cards, the step back with a really full buffer in the game (only synthetic tests).
