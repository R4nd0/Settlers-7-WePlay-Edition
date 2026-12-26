# Remaster evidence bench

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md).

One command shows whether a change looks different, whether it is stable and
what it costs. It starts the test copy once, switches between configuration A
and B in the same world and pose, scene by scene, and writes a local
comparison page.

```
python tools/remaster/bench.py --holder <agent> --b "command:<file>:<key>=1" --scenes town water --output <fresh name>
```

- The command takes the machine lease itself and frees it before it evaluates.
  Do **not** wrap it in `lease.py run`.
- Result: `<work>/remaster/bench/<name>/index.html` (slider, side by side,
  difference, flicker map, all figures) and `result.json`. Both stay private:
  they contain game images.
- Exit code 0: nothing got worse than the noise allows. 1: something did.
  2: a run failed.
- `--expect same` also fails when any image changed. Use it for "effect off
  must equal the state before".
- `--scenes`: name the two or three scenes the change can affect (`town`,
  `forest`, `water`, `far`, `units`). Default: town, water, far.
- `--full`: all scenes, also timing of the still view, A repeated in the same
  start. Once per wave. Above the lease budget: estimated 210 s.
- `repeat_advised` in the output lists cost and flicker figures close to their
  limit. Repeat only for those.

## Time

Measured on 2026-12-24, three scenes, one start:

| Phase | Seconds |
|---|---|
| Game start to main menu, with checks of the copy | 13 - 16 |
| Load the save, pause, warm scene | 21 |
| One scene, A and B | 20 - 21 |
| Regular quit, renderer restored | 7 |
| **Lease held** | **106** |
| Evaluation and page, after the lease | 5 |
| **Total without waiting for the lease** | **112** |

One scene alone holds the lease about 60 s; with a second start 2 x 51 s. The former three starts took 430 s.

## Configurations

A comma separated list, or the path of a JSON file with the same names.
Unknown names are errors.

| Setting | Switched | Meaning |
|---|---|---|
| `command:<file>:<sequence key>=<n>` | at run time | host switch file with one value; the bench waits until the live report confirms its sequence |
| `frame_generation=off\|on\|auto` | at run time | default off |
| `frame_limit=60` | at run time | only if the payload has its own limiter, otherwise a second start |
| `upscale=native\|quality\|performance` | second start | FSR mode, default quality; the host fixes the render size at the start |
| `payload=<folder>` | second start | On12 payload folder; default is the qualified rc4.18 payload |
| `manifest_sha256=<hash>` | second start | allows one development payload by the hash of its manifest, in this process only; every file is still checked against that manifest |
| `env:<NAME>=<value>` | second start | environment of the game process |
| `renderer=dxvk` | second start | the game with DXVK as reference; takes no On12 setting |

"Second start" means: if A and B differ there, each gets its own start and its
own lease of about 41 s plus 10 s per scene. Put the same payload on both
sides to test a new build with its effect off and on in one start.

If only one side names a switch file, the other side gets the shipped value
(`SHIPPED` in `bench.py`). For a new file name the value on both sides.

A new remaster pass needs no change here: give its switch as `command:` or
`env:`. Every `<name>_ticks` counter in the live report appears on the page as
`<name>_ms` per game frame.

## Camera control

Confirmed in the game by images; use it for other tools too.

1. Start with `local_connect_probe=True`, wait for the main menu
   (`state.currentMode == 1 and focalizer.created == true`), then call
   `state.restartWithSaveGame(slot)`. Wait for `world_open()` of
   `s7_fg_cadence.py`.
2. The game calls the Lua function `camera.update()` once per frame. Replace
   it by a function that calls `GUI.SetCamPos(x, y, z)` and
   `GUI.SetCamLookAt(x, y, z)`. The pose is then exact in every frame, with no
   easing, no zoom limit and no mouse input. A path is one fixed step per game
   frame, so it shows the same poses at any frame rate.
3. Undefined globals raise an error in this Lua state. Keep own data in an
   existing table (`camera.bench`). It ends with the world.
4. The same per-frame function pauses the game at one fixed simulation turn
   (`Game.GetCurrentTurn()`, `Game.PauseGame()`). All units then stand at the
   same place in every run.
5. Hide the interface with `ui.hide(desktop[...])` for `frame`,
   `overlayFrame`, `secondLayerFrame`, `cutsceneFrame` and
   `formHandlingFrame`, and hide `game.pause.frame`. The user's mouse otherwise
   opens hover boxes in the image. Never hide `desktop.page`: it holds the game
   view, and the host then rejects every frame.

6. The On12 host freezes the FSR jitter while the camera stands
   (ON12-STATIC-VIEW-STABILITY.md). The same pose therefore gives 18 slightly
   different still images, shifted by a few hundredths of a pixel, depending on
   the number of camera steps before it. In the game this changed up to 26 % of
   the pixels in the far view between two identical runs. `Session.settle()`
   approaches a pose with as many steps as needed to end at the same phase.
   Compare still images of On12 only this way.
