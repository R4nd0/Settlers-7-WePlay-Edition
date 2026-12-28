# The Settlers 7 remaster: start here (developers)

State 2026-12-26, source `4ddc5250` (branch `claude/remaster`). For players: [REMASTER-GUIDE.md](REMASTER-GUIDE.md)
(German and English). This page says what exists, how the parts fit and where the detail is written. When a detail document
contradicts this page, look at its status line, then at the source.

**In short.** The game's own Direct3D 9 picture runs on Direct3D 12 and gets new surfaces, water, plants, light
and an upscaler while the game runs. Nothing of the simulation is touched. It works in the test copies of Ubisoft
History, Steam History and Gold. **No released package contains it.** It is planned for the Development channel.

**Names.** Players see the graphics mode "D3D12 Remaster" (since 2026-12-26, before that "On12 (experimental)"). The developer documents keep **On12** as its technical name.
It uses level Full unless the player saves another one.

Words used in all documents: **game** or *observed* = seen in the running game; **fixture** = a stand-alone test program;
**inferred** = neither.

## 1. Vision

- The game as people remember it, seen again with today's means. New parts follow the original art.
- Stays original: story, rules, balance, maps, models of buildings and people, animation, sound, videos, interface.
- Everything a player sees is remastered or original for a stated reason: [coverage](REMASTER-COVERAGE.md), 153 of 222 visible programs replaced.
- Nothing pops, no front runs ahead of the camera: [LOD](REMASTER-LOD.md).
- A player with the remaster and one without it can share a match.
- The player chooses it. DXVK runs until then; level Off means the bytes of before.

## 2. From the game to the screen

```mermaid
flowchart TD
  subgraph PC["Once on the player's PC"]
    A["Gfx.bba of the player (read only)"] --> G["Generator: build_data.py, Windows shader compiler"]
    G --> D["LocalData/On12: nine data parts"]
  end
  subgraph PKG["In the package"]
    O["Own pictures, no game data"]
    L["Launcher: off / subtle / full"]
  end
  subgraph X86["Game process, 32 bit"]
    S["The Settlers 7, Direct3D 9"] --> H["Host hook: exchanges programs and rock meshes per draw"]
    AD["Adapter: smooth changes of detail"] -.-> S
    H --> R["D3D9On12, WePlay build"]
  end
  subgraph X64["Worker process, 64 bit, Direct3D 12"]
    P["Pass graph: light, shade, clouds, tone"] --> U["FSR 4.1, 3.1 or 2.3"]
    U --> F["Frame generation, pacing"]
  end
  D --> H
  O --> H
  L --> H
  L -.-> AD
  R -- "shared textures: colour, depth, motion, mask" --> P
  F --> M["Screen"]
```

| Step | What happens | Where |
|---|---|---|
| Adapter | the library that starts the game copy. It also changes detail distances and lets versions dissolve | `native/lod_dissolve.*`, `native/steam_lod.h`, `native/ground_level.inc`, `native/rock_shading.inc` |
| Host hook | sees every draw. A known pair of programs gets our pixel program, everything else passes unchanged | `native/on12_spatial_hook*`, [modules](ON12-HOOK-MODULES.md) |
| D3D9On12 | Microsoft's translation layer, built by us, local to the game copy | [product integration](ON12-PRODUCT-INTEGRATION.md) |
| Worker | 64 bit, because AMD's SDK exists only there. Runs our passes, FSR and frame generation, and presents | `native/on12_remaster_worker.h`, `native/remaster_graph.*`, [frame contract](REMASTER-FRAME-CONTRACT.md) |
| Interface | drawn by the game after the upscaler input is taken, so text stays sharp | [frame generation](ON12-FRAME-GENERATION.md) |

Each switch is a small command file beside the host (`on12-<part>.private.command`: size, version, sequence, value). It is
read while the game runs, so a test can compare on and off in one start. Every part reports its counters and
time in the host's live report.

## 3. Data parts and generators

`PARTS` in `tools/remaster/build_data.py` is the only table. An archive part is made on the player's PC from the player's own
`Gfx.bba`; an own picture is calculated when the payload is assembled and holds no game data.

