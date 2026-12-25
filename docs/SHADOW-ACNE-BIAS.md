# Shadow acne flicker on rocks and buildings: caster depth bias

Source change, verified locally on 2026-12-03 (task t15). The fix sits in
the original D3D9 shadow path, so it applies equally to the DXVK release,
native D3D9 and the D3D9On12 lab. It changes one render-only value and
no simulation, save or network state, so mixed peers are unaffected.

## Symptom

Fine diagonal hatching (moiré) on lit rock faces, tent walls and other
building surfaces. With a still camera it shows up as a fixed pattern. When
the camera moves, or with TAA/FSR jitter under On12, the pattern flips
between frames and reads as flicker. On12 makes it much stronger. The
user reported it in the original game, under DXVK and with every setting.

## Cause

High and medium shadows are deferred cascaded shadow maps: a 2048 D16 depth
map per cascade, with a 16-tap rotated PCF kernel in `Shadow/MaskShader`. In
this path the caster vertex shaders apply no bias (`DEFERRED_SHADOW` in
`Entity.inc`/`Cliff.inc`). The only bias is two render states. The two
cascade shadow-map functions push them from fixed globals:

| Edition | Readers | `D3DRS_DEPTHBIAS` | `D3DRS_SLOPESCALEDEPTHBIAS` |
| --- | --- | --- | --- |
| Ubisoft History | `9115C9`, `911DCD` (`PUSH [g]; PUSH C3h`) | `1318B88` = 1e-5 | `1318B84` = 1.0 |
| Steam History (decoded) | `911399`, `911B9D` | `1315BE0` = 1e-5 | `1315BE4` = 1.0 |
| Gold | `8110C8`, `81196E` (`MOV ECX,[g]` … `PUSH C3h`) | `10BF494` = 1e-5 | `10BF498` = 1.0 |

Nothing else reads or writes these globals in any of the three images.

- **The constant bias is below one depth step.** One D16 step is
  1/65536 ≈ 1.53e-5, and the light projection spans the whole far range in
  depth. A live read of cascade 0 showed a texel of 0.83 world units but a
  depth step of ~1.4 units. Rounding the caster depth therefore leaves
  self-shadowing on surfaces at slanted light angles. The 1.0 slope term
  does not cover the 16-tap kernel footprint.
- **The light-space depth offset moves with the camera.** The cascade
  projection is already snapped to shadow texels in X/Y, measured as exact
  1/1024 steps in a live read. The depth offset is not snapped, so the D16
  rounding shifts with every camera move or jitter, and the acne pattern
  flips with it.
- **Why On12 amplifies it.** D3D9On12 converts the bias as
  `(INT32)(DEPTHBIAS * 65536)`
  (`9on12PipelineStateStructures.h`, `DepthBiasFactorFromDSVFormat`), which
  truncates the game's 1e-5 (0.655 steps) to **0**. DXVK passes 0.655 steps
  through as a float. Native drivers convert in their own way. On12
  therefore has no constant bias at all. TAA jitter flips the acne every
  frame, and accumulation halves the flicker but cannot remove it.

The dark zigzag bands on rocks are **not** shadow. They stay unchanged with
SSAO off and with shadows off; they are the triplanar detail texture of the
`Cliff` rock shaders. The terrain variance shadow map, written by `Cliff` and
`Mountain` casters into a separate moments target, has ~59 units per texel
and cannot produce the fine pattern. A larger slope factor alone (2.0) only
partly removed the flicker.

## Fix

`native/visual_detail.inc` (Ubisoft/Steam History) and
`native/gold_visual.inc` (Gold) set the constant caster bias to **four exact
D16 steps, 2⁻¹⁴ = 6.1035156e-5** (rc4.16 shipped two steps). The slope factor
stays at 1.0. The value is an exact integer (4) in every renderer's
conversion, including the
truncation in D3D9On12. Guards:

- Both readers must be the exact original instructions, with the relocated
  operand pointing at the global and the following `PUSH D3DRS_DEPTHBIAS`.