7. Load one world per start. The third world in one session showed the old
   loading picture for ever while the game went on (scene target table full,
   host failure 406). `world_open()` does not see this; also check `failure`
   and `reconstruction_applied` in the live report (`Session.verify()`).

The source is `CAMERA` in `tools/remaster/bench_session.py`.

## What one run does

One game start, one save (slot 69 of the test copy), one paused turn. Per
scene and configuration:

| Step | Data |
|---|---|
| stand still at the pose, same jitter phase | - |
| 120 frames of the still view | flicker, 2 s average, one lossless image |
| camera path, 120 steps | lossless frames around 35 % and 70 % of the path |
| path back and forth, 3 s | PresentMon frame times; GPU and CPU running time of game and worker; host timers; frames without FSR |

The first scene runs A then B, the next B then A, and so on. That saves
switches and cancels slow drift.

Timing and image capture never run at the same time. Capture uses
Windows.Graphics.Capture on the game window, so the window may be covered.
Images are taken after scaling and FSR, as the player sees them.

Before and after every scene the bench checks that the world is open, that the
host reports no failure and that FSR frames advance. The captured image must
follow the camera path, so a loading picture can never pass as a scene.
Otherwise the run fails.
At the end it checks the regular exit, the profile and the DXVK `d3d9.dll`.

## Measures and verdicts

- **Flickering pixels**: brightness reverses direction by 3 grey levels or
  more each way, as in ON12-STATIC-VIEW-STABILITY.md. Lower is better.
- **GPU/CPU time**: running time of game plus worker process per game frame,
  from Windows counters. It counts work, also when the 60 FPS limit hides it.
- **Difference of 2 s averages**: B against A, brightness averaged over the
  flicker capture. Moving leaves and water mostly cancel out.
- **Changed pixels, mean difference, structure change**: B against A. They say
  that an image is different, not that it is better. Look at the page for that.
- **Fine detail**: mean brightness step between neighbouring pixels. Noise
  raises it too.

A difference counts above the largest of: 1.5 times the stored noise
(`bench_noise.json`, per scene), a fixed floor, and a share of A (`MEASURES` in
`bench_metrics.py`). `--full` also uses the difference of its two A passes.

## Noise figures

Largest difference between identical runs on 2026-12-24 (`bench_noise.json`):
10 runs with separate starts in 4 groups, and one A/A pair within one start.
On12 with FSR quality, 1920x1080, 60 FPS limit, one development PC. Timings
leave out one group that ran beside builds of other agents. A verdict needs 1.5
times these values, and at least the floor.

| Measure | Town | Forest | Water | Far | Settlers | Floor |
|---|---|---|---|---|---|---|
| Flickering pixels, % | 0.004 | 0.020 | 0.213 | 0.021 | 0.004 | 0.05; 10 % of A |
| Difference of 2 s averages, grey levels | 0.40 | 1.45 | 1.37 | 0.31 | 0.21 | 0.1 |
| Changed pixels, still, % | 2.8 | 10.6 | 8.9 | 0.5 | 1.1 | 0.2 |
| Changed pixels, moving, % | 2.8 | 18.0 | 11.2 | 1.7 | 1.3 | 0.2 |
| Structure change, still, 1 - SSIM | 0.020 | 0.091 | 0.089 | 0.004 | 0.006 | 0.002 |
| Fine detail, grey levels | 0.005 | 0.030 | 0.052 | 0.009 | 0.005 | 0.05; 1 % of A |
| GPU time per frame, moving, ms | 0.11 | 0.17 | 0.08 | 0.10 | 0.04 | 0.25; 5 % of A |
| CPU time per frame, moving, ms | 1.1 | 1.4 | 1.3 | 0.7 | 1.1 | 2; 10 % of A |
| Frame time, moving, ms | 0.22 | 0.18 | 0.14 | 0.12 | 0.21 | 0.5; 3 % of A |
| Frame time p95, moving, ms | 1.2 | 0.5 | 0.5 | 1.1 | 1.6 | 2; 10 % of A |
| Frames without FSR, moving | 0 | 0 | 0 | 0 | 0 | 2 |

The A/A pair within one start was judged against the older figures and failed
one of its 45 measures: the 2 s average of Water, 1.37 against a limit of 1.23.
Its values are now part of the table. No later identical run has tested the
new limits.

One 136 ms frame once moved the mean frame time of a 3 s capture by 0.8 ms.
Since then the outer 2 % of the frames on each side are left out of the mean;
the longest frame is listed on the page.

## What still varies

- Leaves, water, torches and drifting leaf particles run on real time, also in
  a paused game. That is all that remains in the difference A/A of the still
  views; ground, buildings and units are equal. Judge small image changes in
  Town, Far and Settlers. In Forest and Water use fine detail, flicker and the
  2 s average.
