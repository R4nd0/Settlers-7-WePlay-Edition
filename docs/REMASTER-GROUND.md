# Ground mesh without level changes

Part of the order "no visible LOD change" (docs/REMASTER-LOD.md). Switch `S7_FINE_GROUND=1`, off by default, Ubisoft
History image only; on the Steam image the ground stays original.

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
