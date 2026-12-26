# Level of detail without a visible change

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). Built and run on all three editions. Approved by the owner on 2026-12-26 and switched on with level Full; in the package since rc4.21-dev.1. Adapters with the cure for rocks at 350 m: `04bc2496` (Ubisoft and Steam), `666824e5` (Gold), source 90c81907. They replace `f5b0ac1a` and `77997cf9`, which were never in a package.

Goal (owner, 2026-12-25): nothing pops, no front runs ahead of the camera. Native side: adapter,
`native/lod_dissolve.*`. Picture side: On12 host. Status of each part: section 5.

## 1. Idea

Most rules of the game choose one version of an object per frame and switch in one frame. The adapter
remembers per object which version was shown. When the choice changes, both versions go into the game's own
draw list for a short time: the new one with a growing part of the pixels, the old one with exactly the rest.
Objects at the end of their range fade the same way. The list of an object without a change stays as it was,
so only objects in transition cost a second draw, with an upper bound per frame.

The game draws solid things in a depth pass first and in colour with the depth test EQUAL after it. So only
the depth pass and the shadow pass have to leave pixels out. Colour follows by itself.

## 2. Interface between adapter and host (version 1)

The host owns the block and exports its address. The adapter looks for the export once per frame until it is
found. Without the host (DXVK, native Direct3D, older host) nothing is found and the game stays original.

```c
struct WePlayLodDissolve {            // export of WePlayOn12SpatialLab.dll: WePlayLodDissolve* __cdecl WePlayLodDissolveState()
    DWORD size;                       // sizeof
    DWORD version;                    // 1
    volatile DWORD ready;             // host: 1 while it can leave pixels out, else 0. 0 = original picture
    volatile DWORD draw;              // adapter: state of the draws that follow, 0 = whole object
    volatile DWORD fading, dropped;   // adapter, last frame: objects in transition; changes without one (limit reached)
    volatile DWORD native_ready;      // adapter: 1 while its sites are patched
    volatile DWORD reserved[9];
};
```

`draw` = lo | hi << 8, both 0 to 64; 0 = whole object. A pixel stays if lo <= threshold(x, y) < hi.

| Object | Range |
|---|---|
| new version in a change with progress n | 0 .. n |
| old version in the same change | n .. 64 |
| tree at the end of its range, coverage c | 0 .. c |
| object that leaves, progress n | n .. 64 |
| object that comes back, progress n | 0 .. n |

`threshold` is a whole number from 0 to 63: (5x + 24y + shift) mod 64. The halves of one object share the border,
so they add up to exactly one. `shift` follows the running jitter, for all draws of a frame alike; without jitter it
is 0. The picture side measured with +400 %, FSR Quality, 680 to 775 objects in transition and a resting camera: mean
step between pictures in dissolving pixels 0.24 levels with a standing pattern, 0.29 moving, 0.72 moving with frame
generation. That does not show the moving pattern to be better. The adapter never sends an empty range (lo >= hi),
and sends 0 for 0..64.

Rules:
- `draw` is written and read on the render thread only, directly before the draws of one batch, and set back to 0
  directly after it. A host that reads it in its draw hook needs one load and one test per draw.
- `draw` is set in the depth pass, in the shadow passes and in the colour pass. The host needs a changed pixel
  program in the depth and shadow passes and for draws that write depth in the colour pass themselves. It may ignore it for
  draws with the depth test EQUAL.
- A changed program is the program that would have run, plus `clip`. It must work for every program,
  also for a draw without a pixel program or with a replaced one.
- lo and hi are fixed once per frame, for the depth pass, all shadow cascades and the colour pass.
- Nothing blended without a depth write gets a state.
- When the host sets `ready` to 0, the adapter ends all transitions in the next frame.

## 3. Time and choice

- A change takes 0.4 s of real time (QueryPerformanceCounter; lab value `S7_LOD_DISSOLVE_MS`), also in the paused game and at any game speed.
- No hysteresis is needed: a change that turns back runs backwards from where it is, and a third version waits
  until the running change is done. What is on the screen never jumps.
