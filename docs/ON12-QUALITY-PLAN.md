# On12 quality plan

Status 2026-12-24. On12 stays **experimental** until the release gate at the end
of this document is met; DXVK stays the default. This plan orders the open On12
work and is subproject F of the [remaster plan](REMASTER-PLAN.md). Results already documented are linked, not repeated.

Labels: **measured** = seen in the real game, **code** = follows from source or
vendor documentation, **suspected** = not shown yet.

## 1. Measurement in the open world (2026-12-24)

An earlier table (caps 60/45/90, "~62 fps limit") was **void** and is removed:
the save had never opened. The tool had started the copy without the local
connection the launcher always uses (`local_connect_probe`), so a message box
aborted the load while `Game.InMapMode()` still returned true. Players do not
take that path. The tool now needs the play camera, no message box and rising
skinned draws before and after each capture, and loads one save per start.

Ubisoft History test copy, launcher start path, save 68 at its own (castle) view,
1920x1080 window on a 180 Hz display, RX 9070 XT, FSR Quality, FG 4.0.2, 10 s per
capture (`tools/graphics_lab/s7_fg_cadence.py`, PresentMon 2.6). Figures are the
share of displayed frames with the most frequent duration; the host's camera
counter confirms the motion in every moving capture.

**Before: payload `4d15986c…`, dxwrapper's timer.** Two starts per cap:

| Cap | FG on, still | FG on, moving | FG off, still | FG off, moving |
|---|---|---|---|---|
| 60 (shipped) | 50 / 50 % | 50 / 50 % | 78 / 90 % | 80 / 79 % |
| 45 | 90 / 86 % | 90 / 91 % | 77 / 75 % | 80 / 76 % |
| 90 | 95 / 95 % (85 fps) | 79 / 74 % (69–73 fps) | 59 / 58 % | 66 / 63 % |

**After: the host's own limiter**, release point 0.1 of a refresh. Two starts with
two captures each, all of them listed:

| Setting on 180 Hz | still | moving |
|---|---|---|
| FG on: 45 real → 90 shown | 100 / 100 / 99.9 / 99.8 % | 97.5 / 99.4 / 99.0 / 99.8 % |
| FG off: 60 shown (also `auto`) | **80.4** / 97.3 / 98.1 / 98.3 % | 95.2 / 98.5 / 98.1 / 98.8 % |

- **Measured:** 60 real frames doubled to 120 cannot be even on 180 Hz: 1 and 2
  refreshes alternate, still or moving.
- **Measured:** the rest was drift of dxwrapper's timer against the display. With
  the limiter locked to the refresh, 15 of 16 captures meet the 95 % gate.
- **Remaining cause:** the game missing its 16.7 ms. In the 80.4 % capture it
  ran at 53.6 fps, with late frames spread over all ten seconds (109 of 546); why
  it was slower then is unknown. A limiter cannot repair that.
- The release point matters: 0.05–0.25 is even, 0.45 fell to 82 % (FG on), 0.65 to
  87–91 % and 0.85 to 56–76 % (FG off). Measured at 180 Hz only.
- **Measured, no general 62 fps limit:** without a cap the game ran at 84–92 fps in
  the castle view and 124–132 fps in an open river view, same start, FG on or off;
  removing `-vSynch` changed nothing (88 / 128 fps). The GPU was busy about 2 ms per
  frame. The game's main thread is the limit: it ran 66–82 % of the time and mostly
  waited inside the engine and D3D9 otherwise. 90 → 180 is therefore out of reach
  in heavy views.
- All captures are `Composed: Flip` without tearing. No FG timeout or failure, and
  with the new counters no FG-off frame and no FG reset in any capture.
- P1.6: no worker thread used more than 34 % of a core, so issue 206's full-core
  spin does not occur with our settings.

**Latency** (`s7_latency.py`, camera jump to first changed pixels, medians of 40
trials, repeated; only runs without other load on the PC):

| | first change | view settled |
|---|---|---|
| Timer, 60, FG off (6 sets) | 43.6–43.7 ms | 522–530 ms |
| Timer, 60, FG on (6 sets) | 43.5–49.0 ms | 522–544 ms |
| Limiter, 60, FG off | 43.6 / 43.6 ms | 539 / 544 ms |
| Limiter, 45 → 90, FG on | 46.7 / 49.1 ms | 628 / 644 ms |
| same, queue 1 | 46.5 / 43.8 ms | 622 / 614 ms |

