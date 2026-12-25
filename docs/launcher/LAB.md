# Test laboratory

How several game clients run on one PC for tests, which rules a diagnostic run follows, and two findings about the game process: the slow-down without focus and the crash when leaving the world.
State: rc4.20. Laboratory builds never go into a package. Mixed three-edition rooms and the LAN lobby lab have their own tools; see [`tools/lan_lab`](../../tools/lan_lab/README.md) and the [crossplay lobby](../PUBLIC-CROSSPLAY-LOBBY.md).

## Rules for every run

- Use only separate game copies under `work/`. The original installation stays unchanged.
- A separate EXE does **not** separate the shared Documents profile or its autosave. Find out the real options and save paths, back them up, and check them after the game closed. Never put an older backup over a newer save.
- Do not replace an adapter that is loaded. Check the paths of the running processes first.
- Stop only processes the run started, after checking PID, start time, path and hash.
- Start games in a window, never full screen.
- Close the game normally. A forced end is not a passed run.
- Report behaviour seen in the game separately from synthetic tests. A menu, a lobby, a connection or an ACK does not prove a working match.
- x20 speed is good for finding faults. It does not qualify a release.
- Do not log account data, names or packet contents. Observers read only typed counters.
- An empty process list taken with restricted rights proves nothing: Windows hides processes. In a restricted process loopback connections can fail with WinError 10013; that is the environment, not the product.

Diagnostic control goes through the Lua bridge and widget IDs. Screen capture and clicks were unreliable: capture failed with `FrameArrived timed out` while the game ran on.

## Diagnostic memory policy

Owner decision, 2026-11-26, for all diagnostic runs: **memory monitoring only observes.**

