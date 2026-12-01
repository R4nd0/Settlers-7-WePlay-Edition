# World-exit crash after On12 measurements (investigation, 2026-12-01)

## What was observed

Two lab clients of the D3D9On12 upload-replacement work (2026-12-01 morning)
ended with `0xC0000005` when closed with Alt+F4 inside the loaded world after
the 15-minute measurement budget had expired:

- `on12-direct-constant-game-20261201-01` (upload replacement active)
- `on12-direct-constant-control-game-20261201-01` (**control without** the
  upload replacement)

No Windows Error Reporting event was recorded for them. Profiles, options
and binaries were restored in both cases.

## Assessment

- **Not caused by the upload replacement:** the control build without it
  crashed in the same way.
- **Known, older and renderer-independent:** `DEVELOPMENT-HANDOFF.md`,
  `AMBIENT-OCCLUSION-LAB.md` and `GRAPHICS-QUALIFICATION.md` record the same
  world-exit access violation for original UI exits and Alt+F4 under DXVK,
  plain D3D9 and SDK builds, with CDB evidence of a heap allocation header
  that was already malformed at unlink (corruption earlier in the session).
- **The budget end changes nothing:** `game.py` keeps ownership, memory
  monitoring and services alive after `graphics-measurement-budget-ended`.

## Reproduction attempts

All lab clients of 2026-12-01 afternoon exited with code 0 and full
restoration (22 clients):

| Exit path | Clients | Exit code |
|---|---:|---|
| Lua `system.exitApi()` (in world) | 12 | 0 |
| `WM_CLOSE` in world (Alt+F4 path) | 4 | 0 |
| Game menu "Zurück zum Desktop" | 2 | 0 |
| Steam lab client `WM_CLOSE` (menu) | 2 | 0 |
| Other early lab runs | 2 | 0 |

These sessions were 2–4 minutes long; the crashing ones ran ~15 minutes with
many captures. A matching long session (`s7-long-close-20261201-claude-01`:
load, FPS capture, scene burst, 10 further minutes in the world, then
`WM_CLOSE` like Alt+F4) also exited with code 0 and full restoration, so the
crash did not reproduce in 23 attempts today.

## Practical consequence

Lab automation (`s7_measure`) exits through `system.exitApi()` by default;
`--exit close --dwell N` reproduces the Alt+F4 path for further attempts.
A root cause needs a crash dump of an actual occurrence (`crash_watch.py`
attaches CDB to an owned client) — the corruption happens before the exit.