- At most 512 models and 512 trees change at the same time. Others keep their old version until there is room.
- An object whose picture is under 3 pixels changes at once; nobody sees it and it takes no place among the 512.
- An object that was not in the list in the frame before (outside the picture, new) starts whole with its version.
- Things end at 92 % of the distance at which the engine leaves out their map cell, each at its own place, or at the
  end of their own range if that is nearer. So that nothing ends before it does in the original, the cells of small
  things last to 1,528 m (before 1,272) and those of people and animals to 248 m (before 216). Groups of trees and rocks and the streets have no end of
  their own: their cells last longer instead, trees and rocks to 1,784 m, streets one ring more (312 m), where their
  pixel programs have faded them out already. The list of a model is chosen by the ring before, so no list ends early.
- Models, rocks and cliffs beyond the end of their range are "gone", a version like the others: they leave and come
  back in time. Trees leave by distance, over the last fifth of their range.

## 4. Rules of the game that change the picture

Addresses: History Edition (Ubisoft), private notes hold the disassembly. "+400 %" says whether
`S7_EXTENDED_DETAIL` moves the border.

| Rule | Address | Present value | Kind | Moved by +400 % |
|---|---|---|---|---|
| Model LOD (buildings, props, people, animals, carts, S7M trees) | choice 0x8C95F0, borders set in 0x5068D0 | up to 4 levels, border = file value x resolution / 300 | hard | yes |
| End of range of models | the same | size x 78 x class factor, at least 20,000 (high) | hard; things above a class size never end | yes |
| SpeedTree level | choice 0x94AAA0, table 0x987A10 | 5 borders between 0.8 and 4.8 tree sizes | hard; the leaf threshold rises towards the border | yes |
| Tree to card | 0x94A690 | near 6,000 / 9,000 / 12,000, far 9,000 / 13,500 / 18,000 by quality | fade over the whole band | no |
| Tree shadow level | 0x94AAA0 | own distance, + 6,000 | hard, end faded | yes |
| Attached parts of buildings (class 2 and 3) | 0x8D52A0 | simpler program from 3,000, again from 5,000 | hard, but the programs fade their extra detail out before (2,000-3,000 and 500-5,000) | no |
| Extra list of near objects | 0x8D52A0 | up to 2,500 | used by another pass, not a version | no |
| Grass, small things (picture and shadow) | shaders of Clutter | 7,000 to 12,000 | fade over the border of the alpha test | no |
| Decals on the ground | shaders of Decal | 23,000 to 25,000 | blended fade into a road of another colour; cured for roads, see `REMASTER-ROADS.md`, "One colour near and far" | no |
| Fine ground detail | shaders of Terrain | 2,000-3,200, 10,000-18,000, 15,000-19,200 | fade | no |
| Trees of far map cells | 0x94AAA0 (distance 25,000), groups built in 0x94C220 and 0x984A50 | one buffer of 1 MiB for the map, evenly divided over the blocks of 4 x 4 cells; the rest of a block's trees is left out | hard, the whole cell at once: the wave at 250 m | no |
| Rocks of far map cells | 0x971670 (35,000), same builder | buffer of 2 MiB, 28 bytes each | the same | no |
| Kinds of rock in a group of far cells | 0x984A50 | 18 kinds of mesh for a block of 4 x 4 cells, the most frequent ones; the rest is left out. Large rocks are the rare kinds. Save 69: 123 of 162 blocks were full. Groups of trees: none full | hard, whole large rocks at once at 350 m | no |
| Cliffs | choice at 0x96E90D | as models | hard | yes |
| Shadow of a single rock | 0x97140E | the rock leaves all shadow maps at 28.57 times its size, where it is about 33 pixels high at 1080 lines | hard | no |
| Room in the list of models | 0x8D5450 | 8,192 places for the picture and all shadows; what comes last is not drawn. Save 69 at +400 %, towards the horizon: the original needs up to 8,016, with things ending farther out 10,441 | hard: far bridges and huts vanish | no |
| Room in the list of rocks | 0x971563, 0x9715F9 | 8,192 places likewise. Map 7 at +400 %: full in the original too; 9,236 needed | hard | no |
| End of a kind of thing by map cells | limits read in 0x8B4770 (Display.ini, Culling), distances 0x1120A70 | rings: buildings 31 (1,784 m), props 29 (1,272 m), people and animals 19 (216 m), trees 28 (1,016 m), streets 20 (248 m). Cliffs have none: 0x96E540 walks all cliffs of the map and tests only whether they are in view | hard, a whole cell at once, once its nearest point is beyond the distance | no |
| Lists of the models | 0x8D4C70, passed over in 0x8D5820 | each object goes into one of four lists that end at about 4/9, 2/3 and all of the limit above | hard, a whole cell at once; ends up to one ring before the object's own range | no |
| Display objects (props, piles, fences, people) in a pause | cells updated in 0x81C770, freed in 0x811D50 | freed after 2.5 to 5 s without a mark; marks come with the game turn only | things in view go in bunches as soon as new cells come into view, and stay away until the next turn | no |
| Shadow casters per cascade | 0x8B68B0 | a cell wholly inside one cascade is left out of the later ones | straight line in the shadow ahead of the camera; cure `S7_SHADOW_CASTERS` | no |
| Ground mesh | see `REMASTER-GROUND.md` | 32 distance classes | hard; cure `S7_FINE_GROUND` | no |
| Clouds | shaders of Cloud | 50,000 to 100,000 | fade | no |