| Part | Contents | Generator | Detail |
|---|---|---|---|
| `materials.bin` | ground, rock, buildings, props | `materials.py` | [materials](REMASTER-MATERIALS.md) |
| `classes.bin` | which spot of a texture is stone, plaster, wood, tile... | `material_classes.py`, `material_regions.py`, `props.py` | [materials](REMASTER-MATERIALS.md) |
| `water.bin` | rivers, lakes, ocean, falls, basins, lava | `water.py` | [water](REMASTER-WATER.md) |
| `foliage.bin` | trees, grass, plants, crops | `foliage.py` | [foliage](REMASTER-FOLIAGE.md) |
| `roads.bin` | roads, paths, yards | `roads.py` | [roads](REMASTER-ROADS.md) |
| `farground.bin` | far ground, land beyond the map edge | `farground.py` | [far ground](REMASTER-FARGROUND.md) |
| `effects.bin` | smoke, fire, sky, rain, lightning | `effects.py` | [effects](REMASTER-EFFECTS.md) |
| `units.bin` | people, soldiers, animals, carts, ships | `units.py` | [units](REMASTER-UNITS.md) |
| `cloth.bin` | windows, cloth, building sites, ruins | `cloth.py` | [cloth](REMASTER-CLOTH.md) |
| own pictures | `surfaces`, `rock`, `grass`, `soil`, `water-detail`, `roads-detail`, `farground-land` | the same modules | [package](REMASTER-PACKAGE.md) |

Made in the running game from its own meshes, without a file: finer rock meshes (`on12-geometry`) and far trees drawn from their
models (`on12-cards`). The data are byte for byte the same for all three editions. How they are made, stored and checked:
[package](REMASTER-PACKAGE.md), sections 1 to 4. The first start shows its progress, can be cancelled and goes on with the missing parts.

## 4. Adapter and level of detail

