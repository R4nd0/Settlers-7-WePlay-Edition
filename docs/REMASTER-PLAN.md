# D3D12 remaster: master plan

Owner's vision, 2026-12-24: On12 is not another way to run the same picture –
DXVK already does that. It is the **base of a remaster**. The work is split into
subprojects that agents carry out on their own under one orchestrator.

This file is the orchestrator's contract. [ON12-QUALITY-PLAN.md](ON12-QUALITY-PLAN.md)
is subproject F, the foundation.

## 1. What the remaster is

The same game, simulation, maps and multiplayer, with a modern picture: rich
materials, natural light and shadow, atmosphere, living water and vegetation,
sharp UI at 4K, stable high frame rates.

Fixed limits:
- **No simulation change.** Remaster code never writes game state. Players with
  and without it must share a match, with equal turn checksums.
- **No changed game archives.** Replacements happen at render time, so content
  identity for crossplay stays valid.
- **No original game data in the repository or packages**, only our own code,
  recipes, hashes and own assets.
- DXVK stays available and is the fallback for every failed start.
- Each effect can be switched off alone; everything off equals plain On12.
- Executable, shader and ABI guards stay. Unknown shaders render unchanged.

## 2. Architecture

The game (32-bit, D3D9) runs through D3D9On12. Our host in that process already
identifies draws by shader and separates world from UI. A 64-bit worker with a
native D3D12 device already receives colour, depth, motion and reactive data,
runs FSR and frame generation, and owns the only swap chain.

| Layer | Place | Used for |
|---|---|---|
| 1. Draw replacement | game process | materials, vegetation, water surface, shadow filter: existing guarded shader swaps |
| 2. Frame passes | x64 worker | light, AO, contact shadows, fog, reflections, tone, HDR: **new native D3D12 passes before FSR** |
| 3. Assets | loaded at render time | higher-resolution textures and material maps |

Layer 2 is what DXVK cannot offer here and carries most of the remaster. Two
inputs are missing or unproven: surface **normals/material IDs**, and scene
colour **before** the game's colour grading (today the input is the finished
8-bit image). Subproject A decides both, so it comes early.

## 3. Subprojects

Size: S / M / L. "Needs" must have passed its gate first.

| ID | Subproject | Result | Builds on | Needs | Size |
|---|---|---|---|---|---|
| **F** | Foundation | even pacing, no FG flicker, moving-object vectors, stable starts | quality plan P0–P6 | – | L |
| **B** | Evidence bench | fixed scenes and camera paths, A/B images, flicker, GPU/CPU cost, checksum match | `s7_measure`, `s7_fg_cadence`, Lua bridge | – | M |
| **A** | Frame contract and pass graph | versioned inputs (depth, motion, normals, material ID, light, camera, early colour) and switchable worker passes with GPU timers | worker, scene boundary | – | L |
| **T** | Textures and asset pipeline | inventory, override by content hash, memory budget, local generation | archive tools, shader catalogues | – | L |
| **L** | Light and shadow | better AO, contact shadows, soft stable cascades, bounce light approximation | AO, shadow and acne work, Mittsommer | A, B | L |
| **M** | Materials | terrain, stone, wood, roof and unit surfaces with roughness and detail normals | material V5 | A, B, T | L |
| **V** | Vegetation and particles | translucent leaves, wind and particle vectors, soft smoke | leaf labs, F-P3 | F-P3, B | M |
| **W** | Water | refraction, shore foam, screen-space reflection | accepted water B | A, B | M |
| **S** | Atmosphere | height fog, light shafts, sky, time of day, weather look | atmosphere phase, Mittsommer | A, L | M |
| **H** | Image output | tone mapping, bloom, HDR display output | – | A | M |
| **U** | UI | sharp UI and fonts at 1440p/4K, ultrawide | UI/world separation | B | M |
| **P** | Product | remaster switch, presets by GPU class, launcher texts, packaging, updates | `on12_pipeline.py` | F, then each effect | M |
| **R** | Research | ray-traced light in the worker, higher-detail models: report with go/no-go only | A | A | M |