A fade over the border of the alpha test is no even fade: thin leaves go first and full ones all at the end.
These rows are constants in pixel and vertex programs and belong to the picture side.

Not looked at yet: mountains, particles, loading of textures and models.

## 5. Status

| Part | State |
|---|---|
| Interface | agreed with the picture side 2026-12-25 (module `native/on12_spatial_hook_dissolve.h`) |
| Trees, models (Ubisoft History) | run in the game with the picture side; up to 431 objects in transition at once at +400 %, limit 512 never reached. The film paths hardly contain a version change of a model, so the effect on models is not measured yet |
| Groups of far cells (Ubisoft History) | buffers of 4 and 8 MiB. Save 69: 11,476 of 44,346 trees were missing beyond 250 m; drawn there 82 % before, 98 % after; vanishing cards on the zoom path 1,873 pixels a step before, below 33 after |
| Large rocks beyond 350 m (Ubisoft History) | what a group has no kind for is drawn as a single rock, from 3 pixels on. Picture pairs on save 69: the rocks stay. Each far cell keeps a short list of its rocks. Main thread at +400 %, map 7: +0.15 ms with 1,180 such rocks (one run); GPU at most +0.04 ms. A rock changes its brightness a little when it goes into its group, at about 250 m depth: docs/REMASTER-MATERIALS.md, "One look at every distance" |
| Single rocks on their way into a group | the group has every rock in the shape for 373 m, so a rock with a finer shape changed at once when its cell went over at 350 m. From 310 m of true distance on a single rock now takes the shape its group will have and dissolves into it (or leaves, if the group has none for it). If the camera is faster than the change, the rest of the old shape dissolves above the group; on the way back the rock begins with the shape of its group. The shape comes from the engine's own choice, so it follows every step of the detail setting; tested for all six. Needs no new place in the engine and works in the three editions alike |
| Other ready-made groups | none. Only two places call the engine's builder of groups: trees and rocks. Trees and small plants are cards from 180 m at most, before their group at 250 m, and the group holds cards too |
| Cliffs, single rocks (Ubisoft History) | run in the game without errors. Adapters before 2026-12-25, 16:00 ended cliffs at 582 m by mistake: do not use them |
| Room in the lists | 32,768 places for models and for rocks. Save 69 and map 7 at +400 %: nothing left out |
| Shadows of single rocks | end at 8.25 times the engine's distance, at about 4 pixels. Over the last fifth of the way they get thinner in four steps; by distance, not in time, because so few pixels are not worth a memory of each rock. Longer shadows on map 7, +400 %: main thread +0.3 ms, GPU +0.02 ms |
| Shadows of trees | the engine ended them with the change from tree to card, at 180 m at most, so every wood lost its shadows in a ring. They dissolve now from 170 to 227 m, measured in space, before a cell of 32 m can become part of a ready-made group of cards (250 m to its middle), which casts none. Small plants lost theirs much earlier: the engine tests their end with 60 m added for the shadow (a shrub that stands to 83 m lost it at 58 m, at once). Now the shadow dissolves with its plant (0x94B103, 0x94BB77). Trunks and bare branches, so all of a dead tree, stayed whole to the end of the band and went at once, because the engine thins only leaves out; now the whole shadow dissolves. Only with the longest band of the engine (high quality). Map 7, zoom, +400 %: ground that changes 386 pixels a step before, 191 after |
| Vanishing models at 160 to 660 m | two causes. The larger one is the pause (row "Display objects"): the untouched adapter lost 1,173 of 1,695 models in view after one zoom out and back in a paused game; in the running game none stay away (2,315 in view, at most 8 moved on). It was seen only when the game was paused right after loading (1,359 of 1,695 missing; back 0.14 s after resuming); a pause after a few seconds of play lost none for good (10 of 1,695, people and carts that had moved). Cure `S7_KEEP_PROPS`: on the same path 0 of 2,323 missing, in the pause after loading and in a later one (at most 10 there, things that had moved). The other is the end by map cells; cured with the dissolve. Both built, tests green |
| Steam History | all parts built. Same path, switches off and on (dissolve, props, shadows of small things): map 7 at normal distance and at +400 %, map 12 at +400 %. No standing model lost; what differs is people and animals that moved, up to 35 pixels of rock edges at 216 to 268 m at normal distance (same places in Gold) and patches of at most 21 pixels. One small tree 170 m away is thinner than in the original, by the rule for the end of trees (section 2). Save 78, about 3,000 turns: turn checksums of the released adapter, of the new one with the switches unset and with them set are equal |
| Gold | all parts built. Same path and same maps as Steam: no standing model lost; people that moved (map 7 at +400 % 49 pixels, map 12 about 1,000), up to 41 pixels of rock edges at normal distance, single patches of 4 to 12 pixels. With `S7_FINE_GROUND` the outlines of ground and rock change, as they should. Save 78, about 3,000 turns: checksums equal as on Steam |