The limiter adds no delay to the first change without FG. At 45 real fps the
camera needs about 100 ms longer to settle; the likely reason is that the game
eases it per frame. Queue 1 shows no clear gain, so 2 stays. PresentMon's display
latency agrees: 21.6 ms without FG before and after, 18.7 → 19.6 ms with FG.

Limits: one PC, one display, one save; borderless, VRR and other refresh rates
are not measured, only their arithmetic is tested.

## 2. Symptoms and causes

| Symptom | Cause | Label |
|---|---|---|
| Uneven motion with FG | cap/refresh mismatch, section 1 | measured; fixed on this branch |
| Remaining unevenness | limiter drift (fixed); game frames over budget | measured |
| Trembling units, trees, water, smoke with FG | mode 2519 gives skinned units, wind leaves, blended billboards, water and particles camera motion only; FG has to guess their own motion | code / suspected |
| Trembling while scrolling | camera time step may not match display time (animation error); slow pans under 1 px/frame hold the jitter | suspected |
| Flicker with FG | FG is off for a frame, or resets, whenever one reconstruction frame is missing or rejected | code; none counted in 16 short captures |
| Flicker at screen edges / behind objects | known interpolation limits, FidelityFX issues [213](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/213), [190](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/190), [197](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/197) | suspected here |
| Flicker around dust clouds | ground patches wrote a full rectangle with reactive = 1 | gone with the difference mask, see REMASTER-PARTICLES.md |
| Shimmering without FG | wobbling tree shadows; units get no new samples while the jitter is held | documented / code |
| About 100 unreconstructed frames after a world opens | projection check (reject reason 256) not yet valid | void, seen before the world opened |
| FG switches off after maximizing | window binding | documented |

## 3. Work packages

Each package ends with its exit test and a payload that can be rolled back.
FG-specific and FSR-only faults are separated first: every visual check runs
with FG off and on, on the same save and camera path.

### P0 – Make the faults measurable
1. **Done:** camera sweep in `s7_fg_cadence` (`camera_moved` is true).
2. **Done:** `fg_off_frames`, `fg_resets` and `temporal_rejects` (by reason) in the
   host's live report, plus `limiter_*`.
3. Capture consecutive displayed frames including generated ones, and compare
   each generated frame with its real neighbours: units, trees, water, smoke,
   UI, screen edges. FG 4.0.2 has no debug view, so this needs our own capture.
4. One short owner session with the faults marked by place and FG on/off.

*Exit:* every symptom in section 2 has a number or a capture, repeated twice.

### P1 – Even frame pacing (first, largest visible gain)
1. **Done:** `auto` generates only if the doubled frame rate divides the refresh
   rate (2 % tolerance for 59.94/143.9/179.9): 120, 144, 240 Hz yes; 60, 165, 180 Hz
   no. Rule in `native/on12_frame_pacing_policy.h`, used by host and worker.
2. **Done:** no 62 fps limit in the world; heavy views are bound by the game's main
   thread (section 1).
3. **Done:** own limiter in the host (`native/on12_frame_limiter.h`). It derives the
   rate from the display (nearest divisor to 60: 60 at 180, 72 at 144, 60 at 120/240,
   55 at 165) and follows the refresh clock. FG `on` lowers the real rate where
   needed (45 at 180, 41 at 165); below 40 real fps it does not generate. dxwrapper
   keeps a 120 fps safety cap. Payloads without the limiter keep the old behaviour.
   Recommendation: keep `auto` as default, so 60 even frames at 180 Hz.
4. Reduce game frame time scatter; then tune FFX margin/variance again.
5. VRR and borderless: test tearing/VRR and AMD's driver-assisted pacing
   (RX 9000, Adrenalin 26.10.1 or newer, borderless, VSync off).
6. **Done, not present:** waitable spin of
   [issue 206](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/206)
   (one core at 100 %), checked because we use swap latency 1.

*Exit:* at least 95 % of displayed frames share one duration at 60, 120, 144
and 180 Hz, still and scrolling, FG on and off; no extra latency beyond the
known FG cost.