Earlier lab results that showed no visible gain (terrain macro relief, leaf
wrap, the 2048 shadow filter) are not repeated unchanged.

## 4. Waves

1. **Base:** F-P0/P1, B, A (design and stand-alone pass graph), T (inventory).
2. **First visible remaster slice:** one scene, all layers thin: AO + contact
   shadows (L), one material family (M), tone mapping (H), F-P2/P3 beside it.
   *Go/no-go by the owner on this slice, before anything is built wide.*
3. **Breadth:** L, M, V, W, S, H, U in parallel.
4. **Product:** P, performance presets, three editions, hardware tests, release
   on the Development channel first.

R runs only when capacity is free and never blocks a wave.

## 5. Agents and orchestration

**Orchestrator** (one session): owns this file, contracts and the integration
branch `claude/remaster`; writes briefs, reviews diffs, runs the gate, merges,
collects owner questions. It does not build features.

**Subproject agent**: one agent, one worktree, one branch
`claude/remaster-<id>-<topic>`. It plans, builds, tests, documents and pushes on
its own, then reports. It decides everything inside its scope and its limits.

**Review agent**: for changes to native hooks, the wire protocol or product
start code; gets the diff and the gate, not the author's conclusion.

### Rules that keep agents independent
1. **File ownership.** A brief names the files an agent may change. One writer
   per file and wave. `native/on12_spatial_hook.cpp` is the bottleneck: F owns it
   in wave 1. Before wave 3 it is split into modules (scene, motion, reactive,
   commands) without behaviour change, otherwise wave 3 cannot run in parallel.
2. **Contracts first.** Host/worker formats are versioned; only A changes them.
   Others request a field.
3. **One machine, one game.** There is one test PC and GPU. Game runs and GPU
   timings need an exclusive lease (`tools/remaster/lease.py run`); builds, CPU tests and GPU fixtures may
   continue but not during a timing capture. Hence at most four agents at once,
   at most two of them needing the game.
4. **Own test copy** per agent, with its network filter prepared up front;
   agents never ask for elevation. Always a fixed-size window.
5. **Stop rules.** After three failed attempts at the same cause, or when a
   contract, a limit from section 1 or a foreign file would have to change: stop
   and report. Never weaken a guard to continue.
6. **Owner questions** are bundled per wave. Agents continue with the defaults
   in section 7.

### Test time budget (owner, 2026-12-24: 25 % of the former time)
| Test | Before | Budget |
|---|---|---|
| A/B in the game | 3 starts, ~435 s | **110 s**: one start, switch at run time, stored noise figure instead of a repeat |
| Pacing | 4 x 10 s, repeated | one start, 4 x 4 s, no repeat |
| Latency | 40 jumps, 2 sets | 10 jumps, only if limiter or queue changed |
| Lease per hold | several minutes | **120 s** |

- Work in this order: recorded frames, fixture, then one game run. No game run
  for anything a recorded frame can answer.
- Test only what the change can affect. Rebuild only changed targets.
- Repeat only if a result lies within twice the stored noise of its limit.
- Full test, all scenes and repeats: once per wave, before the owner sees it.
- Not shortened: guards, saves and renderer restoration, one look at the image.
- Price: short runs can miss rare stutter and crashes. Those are looked for in
  the one long run before a release, not in every step.

### Brief
Goal and visible effect · files owned · inputs and contract version · what was
tried before (links) · limits · gate · test copy · default for open questions.

### Report
Commit, gate result with numbers, A/B images, cost in ms, what is not proven,
follow-ups. The orchestrator checks the evidence itself before merging.

## 6. Gate for every merge
1. Build and fixtures pass; the effect switched off gives the same image as
   before, within the noise of two identical runs.
2. A/B images of the bench scenes, still and moving, at near, normal and far zoom.
3. Flicker not worse than before; no new pacing regressions.
4. GPU cost within budget. Working target for all passes together at 1440p on
   the RX 9070 XT, FSR Quality: 5 ms; game thread +1 ms. Wave 2 revises this.