Switches: `S7_LOD_DISSOLVE=1`, `S7_KEEP_PROPS=1`, `S7_FINE_GROUND=1`, `S7_SHADOW_CASTERS=1`, `S7_ROCK_SHADING=1`; without them no site is changed. `S7_KEEP_PROPS` marks the objects
of the cells in view every half second while the turn stands still, with the engine's own function. It reads and
writes display objects only: no game state, no random number, nothing that is saved or sent.

Laboratory only: `S7_LOD_DISSOLVE_MS` (time of a change), `S7_LOD_LAB=1` (the lists of every frame in the shared memory
`WePlayLodRecord`: 4,584 frames in a row, running, paused and zooming, without a gap of one frame) and
`S7_LOD_LAB_CELLS=1` (map cells end as in the original).

Trees and rocks to 1,784 m instead of 1,016 m cost nothing that could be measured at +400 % in the widest view (main
thread 9.02 against 9.01 ms, GPU 1.77 against 1.76 ms).

Metres in the film tool are depth along the view, not distance: a rock that vanished at 350 m stood there as 250 m.

Films and picture pairs of a paused game need the same camera path, or pictures from before the first zoom out.

## 6. Two gates for every film

Counting changed pixels alone rewards missing things: the adapter without far cliffs looked best. So each film passes
two gates (`tools/remaster/lodfilm.py`):

1. `measure` and `pairs`: how much changes from step to step. `strips` shows the same places of the world over consecutive
   stops, with `--other` of two films. Look at them: a road that changes its colour in a ring counts few pixels and is seen at once.
2. `missing --film X --original Y`: the same stops with all switches off. A place counts when we show
   something farther away there (2 % and 0.6 m tolerance), or bare ground where the original shows an object. Without `--original` the film is
   compared with everything drawn (film with `--all`, laboratory switch in `WePlayLodRecord`: nearest version, no end).
   Objects must come to 0 apart from changes in progress. Ground, water and roads are listed apart: fine ground has
   another shape than the coarse tiles of the original.

