# Remaster evidence bench

One command shows whether a change looks different, whether it is stable and
what it costs. It runs configuration A, configuration B and A once more, on
five fixed scenes of the test copy, and writes a local comparison page.

```
python tools/remaster/bench.py compare --holder <agent> --a "" --b "upscale=performance" --output <fresh name>
```

- The command takes the machine lease itself, once per run. Do **not** wrap it
  in `lease.py run`.
- Result: `<work>/remaster/bench/<name>/index.html` (slider, side by side,
  difference A/B, difference A/A, flicker map, all figures) and `result.json`.
  Both stay private: they contain game images.
- Exit code 0: nothing got worse than the noise allows. 1: something did.
  2: a run failed.
- `--expect same` also fails when any image changed. Use it for "effect off
  must equal the state before".
- `--scenes town water` limits the run while developing. A gate needs all five.

## Configurations

A comma separated list, or the path of a JSON file with the same names.
Unknown names are errors.

| Setting | Meaning |
|---|---|
| `payload=<folder>` | On12 payload folder; default is the qualified rc4.18 payload |
| `manifest_sha256=<hash>` | allows one development payload by the hash of its manifest, in this process only; every file is still checked against that manifest |
| `upscale=native\|quality\|performance` | FSR mode, default quality |
| `frame_generation=off\|on\|auto` | default off |
| `frame_limit=60` | as in the launcher |
| `command:<file>:<sequence key>=<n>` | writes a host switch file after the world is warm and waits until the live report confirms it |
| `env:<NAME>=<value>` | environment of the game process |
| `renderer=dxvk` | the game with DXVK as reference; takes no On12 setting |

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

One game start, one save (slot 69 of the test copy), one paused turn. Per scene:

| Step | Data |
|---|---|
| still view, 3 s | PresentMon frame times; GPU and CPU running time of game and worker; host timers; frames without FSR |
| still view | one lossless image, then 120 frames for the flicker measure |
| camera path, 120 steps | lossless frames around 35 % and 70 % of the path |
| camera path back and forth, 3 s | the same timing figures while moving |
| settlers scene only | 120 frames while the simulation runs on |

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

A difference counts above the largest of: 1.5 times the difference of the
two A runs, a fixed floor, and a share of A. The floors are in `MEASURES`
(`bench_metrics.py`) and, for image differences, per scene in `bench_scenes.py`.

## Noise figures

Largest difference between identical runs, On12 with FSR quality, 1920x1080,
60 FPS limit, 11 runs in 4 groups on 2026-12-24 (one development PC). Timings
leave out one group that ran beside builds of other agents.

| Measure | Town | Forest | Water | Far | Settlers | Counts above |
|---|---|---|---|---|---|---|
| Flickering pixels, % | 0.004 | 0.02 | 0.06 | 0.02 | 0.004 | 0.05 or 10 % of A |
| Difference of 2 s averages, grey levels | 0.40 | 1.45 | 0.82 | 0.25 | 0.21 | 0.7 / 2.5 / 1.4 / 0.4 / 0.35 |
| Changed pixels, still, % | 2.8 | 10.6 | 8.1 | 0.5 | 1.1 | 4 / 22 / 15 / 2.5 / 2.5 |
| Changed pixels, moving, % | 2.8 | 18.0 | 10.4 | 1.7 | 1.3 | as above |
| Structure change, still, 1 - SSIM | 0.020 | 0.091 | 0.083 | 0.003 | 0.006 | 0.03 / 0.17 / 0.14 / 0.008 / 0.012 |
| Fine detail, grey levels | 0.004 | 0.03 | 0.05 | 0.01 | 0.005 | 1 % of A |
| GPU time per frame, ms | 0.14 | 0.17 | 0.16 | 0.14 | 0.13 | 0.25 or 5 % of A |
| CPU time per frame, ms | 0.9 | 1.4 | 1.1 | 1.3 | 1.1 | 2 or 10 % of A |
| Frame time, ms | see below | 0.2 | 0.2 | 0.2 | 0.2 | 0.5 or 3 % of A |
| Frames without FSR | 0 | 0 | 0 | 0 | 0 | 0 still, 2 moving |

One 136 ms frame once moved the mean frame time of a 3 s capture by 0.8 ms.
Since then the outer 2 % of the frames on each side are left out of the mean;
the longest frame is listed on the page.

## What still varies

- Leaves, water, torches and drifting leaf particles run on real time, also in
  a paused game. That is all that remains in the difference A/A of the still
  views; ground, buildings and units are equal. Judge small image changes in
  Town, Far and Settlers. In Forest and Water use fine detail, flicker and the
  2 s average.
- The GPU lowers its clock at this small load, so GPU time per frame moves by
  about 0.15 ms between starts. The bench cannot show a cost below 0.25 ms.
  With `frame_limit=0` the clock is steadier, but that was not calibrated.
- Other programs. During each timing the bench measures the CPU and GPU time of
  the rest of the PC. Above 2 busy cores or 30 % GPU it measures again, at most
  three times, and then names the scene as disturbed.
- The settlers in motion after the pause: 22 % of the pixels reverse, plus or
  minus 6. This measure only shows gross faults.

## Limits

- No battle: none of the saves of the test copy holds one. "Settlers, near" is
  the closest view with units. The save slots of the copy are never written.
- One map, one season, one resolution, one GPU.
- Frame generation: the image capture sees displayed frames, generated ones
  included. That path is implemented but was not calibrated.
- The bench proves "different", "steady" and "costs". Whether it looks better
  remains a decision by eye on the page.
- `renderer=dxvk` runs without a frame limit and without FSR. Its frame times
  cannot be compared with a limited run; GPU and CPU time per frame can.
- One comparison needs three game starts, about 7 minutes of machine time.
  Waiting for the lease comes on top; the result lists both.

## Files

`bench.py` command, `bench_session.py` game start and camera, `bench_scenes.py`
poses and image limits, `bench_capture.cpp/.py` window capture (compiled on
first use with the Visual Studio Build Tools), `bench_metrics.py` figures and
verdict, `bench_page.py` page. Tests:
`cd tools/remaster && python -m unittest test_bench test_bench_metrics`.
