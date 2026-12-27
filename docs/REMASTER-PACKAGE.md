# Remaster data on the player's PC

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md).

Status 2026-12-25: works in the test copies of all three editions, started as the launcher
starts it (section 5). No qualified payload contains it, and the launcher setting (section 7) belongs to the graphics mode "D3D12 Remaster", which the player has to choose.

## 1. What is made where

| File | Made | Size | Contents |
|---|---|---|---|
| `materials.bin` | before the first On12 start | 304 KB | changed programs of the player's own archive |
| `water.bin` | before the first On12 start | 291 KB | own programs, SHA-256 of the game's pairs |
| `foliage.bin` | before the first On12 start | 35 KB | changed programs of the player's own archive |
| `classes.bin` | before the first On12 start | 13.0 MB | a map per texture, made from the player's own archive |
| `units`, `cloth`, `farground`, `effects`, `roads` `.bin` | before the first On12 start | 24 to 232 KB each | changed programs of the player's own archive |
| `rock.bin`, `grass.bin`, `soil.bin` | when the payload is assembled | 5.3 MB each | own pictures, no game data |
| `water-detail.bin` | when the payload is assembled | 1.3 MB | own picture, no game data |

The four pictures are **not** made on the player's PC. They are calculated with
numpy, which the package does not carry (its Python is the embeddable one,
standard library only), and they are the same for everybody. They hardly
compress: with LZMA 17.3 MB become 15.0 MB, which is about what the installer grows.

## 2. One table

`PARTS` in `tools/remaster/build_data.py` is the only place to add a part:

```python
'foliage.bin': Part('on12-foliage-programs.private.bin', programs('foliage'),
                    ('tools/remaster/foliage.py', 'native/remaster_foliage.hlsl')),
```

name in the cache, name beside the host, what makes it, and the files of this
part alone. `own=True` marks a picture made with the payload. Packaging, cache
key, start and tests follow from the entry. An archive part may use the standard
library and the generator's modules only.

`on12_package.generator()` writes the table as `Generator/remaster.json` for the
launcher. It is pinned by the payload manifest like every other file.

## 3. Start

Only with a level saved (`subtle`, `full`): with Off, and with only the filled ultrawide
sides, nothing of this section is built or copied. The motion data is built either way.

The launcher has the data made **before** it starts the game, in an operation of its own (section 7), so that
the player can see it, stop it and go on. The start itself (`Desktop.on12_renderer`) only makes the motion data,
which On12 cannot do without. `Session.prepare` copies what `remaster_files` returns.

`on12_pipeline.make_data(root, files, tick=f)` starts two generators side by side: `generate.py` for the motion
data and `build_data.py` for the rest, with the package's Python (`-I -B`), `d3dcompiler_47.dll` of Windows,
and below normal priority.

- **No time limit.** Only a generator in which no process does any work for 300 s (`STANDSTILL`, by the
  processor time of its job object) is ended. A slow PC works for as long as it needs; hours of sleep count as one tick.
- **Progress**: `build_data.py` prints one JSON line per finished part and twice a second the share of every part and
  the remaining seconds. `f` gets part, parts done, overall share, elapsed and remaining time about five times a second.
- **Cancel**: an exception from `f` ends both generators at once and reaches the caller.
- **Finished parts stay**: a part is checked by its SHA-256, moved into place and entered in the state at the
  moment it is finished. Cancel, the end of the launcher, a crash or a power cut lose only what was not finished.
- **Nothing is left running**: each generator runs in a Windows job object that closes with its owner.
- **Two launchers**: a lock file (`data.lock`) lets the second one wait; it then finds the data made. Waiting can be cancelled.
- **Key** of a part: path, size and time of `Gfx.bba`, the SHA-256 of every
  Python file of the generator, and of the part's own files. A changed shader
  rebuilds its part, a changed tool or archive rebuilds all.
- **No half files**: a file is only loaded if key and SHA-256 match the state, so files left there by hand,
  by an older version or by a power cut are ignored and made again.