5. Two-client match, remaster on against off: equal checksums.
6. Ubisoft History first; Steam History and Gold before a release.
7. Documentation and rollback switch present.

A passing gate proves technique, not beauty. Looks are accepted by the owner,
once per wave, from one prepared comparison.

## 7. Owner decisions (defaults apply until changed)

| Question | Default |
|---|---|
| Look | faithful to the original art, richer, not restyled |
| HD textures | the larger masters in the player's own files, no AI upscaling; own new assets may ship; no derived original textures in packages |
| Hardware | recommended RX 7000/9000 or RTX 30 and newer class; older cards use DXVK |
| New models, ray tracing | research only |

## 8. Main risks
- **Normals or early colour cannot be tapped cheaply.** Then rebuild normals
  from depth and grade the 8-bit image; L, H and M shrink. Known after wave 1.
- **32-bit address space** limits HD textures. T measures before producing any.
- **CPU bound game.** New work belongs in the worker, not in the game process.
- **Frame generation hides or multiplies artefacts.** Judge every effect with
  FG off first, then on.
- **Many small effects, no visible leap.** Hence the wave 2 slice with a real stop.

### Known since the frame contract (2026-12-24)
[REMASTER-FRAME-CONTRACT.md](REMASTER-FRAME-CONTRACT.md) answers the open inputs:
- Colour before grading and bloom can be tapped, but it is 8-bit and each
  material is already clipped. **No real HDR scene exists**; H becomes grading,
  bloom and an optional expansion, not true HDR.
- Normals are rebuilt from depth (geometry only); detail normals need shader
  replacement, so M stays in the game process.
- Sun, ambient, shadow mask and a material class per pixel can be sent by the
  host after hook changes (sections 4.1, 4.2 and 4.4 there), once F1 has
  released the hook.
- Ambient occlusion plus contact shadow: 0.23 ms at 1707x960 in the fixture. On
  recorded frames the gain is visible but modest; the wave 2 slice needs more
  than these two.
- Open: no run with the D3D12 debug layer yet; required before the graph enters
  the worker.

### Known since the pacing work (2026-12-24)
- F-P1 is met at 180 Hz on the test PC in 15 of 16 captures: a limiter locked to
  the refresh replaces the fixed 60 fps timer. `auto` now generates only where
  the doubled rate fits (120, 144, 240 Hz, not 165 or 180). Not in a shipped
  payload yet; other real refresh rates are untested.
- The game's main thread is the limit in heavy views, not the GPU: remaster work
  must not add load there.
- The reactive mask marked 45-61 % of some views as particles: fixed (F2).

### Known since the bench (2026-12-24)
- `tools/remaster/bench.py` compares A and B in one start: 106 s lease, 112 s in
  total for three scenes (docs/REMASTER-BENCH.md). Every gate uses it.
- Product fault in the scene target table (`on12_scene_targets.cpp`): after
  several worlds in one session the host reports 406 / E_OUTOFMEMORY and the old
  loading picture stays. Subproject F3.
- A still On12 picture depends on the frozen jitter phase: settle it first
  (`Session.settle()`), or identical runs differ in up to 26 % of the pixels.

### Known since the asset inventory (2026-12-24)
[REMASTER-ASSETS.md](REMASTER-ASSETS.md):
- **T shrinks to S.** 100 larger master textures lie unused in the player's own
  archive (224 MiB, no AI). AI upscaling of the whole set and guessed normal
  maps are a no-go: scored against the artists' originals they add false detail.
- Gain only at near zoom, mostly at 4K. Cliffs and mountains look soft first and
  have no master: they need our own tiling detail textures in M.
- Buildings and props already ship normal and mask maps, so M can start there.
- Budget: 512 MiB video memory, nothing new below 600 MiB free address space.
  A really large settlement has not been measured.
- The override is proven in a fixture, not in the game.