Five switches of the adapter (`S7_LOD_DISSOLVE`, `S7_KEEP_PROPS`, `S7_SHADOW_CASTERS`, `S7_FINE_GROUND`, `S7_ROCK_SHADING`) and
two of the host (`on12-dissolve`, `on12-shadow`) belong together. Both levels, Full and Subtle, set them, and only when the
adapter's hash is in `platform_standalone.SMOOTH_LOD_ADAPTERS`. The owner approved both adapters on 2026-12-26
(`04bc2496` for Ubisoft and Steam, `f07b2c7d` for Gold, up to dev.4 `666824e5`): in the package since rc4.21-dev.1. Detail: [LOD](REMASTER-LOD.md), [ground mesh](REMASTER-GROUND.md),
[detail distance and shadows](graphics/ENGINE.md#detail-distances).

## 5. Launcher and package

| Piece | Where |
|---|---|
| Settings page | `tools/desktop/MainForm.On12.cs`, texts in `Strings.de.json` and `Strings.en.json` |
| Values per level (`REMASTER`, `REMASTER_PASSES`, `SMOOTH_LOD`) | `tools/installer/on12_pipeline.py`; as a table in [package](REMASTER-PACKAGE.md), section 7 |
| Payload assembly | `tools/installer/on12_package.py`; the launcher accepts only a manifest whose hash is in `QUALIFIED_PAYLOADS` |
| Start, fallback to DXVK, restore after the game | `Session` in `on12_pipeline.py`, `platform_standalone.py` |
| Which upscaler runs | [all graphics cards](ON12-ALL-GPUS.md) |
| Release channels | [RELEASE-CHANNELS.md](RELEASE-CHANNELS.md) |

A release needs three pins, each with the owner's approval: payload manifest, adapters, smooth-LOD list (`SMOOTH_LOD_ADAPTERS`).
The adapters and the list were approved on 2026-12-26. **The payload is not approved yet**, so no package can start the remaster.

## 6. Build, test, film, measure

Work below `work/`, which is ignored. Tests without the game:

```
python tools/remaster/test_build_data.py          # and every other tools/remaster/test_*.py
python tools/remaster/water.py build --archive <Gfx.bba> --output work/water/<fresh>
python tools/remaster/lease.py run --holder <id> -- python tools/remaster/water_fixture.py --archive <Gfx.bba> --runtime <payload> --output work/water/<fresh>
```

| Task | Tool | Read |
|---|---|---|
| Build the host | `native/on12_spatial_build.ps1` | [hook modules](ON12-HOOK-MODULES.md) |
| Build the worker | `native/on12_product_worker_build.ps1` | [product integration](ON12-PRODUCT-INTEGRATION.md) |
| Build and check the passes | `native/remaster_build.ps1`, `remaster_replay.py`, `remaster_flicker.py`, `remaster_tone.py`, `remaster_sky.py` | [frame contract](REMASTER-FRAME-CONTRACT.md), section 7 |
| Build the adapters | `native/build_standalone.ps1 -Target History` or `Gold` | addresses per edition: [LOD](REMASTER-LOD.md), section 7 |
| Compare A and B in one start: pictures, flicker, cost | `tools/remaster/bench.py` | [bench](REMASTER-BENCH.md) |
| Film a camera path, find pops and missing objects | `tools/remaster/lodfilm.py` | [LOD](REMASTER-LOD.md), section 6 |
| Which program drew which pixel | `tools/remaster/coverage.py` | [coverage](REMASTER-COVERAGE.md) |
| Processor time per draw | - | [hook CPU](ON12-HOOK-CPU.md) |
| Same simulation | compare the turn checksums in the replays (`.rpl`) of the copies | [LOD](REMASTER-LOD.md), section 8 |

One PC runs one game or timing at a time: `lease.py` holds the lock. Never start in a player's installation; always in a separate test
copy, windowed. A film passes two gates: little changes from step to step, **and** nothing is missing against the original.

## 7. Add a part

1. Look it up in [coverage](REMASTER-COVERAGE.md): which programs draw it, how large it is on screen.
2. Write `native/remaster_<name>.hlsl` and `tools/remaster/<name>.py` with `build(archive)`. The generator changes the player's own
   program and checks registers and inputs; a program that does not fit is left original.
3. Add one entry to `PARTS`. Packaging, cache key and start follow from it.
4. Add the switch: `native/on12_spatial_hook_<name>.h` and one line in the feature list ([how](ON12-HOOK-MODULES.md#adding-a-feature)).
   More programs of a known kind need no feature; they go into the material table.
5. Write a fixture and a test. Off must give the same bytes and draws as before.
6. Compare in the game with the bench. Judge at normal zoom, in motion, by day, by night and on snow.
7. Add the value per level to `REMASTER` in `on12_pipeline.py`, a line to the coverage table and one to the index below.

## 8. Rules

- **Byte-exact guards.** A place in the game's code is changed only when its bytes and the program's hash are the known ones; otherwise it stays original.
- **Own data only.** Nothing of the game is shipped or committed: no archive, texture, program or disassembly. The only pictures of the game are the before/after comparisons for the player guide.
  What needs game data is made on the player's PC.
- **Archives are read, never written.**
- **Nothing reads back into the game.** No turn, order, random number, save or packet depends on the picture.
- **Fail to the original.** A part that is missing or refused shows the game's own graphics.
- **Visible at normal zoom, or no-go.** An effect that needs a magnifier is reported with its pictures and dropped.
- No effect may hide units, roads or borders, or tell a player more than the original picture does.
- Every part has its own switch, counters and timer.
- Say what was observed and what was not. "Not tested" is a result.

## 9. State per edition (2026-12-25)

| | Ubisoft History | Steam History | Gold |
|---|---|---|---|
| All parts of level Full in the game | yes | yes | yes |
| First start with an empty cache | 10 of 10 parts | 10 of 10 | 10 of 10 |
| Campaign maps opened | 11 of 12 | save 69, maps 7 and 12 | save 69, maps 7 and 12 |
| Smooth changes of detail: adapter | `04bc2496` | the same file | `f07b2c7d` (up to dev.4 `666824e5`) |
| ... same picture, nothing missing | films of save 69, maps 7 and 12 with earlier builds; save 69 repeated with this one | maps 7 and 12 with an earlier build | maps 7 and 12 with an earlier build |
| ... turn checksums off and on | equal, about 1,000 turns; 3,000 to 5,649 with earlier builds | equal, about 1,000; 3,000 with the earlier build | equal, about 1,000; 3,000 with the earlier build |
| Host of a room with the remaster | yes, 468 turns | **not run** | yes, 592 turns |

**Rooms.** Laboratory run `room-r1`, 2026-12-25, all copies on one PC, three editions and one computer player in each room.
With Gold as host all three ran Full. With Ubisoft as host, Ubisoft and Gold ran Full and Steam ran without the remaster on DXVK. No turn
checksum differed. That the smooth detail changes were on in the two copies follows from the launcher's code and the
laboratory's list; no log from inside the game shows it. Only the host built, one storehouse, for a few minutes.

**Measured on one PC only** (Radeon RX 9070 XT, mostly 1920x1080): level Full kept 60 fps in the bench scenes; GPU per frame rose from 1.8 to 2.0 ms to 2.5 to 2.9 ms (wave 4; later parts add to it, nothing newer measures them all together).
At +400 % detail distance the smooth changes cost +0.3 to +1.9 ms on the main thread and +1.4 to +2.8 ms GPU.

## 10. Open points

- **Not tested:** NVIDIA, Intel and older AMD cards; a real 4K picture; a slow processor; Steam as host
  with the remaster; saving and loading in such a room; a room with a released version beside it; a start through the launcher
  window; several hours.
- **Confirmed by the owner (2026-12-27):** WePlay Online with mixed renderers, the remaster beside another one. Editions, cards and length were not noted.
- Before a development release: approval of the payload, and one game start from the launcher window with the new generator. The adapters are approved (2026-12-26).
- Main thread in a large town at +400 %: +1.3 to +1.6 ms with the camera still, up to +2.7 ms while it moves, against a goal of +1 ms.
- Films of snow and of most maps; most Ubisoft films were not repeated with the merged adapter.
- Original for now: 12 programs for wet surfaces in rain; not seen in the game: lightning, lava, fountains in models, models in player colour.
- One system crash (bugcheck 0x133, AMD's driver) in a laboratory run on 2026-12-25; the trigger is not proven.
- An older launcher resets the graphics choice when it finds remaster settings ([package](REMASTER-PACKAGE.md), section 7).

**Still to prove for On12** (written as the gate for dropping the word "experimental"; the owner dropped it on 2026-12-26 with these open): even pacing on real displays of 60, 120 and 144 Hz; ten minutes without an unplanned stop of frame generation; 50 starts and
50 changes of world per edition and two hours without a crash; one NVIDIA and one further AMD card; no open crash; the owner accepts a comparison with DXVK.

## 11. Short history

| When | What |
|---|---|
| 2026-12-01 to 12-05 | On12 with FSR and frame generation, first in the laboratory, then selectable in the launcher as experimental |
| 2026-12-24 | The owner makes On12 the base of a remaster. [Plan](REMASTER-PLAN.md), frame contract, bench, first materials (waves 1 and 2) |
| 2026-12-24 | Waves 3 and 4: terrain, water, light, foliage, ultrawide, launcher setting. The owner accepts the look as the reference |
| 2026-12-24 to 12-25 | Wave 5: relief, plants, ocean and falls, people, effects, roads, far ground; coverage list |
| 2026-12-25 | Wave 6: indirect light, cloud shadows, surfaces of buildings, finer rock, tree cards. Detail without popping on all three editions |
| 2026-12-25 | First start and first rooms on all three editions |

**Tried and rejected, or left off**

| Idea | Why not | Where |
|---|---|---|
| Textures enlarged by AI | about two thirds of the added detail is invented; block edges become lines | [assets](REMASTER-ASSETS.md), 6 |
| The 100 larger textures that lie unused in the archive | loaded correctly, nobody sees them; 7 s longer loading | [assets](REMASTER-ASSETS.md), 8 |
| Normal and gloss maps guessed from the colour picture | agree weakly, some point the wrong way | [assets](REMASTER-ASSETS.md), 6 |
| Soft particles | the game already has them; no visible gain | [particles](REMASTER-PARTICLES.md), 3 |
| HDR output | the game's picture is clipped to 8 bits before we get it | [frame contract](REMASTER-FRAME-CONTRACT.md), 6 |
| Fog over land | grey patches on meadows and roads | [frame contract](REMASTER-FRAME-CONTRACT.md), 6 |
| Fog over water | reads as paler water; in the code, in no level | [frame contract](REMASTER-FRAME-CONTRACT.md), 6 |
| Longer detail distances against popping | only move the front | [plan](REMASTER-PLAN.md), 5 |
| XeSS | not planned, FSR 3.1 covers other cards; DLSS ships since rc4.22-dev.1 | [all graphics cards](ON12-ALL-GPUS.md) |

**Rejected first, taken later in another form:** cloud shadows and motion of leaves (no-go in wave 4, in level Full since wave 6).

## 12. All detail documents

**Remaster**

| Document | Contents |
|---|---|
| [REMASTER-GUIDE](REMASTER-GUIDE.md) | for players: what it is, settings, problems, limits |
| [REMASTER-PLAN](REMASTER-PLAN.md) | how agents work, the gate, the owner's decisions, figures per wave |
| [REMASTER-COVERAGE](REMASTER-COVERAGE.md) | everything visible: ours or original, per edition |
| [REMASTER-PACKAGE](REMASTER-PACKAGE.md) | data on the player's PC, payload, first start, launcher setting |
| [REMASTER-FRAME-CONTRACT](REMASTER-FRAME-CONTRACT.md) | what a pass can read per frame, the pass graph, all light passes |
| [REMASTER-LOD](REMASTER-LOD.md) | changes of detail that dissolve; adapter, gates, proofs |
| [REMASTER-GROUND](REMASTER-GROUND.md) | one fine ground mesh without level changes |
| [REMASTER-MATERIALS](REMASTER-MATERIALS.md) | ground, rock, buildings and props: relief, detail, surfaces |
| [REMASTER-FARGROUND](REMASTER-FARGROUND.md) | far ground and the land beyond the map |
| [REMASTER-ROADS](REMASTER-ROADS.md) | roads, paths, yards |
| [REMASTER-WATER](REMASTER-WATER.md) | rivers, ocean, falls, shores, lava |
| [REMASTER-FOLIAGE](REMASTER-FOLIAGE.md) | trees, plants, crops, tree cards |
| [REMASTER-UNITS](REMASTER-UNITS.md) | people, soldiers, animals, carts, ships |
| [REMASTER-CLOTH](REMASTER-CLOTH.md) | windows, cloth, building sites, ruins |
| [REMASTER-EFFECTS](REMASTER-EFFECTS.md) | smoke, fire, sky, rain, lightning |
| [REMASTER-PARTICLES](REMASTER-PARTICLES.md) | motion of machines; why particles stay as they are |
| [REMASTER-UI](REMASTER-UI.md) | filled sides on ultrawide screens |
| [REMASTER-ASSETS](REMASTER-ASSETS.md) | texture inventory; why enlarged textures are a no-go |
| [REMASTER-BENCH](REMASTER-BENCH.md) | comparing two configurations in one game start |

**On12, the base**

| Document | Contents |
|---|---|
| [ON12-PRODUCT-INTEGRATION](ON12-PRODUCT-INTEGRATION.md) | On12 in the launcher and package, licences, three editions |
| [ON12-ALL-GPUS](ON12-ALL-GPUS.md) | which FSR version runs on which card |
| [ON12-FRAME-GENERATION](ON12-FRAME-GENERATION.md) | presentation, frame limiter, pacing, frame generation |
| [ON12-STATIC-VIEW-STABILITY](ON12-STATIC-VIEW-STABILITY.md) | a still picture stays still |
| [ON12-REACTIVE-GRADING-TAA-COST](ON12-REACTIVE-GRADING-TAA-COST.md) | the reactive mask, motion vectors and their cost |
| [ON12-HOOK-MODULES](ON12-HOOK-MODULES.md) | structure of the host hook, adding a feature |
| [ON12-HOOK-CPU](ON12-HOOK-CPU.md) | processor time per draw |
| [ON12-LOADING](ON12-LOADING.md) | shorter pauses when the view changes |
| [ON12-DRAW-CPU](ON12-DRAW-CPU.md) | less work per draw in the runtime |

**Beside them:** [Detail distance and shadows](graphics/ENGINE.md#detail-distances) (detail distance, shadows, in every graphics mode) and
[Shadow acne](graphics/ENGINE.md#acne-on-rocks-and-buildings-depth-bias) (flickering shadows on rock and houses).