Paths `gate` (zoom, 9 stops) and `horizon` (8 directions, view to the horizon). Counter-check: an adapter that removes
far cliffs shows 250,166 missing rock pixels on map 7. Each stop also records how full the engine's lists are.

### Results, 2026-12-25

Films, save 69 at normal detail and map 12 at +400 %: adapter c722636c. The other gates and the cost: adapter 712089e3, the same
but for four batch calls (0x8D77E9, 0x8D7AD9, 0x8F3BAA, 0x8F3927) that drew 8 and more equal models without their range.

Changing pixels a step, +400 % detail, all switches off and on, same camera path:

| Path | Off | On |
|---|---|---|
| Save 69, zoom | 5,312 | 1,612 (1,391 with 712089e3) |
| Save 69, far view | 1,169 | 225 |
| Map 7 (Storm over the Meadows), zoom | 4,166 | 817 |

Save 69 changes about 2,000 pixels a step with the camera standing still, so its zoom figure moves from run to run.

Second gate against the original, 17 stops each, everything on but the fine ground:

| Place | +400 % | normal detail |
|---|---|---|
| Map 7 | 73 pixels (two people) | 67 pixels (people or animals) |
| Save 69 | 14 pixels (one person at 237 m; 712089e3) | 0 (roads 97, not painted 37) |
| Map 12 (The Final Frontier) | 687 pixels (animals at another moment) | 1,030 pixels (mostly flying bats at another moment) |

With the fine ground on, 14,000 to 67,000 pixels count, nearly all of them feet of rocks: the fine ground has the true
height far away too and covers them, as it does near by in the original. No object is missing there.

Repeat on Ubisoft with the previous adapter f5b0ac1a, +400 %, all five switches on, 2026-12-26 (renderer built from the sources of the
release payload, 6de55cdf, plus the marker): map 12 counts 24,887 pixels, save 69 counts 17,244, by far the most of them feet of rocks. In the
picture pairs of the largest places nothing is gone. The gate without the fine ground was not repeated with this file.

Cost on map 12 at +400 %, three views, all on but the fine ground against off: main thread between -0.24 and +0.28 ms, GPU up
to +0.25 ms (view to the horizon, 5,930 against 3,551 models). That setting stayed below 8,192 models; the cost above
that is not measured.

### Final state before the release

Adapter e59886d2 (source 5410a502), all five switches, picture side 6de55cdf. Changing pixels a step, same camera path,
everything off and on:

| Path | Off | On |
|---|---|---|
| Save 69, +400 %, zoom | 4,986 | 405 |
| Save 69, +400 %, far view | 1,156 | 23 |
| Map 7, +400 %, zoom | 3,560 | 289 (128 of them the fire of a beacon) |
| Save 69, normal detail, zoom | 5,112 | 387 |
| Save 69, normal detail, far view | 1,120 | 14 |

By kind on the zoom path at +400 %, off and on (0: not among the twelve largest):

| Kind | Save 69 | Distance now | Map 7 | Distance now |
|---|---|---|---|---|
| distant trees vanish | 1,737 / 0 | - | 101 / 0 | - |
| ground, look | 1,052 / 61 | 40-204 m | 1,186 / 12 | 143-322 m |
| rocks and mountains, look | 909 / 39 | 219-331 m, fog | 940 / 0 | - |
| rocks and mountains vanish | 50 / 0 | - | 490 / 0 | - |
| models, look | 307 / 4 | 175-197 m | 0 / 0 | - |
| water, look | 281 / 0 | - | 299 / 25 | 108-132 m, waves |
| grass, look | 171 / 14 | 41-75 m | 0 / 13 | 87-98 m |
| distant trees, look | 132 / 79 | 175-221 m, fog | 0 / 1 | 227 m |
| leaves vanish (in transition) | 81 / 101 | 30-233 m | 35 / 32 | 155-255 m |
| distant trees appear (in transition) | 32 / 37 | 84-154 m | 0 / 11 | 142-189 m |
| roads, look | 0 / 0 | - | 41 / 36 | 164-200 m |
| small things, look | 0 / 25 | 62-78 m | 0 / 24 | 72-79 m |