### Wave 2 result and owner go (2026-12-24)
Shipped On12 against the slice (bench, town / water / far): flicker at rest
.13 -> .005 %, 16.8 -> 15.8 % (waves), 2.1 -> .3 %; frame time equal at the 60 fps
cap; GPU 1.8 -> 2.3 ms, 1.9 -> 2.5 ms, 1.7 -> 2.2 ms. The owner said "go on".
The step is still modest to the eye. Wave 3 therefore starts with the largest
areas of the picture, not with more screen effects:

| ID | Work | Owns |
|---|---|---|
| F4 | split the hook into modules, no behaviour change; then the hook patches of the others | `native/on12_spatial_hook*`, host build script |
| M2 | terrain materials, then the 100 master textures | `native/remaster_material*`, `tools/remaster/materials*`, `assets*` |
| W1 | water: refraction, shore foam, reflections | new `native/remaster_water*`, `tools/remaster/water*` |
| L1 | light and shadow: larger, visible change | `native/remaster_*` passes, `on12_remaster_*`, wire extension |

Rules for this wave, besides sections 5 and 6:
- Everything is off by default, has its own run-time switch and its own timer.
- **Visible at normal zoom.** An effect that needs a magnifier is reported as
  no-go with its images, not polished. Faithful to the original art.
- Total budget at 1440p, FSR Quality: 5 ms GPU; game thread +0.3 ms per agent.
- A hook change is delivered to F4 as a tested patch with its call sites.
- Not yet shown for the whole remaster: two clients with equal checksums, long
  sessions, other GPUs. One run each at the end of the wave.

### Wave 3 result (2026-12-24, look accepted by the owner)
Hook split, terrain, water, light and shadow are merged. Measured on one PC
(RX 9070 XT), 1080p window, 60 fps cap, frame generation off, undisturbed runs.

| Shipped On12 -> all effects | Town | Water | Far |
|---|---|---|---|
| Flicker at rest, % | .13 -> .005 | 16.7 -> 14.6 | 2.1 -> .3 |
| Frame time, ms | 16.6 -> 16.7 | 16.7 -> 16.7 | 16.6 -> 16.7 |
| Process CPU per frame, ms | 20.4 -> 13.2 | 22.0 -> 18.1 | 20.6 -> 15.9 |
| GPU per frame, ms | 1.9 -> 2.7 | 1.9 -> 2.8 | 1.7 -> 2.5 |

- Same host, effects off -> on: CPU +1.2 / +.3 / +.9 ms, GPU +.8 / +1.7 / +.9 ms.
- New host with everything off against the split-only host (f4b), both orders:
  no difference beyond noise. The earlier +.6 to +2.1 ms did not repeat.
- One world, effects off and on: 630 of 630 turn checksums equal. Twelve minutes
  with effects, still and moving camera: 7271 of 7271 equal, no failed draw,
  58-61 fps, game memory stable near 1.59 GB.
- Buildings can vanish in the *paused* world after a camera move. The game
  itself does not submit the draws; also seen with DXVK, more often with On12.
  The reason for that difference is unknown.
- Open: two clients with equal checksums, a long run with frame generation, the
  D3D12 debug layer (needs a Windows update), 1440p cost, other GPUs, ocean, low
  water quality, and a qualified payload with an installer step for the data.

### Wave 4: the remaining planned features (owner, 2026-12-24)
The owner asked for the planned features before anything new (relief mapping,
tessellation). The two-client match of wave 3 is prepared and postponed.

| ID | Work | Owns |
|---|---|---|
| V1 | foliage: light through leaves, form of crowns, trunks, grass and clutter | new `native/remaster_foliage*`, `native/on12_spatial_hook_foliage.h`, `tools/remaster/foliage*` |
| V2 | soft smoke, dust and mist; vectors or masks for wind, units and particles (quality plan P3) | `native/on12_spatial_hook_{motion,reactive,frame}.h`, new `native/remaster_particles*` |
| S1 | valley and height fog, light by map and time of day, weather look; then H: bloom, tone, banding, HDR output as go/no-go | `native/remaster_{effects,look,graph}*`, `on12_remaster_*`, wire extension |
| U1 | sharp UI and fonts at 1440p and 4K, ultrawide; report first, then build | new `native/remaster_ui*`, `native/on12_spatial_hook_ui.h`, `tools/remaster/ui*` |