- The global must still hold the original 1e-5 bytes.
- Steam uses its own decoded addresses and guard entry in `steam_history.h`.
- The existing executable hash/PE checks, transactional write and rollback
  stay unchanged.

The patch is on by default. `S7_ORIGINAL_SHADOW_BIAS=1` keeps the original
value for A/B comparisons, and other values are refused.

## Evidence

Lab copies with Ubisoft History save slot 68, at the rock and castle area the
user picked. Bias values were switched live in the owned test process, with
the same bytes as the adapter patch. Images are under `work/sfl-20261203-*`
(private).

| Renderer | Observation |
| --- | --- |
| On12 with FSR/TAA (user configuration), paused game | The flicker spot on the rock varied in brightness by 151.7–171.7 over 40 frames. With 2 steps it held 172.7–172.9, and with 4 steps 172.8–172.9. Slope 2.0 alone gave 168.8–173.1. Switching back to the original brought 151.4–171.7 again. In a live ORIGINAL↔FIX switch (8 s each, four times) the user confirmed the flicker is gone with the fix and reported no new defects. |
| Native D3D9 (dxwrapper) | Static diagonal acne hatching on the tent wall. It disappears with the fix; high-frequency energy in that region drops from 19.6 to 18.2, and each repeat is identical to 0.00. PresentMon, 10 s each: original 56.7/56.4 fps, fix 57.1/56.5 fps. |
| DXVK 3.1.1 (release renderer) | The same, weaker tent hatching (HF 19.7 → 18.3, repeat deviation 0.5). This matches DXVK keeping 0.655 steps instead of 0. |
| Steam History, DXVK | The live write to the decoded global `1315BE0` controls the cascade shadows: an extreme value removes the tree shadows, and the original value restores them. |

Bias steps under On12 with cycling FSR jitter (dev.5 renderer, paused, user
profile copy, 2560x1440, 16 full-rate tiles of 3 s; flicker = pixels with
reversals of at least 3 grey levels each way), 2026-12-05:

| Bias | Flicker pixels | at least 1/s |
| --- | --- | --- |
| 2 steps (rc4.16) | 0.363 % / 0.366 % (repeat) | 0.246 % / 0.264 % |
| 4 steps | 0.208 % | 0.131 % |
| 4 steps, slope 2.0 | 0.213 % | 0.135 % |

The remainder is jitter shimmer that the On12 jitter hold removes
([ON12-STATIC-VIEW-STABILITY.md](ON12-STATIC-VIEW-STABILITY.md)). A slope
factor would need new reader guards in all three images and measured no gain.

Synthetic checks: 367 visual-detail, 3212 bootstrap patch, 2108 Steam
profile and 3744 shadow filter checks; the Gold startup fixtures cover the
new guards, with each byte of both readers and the original value corrupted
independently.

All lab runs ended normally (exit 0). The 30-minute On12 budget run ended
through its budget, and in every run profiles were unchanged and options
restored.

## Limits

- Gold was checked statically and with fixtures only; no Gold lab client
  was run.
- The fix removes self-shadowing acne, not the general softness or animated
  tree shadows, which still move with the wind.
- Two steps is the smallest measured value that removed the flicker. A
  larger bias was not needed; four steps looked the same with more risk of
  detached contact shadows.
- The adapter pins in launcher and installer change only with the next
  release build.

## Trees, checked again with the remaster (2026-12-25)

One start each with `S7_ORIGINAL_SHADOW_BIAS=1` and `0` (History test copy, On12, 1920x1080, FSR Quality). On trees the
two do not differ measurably: second difference in time during a slow pan 0.95 against 1.01 in the forest and 1.87 against 1.86 at near
trees with the remaster off, 1.26 / 1.28 and 2.28 / 2.25 at Full. Standing still in a paused game, at most
0.17 % of the pixels flicker in any state. The four steps were read back from the running game; the
original value was not. The pulsing crowns that Full added had another cause
([REMASTER-FRAME-CONTRACT.md](REMASTER-FRAME-CONTRACT.md), "Calm tree crowns").
