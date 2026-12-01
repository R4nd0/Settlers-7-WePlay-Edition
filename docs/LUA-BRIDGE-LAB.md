# Laboratory Lua bridge: drive S7 without mouse input

Lab clients can be operated and inspected from scripts instead of computer
control. `WePlayLuaBridgeLab.dll` runs Lua chunks inside the game's own UI
state and answers through files in the case directory. Lab copies of
Ubisoft History 1.12.1395, Steam History (decoded image) and Gold 1.12.1396;
never production. The DLL selects a per-edition profile from the image's PE
time stamp and size; every address it uses is guarded by original bytes:

| Edition | PeekMessageW slot | Main-loop return | Application | LocalState / reload |
|---|---|---|---|---|
| Ubisoft History | `105156C` | `EC7577` | `[13789A4]` | `+1B8` / `+1C0` |
| Steam History | `104F5A4` | `EC6C67` | `[1375A94]` | `+1B8` / `+1C0` |
| Gold | `EBF940` | `40D412`, `40D442` | `[10F8310]` | `+1BC` / `+1C4` |

Steam's sites were located in the decoded image of an owned lab client; its
LuaJIT prologues are byte-identical to Ubisoft's. Saves, `state.restartWithSaveGame`
and `system.exitApi()` work the same in all three editions (verified in game).

## How it works

- `tools/graphics_lab/s7_lua_bridge.py` loads the DLL into the case's recorded
  client (PID, creation time, path and SHA-256 are checked) through a small
  remote x86 stub that uses the executable's own `LoadLibraryW` and
  `GetProcAddress` imports (`1051218`, `1051194`).
- The DLL checks the image base and the original bytes of `lua_load`,
  `lua_pcall`, `lua_settop`, the string reader, the application getter, the
  main-loop `PeekMessageW` call, the LocalState read and the reload-flag test.
  It then replaces only the `PeekMessageW` import slot (`105156C`), an atomic
  pointer write. Shutdown restores it.
- A worker thread does all file I/O. The main thread only checks a flag once
  per frame: when the original main loop at `EC7571` finds an empty queue —
  between two frames, outside any Lua execution — it runs one pending chunk
  in the UI "LocalState" (`[13789A4]+1B8`) under `lua_pcall` and restores the
  exact stack top. Nothing runs while the original script reload (`+1C0`) is
  pending; the state is re-read every frame, so loading a save is survived.
- Requests: `lua-bridge.private.request` (`S7LB`, version, sequence, code).
  Answers: `lua-bridge-<sequence>.private.response` (`S7LR`, status, type,
  value). Status `liveness`: `lua-bridge-live.private.json`.

## One-command measurement

`tools/graphics_lab/s7_measure.py` runs a complete graphics measurement
without focus, mouse or keyboard: start the isolated copy, inject the bridge,
remove the unfocused `Sleep(50)` ([background pacing](BACKGROUND-FRAME-PACING.md)),
load the save through Lua, wait for a warm reconstruction, restore the recorded
four-core budget, then per variant switch, settle 64 frames and take a 15 s
PresentMon capture (repeated), and finally exit via `system.exitApi()`.

```powershell
python -m tools.graphics_lab.s7_measure --output work/s7-measure-<date>-01 --bridge-build work/lua-bridge-build-<date> --variant colour:on --variant colour:off --repeat 2
```

Variants: `baseline` (no change), `colour:on`, `colour:off` (tree-billboard
coverage AA). Game settings default to the current FSR 4.1 lab configuration
and can be overridden (`--host-build`, `--mode`, `--width`, …). The report is
`<output>/s7-measure.json`; each capture also keeps its PresentMon data and a
receipt. A capture is marked incomplete if camera, scene or rendering state
changed during it. The run always requests a regular exit and records the
launcher's restoration result.

## Usage

```powershell
powershell -File native/lua_bridge_build.ps1 -OutputDirectory work/lua-bridge-build-<date>
python -m tools.graphics_lab.s7_lua_bridge <case> inject work/lua-bridge-build-<date>
python -m tools.graphics_lab.s7_lua_bridge <case> saves
python -m tools.graphics_lab.s7_lua_bridge <case> load "DXW Native 20261126 A"
python -m tools.graphics_lab.s7_lua_bridge <case> eval "Game.InMapMode()"
python -m tools.graphics_lab.s7_lua_bridge <case> query "return Game.GetSaveGameSlotRangeSP()"
python -m tools.graphics_lab.s7_lua_bridge <case> ui          # visible widget tree
python -m tools.graphics_lab.s7_lua_bridge <case> find --name todoList
python -m tools.graphics_lab.s7_lua_bridge <case> activate <widget-id>
python -m tools.graphics_lab.s7_lua_bridge <case> quit        # system.exitApi()
```

From Python: `Bridge(case).eval(...)`, `.query(...)` (JSON-encoded result),
`.load_save(...)`, `.ui_tree()`, `.find(...)`, `.activate(id)`, `.quit()`.

Lua runs in the real game: what it calls has real effects. Errors come back
as `runtime-error`/`syntax-error` with the message; the game continues.

## Findings about the retail UI state

- Full UI environment: `Game`, `UI`, `GUI`, `Network`, `state`, `system`,
  `ui`, `desktop`, `require`, `loadstring`. `debug.getinfo` is absent.
- `pcall` is a stub that raises "Call to unsupported function"; the bridge's
  own `lua_pcall` from native code is unaffected. Helpers therefore avoid
  native getters that raise (e.g. `ui.getChildren` on non-frames) and build
  the widget tree from `ui.widgetList[id].parent`.
- Saves: `Game.GetSaveGames(first, count)`; quick/autosave in 30–31, named
  saves from 51 up; `state.restartWithSaveGame(slot)` takes the slot number
  in this build (a `{slot=…}` table raises in `boot.lua:82`).
- `system.exitApi()` exits regularly; the lab launcher's restoration checks pass.
- Button actions are `ui.widgetList[id].method(parameter)`; most HUD buttons
  carry no Lua label text (`content`), only names.

## Verification, 2026-12-01

Synthetic: `lua_bridge_fixture.exe` 25 checks (results, errors, stack
restoration, truncation, request parsing); 6 Python tests (stub branches,
protocol, JSON query, timeout).

Actual game, isolated Ubisoft History lab copy, no mouse or keyboard input:
inject → list saves → load slot 69 → 1080p FSR 4.1 measurement → quit via
`system.exitApi()`; exit code 0, profiles and binaries unchanged, options
restored. Cost in the same scene, unfocused, background-pacing patch active:

| Bridge | FPS |
|---|---:|
| Not installed (after shutdown) | 15.16 |
| Installed, idle | 14.88 |
| Installed, 40 requests during the capture | 15.02 |

A first version polled files on the main thread and cost ~8 ms per frame
(13.53 FPS); all I/O now runs on the worker thread.