- The rules of wave 3 stay: off by default, own switch and timer, visible at
  normal zoom or no-go, faithful to the original.
- Fog and light follow what the map shows. No effect may hide units, roads or
  borders, or tell a player more than the original picture does.
- Nothing may read back into the game: turn checksums stay equal on and off.
- Budget for all passes together stays 5 ms GPU at 1440p and +1 ms game thread;
  wave 3 used most of the second. V1 and V2 together get +0.4 ms.
- `on12_spatial_hook_features.h` is the one shared file: one include and one
  list entry each, merged by the orchestrator.
- P (switch in the launcher, presets, package) follows once this wave is accepted.

### Wave 4 result (2026-12-24, look accepted by the owner)
Merged at f8be6d2, all switches off for players. Observed in the game on an RX 9070 XT,
1920x1080, FSR Quality, 60 fps cap, frame generation off, same host, effects off -> on:

| | Town | Forest | Water | Far |
|---|---|---|---|---|
| Frame time, ms | 16.7, same | 16.7, same | 16.7, same | 16.7, same |
| GPU per frame, ms | 1.8 -> 2.7 | 2.0 -> 2.9 | 1.9 -> 2.8 | 1.8 -> 2.5 |
| Process CPU per frame, ms | 12.9 -> 14.2 | 15.8 -> 17.3 | 17.1 -> 17.5 | 14.0 -> 15.7 |
| Pixels that flicker at rest, % | .007 -> .005 | .009 -> .013 | 16.8 -> 14.5 | .35 -> .29 |

- In: foliage light, interface fill for ultrawide, motion for turning machines (mode
  6615), retuned light, FSR 4.1/3.1/2.3 by what the card can run, remaster data built on
  the player's PC. In the code but off: fog over water (bit 512).
- No-go: soft particles, vectors for people and leaves, cloud shadows, HDR output, land fog.
- Ten minutes with every effect, frame generation and mode 6615: no failure, 44.7 real fps at a
  cap of 45, game memory 1560-1661 MiB. All 6111 turn checksums equal those of a run with
  every effect off.
- FSR 3.1 and 2.3 with every effect: no standing grid in town, forest and units.
- Game thread (C1, d310cb6), effects off -> on: 0.00 to +.76 ms with a still camera, no
  difference with a moving one; budget 1 ms. All threads together: about +1.1 to +1.3 ms.
- In the launcher (P2): Remaster Off / Subtle / Full, off by default. Medium lighting is
  covered, Low shows the original (Q1).
- Open: two clients, the D3D12 debug layer, NVIDIA, Intel and older AMD cards, Medium and
  Low shader quality, trade board at 32:9, units inside fog.

### Wave 5 (2026-12-24)
The accepted look is the reference. Each part has its own switch and stays off until its
pictures have been reviewed. Then follows the package for a development build.

| ID | Work | Owns |
|---|---|---|
| R1 | relief for rock, walls, roads and roofs; feasibility of real tessellation | `tools/remaster/materials.py`, `native/remaster_material.*` |
| G1 | grass, reeds, flowers and bushes; sway only with motion vectors | `tools/remaster/foliage.py`, `native/remaster_foliage.*` |
| O1 | ocean, waterfalls, rapids, shorelines | `tools/remaster/water.py`, `native/remaster_water.*` |
| N1 | people, soldiers, animals, carts, ships | new `tools/remaster/units.py`, `native/remaster_units.*`, `native/on12_spatial_hook_units.h` |
| E1 | sky and clouds, fire, smoke, dust, snow and light effects | new `tools/remaster/effects.py`, `native/remaster_effects.*`, `native/on12_spatial_hook_effects.h` |
| K1 | coverage map of everything visible, ranked list of the next parts | `docs/REMASTER-COVERAGE.md` |

