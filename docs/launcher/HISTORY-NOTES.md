# Lessons from the release notes

Technical findings that stood only in the notes of rc2 to rc4.20: faults that could come back, how to recognise them, and measured limits.
State: rc4.20; every fault here is cured unless it says "open". What changed for players is in the [changelog](../../CHANGELOG.md).
Causes of desyncs are collected in [DESYNC-AND-CRASHES](../network/DESYNC-AND-CRASHES.md), room and save details in [MIXED-ROOMS](../gold/MIXED-ROOMS.md) and [SAVED-GAMES](../network/SAVED-GAMES.md).

## Rooms and lobbies

### Room ends about 10 seconds after a guest joins

- **Cause:** the fourth argument of `SessionCreate` is the original literal 2 (multiplayer), not the number of seats. The room menu passed the map's seat count. On maps with more than two seats the game filled the guest's local lobby with computer seats and opened them late; these events threw the guest off its own seat. It never sent its configuration receipt, and the host closed the room after 10 s.
- **Rule:** always pass 2 there. Test with a map that has more than two seats.

### Loading screen that does not close

The match runs on behind the loading screen. Two causes had the same picture, both only with the simple main menu:

1. The game built its interface only if a map was already loaded at the start. With the 3D menu that was, by chance, the menu world. Now it waits for the room's map and builds the interface once.
2. A match counted as present only after the replay clock fell back from the running menu world. The simple menu has no world, its clock stands on turn 1, so the rule could never be met. NEO then refused the start inside `game.startNetwork`, which stops the scripts without a message. A standing clock now counts as "no menu world". A refused start leaves `crossplay-world-refused` in `native-status.txt`.

**Rule:** test every room change with the simple menu **and** the 3D menu. The simple menu is the default for players.

### Room ends while the map loads

The host's launcher checked the lobby connection four times a second and started a Windows helper program each time. On a PC busy with loading, one check was too slow and the launcher closed the room. Now it checks at most every 2 s, and one slow check does not end the room. Never tie a room's life to a single timed call into another process.

### Launcher uses another PC's session service

With two WePlay PCs on one network, the launcher attached itself to the local session service of the other PC. Sessions were then created on the wrong PC, creating a match could fail, and the game crashed when someone joined. For lobbies in the game a launcher uses only its own service. A different WePlay version on the network must not block the start.

### "Connecting" takes up to 40 seconds

30 of 37 s were cold reads from a hard disk that had stopped: EasyTier check 13.9 s, loading the copy 6.8 s, Windows helper 15.7 s, against 0.3 to 0.9 s each when warm. `DiskWarmer` in the late-join backend reads those folders ahead while the game runs, again every 5 minutes, and reads one uncached block every minute so that the disk stays awake. No check is skipped. The connection itself needs about 5 s.

### Other causes

| Sign | Cause | Rule |
| --- | --- | --- |
| Guest: "room creator not ready or reachable", host answers HTTP 403 on TCP 9110 | the guest asked for the protected configuration before it was admitted | align content through the public lobby status, then admission, then configuration |
| Public game disappears after five minutes | a successful renewal did not extend the host's local expiry | renewing the credential also extends the expiry |
| Lobby still listed after its launcher was killed | nobody signs it off | up to 45 s; normal |
| `crossplay_content_changed` only with On12 | On12 puts renderer files next to the running game | the content check allows exactly the pinned On12 files |
| `crossplay_content_changed` after every reinstall and repair | the original game folder holds an added, changed or missing file. A new copy takes over whatever is there, and a repair with the WePlay copy as its source keeps it | every install and repair leaves added files out and takes damaged ones from an intact original; the real online check runs at the end, and `online_files` in the support package names what is left. Never report a setup as ready without that check |
| Game exits right after **Start S7** | two new Python modules were missing in the package | a new module must be added to the list in `tools/installer/build_package.py`; start the game once from the built package |

## Starting the game

### `network_isolation_unavailable`, Windows code 13

Windows can report WePlay's filter sublayer with another weight than the one it was created with. An exact comparison refused every start and every reinstall. The sublayer is recognised by key, name, persistence and provider (`native/standalone_network_policy.cpp`); the weight is ignored, because WePlay's blocks apply in any order.

