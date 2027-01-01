# Launcher

How the Windows launcher (`tools/desktop/`, .NET 10 WinForms) and its backend (`tools/installer/desktop_backend.py`, bundled Python) work, which rules came out of the reviews, and what a game start changes in the game.
State: rc4.20. Players read the [launcher guide](../LAUNCHER-GUIDE.md). Setup, copies and updates are in [INSTALL-AND-UPDATE.md](INSTALL-AND-UPDATE.md), test clients in [LAB.md](LAB.md).

## Structure

| Part | Job |
| --- | --- |
| `S7Launcher.exe` | User interface, German and English. Starts one backend process per request and shows its progress |
| `Backend.cs` | Bounded frame protocol over stdin/stdout, time limits, cancellation, one foreground operation at a time |
| `desktop_backend.py` | All work: detect, install, repair, save, play, lobbies, updates, diagnostics |
| `desktop_settings.py` | Journal for the group of settings files |
| `InternetChannel.cs`, `internet_private_channel.py` | Named pipe for the current user only. Invitations and connection codes go through it, never through arguments or normal events |
| `WePlay.WindowsHelper.exe`, `WePlay.UpdateHelper.exe` | Windows network and update work, see [Windows helpers](#windows-helpers) |

The launcher has three tabs: Start, Settings, Help. It restarts itself as administrator, so that Windows asks once per launcher start and not once per network rule. The game it starts is elevated too.
`--self-test`, `--uninstall` and `WEPLAY_NO_ELEVATE=1` keep normal rights. If other Windows accounts can write to the launcher folder, the launcher asks before it starts elevated (`FolderAccess.cs`).

`S7Launcher.exe --self-test <output folder>` draws all pages in both languages and checks them without a game. It needs the `DesktopRuntime` folder of a finished stage; the bare publish folder cannot run.

## Game paths and lobbies

| Path | How it works | Transport |
| --- | --- | --- |
| Single player | **Start S7** | none |
| WePlay Online | **Start S7**, then create or join a lobby inside the game. Any mix of Gold, Ubisoft History and Steam History, any edition hosts | EasyTier room per lobby, one overlay port, TCP 9113 |
| LAN | **Play on LAN**, then Multiplayer in the game. Same History edition on all PCs | home network |

Rules that hold for all lobbies:

- The public crossplay lobby is the only Internet path (owner decision, 2026-12-08). The private Internet tab with room invitations and the edition-only public game are gone. Backend actions `internet-create` and `internet-join` still exist, but the launcher does not offer them.
- The public list is a common directory of game metadata. It is **not** one shared virtual network. Each lobby has its own bounded room; reading the list joins nothing.
- A connection needs consent. The launcher asks before the first start and remembers the answer.
- A listing from another release shows as "Different WePlay version" and cannot be joined.
- Discord is not a transport and not needed for joining. See [Discord integration](../DISCORD-INTEGRATION.md).
- Symbols and colour are never the only distinction. Buttons have readable text and accessible names. Primary actions stay visible at the minimum window size of 880x620 and with 125 % and 150 % text.

### Public hosting: two faults that must not come back

1. **A host was never listed.** `launch_auto_lan.run` calls its public observer after the membership and content checks, *before* `before_game`. The external `invitation_ready` callback runs later. When the observer took the room from that later callback, a new host had a reporter but no `HostBroker`. Reports alone are not joinable: the directory also needs an admitted host lease. The orchestrator therefore passes `room_invitation` directly to its internal observer, and a joinable public host requires it. The external "ready" keeps its later time, so an unreachable room is not advertised.
2. **Active hosts expired.** The reporter renews every 60 s, but the service removed the identity after 300 s, because the renewal did not change `expires_at`. Renewal now moves `expires_at` atomically, only for the matching, unexpired identity and token hash. Creation limits, and expiry after hosting stops, are unchanged.

In the game's lobby browser the selection is consumed on `close`, not while the browser runs. A test that waits for it earlier waits for ever.

### Guest joins before it may read the configuration

The Windows guest must use the **public lobby status** to compare content and renderer. The configuration is protected by membership: HTTP 403 before admission, 200 after it, 403 again after leaving. RC3.20 asked for the configuration during the comparison and failed with 403 although relay and P2P routes and TCP 9110 worked. A 403 right after a good connection points to this order, not to the network.

## Backend process: limits and cancellation

- Time without a sign of life: 60 s for `directory-list`, `lan-list`, `recovery-status`; 90 s for `diagnostics`; 3 min for update checks and most others; 10 min for `detect` and `verify`. After that 5 s grace.
- Only read-only requests may be ended by force: `directory-list`, `update-check`, `update-versions`, `recovery-status`, `diagnostics`. Before the end the handle, PID, start identity, path and hash are checked. Never a whole process tree.
- Everything that changes files is cancelled cooperatively. The backend reports `cancellable`, `critical` or `idle`. In `critical` (commit) and while a game runs nothing is stopped; the user interface says once that the operation does not answer. A stalled disk during a commit cannot always be ended safely, and the launcher does not claim that.
- IPC lines are limited while they are read, not after the whole line is in memory.
- A failed write of the cancel file is shown. It must not leave a request nobody can stop.
- If a pipe or window fails after the game started, the room closes and the parent waits for the regular end of the game. A healthy game is never terminated.

## Verification cost

Reading and hashing the package is the most expensive thing the launcher does. RC3.23 hashed 177.90 MiB (356 digests) for every refresh of the public list, every 15 s. That took 22.8 s and 25.1 s on the measured drive and blocked all pages.

- List requests use bounded, schema-checked display data and the known content identity. They hash nothing (measured: 0 digests, 2-3 ms without network). Display data is never permission: join and start run the full checks.
- One full verification counts for one operation. A change of identity, size or time, a short age limit or the end of the operation ends it. Do not replace this with a time-stamp cache that is trusted for ever.
- The old list stays visible during a refresh. A failed refresh marks it stale and disables joining. Late answers are dropped.
- Cleaning old game copies and rewriting shortcuts are not part of the start. Existing shortcuts are left alone.
- Display devices are enumerated once per save; before a game start they are read again (a screen may have been unplugged).

## Saving settings

Renderer, graphics choice, quality, player name, installation policy and ownership record are one group. `State/settings-transaction.json` holds the before-images, under the same lock as the game session. Without it, an error between two files left a new choice next to old quality values.

- An error or a restart restores one complete older generation. Foreign edits are kept and stop the recovery.
- A commit that worked and a refresh that failed after it are two different messages. The committed settings come back separately from the hardware snapshot. Otherwise **Discard** loads an obsolete generation and the next save overwrites the good one.
- Unsaved graphics changes survive a hardware check and navigation. Save, Discard or Cancel is the player's decision.

### Recovery must stay reachable

A conflict in the journal must not block the tools that repair it:

- `recovery-status` and `diagnostics` run before any automatic recovery and change nothing.
- A broken or unreadable journal gives the same error code (`preferences_invalid`) as a conflict. The launcher asks for the recovery status after **every** backend error, not only after selected codes.
- **Restore** makes a backup of the present state, then writes the last managed generation. **New setup** removes only the registration (`settings-detach.json` makes this repeatable); game copies and saves stay.
- An update can be installed even when recovery fails. A faulty release must stay replaceable.
- Recovery status names fields, never paths or values.

### ReShade preparation

- An interrupted preparation left a `.preparing` folder that blocked every further attempt. Staging now has a receipt: unchanged own parts are continued, foreign, changed or linked content is kept. Publication needs the complete inventory.
- The download has a total limit of 120 s, small blocks and cancellation. The pinned hash is checked before anything is written.
- ReShade rewrites its own preset at runtime (CRLF, key order, clock uniforms, technique list). A strict comparison then refuses the next save. Only the generated preset is restored, with one backup of the first changed one per profile. DLLs, shaders, add-ons and manifests stay strictly checked, and nothing is written while the game runs.

## What the four reviews left as rules

The reviews of 2026-11-08 and 2026-11-09 found and closed the faults above. Further rules:

| Rule | Fault behind it |
| --- | --- |
| Check a selection **before** the exclusive operation starts and pass the captured ID on | The shared click handler set "busy", which marked the list stale, and then the join refused its own fresh selection |
| Leave and Cancel use a handler that is not exclusive | During a room "busy" is true, so the normal handler returned without cancelling, although the button was enabled |
| Test the real `PerformClick` chain | Both faults were invisible in tests of single methods |
| Presets that need Vulkan are disabled with a reason until a suitable adapter is confirmed | The backend refused them only after the click |
| Every write from the user interface has an error boundary (also language and cancel) | A read-only state folder ended in the framework's crash dialog |
| Diagnostics read version and revisions from the release record, each under its own name | A fixed "RC2.1" was reported for many releases |
| Update checks: see [Update client](INSTALL-AND-UPDATE.md#update-client-rules) | One old release that could not be read hid a verified new one |

A new framework or a permanent backend service was not justified by the measurements. Operating system stalls in DNS or in the file system remain outside every time limit.

## Starting the game

### Processor cores

All editions start with up to four physical cores and one logical processor per core, the fastest class first. The mask is set and checked before the first instruction (`isolated_process.core_mask`, `cpu_affinity.cpp`). With fewer cores the available ones are used. Two cores and offsets are for diagnostics only. The mask of one PC is not a setting for another PC.

### Memory check

Free physical memory, commit headroom and the 32-bit address space of the game are different things. A normal start does not need 4 GiB of free memory; that rule belonged to a graphics experiment and refused good starts.

| Measurement | At start | While running: warning | While running: critical |
| --- | --- | --- | --- |
| System commit headroom | <= 1 GiB stops the start | <= 2 GiB | <= 1 GiB |
| Free physical memory | hint only | <= 1536 MiB | <= 768 MiB |
| Free address space of the game | - | <= 768 MiB | <= 256 MiB |
| Largest free block | - | <= 64 MiB | <= 16 MiB |
| Private memory of the game | - | >= 2816 MiB | >= 3328 MiB |

- The check runs again directly before the game process is created. Missing or impossible counters are an error, not a pass. The counters come from `GetPerformanceInfo`, because `GlobalMemoryStatusEx` in the 64-bit launcher describes the launcher.
- WePlay never changes the page file, closes programs, trims memory or ends a match because of memory.
- The address space scan is one native call (`memory_scan.dll`, pinned by hash, next to `memory_guard.py`): 50 ms limit, at most 20,000 regions, one repetition after a timeout. An incomplete scan is thrown away. The old Python loop gave up the interpreter lock at every query; with a second busy thread it failed in 4 of 4 samples, the native call passed 20 of 20.
- A measurement that failed is not memory pressure. Both are recorded separately.

The code is in `tools/d3d11/memory_guard.py`. Diagnostic starts use other rules, see [Diagnostic memory policy](LAB.md#diagnostic-memory-policy).

### Local service

History needs its local configuration service and a fresh `LocalData/s7-local-runtime.ini`. The adapter refuses a file older than 300 s. The first start of a newly copied .NET runtime can take 19-33 s, so the launcher waits up to 60 s (15 s was too short). When the wait fails, the game is not started.

### Startup question about options

S7 asks "Startup problem detected!" and offers to reset the options. It tests the Shift key and the file `Startup.tag`. The game removes that marker only when a map was loaded. With `-noMapInMainMenu` no map is loaded, so the marker says nothing about a failed menu.

WePlay answers this one question with **No**. Only the call is replaced in memory; the options file, the marker and all other dialogs stay as they are.

| Edition | Call site | Original target |
| --- | --- | --- |
| Ubisoft History | `EC698B` | `4E7B90` |
| Steam History | `EC6076` | `4E7930` |

Both dialogs end with `RET 4`: the replacement returns false in AL and removes one stack argument.

### Legacy Ubisoft launcher (Orbit)

"Ubisoft Game Launcher error code 1" after a good local start has a second source. The History executable contains an old Orbit client that reads the registration of the former launcher and loads `ubiorbitapi_r2.dll`. Without the registration it reports error 1, and a later constructor treats that as fatal. The adapter keeps an explicitly unavailable interface and an empty session, and lets exactly that state pass in the constructor. It creates no registry entry, DLL, account or session. Steam has its own mapped addresses.

### Renderer

DXVK is the default. Settings offer DXVK-Async, DXVK-GPLAsync and native D3D9 as well, and On12 as an experiment. The launcher checks before the start what the chosen renderer needs. Each PC may use its own renderer in LAN and online games: the content identity ignores the pinned renderer files.

## Achievement popups

Long matches (about 3 h) showed the same achievement popups again and again. The cause is not established. The prepared copy replaces the popup factory `Script/local/menu/panel/shared/achievement.lua`: it returns a closed object with `destroy`, `update` and `isCreated`, not nil, because its callers use the result:

| Caller | Use |
| --- | --- |
| `local/menu/game.lua` | puts the result in `achievementList`, calls `update`, removes it when `isCreated` is false |
| `local/menu/panel/menu/control/mainState.lua` | destroys an older result, updates and clears a closed one, does not retry |
| `local/menu/panel/menu/community/achievementBrowser.lua` | uses only `getAchievementData`, which is untouched |

Unlocks, rewards, progress, simulation and native code are unchanged. `tools/installer/achievement_notifications.py` applies `tools/offline-ui/achievement-notifications.json` after the step for public LAN creation; the JSON file holds the hashes of input, output and member. The step works only on this exact input archive.
Tests: `tests/test_achievement_notifications.py`. With `S7_ACHIEVEMENT_ARCHIVE` (path of a matching input archive) and a Lua 5.1 `lupa` it runs the original callers too.

## Mixed rooms: how the launcher hands over

These rules are in `crossplay_session.py`, `crossplay_content.py`, `crossplay_broker.py`, `crossplay_room*.py`, `crossplay_lobby*.py` and `tools/gold/gold_session.py`.

- **Environment.** Every start removes inherited `WEPLAY_CROSSPLAY_*` values, whatever their case. Only an admitted binding sets fresh ones. Keys never appear in logs or in the printed form of an object.
- **Admission.** A mixed start needs an adapter from `ADAPTER_PINS` and a catalog from `APPROVED_DIGESTS`. A valid format is no approval. An adapter that is accepted for repair is not automatically admitted for mixed play.
- **Content catalog.** Per edition: original executable, adapter and every file below Gold `Data/` or History `Base/`. Gold's adapter `Launcher/weplay_gold_startup.dll` is the one entry outside this area. Added files fail too; there is no exception for `.log`, `.dmp` or `.dxvk-cache`. Links are refused before the walk, the file set is compared before and after hashing.
- **Identities.** Gold has a numeric identity, History a 16-byte one. The History platform profile (UUID), the channel identity and the Storm principal are three different things. Do not convert one into another.
- **Local services.** Broker and Gold services bind `127.0.0.1`. Gold's second source `127.0.0.2` is allowed. A seat reaches the broker as `127.0.0.<slot+1>`. Game sockets stay on loopback in a mixed game; remote traffic ends in the broker.
- **Lifetime.** Services live as long as the room or the game. There is no time limit for a healthy game. Partial starts release their own ports. The gateway keeps the first bytes unread until the tunnel reports the expected guest.
- **History service file.** An earlier `s7-local-runtime.ini` is restored with its time stamps, but only when the present bytes are still the launcher's own.

Findings about the original menus, needed when the menu Lua is changed:

- Console queries (`UI.WriteToConsole`) must be **direct and yieldable**. Inside `pcall` the call did not return in the real game, although both functions exist.
- History may call `SessionCreate` only after its browser is open, its discovery callback is done, the menu is idle and `Network.SessionGetDiscovery(false).State == 2`. A login alone is not enough.
- `MapSetup.SetCoopMode(1/0)` follows a successful creation, with an explicit 0. After a failed creation it is not called.
- Map names use either separator. The exact spelling goes to the original loader. Absolute paths and empty, `.` or `..` parts are refused.
- Gold's own menu offers Save and Load only in single player, but the multiplayer dialogs exist.
- The whole routing step must be locked while a callback or query yields.

## Windows helpers

Players' packages contain no PowerShell script and change no execution policy, firewall policy, SmartScreen, App Control or UAC setting. A refused prompt is reported as a failure. Never ask players to disable a protection.

**`WePlay.WindowsHelper.exe`** (.NET 10, bundled runtime) has fixed commands: network interfaces, process paths (never command lines), firewall rules, adapter cleanup. It accepts no program or rule from outside. Its child environment has no CLR startup hook or profiler.

- LAN: six inbound program rules, private profile, local subnet only.
- Internet room: rules for the game and the runtime, limited to the room's interface, address and /24; two outer rules for EasyTier's fixed TCP listener and UDP transport. In a mixed room only the broker's TCP 9113 is open and no rule for the game exists.
- If local rules are switched off by policy, that is respected.
- Adapter cleanup compares the random WePlay name, the address, the interface GUID and the Wintun service, then removes this one device. Wintun and all other adapters stay.

Game ports: UDP 3074, 6200, 9103. Lobby: TCP 9110, UDP 9111, discovery UDP 9112. Room broker: TCP 9113.

**`WePlay.UpdateHelper.exe`** (native, public key built in) works without Python and .NET, because it replaces them. See [Handover to Setup](INSTALL-AND-UPDATE.md#handover-to-setup).

Build both: `python -B tools/windows/build_helpers.py --dotnet <dotnet.exe> --output work/<new folder>` (needs the .NET 10 SDK, the C++ build tools for Native AOT, and NuGet). `tests/WindowsHelperLiveTests` creates and removes real rules and its own Wintun adapter; it is opt-in.
The executables have no Authenticode signature. SmartScreen or company policy can still warn or block.

**`weplay_network_policy.exe`** (native, x86, from `native/build_standalone.ps1`) sets the Windows filters of one game copy, see [How the network lock works](INSTALL-AND-UPDATE.md#how-the-network-lock-works). It asks for administrator rights through UAC, opens no connection of its own and leaves Windows Firewall and antivirus settings alone. Its SHA-256 is pinned as `POLICY` in `tools/installer/platform_standalone.py`.

### Antivirus detections of the network helper

| Build | Reported | State of the evidence |
| --- | --- | --- |
| `c40a3f55…` (rc4.17) | Norton: `Win32:MalwareX-gen [Adw]`, installation failed ([issue 3](https://github.com/R4nd0/Settlers-7-WePlay-Edition/issues/3), 2026-12-06) | VirusTotal, analysis of 2026-12-26: 29 of 67 engines, Microsoft not among them |
| `964801ba…` (rc4.22, rc4.22-dev.1, rc4.23-dev.1) | Microsoft Defender: `Trojan:Win32/Wacatac.B!ml` with signatures 1.469.45.0, quarantined on a test PC (2026-12-30) | Not known to VirusTotal on 2026-12-31 |
| `0ff7a12b…` (since rc4.23-dev.2) | Microsoft on VirusTotal: `Trojan:Win32/Wacatac.B!ml`; Defender on the build PC (signatures 1.469.49.0) reported nothing | VirusTotal 2026-12-31: 2 of 70 (Microsoft, SecureAge). Avast, AVG, Avira, BitDefender, Sophos and Symantec: no detection |

- `!ml` names a detection by machine learning. A false positive is likely, but only the vendor's analysis settles it. Report a detection to the vendor with the pinned hash.
- The two builds above have no signature, no version information and no embedded manifest. `0ff7a12b…` (pinned 2026-12-31, shipped since rc4.23-dev.2) has the same filters and commands, but names itself in a version resource and manifest, is compiled without the AES and memory functions of the game adapters, uses the C runtime of Windows (`ucrtbase.dll`) instead of an own copy, and loads DLLs from System32 only. It is 72 KB and not signed either. Every new build has a new hash and starts without reputation.
- Every command of `0ff7a12b…` ran elevated in Windows Sandbox (2026-12-31): install, check, refresh, remove and a LAN lease. A test program confirmed with real loopback, IPv4 and IPv6 traffic that the installed filters block and the lease opens only while it runs.
- A missing or blocked helper is reported as `network_helper_blocked`, by the launcher for the game copy and the package, and by Setup with its own message (`check_package.py` exit code 3). The support package has `system_code` 2 (file missing), or 22, 225 or 226 (Windows refused access). Up to rc4.23-dev.1 the launcher said `game_copy_changed` or `operation_failed` instead.
- Do not replace the file from another place and do not relax the pin.

## Windows network permissions

| Permission | When | What stays |
| --- | --- | --- |
| Network isolation of a game copy | During setup, or at the first start when the check does not confirm it | Lasting Windows filters for this program path. Checked before every start |
| Private LAN rules for History | During setup, or in the network settings | Rules for the programs of this copy on the private profile. Removed when the copy is cleaned up |
| LAN traffic to admitted players | At a LAN start | Filters with a time limit, only for this session |
| EasyTier adapter and rules | When a room is opened | Removed when the room closes |
| Folder outside the user's area | When Windows asks | Folder rights are not changed by WePlay |

The rules hang on the path. A moved, repaired or new copy needs them again, and Windows may ask again. A refused permission leaves the finished copy usable. WePlay stores the choice for the next repair, but no administrator data and no access token. How the filters work: [Platform independence](INSTALL-AND-UPDATE.md#platform-independence).

## Local session service: UpdateSession

Wire format of the History service call that updates a lobby (`Source/LocalSessionUpdateCodec.cs`). Addresses: Ubisoft History, base `0x400000`; the writer names `UpdateSession_V1` at `E53B25`. After the named RPC header:

| Field | Encoding | Evidence |
| --- | --- | --- |
| Class version map | u32 zero | `E53B52..E53B76` |
| Space | qString | `E53B82`, `EAFCB0` |
| Session ID | u32 | `E53B8D..E53B94`, `E673B0` |
| Attributes | map qString -> Variant | `E53BA0`, `E4EAD0` |
| Member metadata | map qString -> map GUID16 -> Variant | `E53BAC`, `E4EA40` |

There are no further fields. The reply has no body: the dispatcher at `E54C1C` compares the method name with the `*` suffix and jumps at `E54C50` to the common end `E558AE`. So the answer is the envelope, the response and success marks, the call ID and the name with suffix.

State rules: session ID, transport owner and space must all match; a GUID or name in the data gives no ownership. Updates replace single keys and keep the rest. A refused update changes nothing. Limits: 64 attributes, 64 member groups, 256 entries per group, 65,536 bytes. Duplicate keys, extra bytes and unknown class versions are refused. That unknown entries are kept is this service's policy; the meaning of every Variant is not known.

## Open

- An Internet match with rc4.20 and a LAN match between two PCs with rc4.20 were not played.
- Real screen readers and mixed DPI on several monitors were not tested; scaling was tested by calculation.
- `internet_gameplay_verified` in the release record is still false.