The strips of the largest places were looked at in order of motion (save 69 at both details, map 7): no jump and no ring.
What changes is a dissolve in progress, a shadow that gets thinner, drifting fog, fire or waves. At normal detail a heap of
rocks at 217 m still ends, as in the original, but over several stops instead of at once.

Second gate, 17 stops each, against the same path with everything off:

| Place | All but the fine ground | With the fine ground |
|---|---|---|
| Map 12, +400 % | 131 pixels, all people or animals that had moved on | 19,568 |
| Save 69, normal detail | 55 pixels: grass, a person, 23 of one rock at 375 m at one stop; roads 98 | 17,703 |

So the figures of the last column come from the true shape of the ground alone (feet of rocks, edges of hills). At one place of
map 12, 831 m away, that shows bare ground where the coarse hill of the original lets rocks look out.

**Remaster Subtle**, map 7, zoom, 2026-12-26, adapter f5b0ac1a, payload w44: 237 pixels a step at +400 % (3,715 with the
switches off) and 319 at the default detail (3,382). All switches active, no errors. Second gate at +400 %, 29 stops, all but the fine ground: 201 pixels,
all people that had moved. Second gate at the default detail and cost with Subtle: not measured, waived by the owner 2026-12-26.

**Cost**, camera still, 1920x1080, +400 %, two starts each, three stops of the zoom; mean of the least value of each start:

| Place | Main thread, on against off | GPU, on against off |
|---|---|---|
| Map 7 | +0.7, +0.5, +0.4 ms (of 8.5 to 9.4; third stop: one start with everything on, and one of the two pairs with an adapter from the same day) | +1.5, +1.9, +2.8 ms (of 3.5) |
| Map 12 | +1.0, +0.6, +0.3 ms (of 7.7 to 10.0) | +1.6, +1.9, +2.5 ms (of 4.7) |
| Save 69 (large town) | **+1.9, +1.8, +1.6 ms** (of 7.9 to 9.0) | +1.4, +2.1, +2.8 ms (of 3.2) |
| Save 69, repeated 2026-12-26 | **+1.6, +1.6, +1.3 ms** (of 8.0 to 9.0) | +1.3, +1.8, +2.8 ms (of 3.1 to 3.4) |

The repeat used the release payload and adapter f5b0ac1a, starts off, on, on, off in one hold, no laboratory switches in the adapter. The first row of
save 69 may have been disturbed by a leftover script that kept one core busy that evening. While the camera zooms, save 69 costs
+2.5 to +2.7 ms on the main thread and +2.0 ms GPU; a frame takes 18.2 to 19.7 ms instead of 15.0 to 16.6 ms.

The aim of +1 ms on the main thread is met on maps 7 and 12 and missed on save 69. There the shadows of far rocks and
beyond the engine's distance are 0.5 to 0.9 ms of it (switched within one start).

## 7. Other editions

The parts are one source for all three editions; what differs stands in tables. An address without a place in the table of
its edition is an error when the adapter is built, and a changed byte at any place leaves the game original.

**Steam History.** The same engine source, built again: `native/steam_lod.h` holds 241 pairs of addresses and the bytes of
the 71 places that contain an address or a call out of the shifted range. All offsets in objects and all other guard bytes
are equal. Every address was found by its own bytes in the code of the Steam program, not by adding the shift; code
between 0x770906 and 0x9A0CD0 is indeed shifted by -0x230. The tests `lod_dissolve_hook_tests`, `ground_level_tests`,
`keep_props_tests` and `rock_shading_tests` run a second time on these addresses with the argument `steam`.

**Gold.** An older build by another compiler that hands over arguments in registers, but the rules, lists, limits and
constants are the same. `native/gold_lod.inc` translates the addresses and calls the engine's functions the way Gold does,
`native/gold_lod_sites.inc` holds the places, the hooks and the guards; `gold_lod_tests` checks each of them with chosen
registers. Differences:

