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

In-game verification of the candidate needs its adapter hash admitted by the
lab launcher/installer pins (a release decision); see the handoff.