- **Failure**: `LocalData/On12/remaster.json` names the reason, without local paths. A part that failed for good
  (another archive shape, a program that does not fit) is not repeated by itself until the key changes, any other
  one at up to three starts. The player can repeat every part at any time (`again=True`). On12 starts without a missing part.
- **Motion data** keeps its strict check: unknown data still ends the On12 start.
- A payload without `Generator/remaster.json` makes and loads nothing but the motion data.

### How the generator works

`build_data.Farm` is one queue for the jobs of all parts: shader programs in threads (the Windows compiler works
outside Python's lock) and the maps of one texture each in a process per thread. Up to four processors one stays
free, above that two, and more than 16 are not used. The parts are finished one after the other, cheap ones first, so that a
stopped build keeps many of them; a job so long that everything would wait for it goes first.

The programs for ATI, ATIx and NV differ only in names the compiler never reads. `Farm` compares what is left after
the preprocessor and compiles such a program once: 110 instead of 274 calls. Every part is byte for byte what the
former generator made. The archive is opened once for all parts. `SECONDS` and `WORK` only decide order and progress.

## 4. Payload additions

Below `Generator/`: `remaster.json`, `data/{rock,grass,soil,water-detail}.bin`,
`native/remaster_{material,water,foliage}.hlsl`, and `tools/remaster/`
`{build_data,materials,water,foliage,assets_inventory,assets_formats}.py`.
Everything else they import was already there (`tools/lan/bba.py`,
`tools/graphics_lab/on12_*`, `recover.py`, `tools/material_shaders`,
`tools/shadow_detail/profile_guard.py`). No new third-party package or program.
`assets_inventory.py` and `assets_formats.py` name Pillow and numpy only inside
functions the generator does not call; a test checks that no module loads them on import.

Assembling a payload now needs numpy on the build PC and takes about 9 s longer.

## 5. Measured

2026-12-26, development PC (8 cores, 16 threads), the package's Python, the nine archive parts, the former and the
present generator one right after the other:

| | Before | Now |
|---|---:|---:|
| all processors | 98 s | 24 s |
| tied to 4 processors | 157 s | 72 s |
| memory at most, all processors | 755 MB | 804 MB |

The pair on 4 processors was taken while another program kept one processor busy. All ten parts together, motion
data included, took 25 s in one run. The data takes 14.9 MB. A later start only checks it.
A really slower PC has not been measured. Most of the time went into the Windows compiler, much of it for programs
that existed already; the archive was opened once per part (1 s each).

| Edition | Motion data | Remaster data |
|---|---|---|
| History, Ubisoft | as pinned | identical to the hand-made files |
| History, Steam (same archive as Ubisoft) | as pinned | identical |
| Gold (another archive) | as pinned | identical |

The copies were only read. "Identical" means byte for byte. Repeated on 2026-12-25
with each copy's own archive for all nine archive parts
(materials, classes, water, foliage, roads, farground, effects, units, cloth).
Repeated on 2026-12-26 with the present generator, run from the packed payload after the fix for pale cloth, on the archives of
all three editions: ten of ten parts each in 24 to 27 s, the same bytes in all three and equal to the development files.

Why Gold gives the same: of the 10,870 files of `Gfx.bba` only seven differ, all
pictures of the interface. In `Shr.bba` only texts and key bindings differ, in
`Maps.bba` three files of the maps Battle of Tanholm and Throne of Tandria.

In the game (History, 1920x1080, one start of the lab copy with files left there
by hand in an older version): the old files were replaced, all seven parts lay
beside the host, and with the switches on the live report counted
275,360 material, 51,680 water and 19,840 foliage draws, `*_failed` 0, `failure` 0.

### Steam History and Gold in the game

2026-12-25, level Full in the separate test copies, 1920x1080, the same save, paused
turn and camera in all three. The Gold copy carries the released adapter `676a483b`;
an older Gold adapter refuses On12. Exchanged draws per frame, castle / forest / lake / town:

| Part | Ubisoft | Steam | Gold |
|---|---|---|---|
| materials | 1375 / 1381 / 1247 / 1076 | same | same |
| water (with the fall) | 148 / 156 / 147 / 80 | same | same |
| foliage | 146 / 176 / 133 / 98 | same | same |
| roads | 104 / 85 / 92 / 96 | same | same |
| far ground | 467 / 323 / 283 / 237 | same | same |
| units | 130 / 170 / 70 / 117 | same | same |
| cloth | 68 / 49 / 55 / 32 | same | same |
| effects (particles vary) | 129 / 145 / 23 / 63 | 131 / 145 / 25 / 63 | 129 / 145 / 23 / 63 |
| geometry | 529 / 823 / 420 / 480 | same | 521 / 815 / 415 / 468 |

Tree cards were drawn and exchanged in all three. Every `*_failed` was 0, frame
generation ran with 0 failures, the game ended with 0 and DXVK was back.

Gold draws fewer rocks because its copy had Midsummer selected: another sun. The meshes
are the same; the shadow map holds others. With the sun turned in Gold the same views gave
520 / 821 / 420 / 467.

### First start in the three editions (with the former generator)

2026-12-25, separate test copies, a payload assembled as for a release and admitted only in the lab process,
started through `Desktop.on12_renderer` and `platform_standalone.launch`, On12, level Full, empty cache:

| | Ubisoft | Steam | Gold |
|---|---|---|---|
| Data built (busy PC) | 120.6 s | 116.4 s | 123.7 s |
| Progress text shown to the launcher | yes | yes | yes |
| Parts active in this first start | 10 of 10 | 10 of 10 | 10 of 10 |
| Later start, data from the cache | 0.4 to 0.5 s | 0.5 to 1.4 s | 0.6 to 2.7 s |
| Tree cards ready in the first report with a map | yes | yes | yes |
| Camera path, game running, frame generation on | 144 s in three runs | 124 s in two runs | 144 s in three runs |
| `*_failed`, failed or late generated frames | 0 | 0 | 0 |
| End | exit 0, DXVK back, saves and options unchanged | same | same |

Moving, the limiter held the game at 45 frames/s; two Ubisoft runs reached 40.9 and 31.9 while other work ran on the
PC. No run was repeated on an idle PC, so these are not speed measurements. With all switches off the
town view differed by 1.5 of 255 on average from an earlier picture without the remaster (Ubisoft; the game is not
frame-identical between starts). Two things differ from a player's PC: the cache lay in a folder of its own, and the
adapters were the released ones, without the switches of `docs/REMASTER-LOD.md`.

### In the launcher window

2026-12-26, a launcher and an installed game copy of their own, real clicks: start, question, progress, cancel after 9 s
(4 of 10 parts kept), "Continue now", launcher process killed (no generator left, the parts kept), started again,
"Make data now", window closed while it worked (question, then closed, no generator left), started again,
"Make data now" to the end. All ten parts complete, all nine archive parts byte-identical to the former ones.
The window answered at once in every check while the data was made. The game was not started in this run.

### In the game with the present generator

2026-12-26, one start of the Ubisoft test copy through `Desktop.on12_renderer`, the backend call behind the launcher's start button, empty cache,
level Full, 1280x720 window: data made in 29 s, main menu, one map, castle, forest and town views. All parts active, nothing
missing, every `*_failed` and `failure` 0, exit 0, DXVK back, saves and options unchanged.

## 6. Not proven

- Another PC: a really slower processor (above only fewer processors were allowed), an older `d3dcompiler_47.dll`. Another compiler
  version may give other bytes; every program is checked against the original's
  registers and inputs, not against a fixed hash.
- A click on start in the launcher window that ends in the running game, with the present generator. The window (above) and the
  game start through the backend were each tried on their own. A freshly installed copy first needs its Windows network filter,
  which asks for administrator rights.
- An archive changed by another mod. Fixtures cover a damaged archive, a missing
  compiler, a standstill and an interrupted build.

## 7. Setting in the launcher

Graphics page, only with D3D12 Remaster (On12) selected (players see "D3D12 Remaster") and only if the package's payload carries the remaster.
**Default** (2026-12-26): the Remaster belongs to this mode. A choice without a level, new or saved before there were levels, means Full (`validate_settings` in `tools/installer/on12_pipeline.py`, `LoadOn12` in `tools/desktop/MainForm.On12.cs`). Off is stored as `off`.
Up to rc4.21-dev.3 Off was stored without a level, so a player who had switched it off there gets Full once and has to choose Off again. The first change to the mode also raises the game's quality settings, the first step of distant detail and, up to 1200 lines, FSR Native (`OfferOn12Settings`).

| Switch of the host | Off | Subtle | Full |
|---|---|---|---|
| `on12-material` | - | 7 | 63 (with relief, fewer samples, own surfaces) |
| `on12-water` | - | 5 (calm, with ocean, falls and lava) | 6 (strong, with ocean, falls and lava) |
| `on12-foliage` | - | 3 (cheaper plants) | 2 (trees, plants, corn) |
| `on12-cards` | - | 0 | 1 (far trees drawn from their models) |
| `on12-roads` | - | 2 (light) | 1 (full) |
| `on12-farground` | - | 1 (light) | 2 (full) |
| `on12-effects` | - | 1 (light) | 2 (full) |
| `on12-units` | - | 1 (light) | 2 (full) |
| `on12-cloth` | - | 15 (light) | 7 (full) |
| `on12-ui` | - | 1 | 1 |
| `on12-geometry` | - | 1 (rock meshes, fewer triangles) | 2 (rock meshes, all) |
| `on12-remaster`: passes | - | 511 | 32248 (with indirect light, finer contact shadows, cloud shadows, ground shadows of far trees and shade at the foot of things) |
| `on12-remaster`: look | - | 1 (subtle) | 0 (default) |
| `on12-camera-motion` | 2519 | 6615 while frame generation runs, else 2519 | 8151 while frame generation runs, else 4055 (leaves with motion of their own) |

- `-` means that no file is written. The packet has three looks, 0 default, 1 subtle and
  2 strong; strong is not offered. Fog over water (512) is in no level.
- **Off writes the same bytes as before the setting existed**, checked by
  `RemasterTests.test_off_writes_exactly_the_same_files`; the expected bytes also match the code before it.
- **Off builds and copies no remaster data**: no question, no waiting, and no copy per start. The same with
  only the filled ultrawide sides, which need no data. Data built earlier stays in `LocalData/On12` and is used
  again by the next start with a level; if it is missing or outdated, the launcher offers to make it.
- **Lab**: `scene_inputs` and `Session` take `remaster_data`. `bench_session` passes True, because it starts as Off and switches
  effects on in the running game. There is no environment variable or marker file for it.
- **Saved** in the On12 settings as `remaster` (`off`, `subtle`, `full`); a missing key means `full`.
- **Older launcher on such settings** (checked with the code of rc4.20 and invented files, not in a real version switch):
  rc4.20 refuses `remaster` and `ultrawide`, and `upscaler` too. No start fails, but the graphics choice is lost:
  1. After the switch of version it opens its usual setup page (`managedFound`, button `update`), as after every switch.
  2. The setup resets the whole graphics choice, display and resolution included, and says so (`preferences_reset`).
     Quality settings and the graphics mode On12 stay. The older game copy keeps the old file.
  3. The next start has no display for On12: `on12_fallback` is shown and the game starts with the standard
     graphics mode. On12 works again once a display and resolution are saved.

  With Remaster and fill Off and FSR on Auto none of this happens.
- **Filled sides on ultrawide screens** are a choice of their own, `ultrawide`: a player may want them with
  the original look. The Remaster includes them, so the box is only shown when it is Off. It is off by default.
- **Frame generation runs** means `fg_state` 2 and `limiter_generate` in the live report,
  not the setting: on a display where Auto does not generate, mode 2519 (Full: 4055) stays.
- **Before a start** with a level and missing data the launcher asks (`remaster-status`, then `MainForm.RemasterData.cs`):

  | When | Choices (German / English) |
  |---|---|
  | nothing made yet | Daten erstellen und spielen / Make the data and play; Dieses Mal ohne Remaster spielen / Play without the Remaster this time; Zurück zum Launcher / Back to the launcher |
  | some parts missing, or cancelled | Jetzt fortsetzen / Continue now; Ohne die fehlenden Teile spielen / Play without the missing parts; and the last two above |
  | a part failed | Noch einmal versuchen / Try again; and the last three above |

- **While it is made** the footer shows part n of 10 with its name, the time used, the remaining time and a bar that
  moves inside a part; `Abbrechen` / `Cancel` is there from the first moment. Closing the window asks, stops and closes.
- **Below the fields**: state of the data and size, `Daten jetzt erstellen` / `Make data now` (also repeats failed
  parts) and `Daten löschen` / `Delete data`. Both work without a game start, also while the level is Off.
- **Backend actions**: `remaster-status`, `remaster-build` (`again`), `remaster-delete`; `without_remaster` in a start
  action leaves the level out for this start, the setting stays. The lab and other callers of the backend that skip
  the launcher window must call `remaster-build` themselves, otherwise the game starts with the parts that exist.
- **A part is missing**: its switch is not written, the launcher warns with
  `on12_remaster_incomplete`, and `last-start.json` in the support package names part and reason.
- **Support package**: `play` in `last-start.json` holds what happened in the game, written once a minute and at the end: real frames per
  second without generated ones (median, the slowest 5 percent, seconds below 40), why On12 stopped, and the counters of refused and failed frames. No paths.

One start each through `Desktop.on12_renderer` (History test copy, 1920x1080 window, frame generation on,
2026-12-24, before the indirect light, the finer contact shadows and the rock meshes: Full then
had passes 511 and no leaf motion). Values of the host's live report:

| | Off | Subtle | Full |
|---|---:|---:|---:|
| material / water / foliage draws | 0 / 0 / 0 | 337,913 / 63,096 / 24,322 | 338,858 / 63,380 / 24,399 |
| water, passes, look | 0, 0, 0 | 1, 511, 1 | 2, 511, 0 |
| camera motion mode | 2519 | 6615 | 6615 |
| moving machine draws | 0 | 1,065 | 1,040 |
| failures | 0 | 0 | 0 |

## Changes of detail without a visible switch

`on12_pipeline.SMOOTH_LOD` holds what both levels, Subtle and Full, add for `docs/REMASTER-LOD.md`: five switches in the
environment of the game (`S7_LOD_DISSOLVE`, `S7_KEEP_PROPS`, `S7_SHADOW_CASTERS`, `S7_FINE_GROUND`, `S7_ROCK_SHADING`) and two of the host
(`on12-dissolve`, `on12-shadow`). Both halves are set together or not at all. The launcher sets them only when the
adapter of this copy is in `platform_standalone.SMOOTH_LOD_ADAPTERS`. The owner approved two on
2026-12-26: `04bc2496` (Ubisoft and Steam) and `666824e5` (Gold; from rc4.21-dev.5 `f07b2c7d`, which also loads saves with a waiting settler assignment), see [LOD](REMASTER-LOD.md), section 5. Both levels therefore switch the changes on in the
development state. The payload manifest `d1369ea3` was approved the same day for the development release. They are in rc4.21-dev.1; rc4.21-dev.2 has the payload `46966776` with a corrected host, rc4.21-dev.3 `a074b5f4` with picture fixes (both approved 2026-12-26), rc4.21-dev.4 `37b56792`, faster and with the picture complete from the start, rc4.21-dev.5 `13282067` without the rare crash while closing (both approved 2026-12-27).
