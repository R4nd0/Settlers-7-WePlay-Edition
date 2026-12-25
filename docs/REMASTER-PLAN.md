# Remaster: how the work is organised

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md), which holds vision, architecture, state and history. This page keeps
> the rules for the agents, the gate and the owner's decisions. Condensed; briefs and results of all waves are in the history of git.

## 1. Limits that do not move

- Remaster code never writes game state. Players with and without it share a match with equal turn checksums.
- No changed game archive; replacements happen while drawing, so the content identity for crossplay stays valid.
- No game data in the repository or in packages, only our own code, recipes, hashes and pictures.
- Each effect can be switched off alone. Everything off equals plain On12.
- DXVK stays and is the fallback for every failed start.
- Guards on executable, shader and interface stay. What is unknown is drawn unchanged.

## 2. Roles

- **Orchestrator** (one session): owns the integration branch `claude/remaster`, briefs, reviews, merges, collects questions for the owner. Builds no features.
- **Subproject agent**: one worktree, one branch `claude/remaster-<id>-<topic>`. Plans, builds, tests, documents and pushes on its own, then reports.
- **Review agent** for native hooks, the wire format and start code: gets the diff and the gate, not the author's conclusion.

Rules between agents:

1. A brief names the files an agent may change. One writer per file.
2. Host and worker formats have versions; one owner changes them, the others ask for a field.
3. One test PC. Game runs and timings need the lease (`tools/remaster/lease.py run`).
4. Each agent has its own test copy with its network filter prepared; always a window of fixed size; nobody asks for elevation.
5. After three failed attempts at the same cause, or when a limit of section 1 would have to move: stop and report. Never weaken a guard to go on.
6. Questions for the owner are bundled.

A **report** has the commit, the gate with numbers, pictures of A and B, the cost, and what is not proven. The evidence is checked before merging.

## 3. Test time budget (owner, 2026-12-24: a quarter of the former time)

| Test | Budget |
|---|---|
| A/B in the game | 110 s, one start, switched at run time, stored noise instead of a repeat |
| Pacing | one start, 4 x 4 s |
| Delay | 10 jumps, only if limiter or queue changed |
| Lease per hold | 120 s |

- Recorded frames first, then a fixture, then one game run. Test only what the change can affect.
- Repeat only if a result lies within twice the stored noise of its limit.
- All scenes with repeats: once per wave, before the owner sees it. Rare crashes and stutter are looked for in one long run before a release.
- Not shortened: guards, saves, restoring the renderer, one look at the picture.

## 4. Gate for every merge

1. Build and fixtures pass; switched off, the picture is the same as before within the noise of two identical runs.
2. Pictures of A and B at near, normal and far zoom, still and moving.
3. Flicker not worse; no loss in pacing; no change of detail that jumps.
4. Cost: all passes together at most 5 ms GPU at 1440p, FSR Quality, on the test PC; game thread +1 ms for everything.
5. Turn checksums equal with and without.
6. Ubisoft History first; Steam History and Gold before a release.
7. Documentation and switch present.

The gate proves technique, not beauty. Looks are accepted by the owner, from one prepared comparison.

## 5. The owner's decisions

| Question | Decision |
|---|---|
| Look | faithful to the original art, richer, not restyled. The look of waves 3 and 4 is the reference (2026-12-24) |
| Completeness | finished when every visible class is remastered or original for a stated reason: [coverage](REMASTER-COVERAGE.md) (2026-12-24) |
| Detail | nothing pops, no front ahead of the camera. Longer distances only move the front and are no solution; not hidden behind fog: [LOD](REMASTER-LOD.md) (2026-12-25) |
| Buildings and props | own fine surfaces per material; no enlarged pictures: [materials](REMASTER-MATERIALS.md) (2026-12-25) |
| Release | Development channel first, and only when Ubisoft, Steam and Gold are proven (2026-12-25) |
| First start | progress, cancel, continue and no fixed time limit before that release (2026-12-25) |
| New models, ray tracing | research only |

## 6. Measured per wave

RX 9070 XT, 1920x1080, FSR Quality, cap of 60 fps, frame generation off, same host, effects off to on:

| Wave 4, 2026-12-24 | Town | Forest | Water | Far |
|---|---|---|---|---|
| Frame time, ms | 16.7, same | 16.7, same | 16.7, same | 16.7, same |
| GPU per frame, ms | 1.8 to 2.7 | 2.0 to 2.9 | 1.9 to 2.8 | 1.8 to 2.5 |
| Processor per frame, all threads, ms | 12.9 to 14.2 | 15.8 to 17.3 | 17.1 to 17.5 | 14.0 to 15.7 |
| Pixels that flicker at rest, % | .007 to .005 | .009 to .013 | 16.8 to 14.5 | .35 to .29 |

- Ten minutes with every effect and frame generation: 44.7 real fps at a cap of 45, game memory 1.56 to 1.66 GB, 6,111 turn checksums equal.
- Wave 5: about +.45 ms on the game thread for all parts, 60 fps held. The parts of wave 6 were measured one by one, see their documents.
- **No measurement of everything together exists for the present state.**
