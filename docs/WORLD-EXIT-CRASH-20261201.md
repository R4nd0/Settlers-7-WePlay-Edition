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

## Root cause (Ubisoft History, verified 2026-12-01 evening)

The existing CDB logs of real occurrences (`c30`, `c46` Steam; `c42`
Ubisoft) all fault in StormMM `free` (`D351D0` → unlink `D35AA0`,
`mov [edx+30h],eax` with `edx = 0`) with the same caller chain:

main loop `EC7289` → `675177` → `C8BECF` → OnlineCore shutdown sequence
(`EB73E3…EB7438`) → registry shutdown `E6E7F0` → `E580F0` → `D351D0`.

`E6E7F0` drains the OnlineCore object registry at `[13785C0]`
(`{first, last, end, count}`, objects linked through their first dword):
while `count != 0` it unregisters `last` (`E6E630`) and passes it to StormMM
`free`, which unconditionally unlinks the header at `object - 34h`.

`tools/graphics_lab/stormmm_inspect.py` (read-only) showed in owned clients:

- The allocator's block ring is intact throughout a session (~38.7k blocks,
  closed, no broken link) — there is no general heap corruption.
- Of 38 registered objects, only 8 are own StormMM blocks. **30 are embedded
  in arrays** (two regions, element stride `88h`) and have no allocation
  header at `object - 34h`.
- During a regular exit the owners unregister them in earlier shutdown steps
  (count 38 → 24 → …). A CDB breakpoint in the drain loop (`E6E81E`,
  `s7-stormmm-20261201-claude-04`) **never fired** on a clean exit: the
  registry is already empty when `E6E7F0` runs.

In every crash the drain loop *did* run and passed an object whose "header"
was not one (`c42`: object `2C60BF8C`, header next `0`, prev `31286E5B` —
plain data). So the crash happens whenever an embedded (or already released)
registered object is still registered when the shutdown sequence reaches
`E6E7F0`; StormMM then unlinks arbitrary memory. Why an owner sometimes has
not unregistered yet (which earlier shutdown step is skipped or deferred,
e.g. by the offline UbiServices session state) is not established; it is
timing-/state-dependent and did not occur in 26 owned exits today.

## Defensive fix (History adapters)

`native/offline_bootstrap.cpp` replaces only the drain loop's `CALL E580F0`
at `E6E826` (`E8 C5 98 FE FF`) with `FreeRegisteredObject`. Under the
allocator's own recursive lock (`135DB88`) it calls the original tagged free
only when `object - 34h` is a verified ring member (`next`/`prev` non-null and
both neighbours link back; reads are SEH-protected). Any other object stays
unregistered (`E6E630` already ran) and is left unreleased — at process exit
that is a harmless leak instead of an unlink through arbitrary memory.

| Edition | Drain CALL | Free wrapper | StormMM free | Lock | Source |
|---|---|---|---|---|---|
| Ubisoft History | `E6E826` `E8 C5 98 FE FF` | `E580F0` | `D351D0` | `135DB88` | original EXE |
| Steam History | `E6DB86` `E8 A5 99 FE FF` | `E57530` | `D34800` | `135AC78` | decoded image of an owned lab client (single match) |
| Gold 1.12.1396 | — | — | — | — | no matching drain loop in the image |

The patch is part of the guarded `Patches` set: a changed call site rejects
the whole install before anything is written. Synthetic verification:
`bootstrap_patch_tests` 950 checks (linked block freed under the lock;
array element, crash-shaped header `next = 0`, a neighbour that does not link
back and `NULL` skipped; for both editions), `steam_profile_tests` 668 checks.

In-game effect cannot be demonstrated directly: on a regular exit the
patched site never executes (registry already empty, see above), and the
lab copies still carry the adapter of 2026-11-12. The fix takes effect with
the next adapter build that installs it.

## Practical consequence

Lab automation (`s7_measure`) exits through `system.exitApi()` by default;
`--exit close --dwell N` reproduces the Alt+F4 path for further attempts.
`python -m tools.graphics_lab.stormmm_inspect <case> --until-exit --interval 1`
records the registry until the client ends.
