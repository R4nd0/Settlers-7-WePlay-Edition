# Level of detail without a visible change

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
- An object that was not in the list in the frame before (outside the picture, new) starts whole with its version.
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
| Decals on the ground | shaders of Decal | 23,000 to 25,000 | blended fade | no |
| Fine ground detail | shaders of Terrain | 2,000-3,200, 10,000-18,000, 15,000-19,200 | fade | no |
| Trees of far map cells | 0x94AAA0 (distance 25,000), groups built in 0x94C220 and 0x984A50 | one buffer of 1 MiB for the map, evenly divided over the blocks of 4 x 4 cells; the rest of a block's trees is left out | hard, the whole cell at once: the wave at 250 m | no |
| Rocks of far map cells | 0x971670 (35,000), same builder | buffer of 2 MiB, 28 bytes each | the same | no |
| Cliffs | choice at 0x96E90D | as models | hard | yes |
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
| Cliffs, single rocks (Ubisoft History) | built, synthetic tests green; one start in the game without errors, effect not measured yet |
| Vanishing models at 160 to 660 m | open. Leaving in time did not change them (film: 66 and 65 pixels a step). They stand in the model list or belong to another list; being traced |
| Steam History, Gold | not mapped: the switch leaves the game original there |

Switch: `S7_LOD_DISSOLVE=1`; without it no site is changed.
