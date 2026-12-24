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
host reports no failure and that FSR frames advance. Otherwise the run fails.
At the end it checks the regular exit, the profile and the DXVK `d3d9.dll`.

## Measures and verdicts

- **Flickering pixels**: brightness reverses direction by 3 grey levels or
  more each way, as in ON12-STATIC-VIEW-STABILITY.md. Lower is better.
- **GPU/CPU time**: running time of game plus worker process per game frame,
  from Windows counters. It counts work, also when the 60 FPS limit hides it.
- **Changed pixels, mean difference, structure change**: B against A. They say
  that an image is different, not that it is better. Look at the page for that.
- **Fine detail**: mean brightness step between neighbouring pixels. Noise
  raises it too.

A difference counts above the largest of: twice the difference of the two A
runs, a fixed floor, and a share of A (`MEASURES` in
`tools/remaster/bench_metrics.py`).