- No start is refused and no game is stopped because of free memory, commit headroom, recorded pressure or a failed monitor. Do not add private memory limits to new scripts.
- `observe_host_memory` and `DiagnosticSentinel` in `tools/d3d11/memory_guard.py` return the true values or say that a value is not available. A failed monitor still writes a fresh heartbeat; an error while writing the report is not fatal.
- A run under memory pressure is reported as such. Continuing does not make the measurement healthy.
- Checks of hashes, ABI, ownership, isolation and restoration stay mandatory.
- Normal starts by players use other rules, see [Memory check](LAUNCHER.md#memory-check).

Older texts that name a 4-GiB threshold are superseded.

## Two or three clients on one PC

`tools/local-pair` derives fixed laboratory EXEs from the original Ubisoft EXE.

| Slots | Address per slot | Build option |
| --- | --- | --- |
| A, B | 127.0.0.2, 127.0.0.3 | `-LocalPairLab` |
| E, F, G | 127.0.0.2, 127.0.0.3, 127.0.0.4 | `-LocalPairLab -LocalThreeLab` |

Each game binds UDP 3074, 6200 and 9103, so each needs its own address. No Windows adapter, hosts file or firewall setting is changed.

- `lab_executable.derive(original, slot, three_clients=False)` changes the mutex name and the profile folder below Documents. The original folder name has a 36-byte slot: 33 characters and 3 NUL. The laboratory name has 34 characters and 2 NUL. For this, nine guarded length operands change (34 to 35, 33 to 34). The next text (`\DLC`) stays. The whole result is checked by hash.
- The normal adapter refuses these EXEs. The laboratory adapter refuses the original.
- `python tools/local-pair/check_executable.py <original-EXE>` tests the derivation.
- The local service needs its own build with `-p:DefineConstants=S7_LOCAL_PAIR_LAB`. Only this build reads `S7_LOCAL_PAIR_ADDRESS`.

```powershell
native/build.ps1 -OutputDirectory work/<new-folder> -LocalPairLab -LocalThreeLab -LocalNetworkPump -GameDirectory -ResumeCatchup -NeoLogistics
```

`-PlatformIndependent` and `-LocalPairLab` exclude each other. The start scripts of single runs are private and stay under `work/`.

**Order for a resumed match:** the same patched `Interface.bba` on all copies, start the service, the host, the guests; wait until all guests sit on their saved places; then Ready. Watch the end of the save transfer and the loading display on every client before time is measured.

### Compare the simulations

`python tools/local-pair/replay_crc.py <replay1> <replay2> <replay3> [--min-common-checksums N]`

- Needs exactly three different replays of the **same** reload, at most 64 MiB each. It compares the checksum records (event `0x44A67F59`). Exit code 1 means a difference or too few common records.
- Set the minimum so high that the known fault position is covered. Example: the History autosave of turn 27,001 needed 3,195 records for the first two reported faults and 8,608 for the faults at turns 30,195 and 35,607 (first difference at record 8,605).
- Clients at the same loaded turn prove nothing. The turns must advance on each client, and common checksums must exist.

### What was observed

On one PC two Ubisoft clients joined, loaded the map and played, with each slot as host. Five minutes with actions on both sides showed no desync message. A run of 600 s with two AI players went beyond turn 5100. These runs say nothing about two PCs, packet loss or long matches.

### How the peer connection starts (Ubisoft addresses)

Found while joining in the pair laboratory. Useful when a join hangs with "session error 0" or `link-reach-failed`.

1. Two clients on the same loopback address: the host's descriptor is refused, then the join ends with `link-reach-failed`. Separate addresses are needed.
2. The blocking wait for the join (`ED68B9..ED68D3`) calls only `ED3BA0` and sleeps. It never returns to `UPLAY_Update`. The local network pump must therefore run inside this loop (call at `ED68C4`).
3. `C97FE0` calls `BAF5D0` only when the master state is above 1. With `network+30 = 1`, `ED3BA0` leaves out the `CB90C0` phases 1 and 2. The pump supplies both.
4. The manager tick is `ED7A40`/`ED7A47`. Vtable `10934EC+14C` leads to `CA6380`, which finishes jobs and calls their callbacks.
5. **Cause of the hang:** the pump stopped for ever after one natural update of the owner (`C956C0`), because a flag remembered it. The host's main queue kept ten events. Now the pump watches the scheduler's frame counter (`+78`): it pauses while the counter moves and continues when it stops.

| Step of a join | Address |
| --- | --- |
| Player event RequestJoin | `B64190`, vtable `1087F1C` |
| Player handler | `B833E0`, called at `B7D92F` |
| Event RequestTicketSessionId | `B643C0`, vtable `108737C`; initialised by `C0BC30`, dispatched at `C0E809` |
| Dispatchers of the scheduler: Echo, PlayerManager | `C0CD90`, `B7D570` |
| Session lookup | `C25610`, then `C24BC0` |
| Transport to the host | `C2BEB0`, `C0BAE0` (thiscall, `RET 1C`) |
| Host receives and approves the request | `C22790`, `C223F0`, `C15E80` |
| Player ticket, then JoinRequest | `B86710`, routed at `B86886` to `CFA5E0` |
| The game's own gate "full or in game" (`+C0`) | `ED3070`, otherwise `CA36C0` |

`D49B10` is stdcall with seven arguments (`RET 1C`). A positive result there, or an accepted link, only means that the request started.

## Offline tests and launcher tests

| Command | What it does |
| --- | --- |
| `python tools/testing/run_offline.py [--focused\|--updates]` | Source tests on Windows. Blocks child processes, sockets, registry and DLL loading. Output in `work/offline-source-tests` |
| `tests/LauncherBackendTests` | Process limits and protocol of the launcher |
| `S7Launcher.exe --self-test <folder>` | Draws and checks all pages without a game |
| `python -B -m unittest discover -s tests -p <pattern>` | Single suites. Lua suites need `lupa` on `PYTHONPATH`; without it they are **skipped and still report OK**, so read the number of skipped tests |

Setup built with `InstallerTest` accepts `/WePlayPackageTest=` with the points `tamper-stage`, `before-swap`, `after-old-moved`, `after-new-moved` and `after-final-check`. It interrupts the package swap there. The public Setup does not have this option.

## Measuring in the game

`tools/graphics_lab/s7_measure.py` starts a laboratory copy, loads a save through the Lua bridge, measures and exits. Important options: `--output work/<new>`, `--bridge-build <folder>`, `--variant` (repeatable), `--exit lua|close`, `--capture-seconds` (15), `--dwell`, `--bursts`, `--frame-limit` (60), `--upscale`, `--keep-inactive-sleep`.

## Background frame pacing

S7 slows down when its window is not active. Moving the mouse to a second screen is enough.

The window procedure (`EC7790` in Ubisoft History) turns `WM_ACTIVATE` (inactive or minimized), `WM_KILLFOCUS` and `WM_MOUSELEAVE` into one event. Its handler `53AFD0` sets the inactive flag at `+96`. In single player the consumer at `53AC39` then calls `Sleep(50)` in every frame. The network mode has its own branch.

WePlay changes only the jump, so that the loop always takes the path of a focused window. The flag and all its other readers stay original.

| Edition | Flag test | Patched jump | `Sleep(50)` |
| --- | --- | --- | --- |
| Ubisoft History | `53AC39` | `53AC40`: `74 2F` to `EB 2F` | `53AC69` |
| Steam History | `53A229` | `53A230`: `74 2F` to `EB 2F` | `53A259` |
| Gold 1.12.1396 | `5A6967` | `5A696E`: `74 36` to `EB 36` | `5A699E` |

The flag test, the jump and the `Sleep` call must all match. Otherwise the whole patch set is refused before anything is written. Code: `BackgroundPacingPatch` in `native/offline_bootstrap.cpp`, `native/gold_background_pacing.inc`.

Measured in the game without focus (DXVK, 12 s per state):

| Edition | Original | Patched | Restored |
| --- | --- | --- | --- |
| Steam History | 5.00 FPS | 28.26 FPS | 4.98 FPS |
| Gold | 4.98 FPS | 28.91 FPS | 5.01 FPS |

The Gold release adapter reached 28.42 FPS. For a running laboratory client without the patch: `python -m tools.graphics_lab.on12_background_pacing <case> [--restore]`.

## World-exit crash

Sometimes the game ended with `0xC0000005` when it was closed inside a loaded world. The crash is old and does not depend on the renderer: it appeared with DXVK, plain D3D9 and On12, and in control builds without the feature under test.

### Cause

The fault is in the game's own allocator (StormMM): `free` (`D351D0`) unlinks a block at `D35AA0` with `mov [edx+30h],eax` and `edx = 0`. The call chain (Ubisoft) is:

`EC7289` -> `675177` -> `C8BECF` -> `EB73E3..EB7438` -> `E6E7F0` -> `E580F0` -> `D351D0`

- `E6E7F0` empties a registry of OnlineCore objects at `[13785C0]` (`first, last, end, count`). While the count is not 0, it unregisters the last object (`E6E630`) and frees it.
- `free` expects a block header at `object - 34h` (next at `+2Ch`, previous at `+30h`, the allocator pointer at `135D9F0`).
- Of 38 registered objects only 8 are blocks of their own. The other 30 lie inside arrays (distance `88h`) and have no header. When one of them is still registered, `free` unlinks through unrelated memory.
- In a clean exit the owners unregister everything earlier (38, 24, 0) and this loop never runs.
- The allocator's ring of about 38,700 blocks was intact. **It is no general heap corruption.** Earlier notes that say so are superseded.

Open: why an owner sometimes has not unregistered yet. The crash did not come back in 26 own exits, including one after 10 more minutes in the world.

### Fix

`FreeRegisteredObject` in `native/offline_bootstrap.cpp` replaces only the free call of this loop. Under the allocator's lock it frees an object only when both neighbours in the ring point back to it. Every other object is left alone; at process exit this is a harmless leak.

| Edition | Replaced call | Wrapper | `free` | Lock |
| --- | --- | --- | --- | --- |
| Ubisoft History | `E6E826`: `E8 C5 98 FE FF` | `E580F0` | `D351D0` | `135DB88` |
| Steam History | `E6DB86`: `E8 A5 99 FE FF` | `E57530` | `D34800` | `135AC78` |
| Gold 1.12.1396 | no such loop in the image | - | - | - |

A changed call site refuses the whole patch set. The logic is covered by synthetic tests. Its effect cannot be shown in a normal exit, because the loop does not run there.

### Look for it again

- `s7_measure --exit close --dwell <seconds>` closes the window inside the world, as Alt+F4 does. The default exit is the Lua call `system.exitApi()`.
- `python -m tools.graphics_lab.stormmm_inspect <case> --until-exit --interval 1` records the registry until the client ends. It only reads, and works only with the Ubisoft laboratory EXE.