**Goal of completeness (owner, 2026-12-24):** the remaster is comprehensive and complete.
It is finished when every visible class in `REMASTER-COVERAGE.md` is remastered or is
left original for a stated reason. The next waves follow the ranked list there.

### Wave 5 result (2026-12-25)
All six parts are merged, and with them cloth, roads and yards, and the distant land from the
coverage list. Eleven of the twelve campaign maps were opened with the effects off and on.
One fault was found and fixed: falls in blue daylight shade were violet (map 6).

- Joint cost at 1080p: about +.45 ms on the game thread, 60 fps held.
- Level of detail: the launcher step +50 % works with On12 and all effects; far view +3 ms
  process CPU per frame (one run each). +400 % sets the same operand, not run with On12 yet.
- 2026-12-25 01:43, bugcheck 0x133 in the AMD kernel driver during a lab run (On12, frame
  generation off). Trigger not proven. More than a dozen starts since then without a fault.
- Open: ruins and burning houses, lightning, 1440p in the game, frame generation in a joint
  run, NVIDIA and Intel,
  the two-client match.

### LOD without a visible change (owner, 2026-12-25)

The owner's order: LOD must become perfect, nothing may pop visibly, no front running ahead
of the camera. Longer switch distances (up to +400 %) only move the front, so they are not
the solution.

- Every change of representation dissolves: old and new version with complementary coverage,
  also where things appear or vanish, in the shadow and depth passes too, with hysteresis.
- Changes happen where the difference is small on screen; near and far versions match in
  colour, brightness, silhouette and shadow.
- The same holds for shadow cascades, the end of the shadow range and every distance limit
  of our own effects.
- Not hidden behind fog. Render state only: simulation, saves and checksums stay as they are.
- Pass mark: a film of fixed camera paths, compensated for camera motion, shows no pop above
  the noise of a path without changes, and no ring in the radial profile around the camera.

## 9. Wave 1 briefs

**F1 pacing** – quality plan P0.1–2, P1.1–P1.3. Owns `on12_frame_generation*`,
`on12_worker_presentation.h`, `on12_spatial_hook.cpp`, `on12_pipeline.py`.
Gate: quality plan P1 at 180 Hz, still and with proven camera motion. Needs game.

**B1 bench** – five scenes (town, forest, water, battle, far
zoom) with a camera path; one command that writes images, flicker, cost and a
comparison page. Owns new files `tools/remaster/bench*`. Gate: two identical
runs agree within a stated noise figure. Needs game.

**A1 frame contract** – prove where normals, material ID, light constants and
colour before grading can be taken; specify the format; build the pass graph
with timers and a depth-based AO sample pass against recorded frames. Reads the
hook, does not edit it. Owns new `native/remaster_*`. Gate: GPU fixture passes,
costs stated, one answer per input: available, rebuildable or not. No game run
except one capture lease.

**T1 asset inventory** – count, size, format and use of textures by material;
address space and VRAM headroom; override by content hash shown in a fixture;
texture generation options with licences. Owns new `tools/remaster/assets*`.
Gate: report with a memory budget and a recommendation. No game run except one
memory lease.

## Surfaces of buildings and props (owner, 2026-12-25)

The owner misses better textures on buildings and small objects. So far they only got
stronger normals, relief and light. Enlarged pictures stay a no-go
([REMASTER-ASSETS.md](REMASTER-ASSETS.md)). New way: the generator on the player's PC
makes a small material class map per texture (stone, plaster, wood, tile, thatch, metal,
glass, canvas), and the material program adds our own drawn detail per class.

| Part | Scope |
| --- | --- |
| Buildings | mechanism, all houses and the castle, glass |
| Props | tents, carts, piles, fences, piers, stalls, building sites, ruins |

Done when both are clearly sharper at near and normal zoom, do not shimmer and do not
change visibly with distance. Together at most about 40 MiB of video memory.
