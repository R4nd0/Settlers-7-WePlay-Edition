# Multiplayer stalls until the mouse moves

Reported on rc4.14 (Ubisoft History, 2 humans, ~350 inhabitants): late in a
match the game repeatedly froze until the camera or mouse moved; after about
five seconds without input the other side reported the player as blocking.
Settlers moved in jumps.

## Cause

The local platform reports `UPLAY_USER_IsInOfflineMode() = 1`
(`native/local_platform.cpp`). The game stores that answer in
`UPlay::UPlayAdapter+80` (constructor `4C7F65`, object `[13789D0]`, vtable
`112BE3C`). Its main loop (Ubisoft History image):

| Site | Behavior |
|---|---|
| `EC7565`..`EC75AC` | `PeekMessageW` loop; **per message** it calls adapter slot +4 (`4C8010`) → `UPLAY_Update` |
| `EC7632` | **per frame** asks adapter slot +28 (`4C7CE0`, returns the offline byte) |
| `EC763C` | when offline, skips `52B360` → `ECA140` → `ED7950`, the original network update (master `ED3BA0`, core `CBC710`) |

With the original platform offline and no replacement, the network update
would never run. WePlay's `PumpOfflineBootstrap` supplies it from
`UPLAY_Update`, i.e. only while window messages arrive. A player who only
watches produces no messages, so neither turn data nor acknowledgements are
pumped: lockstep stalls until any input arrives. Early in a match the player
clicks constantly, which hid the problem.

The application states' `Update()` never returns 1 in game (`GUIOnly`
`53A790`, `GraphicsAndLogic` `53AA50`, `Editor`, `TriggerRestart` `53C9B0`
all return 0), so the loop's `WaitMessage` at `EC75CC` is not involved.

## Simulation load ruled out

The reporter's save (turn ~44,200) loads in single player on an isolated lab
copy with the rc4.14 adapter. Without any input it holds the nominal
10 turns/s (minimum 8.4 per 0.5 s window). A main-thread stack sampler puts
the tick loop at 2.8 % of wall time (≈2.8 ms per tick, 9800X3D) against a
100 ms budget; the main thread uses 14 % of a core. A reference late-game
save measures 1.2 ms per tick. The reporter's replay has 44,112 turns over
77.8 minutes (9.45 turns/s), consistent with stalls rather than load.

## Change

Only the five-byte per-frame query `MOV EDX,[EAX+28]; CALL EDX` at `EC7632`
is replaced (`QueryOfflineModeAndPumpFrame`). It calls the adapter's own slot
+28 and returns that answer unchanged. Only when the answer makes the loop
skip the native update, and only for the exact platform object and vtable on
the bootstrap thread after initialization, it calls `PumpOfflineBootstrap()`
once, preserving `GetLastError`. The pump keeps its thread, reentrancy and
natural-core-progress guards; `UPLAY_Update` still pumps per message.
`IsInOfflineMode`, the offline byte and the native update path stay original.

| Edition | Site | Original bytes | Source |
|---|---|---|---|
| Ubisoft History | `EC7632` | `8B 50 28 FF D2` | original EXE |
| Steam History | `EC6D22` | `8B 50 28 FF D2` | decoded image of an owned lab client (single match; its getter `4C7B80` reads `[1375AC0]`, vtable `112A3A4`, slot +28 `4C7E40` = `mov al,[ecx+80h]; ret`) |

Gold is not affected by this path; its platform bridge is separate.

## Verification

Synthetic (build `-PlatformIndependent -GameDirectory -NeoLogistics
-CrossplayRoom`): `bootstrap_patch_tests` 3186 checks (install, rollback,
neighbour canaries; original answer kept, one pump only when offline, none for
another object, vtable, thread, uninitialized or disabled probe,
`GetLastError` preserved), `steam_profile_tests` 2085 checks with the new
Steam mapping, all other suites pass.

## Release adapter

Built from a clean `git archive` of `a19dbb6` (no uncommitted working-tree
sources) with `native/build.ps1 -PlatformIndependent -GameDirectory
-NeoLogistics -CrossplayRoom`: `uplay_r1_loader.dll`, 1,093,120 bytes, SHA-256
`5fd5aeb3aa96ce14e1f2b581a2a5ed251dc5127218b2b0d0fbeb3120c137b8ed`
(`HISTORY_FRAME_PUMP`). It is the shipped History pin
`HISTORY_PINS[(True,True)]` for Ubisoft and Steam History; the rc4.14 adapter
`6a1db…` (`HISTORY_SAVED_REPLAY`) moves to the legacy pins so existing copies
stay readable and repairable. Mixed-room and graphics admission accept both.
The three other `HISTORY_PINS` variants are not shipped by current packages
and are unchanged. Gold's adapter is unchanged.

All native suites pass on this build (bootstrap 3186, Steam profile 2085,
local platform 94, …); the 28 Python test modules that import the pin
modules pass (464 tests, 12 skipped).

Observed in game (isolated lab copies, no mouse or keyboard input):

- Ubisoft History: the reporter's save loads; 9.99 turns/s over 30 s; regular
  exit code 0, profiles and binaries unchanged.
- Steam History: menu, a lab save loads, regular exit code 0; the lab copy's
  original adapter and manifest were restored byte-exactly afterwards.
- The project owner played the reporter's save with the earlier working-tree
  candidate (`9d4d355d…`, same fix) and reported that it works.

A two-client match without input on separate PCs is the remaining field check.