- the level node lies 8 bytes further back: list of levels +a4, size +a8, end +b0; versions of the cells at +34;
- the choice of the ground is called from three places, and part of its table is written from registers;
- the room of the card groups is changed in the two numbers of the code instead of after the construction;
- the band of the tree shadows lies at +57058; the parts of a rock's material at +70, +48 and +38 instead of +60, +40, +34;
- the engine sorts the lists of models and rocks with aligned moves: own lists must begin at a multiple of 16 bytes;
- the limits of the map cells are read from the settings at two places, when the view is made (0x7A54ED) and when settings
  are applied, before every map (0x7AF367); both must be replaced, the last one counts. Until 2026-12-25 only the first
  was, and thin plants between 750 and 1000 m vanished at +400 %;
- 25 places that draw a batch of models instead of 13; the function comes in EAX, ECX or EDX, or from the mesh.

**Proof for each edition:** (1) all guards match on the unchanged program; (2) switch off: same picture; (3) the second gate
on map 7, save 69 or another town, and map 12; (4) `WePlayLodRecord` without a gap of one frame; (5) two copies in a match
with equal turn checksums, one with and one without the switches.

## 8. Everything the adapter writes in the engine, and why the simulation does not see it

Two proofs of different kinds: this list (what is written, from the disassembly) and the checksums below (what comes out).
All sites are guarded by their original bytes; without its switch none is changed. The addresses are those of Ubisoft History;
Steam and Gold have their own in `native/steam_lod.h`, `native/ground_level.inc` and `native/gold_lod.inc`.

**Code and constants** (written once at the start, before the game runs)

| Switch | Sites | What changes |
|---|---|---|
| `S7_LOD_DISSOLVE` | calls inside the collection and drawing of models, trees, rocks and cliffs (0x8D4EE6 to 0x8F3E45, 0x941F65 to 0x972200, 0x8B87DC, 0x8B880C, 0x8BDB88) | the renderer's own functions, called while a picture is made; the draw functions of trees at 0x94F0CF |
| | 0x8B48FC, 0x8B492E, 0x8B495F, 0x8B4991 | up to which ring of map cells the renderer looks for small things, people, trees, streets (Display.ini, Culling) |
| | 0x8D5456, 0x971564, 0x9715FA, 0x96F94C | room of the lists of models and rocks to draw |
| | 0x971412; 0x94B1C9 to 0x94C0A1; 0x94B103, 0x94BB77 | distance at which shadows of rocks and trees end |
| `S7_SHADOW_CASTERS` | 0x8B6C11, 0x8B6D4F, 0x8B6E8D, 0x8B6FCB, 0x8B729E | a mark per cell and frame, read by the shadow cascades only |
| `S7_FINE_GROUND` | 0x8B734F | choice of the ground grid to draw |
| `S7_ROCK_SHADING` | 0x9709A3, 0x970BE3, 0x970C12, 0x970E52 | shader of a rock mesh |
| `S7_KEEP_PROPS` | 0x81C881 | see the last row below |

**Data** (written while the game runs)

| What | Where | Who reads it |
|---|---|---|
| draw items: key, mesh, passes, range | lists of the renderer, made anew for every picture (models +0x3FC/+0x400, trees +8/+0x10, rocks +0x38/+0x3C, cliffs) | sorting and drawing |
| address of the list of models | renderer +0x400 | the same |
| size of the buffers for groups of trees and rocks | +0x52FFC and +0x5A278 of their renderers, once when they are made | making of the graphics buffers |
| table of 32 ground levels; level, detail, edge of a ground block | terrain renderer +0x10B44; block +4, +0x58, +0x27 | drawing of the ground. Heights for building, walking and picking come from the map |
| level in the sorting key and in shader constant c33.w | the material of a rock mesh, by the engine's own branch | drawing |
| time of last use of display objects (+0x28) | by the engine's own function, for cells in view while the turn stands still (`S7_KEEP_PROPS`) | the clean-up of display objects only |
| range of the running draw | memory of the host | the host's shaders |

The adapter writes no turn, player, settler, building, stock, path or map value, calls no random number of the game, sends
and saves nothing, and changes no speed or pause. The only code here that is not called from the making of a picture is the
mark of `S7_KEEP_PROPS`, called from the update of the display objects of a cell; it does nothing while turns go on.

