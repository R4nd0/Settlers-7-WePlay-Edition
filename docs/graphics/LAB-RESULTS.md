# Graphics labs: what was tried and what came of it

Experiments with the Direct3D 9 picture between October and December 2026, before and beside the Direct3D 12 remaster.
Read this before trying one of these ideas again. How the renderer works: [ENGINE.md](ENGINE.md).
What is shipped: [DX9-LOOKS.md](DX9-LOOKS.md).

## Verdicts

| Experiment | Result | State |
|---|---|---|
| Supersampling 1.5x / 2x | works on all three editions, steadier edges | not released; FSR in On12 took its place |
| Interface rotation above 3276 pixels | cause found, streaks gone | **shipped** |
| Depth bias of the shadow maps | hatching gone | **shipped** (four steps) |
| Longer detail and shadow distance, 4096/8192 maps | visible, render only | **shipped** |
| Global mip bias -1.0 | flicker at walls and plants | dropped |
| Soft edge of far cascades on large maps | softer, no cure for flicker | shipped |
| Shadow filter 1.75 texels on a 2048 map | no gain at normal view | dropped |
| River: depth, reflection, highlights | visible, chosen by the owner | not released; `REMASTER-WATER` |
| River: only constants c68/c69 | hardly visible | dropped |
| Leaves: narrower backlight | no effect in the tested view | dropped |
| Leaves: hemisphere light | at most slightly darker | dropped |
| Leaves: wrapped sunlight ("Blatt B") | clearly lighter sides, can look flat | chosen, not released; `REMASTER-FOLIAGE` |
| Terrain: detail kept farther away | no convincing gain | dropped; `REMASTER-GROUND`, `REMASTER-MATERIALS` |
| Terrain: larger detail pattern | no convincing gain | dropped |
| The game's ambient occlusion stronger by 1.25 | very subtle | dropped; the remaster has its own light |
| Cinematic ReShade look | owner withdrew his approval | optional, off |
| Direct3D 11 through dgVoodoo2 | out of address space on every map | dropped |
| dxwrapper with D3D9On12 | rivers black at first, cause found | base of On12 |
| More than four processor cores | no benefit at 60 pictures per second | dropped |

The common lesson: the game's own shaders have little room. Changing a constant is seldom visible; new surfaces, light and
water needed the passes of the remaster.

## Rules for a fair comparison

1. Take pictures as off, on, off (better: off, on, off, on). The two "off" pictures show how much changes by itself.
   Wind, animation and the sun change more than most effects.
2. Keep save, camera, sun, exposure, window size, render size and all other settings equal. Read camera and light from the
   river constants of the same frame.
3. Use close and equal frame distances.
4. A counter that says "applied" does not show a visible gain. Judge at normal zoom, whole picture, without enlarging.
5. A picture belongs to a setting only if the world was drawn after the change. Pause can repeat an old picture.
6. Reading back a picture stops the graphics card. Never measure speed in the same interval.
7. Keep the mouse away from buildings. In the background the game drops to about 5 pictures per second, so keep it in front.
8. Back up the shared profile first. All copies on one PC share the Documents folder: a test once overwrote the campaign
   autosave, and it could not be recovered.
9. If a memory limit ends a run, or the exit fails, say so. It is not a normal exit.

## The lab for native shaders

For a separate, backed-up test copy. It needs an own build of the lab module and files generated from the player's archives.

```powershell
pwsh -File native/supersampling_build.ps1 -OutputDirectory work/<new>
python -B -m tools.supersampling.plan --width 2560 --height 1440 --scale 1.5
python -B -m tools.supersampling.probe --probe <probe.exe> --dxvk <d3d9.dll> --output work/<new>
python -B -m tools.graphics_lab.game --bundle <copy> --output work/<case> --hook <dll> --width 3840 --height 2160 --output-width 1920 --output-height 1080 …
python -B -m tools.graphics_lab.recover <case>
```

`plan` only calculates sizes; `probe` checks the filter on the graphics card without the game; `recover` restores the files after a crash.

- `--shader-profile water|vegetation|terrain|shadow|ambient|all` with `--shader-overlay` gives a small selector in the game
  (Ctrl+Shift+F9). In profile `all` the tabs keep their choices together. The last choice is saved in the case folder.
- `tools/graphics_lab/quick_compare.py --case --dll --output --profile leaf-palette|water-palette` takes the pictures of all
  variants with "off" between them.
- `tools/graphics_lab/pacing.py` measures picture intervals of a running case with PresentMon and refuses an interval in which a
  picture was read back or a setting changed.
- `tools/graphics_lab/qualification.py <manifest> --output <report>` collects the evidence of a case. It never declares a look or a
  release good; people do that.
- `tools/graphics_lab/crash_watch.py`: see [CRASH-WATCH.md](../../tools/graphics_lab/CRASH-WATCH.md).
- The two baseline options (`--baseline-crash-watch`, `--baseline-metric-profile`) run without the graphics module, to see
  whether a fault is there without it. The second sets two software breakpoints around a performance-counter destructor on
  Steam and records at most three pairs. It changes timing, so it is no speed test.

