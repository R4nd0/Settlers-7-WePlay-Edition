# On12 quality plan

Status 2026-12-24. On12 stays **experimental** until the release gate at the end
of this document is met; DXVK stays the default. This plan orders the open On12
work and is subproject F of the [remaster plan](REMASTER-PLAN.md). Results already documented are linked, not repeated.

Labels: **measured** = seen in the real game, **code** = follows from source or
vendor documentation, **suspected** = not shown yet. **void** = measured, but
not in an open world; see section 1.

## 1. First measurement (void, being repeated in the world)

> **Not valid for the world.** The save was never opened in these runs, so the
> figures below were probably taken on the loading screen. The tool started the
> copy without the local connection the launcher always uses
> (`local_connect_probe`); the adapter then refused the NEO-Logistics state of
> the save and a message box aborted the load, while `Game.InMapMode()` still
> returned true. Players do not take that path: every product start sets it.
> The tool now sets it and refuses to capture unless the play camera exists and
> no message box is shown. Confirmed by screenshot on 2026-12-24.

Ubisoft History test copy, launcher start path, payload `4d15986c…`, 1920x1080
window on a 2560x1440 180 Hz display, RX 9070 XT, FSR Quality, FG 4.0.2 with the
shipped settings, 10 s per capture (`tools/graphics_lab/s7_fg_cadence.py`,
PresentMon 2.6). Share of displayed frames by duration in refresh periods:

| Game cap | FG | 1 | 2 | 3 | 4 | Reading |
|---|---|---|---|---|---|---|
| 60 (shipped) | on | 44 % | 56 % | <1 % | – | alternates 5.6 / 11.1 ms: **judder by design** |
| 60 (shipped) | off | – | 4 % | 83 % | 13 % | mostly even, about one frame in six off |
| 45 | on | 8 % | **84 %** | 8 % | – | even apart from input jitter |
| 90 | on | 48 % | 52 % | – | – | game still delivers only ~62 fps |
| 90 | off | – | 12 % | 78 % | 10 % | same, ~62 fps |

- **Void, but follows from arithmetic:** 60 real frames become 120 displayed ones; 180 / 120 =
  1.5 refreshes per frame, which a fixed refresh display can only show as 1-2-1-2.
  A still view shows the same figures, so image content is not the cause.
- **Void:** the game's own frame times scatter (p95 ~20 ms at a
  16.7 ms target). That accounts for the unevenness left at 45 fps and without FG.
- **Void:** with the cap at 90 the game stays near 62 fps with a
  sharp lower edge of ~15.4 ms. This looks like a second limiter; where it sits
  (engine timer, `-vSynch`, simulation) is unknown.
- All captures are `Composed: Flip` without tearing: no VRR path in a window.
- No FG timeouts, failures or FSR fallbacks occurred during the captures.

Limits: one PC, one scene, one capture per row. The scripted camera sweep
reported success, but the host counted every frame as a still view, so the
captures **do not cover camera motion**. Borderless and VRR are not covered.
Older notes calling the FG pacing good compared FG variants with each other, not
with the refresh rate.

## 2. Symptoms and causes

| Symptom | Cause | Label |
|---|---|---|
| Uneven motion with FG | cap/refresh mismatch, section 1 | arithmetic; being repeated |
| Remaining unevenness | scattered game frame times; the FFX pacer averages 10 frames and moves real frames too | void / code |
| Trembling units, trees, water, smoke with FG | mode 2519 gives skinned units, wind leaves, blended billboards, water and particles camera motion only; FG has to guess their own motion | code / suspected |
| Trembling while scrolling | camera time step may not match display time (animation error); slow pans under 1 px/frame hold the jitter | suspected |
| Flicker with FG | FG is off for a frame, or resets, whenever one reconstruction frame is missing or rejected | code; rate not measured |
| Flicker at screen edges / behind objects | known interpolation limits, FidelityFX issues [213](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/213), [190](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/190), [197](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/197) | suspected here |
| Flicker around dust clouds | dust writes a full rectangle with reactive = 1 | documented |
| Shimmering without FG | wobbling tree shadows; units get no new samples while the jitter is held | documented / code |
| About 100 unreconstructed frames after a world opens | projection check (reject reason 256) not yet valid | void, seen before the world opened |
| FG switches off after maximizing | window binding | documented |

## 3. Work packages

Each package ends with its exit test and a payload that can be rolled back.
FG-specific and FSR-only faults are separated first: every visual check runs
with FG off and on, on the same save and camera path.

### P0 – Make the faults measurable
1. Fix the camera sweep in `s7_fg_cadence` (`camera_moved` must be true).
2. Count per session: FG off frames, FG resets, rejected FSR frames by reason.
3. Capture consecutive displayed frames including generated ones, and compare
   each generated frame with its real neighbours: units, trees, water, smoke,
   UI, screen edges. FG 4.0.2 has no debug view, so this needs our own capture.
4. One short owner session with the faults marked by place and FG on/off.

*Exit:* every symptom in section 2 has a number or a capture, repeated twice.

### P1 – Even frame pacing (first, largest visible gain)
1. **Immediate rule for `auto`:** generate only if the refresh rate is a whole
   multiple of the doubled cap (120, 240 Hz at 60 fps). Otherwise FG off. Today
   `auto` generates from 100 Hz, which is wrong for 144, 165 and 180 Hz.
2. The ~62 fps limit is void (section 1): repeat in the world and find what
   limits the game there. Without 72 or 90 fps, 144 and 180 Hz cannot be filled.
3. Replace dxwrapper's fixed limiter with our own in the host: cap derived from
   the display (45 or 90 at 180 Hz, 72 at 144 Hz), steady time base, pacing the
   present instead of the frame start. Compare 45 → 90 with 60 without FG: AMD
   names 30 fps as minimum input for FG 4.0.2, but latency gets worse.
4. Reduce game frame time scatter; then tune FFX margin/variance again.
5. VRR and borderless: test tearing/VRR and AMD's driver-assisted pacing
   (RX 9000, Adrenalin 26.10.1 or newer, borderless, VSync off).
6. Check the waitable spin of
   [issue 206](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/206)
   (one core at 100 %), because we use swap latency 1.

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
backs up the copy's profile; in these runs saves and options were unchanged and
DXVK was restored afterwards.
