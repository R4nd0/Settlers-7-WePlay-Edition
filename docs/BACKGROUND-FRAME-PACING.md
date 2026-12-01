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
original Ubisoft and Gold images (`test_on12_background_pacing`).

In-game, without any mouse input: each client loaded a save through the Lua
bridge (now supporting all three editions), a separate owned window took the
focus, and PresentMon measured 12 s per state; the lab tool wrote and
restored the same byte in the running client:

| Edition | Unfocused original | Patched | Restored |
|---|---:|---:|---:|
| Steam History (`sgs24`, DXVK) | 5.00 FPS | **28.26 FPS** | 4.98 FPS |
| Gold 1.12.1396 (`sgg24`, DXVK) | 4.98 FPS | **28.91 FPS** | 5.01 FPS |

Both clients exited normally (code 0) with unchanged profiles and binaries.
The production adapters install the patch at startup (`offline_bootstrap.cpp`
for both History images, `gold_background_pacing.inc` for Gold).
