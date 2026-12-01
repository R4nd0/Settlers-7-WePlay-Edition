# Full frame rate without window focus

S7 slows down whenever its window is not active. In the Ubisoft History image
(SHA-256 `4ef51632…df64f`) the window procedure at `EC7790` turns
`WM_ACTIVATE` (inactive or minimized), `WM_KILLFOCUS` and `WM_MOUSELEAVE` into
one focus event. Its handler at `53AFD0` stores an inactive flag at `+96`. The
per-frame consumer at `53AC39` then calls `Sleep(50)` in single-player mode;
in network mode it takes a separate inactive branch. Moving the mouse to a
second monitor is therefore enough to trigger it.

## Change

`BackgroundPacingPatch` in `native/offline_bootstrap.cpp` turns only the
consumer's `JE` at `53AC40` into `JMP` (`74 2F` → `EB 2F`). That is exactly the
continuation the focused path already takes. The flag, the focus events and
every other reader stay original. Installation requires the original flag test
at `53AC39`, the `Sleep(50)` push/call at `53AC69` and the original branch;
any difference rejects the whole patch set before anything is written.

## Steam History and Gold (2026-12-01)

The same consumer exists in both other editions, with byte-identical structure:

| Edition | Flag test | Patched JE | `Sleep(50)` | Source of the bytes |
|---|---|---|---|---|
| Ubisoft History | `53AC39` | `53AC40` `74 2F` → `EB 2F` | `53AC69` | original EXE |
| Steam History | `53A229` | `53A230` `74 2F` → `EB 2F` | `53A259` | decoded image of an owned lab client (single match) |
| Gold 1.12.1396 | `5A6967` | `5A696E` `74 36` → `EB 36` | `5A699E` | original image `76ae5c8a…` |

Steam uses the existing `steam_history.h` mapping and guard tables, so the
same `BackgroundPacingPatch` and guards apply. Gold installs it from
`native/gold_background_pacing.inc` through `GoldInitialize`, guarded by the
flag test, the branch and the `Sleep(50)` push/call.

Verification: `steam_profile_tests` 656 checks (address mapping, install,
rollback), `gold_startup_tests` pass including the new install/rollback and
six guard-mutation cases, and the lab tool's per-edition guards match the
original Ubisoft and Gold images (`test_on12_background_pacing`). In a running
Steam lab client the tool wrote, verified and restored the byte. The Steam
main menu runs at 60 FPS unfocused even without the patch — the sleep applies
in a loaded map — and loading a map there needed computer control, which was
declined, so the in-game Steam FPS effect is not measured. No launchable Gold
copy was available, so Gold is verified offline only.

`tools/graphics_lab/on12_background_pacing.py` applies or restores the same
byte in one running, owned lab client (PID, creation time, path, SHA-256 and
surrounding bytes are checked), so lab copies with an older loader can be
measured without rebuilding.

## Verification, 2026-12-01

Synthetic: `bootstrap_patch_tests.exe` passes 924 checks, including install,
rollback and rejection when any of four guard bytes changes; Steam profile
tests pass 642 checks unchanged.

Actual game, isolated Ubisoft History lab copy, same scene, 1080p native,
FSR 4.1, four-core budget, 15 s PresentMon captures. Focus was taken by a
separate owned helper window, not by input to the game:

| State | Window focus | FPS | Mean frame |
|---|---|---:|---:|
| Original | focused | 15.08 | 66.3 ms |
| Original | unfocused | 5.00 | 199.9 ms |
| Patched | unfocused | 15.09 / 15.11 | 66.2 ms |
| Restored original | unfocused | 5.01 | 199.7 ms |
| Patched | focused | 15.10 | 66.2 ms |

The client exited normally (code 0) with unchanged profiles and binaries.
Network-mode behavior while unfocused was not exercised.