**Checksums.** Every replay holds one checksum of the simulation per turn. Save 69 from turn 56,440, one copy, camera moving out
and back all the time, 100 to 210 turns a second, picture side of the last two runs before 6de55cdf:

| Run | Turns | Different from the first |
|---|---|---|
| everything off, normal detail | 6,026 | (the first) |
| all but rock shading, +400 % | 4,935 | 0 |
| all switches, +400 %, adapter before the last tree shadow changes | 5,403 | 0 |
| all switches, +400 %, final adapter, up to 989 objects dissolving at once | 5,519 | 0 |
| everything off, +400 %, final adapter | 5,649 | 0 |

So a loaded save gives the same turns again from run to run, and neither the switches nor the detail change them. Not shown by
this: commands of players during the runs and other maps. Steam and Gold: section 5.

**Copies with and without the switches in one match** (laboratory run `room-r1`, 2026-12-25): Ubisoft and Gold with On12 at Full, Steam on DXVK without the switches, one
computer player. 468 turns, 0 checksums different, one storehouse built by the host. That the switches were on follows from the launcher's code
and the laboratory's list of adapters, not from a log inside the game.

### Fixed after rc4.21-dev.1: the picture broke while the camera turned or zoomed (2026-12-26)

Dragging with the middle mouse button and the mouse wheel made the picture harsh and jagged, and frame generation stopped. The adapter's
dissolve draws an object with a thinned program. The motion assets do not know that program, so the driver refused the motion of the draw in the
depth pass, and one refused draw makes the whole frame invalid (`temporal_rejects.unbalanced`): no reconstruction, no remaster passes, no
interpolated frame. It happened in every frame in which an animated or swaying object dissolved.
Such a draw now has no motion of its own; the object moves with the camera while it dissolves (`DepthDrawDissolves`,
counter `automatic_dissolving_draws`). Consequence: a swaying tree or a machine has no sway or work motion for those moments.

| save 69, 1280x720, Full | refused frames |
| --- | --- |
| published host, drag 900 units | 173 of 166 camera frames |
| published host, dissolve off | 0 of 196 |
| new host, drag slow, fast, up and down, wheel in and out, wheel with drag; frame generation on and off (16 movements) | 0 of 1,736 |

The gates of section 6 move the camera through the game's script and did not look at this counter. A film of a camera movement must also show
`unbalanced` = 0. With frame generation on, single interpolated frames of a very fast zoom still smear at edges.

## 9. Open points (nothing is cured here any more before the release)

- **Rocks at 350 m** are cured (section 5) in the pinned adapters `04bc2496` / `666824e5`. Films of the
  zoom at the default detail: map 7 with Full 21 pixels of rock a step and 287 in all (before, with Subtle: 83 and 319; Full was not filmed
  before), save 69 with Full no change of a rock and 365 in all, mostly ground and drifting smoke. The film of map 7 used a build of the same
  source from another folder, whose hash differs.
- **One part of a rock tower on map 7 still vanishes at once**, about 410 m away, 235 pixels, at the default detail. The original does the
  same at the same step. The cause is not known. It is not the change from single rock to group: the lists of the group do not change there.
- Subtle uses the same switches as Full. It has neither the remodelled tree cards nor the ground shadows of far trees: trees
  change their shape more while they dissolve, and woods beyond 227 m stand without shadows.
- Main thread on a large town (save 69) at +400 %: +1.3 to +1.6 ms with the camera still and +2.5 to +2.7 ms while it moves, instead of +1 ms.
- Trees in ready-made groups (beyond 250 m to the middle of their cell) cast no shadow; shadows of trees dissolve before, from 170 m on.
- Buildings, bridges and huts end at 1,641 m. More than 8,192 models at once were not measured for cost.
- The films, costs and most checksums on Ubisoft are of the adapter before the merge (`e59886d2`). With the merged one (`f5b0ac1a`) were repeated: checksums on
  save 78 (about 3,000 turns, 0 different) and the second gate on map 7 at +400 % without fine ground. Not repeated: map 7 at normal distance, map 12, save 69, cost.
- Snow and most maps were not filmed. What can be said is "no jump seen on the filmed paths", not "nothing pops anywhere".