### P2 – Flicker of frame generation
1. Use P0's counters; hold the last valid state for a single missing frame
   rather than switching FG off and on.
2. Reset only on real cuts (load, camera jump, resize).
3. Fix FG after maximize/restore; keep FG off until FSR has valid frames after a
   world opens.
4. Check HUD-less input and depth/motion at the screen edges.

*Exit:* 10 minutes of play without an unplanned FG off frame or reset.

### P3 – Motion vectors for moving objects (trembling)
Turn on one class at a time and compare artefacts and cost:
1. Skinned units, moving only (mode bit 32, ~2 ms measured earlier).
2. Wind leaves (bits 512/1024, mode 4055, +8–13 %).
3. Billboards, smoke, dust: motion, or a mask so FG does not warp them.
4. Water: separate decision; it has no meaningful surface motion.

*Exit:* visible artefact measure for the class halved at least, average game
frame time +1 ms at most, otherwise the class stays off with the reason noted.

### P4 – Image stability without FG
Dust rectangle, tree shadow wobble, unit sampling while the jitter is held,
slow scrolling under 1 px/frame, TAA cost (~6 %), first frames after load.
Continues `ON12-STATIC-VIEW-STABILITY.md` and `ON12-REACTIVE-GRADING-TAA-COST.md`.

*Exit:* no worse than DXVK in the static flicker measure on the same save.

### P5 – Robustness
1. Access violation when leaving a world (seen once in a 30 min soak).
2. One of six starts in this session ended with `on12_start_failed` before the
   game opened; an identical start right after it worked. Cause not captured;
   the tool now records it. Log the underlying code in the launcher too.
3. Gold: early room exit, self-exit at On12 start, water not checked visually.
4. Unfocused clients at ~5 fps in three-client games.
5. Rebuild the lab chain reproducibly: a rebuilt depth-resolve build has a
   different manifest hash than the one pinned, so the old lab route is blocked.

*Exit:* 50 starts and 50 world changes per edition, 2 h soak, one On12 network
game per edition mix, no crash and no desync.

### P6 – Upstream updates (separate change, never mixed with P1–P4)
- D3D9On12 / D3D12TranslationLayer: upstream has newer commits than our pins
  `9543ac63` / `4b9c8f8a`, including a row pitch fix (`63715894`). Rebase our
  patches in a branch; adopt only with equal or better water, soak and timing.
- dxwrapper 1.10.8800.25: its limiter adds a periodic `DwmFlush`, which halved
  our rate before. Do not adopt for pacing; P1 replaces the limiter.
- FidelityFX SDK: 2.4.0 is in use; watch issue 206 and the FG issues above.

### P7 – Hardware and release
Test NVIDIA, Intel, older AMD (FG 3.1 needs about 60 fps input), 60/144 Hz and
VRR displays; only an RX 9070 XT has been tested. Rename the payload DLL that is
still called "Lab"; explain in the launcher when and why FG is off.

## 4. Order

P0.1–2 and P1.1 → P1.2–3 → P2 → P3 → P4. P5 runs alongside, P6 after P2 and P7
last. P1 precedes image work because uneven display hides the effect of the rest.

## 5. Gate for dropping "experimental"
P1, P2 and P5 exits met; P3 decided per class; no open crash; at least one
NVIDIA and one further AMD card tested; the owner accepts a side-by-side with
DXVK on the same save.

## 6. GitHub review
The project's own repository has no open On12 issue or pull request, so there
are no player reports to rank by; the rc4.19 and rc4.20 notes do not mention
On12. Upstream findings used here come from the FidelityFX SDK, D3D9On12,
D3D12TranslationLayer and dxwrapper repositories.

## 7. Repeating the measurement

```powershell
python -B -m tools.graphics_lab.s7_fg_cadence --work <main checkout>/work --bundle <work>/sg24 --payload <package>/Payload/On12 --refresh 180 --size 1920 1080 --output <work>/fg-cadence-NEW
```

Only for separate test copies that already have their network filter. The tool
backs up the copy's profile and compares it afterwards. An own test payload also
needs `--payload-pin <manifest SHA-256>`; `--fps`, `--phase`, `--queue` and `--repeat`
drive the limiter. A world left open for about ten minutes lets the game autosave
over a slot of the copy (seen once, restored).