### `network_isolation_cloud_path`

The network helper refuses every reparse point above the game. OneDrive and other cloud folders are such points, not only links and junctions. The installer checks this before it calls the helper, so that the player gets a clear message.

### Start stages in a diagnostic report

| Stage | Meaning | Known causes |
| --- | --- | --- |
| 11 | isolation check: a socket test did not behave as expected | filters without explicit address limits (before rc4.12); damaged filters, which the launcher renews once |
| 15 | mixed match refused; the report names the reason | PC without IPv6. Only the address families that exist are tested; IPv4 is required |

### Slow starts

- History's local service answered after 18.8 s on one PC and 33.2 s on another. A limit of 15 s was too short; it is 60 s now.
- A full check of a game copy took 206 s on a hard disk, the check of an unchanged copy 0.07 s (compares size, time and file ID with the last full check).
- The address space scan took at most 29.559 ms in Gold and 24.953 ms in Ubisoft History; its limit is 50 ms.
- The first loading of a match can take 1 to 2 minutes while shaders are built. That is not a hang.

### Rights

- Launcher and game run as administrator. A game on a mapped network drive may be invisible to them, because drive letters belong to the normal user session.
- With On12 a Windows security prompt during the game can end the game (open).

## Graphics

| Finding | Detail |
| --- | --- |
| Gold needs an absolute path to its DXVK configuration | Gold changes its working directory before it starts graphics. With a relative path the settings are not found and **water is black** |
| Gold's DXVK needs strict float emulation | part of the same fix |
| Filtering override "off" | is DXVK's own default `-1`, not 0 |
| Gold's camera turned by itself | the counter of executed turns was added to the camera angle in every frame; the fix is in the Gold menu archive |
| ReShade Maximum in Gold | draws the outlines of menus twice, so it is not offered |
| "The WePlay graphics profile was changed" after a normal exit | ReShade rewrites its preset when the game closes. The preset is rebuilt from the player's choices; the first changed one is kept as `WePlay-Midsummer.before-repair.ini` |
| Host's renderer forced on guests (before rc3.23) | renderer and effects belong to each PC and are not part of the match's content |
| Frame generation off in a maximised window | On12, known limit; far lower frame rate in the background as well |

Shadow bias, mip bias and the minimap limit of 3276 pixels are in [ENGINE](../graphics/ENGINE.md).

## Setup and updates

- **A new launcher runs its preflight against the old backend.** The rc3.24 update stopped because the preflight needed a property that older backends lack. New requirements must be optional for older versions; test the update from the last published version, not only a fresh install.
- **Repair works without the original installation** only while the copy holds its `RepairSource` folder. A backup must include it.
- Lua code in an update path must not assume a page that a later version removes: Gold's retired chat page still needed its lifecycle method.
- Path length: deeply nested copies failed to repair before rc4.01. Setup offers another folder closer to the drive root.

## Reading a support package

`S7-Supportpaket.zip` covers the last 7 days and stays below 10 MB.

| File | Tells |
| --- | --- |
| `S7-Diagnose.json` | launcher actions, start stage, exit code, Winsock code |
| `LocalData\weplay-online.jsonl` | every step of creating and joining, why a connection was closed, message counts; codes only |
| `native-status.txt` | first failure in the adapter, what a guest is waiting for, why a start was refused |
| replays and `DESYNCSAVE` | input for the [checksum comparison](../network/DESYNC-AND-CRASHES.md#compare-checksums) |

## Release build details

The steps are in [DEVELOPMENT](../DEVELOPMENT.md#build-the-package). In addition:

- `S7Launcher.exe --self-test <folder>` works only in the finished stage, because the program needs the `DesktopRuntime` folder next to it. It checks layouts and texts in both languages and starts no game.
- Every build needs a new stage folder. `--base-package` supplies verified runtimes and services from an earlier package; anything given explicitly replaces them. A missing Gold or platform part is an error, never a reason to ship less.
- The stage must not contain a game copy, `State`, `LocalData` or debug symbols.