## Supersampling

Goal: draw larger, show smaller, without changing the desktop. The mechanics are in
[ENGINE.md](ENGINE.md#drawing-larger-than-the-window).

- All three editions drew 1920x1080 and showed 1280x720 (memory peaks 1,948 / 2,032 / 2,025 MiB). Ubisoft and Steam also drew
  3840x2160 for 1920x1080.
- The filtered picture matches the expected colours to 0.5 of 255. The direct way was wrong by up to 127.5 at 2x and 159.19 at 1.5x.
- With the material changes on, the interval was 16.674 ms against 16.654 ms (both limited to 60).
- A higher render size also raises the game's detail distance, so a comparison mixes two effects. Record the detail scale.
- Costs: 2.25 or 4 times the pixels. On large screens the limit of 3840x2160 leaves no room.
- Open: change of resolution during a game, other graphics cards, endurance. No work is planned; On12 has FSR.

## Black streaks on the ground

Solved: rotation numbers of the interface overflow ([ENGINE.md](ENGINE.md#interface-rotation-at-large-widths)).

What did *not* help, and what the search taught:

- Clutter off, shadows off, other filters: the streaks stayed.
- They were already in the large picture, so the reduction was not the cause.
- Only the exact order of draws gave the answer: read back the area before and after each draw until the streak appears. It was an
  interface draw, not terrain or shadow.
- A prepared diagnostic that made blob shadows neutral was not needed. Blob shadows were never seen in the observed draws.

### Draw trace tool

```powershell
python -B -m tools.graphics_lab.draw_trace --case <case> --dll <dll> --sequence N
python -B -m tools.graphics_lab.draw_trace --case <case> --dll <dll> --sequence N+1 --first-draw D --draw-count 8 --target 3840 2160 --roi X Y W H
```

The first call lists one frame (at most 32,768 rows). The second compares an area of at most 256x256 pixels around at most eight draws.
`Clear`, `StretchRect` and uploads are not listed. Draws through `DrawPrimitiveUP` and `DrawIndexedPrimitiveUP` (method slots 83 and
84) are listed too; using them does not make a draw an interface draw. The read-only observer takes only the first matching
draw per frame and shader pair, so it cannot tell the cascades apart.

## Camera orbit

`native/camera_orbit_diagnostic.*` turns the camera once by 135 degrees in 1 to 600 frames, for equal moving pictures. Ubisoft
History only (addresses in [ENGINE.md](ENGINE.md#reading-the-camera-and-the-light)). It was tested with fixtures, **never in the game**.
Reason for it: camera keys are held keys, so scripted key events do not give the same path twice.

## Leaf shading

The trees look dark from the lit side as well. Four attempts on the leaf card shader:

| Attempt | Formula | Result |
|---|---|---|
| Backlight to the second power instead of the fourth | vertex program, 3828 bytes `119352b9def2ba290c8a5bc99b18b77cf4730461e97d0fbf677fba104e1e472a` | no change: the test view had the sun behind the camera (angle product about -0.792), where this light is zero |
| Hemisphere | sky light `0.5+0.5*saturate(z)`, 3852 bytes `ffb6d89661e9ae8a9d75ba3d322a318996d07d1dbb81281fefdb4b8df2f277f7` | can only darken; barely visible |
| Palette A | `saturate(0.8d + 0.2)` | weak |
| Palette B, same as "wrapped" | `saturate((d + 0.5)/1.5)`, 1372 bytes `284d5c84ee6700039ee818fe7f063b2b90536beac45e261a5b3e0cf8a6d1746a` | lighter sides, groups easier to tell apart; can flatten crowns. **Chosen.** |
| Palette C | `saturate((4d + 3)/7)` | strongest, flattest |

- `d` is normal times sun direction. The saturation must be removed from the product first; wrapping a number that is already
  clipped lights every back side.
- Speed, Ubisoft, 4K to 1080p, off / on / off: 32.411 / 35.425 / 32.012 ms. So about 3.2 ms more, one series, no approval of the cost.
- Before a leaf test, check where the sun is relative to the camera.

## Terrain

- Near detail stays to 8,000 to 12,800 units instead of 2,000 to 3,200: no convincing gain at normal zoom.
- The same with the detail pattern at twice the size (relief to 12,000 to 18,000, parallax 8,000 to 12,800): also none.
- Larger normal strength must keep the length of X and Y below 0.99, or the third component breaks.
- Vertex and pixel program of a terrain pass must be changed as a pair; the vertex program holds the distances.

Hashes of the farther-detail programs (still used as fixtures): bump VS `46a8dd89646f84cb761f832f47739f3d0c4fe5494688b3104b56c43fac8d3f07`,
parallax VS `d985366573816225b04473b762fd6f899241849185274347f513c1f4cf7de6c6`, bump PS
`c2ae22a6739e071774edd071870e6dc8fd058b5bf6eec6490bc1a4603fea2fa3`, parallax PS
`d0d082bbb9b8d2de1388b790165bcebc5fda571d88895db3e8b36004bf2e52fa`.

## Ambient occlusion

The strength (PS c81.x) was raised by 1.25, with a ceiling of 1.0 (A) or 1.25 (B). The game itself already used 1.036 in the test view,
so A refused to act and B went to 1.25. The difference was very subtle. Dropped. If the remaster's own occlusion is on, the game's must
be off, or corners darken twice.

## Shadow detail

- **Filter on the 2048 map.** Sampling step 1.75/2048 instead of 1/2048: mean difference on to off 2.168, off to off 2.307. The effect is
  smaller than the natural change.
- **Wider step for 4096 and 8192 maps (1.25).** Written as a rule in `native/shadow_detail_candidate.h`, never run.
- **Next idea if needed:** first observe the later cascades of a frame. The tool sees only the first.
- Measured successes are in [ENGINE.md](ENGINE.md#shadow-maps).

`tools/shadow_detail/compare.py control.json candidate.json --output report.json` measures flicker in a still area. Each manifest
(schema 1) names the conditions, the one changed setting, the area and 3 to 300 uncompressed 24 or 32 bit BMP files with hash,
time, game turn, sun angles and exposure. Limits between both series: 0.05 s, 0.1 degrees, 0.001 exposure, same turns. It reports mean step, range
and reversals above five levels, and no verdict. Bounds: 65,536 pixels per area, two million in all.
`tools/shadow_detail/profile_guard.py` backs up saves and options and reports changes; it never overwrites a newer save.

## Processor cores

Ryzen 7 9800X3D, DXVK 3.1.1, 60 pictures per second, 1920x1080, city on Schlacht um Tanholm, 45 seconds each (2026-10-30):

| Physical cores | Update loop | p95 | Longest | Processor use (cores) |
|---|---:|---:|---:|---:|
| 2 | 59.998 Hz | 16.837 ms | 33.756 ms | 1.069 |
| 4 | 59.999 Hz | 16.945 ms | 19.706 ms | 1.260 |
| 8 | 59.999 Hz | 17.690 ms | 19.576 ms | 1.674 |
| 2, repeated | 60.000 Hz | 17.144 ms | 19.575 ms | 1.032 |

- More cores gave nothing under the limit. This does not say anything about a very large late game; that was not measured.
- The affinity patch itself changed nothing (63.6 pictures per second with and without). One first run had a single gap of 691 ms with only 3.7 ms
  of graphics work, so it was on the processor side; it never came back in the comparison.
- The product uses up to four cores (decision of 2026-11-17). The selection was checked with a test program of our own, without a claim of more speed.

## Performance diagnostics

`tools/installer/observe_game.py` reads a running test copy without changing it: threads, processor time, memory, file access.

```powershell
python -B tools/installer/observe_game.py --bundle <copy> --pid <pid> --seconds 30 --interval 1 --output work/<new> [--presentmon <PresentMon-2.6.0-x64.exe>] --quiet
```

It accepts only adapter builds whose memory map it knows (`ADAPTERS` in the file), so a new adapter needs its own entry.

How to read the numbers:

- `FrameTime` of PresentMon is the interval in which the game makes pictures, not what the screen shows. A gap includes waiting.
- With lost events, an overflow or a missing file there is **no** valid rate. Missing pictures are not zero.
- File access counts include the Windows cache. They are not disk reads.
- The simulation runs on its own clock. A smooth picture does not show that turns advance, and the reverse.
- Do not list the game's logistics tasks often: that work grows with the size of the city.
- Memory is only observed. No tool may refuse or stop a run because of free memory.
- The picture limit hides the reserve. Compare graphics busy time, not pictures per second, while the limit is on.

The network pump was excluded as a cause of stutter (longest call 989 microseconds in 4,158 calls). The desyncs reported in October 2026 were not
caused by the graphics options: turn checksums are equal with them on and off.

## Crash when leaving a world

Several lab runs ended with `C0000005` on the way to the menu (Ubisoft offset `935AB0`, Steam `9350E0`, `mov [edx+30h],eax` with
`edx` = 0). It happened with and without the graphics module, so the graphics were not the cause. The later analysis found the engine's
object registry freeing objects that are parts of arrays. The guard is `FreeRegisteredObject` in `native/offline_bootstrap.cpp`.

## Still open

- Interface rotation: proof in the game exists for Ubisoft History with DXVK only.
- Depth bias in Gold: static and fixture checks only.
- Casters in every cascade (`S7_SHADOW_CASTERS`): the graphics time was never measured.
- Costs on other graphics cards than the Radeon RX 9070 XT.
- Gold: ReShade Maximum with the interface; first start with SMAA that once hung.