- GPU time per frame moves by about 0.15 ms between starts, probably because
  the GPU clock changes at this small load. The bench cannot show a cost below
  0.25 ms per frame.
- Other programs. During each timing the bench measures the CPU and GPU time of
  the rest of the PC. Above 2 busy cores or 30 % GPU it measures once more and then
  names the scene as disturbed.
- The settlers in motion after the pause (`--full`): 22 % of the pixels reverse, plus or
  minus 6. This measure only shows gross faults.

## Objects that vanish while the world is paused

On save 69, walls, a tent, a house and units (about 300 draws of the depth and colour
passes) can be missing after a camera move in the **paused** world. This is the game's own
behaviour, not the host and not a replacement. Observed in the game on 2026-12-24, camera
between the start and end of the `water` path:

| Question | Result |
|---|---|
| Are the draws lost in the host? | No. The game does not submit them: 6411 against 5950 draw calls, counted at the hook's entry before any host logic. They are missing from the depth, colour and shadow passes alike |
| An occlusion query that On12 answers differently? | No. The game only uses event queries, and all of them were answered |
| Only with On12? | No. The same objects vanish with DXVK, without host and D3D9On12, paused, limited to 60 and to 30 FPS (1 of 10 checks each). Unlimited DXVK (168 FPS) did not show it in 28 paused checks. On12 shows it far more often, usually after the first move |
| Does it come back? | Every time after a visit to the `town` view. After a visit to `far` only sometimes |
| Does a player see it? | Not while the world runs: after resuming, the objects were back at the first look (below 0.2 s), and 34 checks after jumps and paths in two starts of the running world showed no loss. It needs a paused world and a moved camera |

Which condition in the game skips the objects is not known; that On12 triggers it more
often is observed, not explained. For the bench it means: a picture B can miss objects that
A has. **Bench `town` first** (`town water far`), never `water` alone, and compare the walls
before blaming a change.

## Limits

- No battle: none of the saves of the test copy holds one. "Settlers, near" is
  the closest view with units. The save slots of the copy are never written.
- One map, one season, one resolution, one GPU.
- Frame generation: switching it on at run time works, but the stored noise is
  for "off". With it the game presents through the worker, so there is no game
  frame time; displayed frames are in the details.
- `renderer=dxvk` is **open**. The start works, and water and animation were
  right in a check with the launcher's DXVK setting, but no full comparison has
  run since. It has no frame limit and no FSR.
- **Which card DXVK used.** DXVK 3.1.1 gives display number i its card number i
  and does not look at the cable. With two cards in the PC a start without a
  filter could therefore run on the integrated chip. The bench now takes the launcher's
  choice (`strongest_card.py`: discrete first, then most memory) and writes the
  cards found and the one used into `card` of `session.json`; for On12 it notes the card
  of the display the window opens on. The "168 FPS" of unlimited DXVK above
  (2026-12-24) was measured without recording the card. Every readable DXVK log from
  2026-12-22 16:07 to 2026-12-23 22:30 names the RX 9070 XT alone, and the driver of the
  integrated chip was installed again on 2026-12-25 00:10, so it was most likely the
  RX 9070 XT, but this is **not proven**. It is the only DXVK speed in the `REMASTER*.md` documents;
  the On12 figures do not depend on DXVK.
- `--full` has not run in the game yet.
- The bench proves "different", "steady" and "costs". Whether it looks better
  remains a decision by eye on the page.

## LOD film

`tools/remaster/lodfilm.py` finds what pops while the camera moves. It takes a paused world along a fixed path
(`pan`, `zoom`, `turn`, `far`), about one stop a second, projects each picture into the next by depth and
reports what changed although nothing hides it: by class, by kind (appear, vanish, look) and by distance.

1. `payload` adds the class marker to a built payload; the game draws it instead of the product payload.
2. `film` takes the pictures. `--detail 5` is +400 %, `--quality 3` High with ultra shadows, `--map` a
   campaign map, `--shadow` the soft cascade borders.
3. `measure` writes `measure.json`, `patches-<path>.json` and the worst pair as a picture.
4. `pairs` puts the largest patches side by side, before and after: look at them before naming a cause.

Limits: the first step is a standing camera and gives the noise. Mist and smoke drift in a paused world and count as
`ground, look`, at changing steps; water shows its reflection. Shadows have no class of their own; they
count to the surface they lie on. Stops are far apart, so the film counts changes and says nothing about how
long a dissolve takes. The mouse is kept away from models, because the game brightens the one under it.

## Files

`bench.py` command, `bench_session.py` game start and camera, `bench_scenes.py`
poses, `bench_noise.json` stored noise, `bench_capture.cpp/.py` window capture (compiled on
first use with the Visual Studio Build Tools), `bench_metrics.py` figures and
verdict, `bench_page.py` page. Tests:
`cd tools/remaster && python -m unittest test_bench test_bench_metrics`.
