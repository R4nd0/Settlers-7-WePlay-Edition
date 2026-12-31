# Installation, game copies and updates

How the Windows package gets on a PC, how it builds separate game copies for Gold, Ubisoft History and Steam History, how signed updates replace it, and what a maintainer must know when adapters or packages change.
State: rc4.20. Channels: [RELEASE-CHANNELS.md](../RELEASE-CHANNELS.md). Signing and version selection: [UPDATES.md](../UPDATES.md). Package swap and recovery in detail: [UPDATE-RECOVERY.md](../UPDATE-RECOVERY.md). Release history: [CHANGELOG.md](../../CHANGELOG.md).

## Installer

One `Setup.exe` (Inno Setup, per user, no administrator rights in the normal case) installs only the launcher. The launcher then makes its own copy of the player's game, about 7 GB.

Design rules:

- The original installation is never changed. The package contains no game files and no platform accounts.
- The game is found through install records and known libraries. There is no search over the whole drive and no reading of account caches.
- The copy is published and shortcuts are made only after everything was verified. A failed attempt leaves the previous copy active.
- Unknown older copies are not taken over; they get a new separate installation beside them.
- Removing WePlay deletes only its own unchanged files. Saves, personal, changed and unknown files stay. The uninstaller runs `S7Launcher.exe --uninstall`; if that fails, the uninstall stops so that it can be repaired and repeated. Exit code 2 means the launcher already explained the problem.

### How Setup replaces a package

| Step | Mechanism |
| --- | --- |
| One Setup and no running launcher | `SetupMutex` `Local\S7Launcher-Setup`, `AppMutex` `S7Launcher-Install` |
| Check the new package | `check_package.py` compares every file with the exact manifest before any package code is imported |
| Stage | `.weplay-package-<32 hex>` on the target drive, verified again |
| Swap | Journal `State\package-upgrade.ini`; the old package goes to `State\PackageBackups` |
| Publish | `desktop-release.json` is copied **last**. After an interrupted Setup the launcher still shows the old version and offers the update again |

`/DIR=` has priority over a found installation. A portable copy is found through the neighbouring folder, the registration or shortcuts.

**The new preflight must run with old backends.** The check of an existing portable copy uses that copy's own Python and backend. RC3.24 called an attribute (`verification`) that older installed backends do not have, so the update of a portable copy failed; RC3.25 fixed it. Code that runs before the swap may use only what the frozen older releases offer.

**Runtime inventory.** Every file of the bundled EasyTier runtime, including its four notice files, must be in the pinned manifest. Otherwise the package fails its own check (RC3.13).

### Why updates failed in the past

The audit of 2026-11-03 reproduced these faults. All are fixed by the recovery design; the rules stay.

| Fault | Cause | Rule |
| --- | --- | --- |
| Launcher refuses the package after an update | An overlay install left files behind that the new package had removed; the strict inventory rejects them | Replace the package as a whole. Never weaken the inventory check, never delete `Package` recursively |
| Active copy and `standalone.json` disagree | `installation.json` and `standalone.json` were published at two moments | Both are one journalled operation (`State/installation-transaction.json`) |
| A failed preparation leaves a folder nobody owns | Ownership was written only at the end | A record under `State/Preparations` from the first allocation |
| A moved copy is refused | A deferred old copy still had its old absolute path | Rebind only declared copies inside the export |
| Not enough space in the middle of the work | The estimate left out repair inputs, staging and saves | Reserve all of them; check again directly before saves are copied |

## Update client rules

`tools/installer/update_client.py`:

- RSA-3072 signature over canonical JSON; fixed repository, channel, tag, asset URL, size and SHA-256. The helper repeats the checks before it starts Setup.
- Limits: Setup 768 MiB, manifest 49,152 bytes, 20 releases per check, up to 12 versions from the newest 50 releases in the version selection. A download continues after an interruption; it gives up after 6 reconnects without progress.
- `State/Updates/highest.json` stores the highest verified sequence. A sequence is never used for two payloads, not even locally. Changing the URL of an already signed sequence breaks the offer for clients that cached it.
- A failed download of **one** candidate must not hide a candidate that was already verified. All candidates share a budget of 120 s, and an incomplete check is shown as incomplete. Signature errors, conflicts and high-water errors stay fatal.
- Update jobs under `State/Updates` carry an ownership inventory. Deletion can be resumed. Kept: at most 2 finished jobs, 256 MiB, 7 days. Unknown, changed, linked, active or old-format jobs are never deleted.
- The download receipt is written per 1-MiB block, so receipts add about 1.33 times the download size in writes.
- Cancellation is checked before the handover. Once the handover has begun it is protected.

### Handover to Setup

1. The launcher copies `WePlay.UpdateHelper.exe` (native, public key inside) and the signed manifest to `State/Updates/<id>`.
2. The helper checks the exact launcher and backend processes, takes the update mutex and reports ready. Only then does the launcher close.
3. It waits for both processes, refuses while S7 or a local S7 service runs, checks the Setup hash again and starts Setup silently for the same folder.
4. After success it starts the new launcher. After a failure it writes a fixed error to `State/Updates/status.json`.

`State`, `Instances` and `LocalData` are never part of an update. There is no automatic roll-back after a successful Setup. The version selection can install an older signed release.

### Channels and isolation manifests

| Channel | Manifest | Manifest for isolated copies |
| --- | --- | --- |
| Development (`preview`) | `weplay-update.json` | `weplay-update-isolated.json` |
| Stable | `weplay-update-stable.json` | `weplay-update-stable-isolated.json` |

`tools/installer/release_policy.py` defines the isolation contract (revision 1; editions `gold`, `history-steam`, `history-ubisoft`). `State/platform-isolation.json` is a floor: a protected copy accepts only packages with this contract and otherwise reports `platform_isolation_required`. A missing descriptor never falls back to the shared Documents profile.

## Private standalone copy

A finished copy can be moved or saved as a whole folder. **It contains the game files. It is a private backup and must never be uploaded.** Only the installer packages are public.

- Start with `App/S7Launcher.exe` or `WePlay-Starten.cmd`. Needs Windows 10 build 19045 or newer, x64.
- Keep the whole folder, also `standalone.json`, `Instances` and `RepairSource`. Close the game before copying.
- The copy binds itself to its new location and never follows the old absolute path. Windows asks again for the network isolation, because the filters hang on the path.
- Repairs work without the original installation: they rebuild from `RepairSource` and `ArchiveStage`. A missing unchanged original asset still needs a healthy backup.
- `EXPORT-INCOMPLETE.txt` marks an export that was not finished.
- Use a short folder. The profile path plus 64 characters must stay below 260 (`validate_location`, error `destination_too_long`); the native limit for the save root, including `LocalData\saves`, is below 196 UTF-16 units.

```powershell
python -B tools/installer/standalone.py --build --app <release-App> --source <original-game> --output outputs/<new-folder>
python -B tools/installer/standalone.py --root <export> --check-only
```

`--check-only` also sets up the binding, so run it on a copy of the export. A manual update of an export is `Setup.exe "/DIR=<export>\App"`.

A copy with its source files locked by another process reached the menu (2026-11-04). This shows that it does not read the original installation.

## Platform independence

Goal: each prepared copy starts, plays, saves, exits and loads again without Steam or Ubisoft Connect, and without contacting them. Reached for all three editions since RC3.26. The runtime is described in [PLATFORM-STANDALONE.md](../PLATFORM-STANDALONE.md), its evidence in the [receipt](../receipts/platform-standalone-20261112.json).

### What counts as proof

- A cold start with neither client running, usable menus, a local game, a save, a complete exit and a reload of this save.
- Checks of loaded modules and child processes, and of the Windows filters in the real game process.
- Not proof: Steam game data started with another executable; a hidden login dialog; one suppressed HTTP request; a process list taken with restricted rights (it hides processes, so a count of 0 says nothing).
- Executable, ABI, call-site and object guards stay on. No account caches are read. Performance is measured separately.

### How the network lock works

Lasting Windows filters on the exact EXE path block IPv4 and IPv6 below and above the loopback range. They are checked before every start. For a LAN game there are extra filters with a time limit, only for admitted private players and UDP 3074, 6200, 9103 and 9111. They expire without the launcher's heartbeat. The game may not start child processes, and starts outside the launcher are refused.

### Findings

- `SteamAPI_Init()` returned false in the test copy even with a signed-in client; a temporary App-ID file did not help. An emulated "yes" was therefore not enough: the game side of the platform interface had to be replaced.
- An offline page that replaces a retired platform page must keep the whole life cycle. The replacement of the global chat had no `hide()`; the game calls it while it builds the game screen (`gameChatMessages`), and Gold stayed at the loading overlay for ever.
- A debugger (Frida) must be imported before the controlled entry of the game. Otherwise its cold start uses up the game's limited waiting time.
- The very small API stubs of the replacement cannot be intercepted by an optional diagnostic hook. Such a diagnostic must be allowed to fail.

### Laboratory facade for Steam

`tools/platform-standalone` is an earlier laboratory tool (Steam lab slots), not the product runtime. It replaces the game-side facade at three guarded functions of 368, 483 and 275 bytes and always needs an explicit language.

Observed on 2026-11-12 in one isolated Steam laboratory copy: menu, a local world, a save, a complete exit, a reload in a new process, and a start with no Steam, SteamService or Ubisoft process (counted with normal host rights). The later regression with the source of that day passed 11 real debugger stops each on Ubisoft and Gold, exit code 0, all files restored.

Limits: that tool never qualified the packed production Steam EXE; the product runtime did that separately. There were no breakpoints in a running world and no complete recording of outgoing traffic. The 4-GiB memory preflight of that test day is no longer policy, see [Diagnostic memory policy](LAB.md#diagnostic-memory-policy).

## Supported game builds

| | Ubisoft History | Steam History | Gold 1.12.1396 |
| --- | --- | --- | --- |
| EXE SHA-256 | `4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f` | `8349ae6523dfb5c54feaaa61370ec65708d2cde6d1063c1c9cfbe030b2aab410` | `76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab` |
| EXE size | 17,333,680 bytes | 17,459,856 bytes | - |
| PE time stamp | `0x5d1b15c1` | `0x5d305b24` | - |
| Image size | `0x10e7000` | `0x1106000` | - |
| Product ID in the game | 11788 | 5321 | - |
| Data folder in the install | `Base` | `Data/Base` | `Data` |

Both History builds are x86 with image base `0x400000`.

### Steam against Ubisoft

- 51 of 52 shared files in `Base` are identical. The original `Interface.bba` is the same in both: `766ae21ef06709309a68fb5bb792b0fd56373c668f02140122eef181917b0b94`.
- The code is almost the same, but at other addresses. `native/steam_history.h` maps addresses and guards. Never use a Ubisoft address in the Steam process without this table.
- The product ID is not the store App ID (965320). A service that accepts only 11788 blocks the Steam start.
- Steam also needs its `steam_api.dll` next to the EXE. The EXE on disk is packed and stays unchanged; the exact game code is provided in the game's own process before the original entry.

### Which files must match in LAN

`compatibility.network_id` (`s7-play-content-v3`) compares all files below `Base`. Left out are the pinned files of the local graphics profile and `Base/Support/vc_redist.x64.exe` and `vc_redist.x86.exe`. The two installers are missing in some game installations and made equal copies look different.

## Adapter migration

`tools/installer/platform_standalone.py` holds the pinned adapter hashes: current (`HISTORY_PINS`, `GOLD`) and older (`LEGACY_HISTORY_PINS`, `LEGACY_GOLD_PINS`).

- New copies get only the current pin. Older known adapters are read only so that an existing copy can be repaired or migrated.
- A foreign DLL is refused, also when its own records are consistent.
- The builder needs `--adapter` and `--gold-adapter` files that match the current pins.
- Laboratory builds are never release inputs.
- For mixed play an adapter must also be in `crossplay_session.ADAPTER_PINS` and the catalog in `crossplay_content.APPROVED_DIGESTS`. Change pins and catalog together. The product reads `Payload/Crossplay/catalog.json`.
- Old and new lines can be mixed only when both sides know the same wire format: mixed rooms use the NEO feature mask 115 (51 in rc4.23-dev.1, 19 up to rc4.22), History-only games NEO wire revision 7 (6 up to rc4.22).

Build ordinary adapters into a new folder:

```powershell
./native/build_standalone.ps1 -Target All -GameDirectory <game> -NeoLogistics -CrossplayRoom -OutputDirectory work/<new-folder> -MilesOriginal <original-dll>
```

A Gold build repeats byte for byte only from the same source path. From another path about 16,000 bytes differ. Build twice from the path that will be recorded, and compare.

## Signing gate

- `tools/updates/build_release.py` signs only a complete `Setup.exe` whose `Setup.release.json` matches it in hash and size and carries the isolation contract. It writes both manifests of a channel.
- `tools/updates/mixed_release_gate.py` applies only to rc4.00 (`2.0.0-rc4.0`, sequence 29). It demanded three installed mixed runs, one per host edition. rc4.00 was published with a one-time exception for one exact installer. The method is in [RC4-RELOAD-RELEASE-GATE.md](../RC4-RELOAD-RELEASE-GATE.md); the current conditions are in [RELEASE-CHANNELS.md](../RELEASE-CHANNELS.md).
- Lasting rule: evidence belongs to one exact Setup hash. Another Setup, adapter or catalog needs its own runs, at normal speed. x20 runs do not qualify a release.

## Mixed save transfer, measured

One PC, local broker, map Monhaim, 3 humans and 1 AI, rc4.14 (2026-11-27). Time until both guests had confirmed the save:

| Host | Packets per guest | Time |
| --- | --- | --- |
| Gold | 2,975 (24,365,991 bytes) | 56.0 s |
| History (Ubisoft, Steam) | about 23,700 | 332-335 s |

No checksum differences. rc4.13 was about equal. A History host needs almost eight times as many packets, so minutes of waiting are normal and no hang. This is no proof for the Internet or for other PCs.

## Delivery to two PCs

What one PC cannot show. These checks were planned and have no complete recorded run:

1. Each PC hosts once. Several maps, with and without AI, at least 60 minutes each.
2. Compare simulation checksums of the **same turn**, not of the same clock time. Desync detection stays on.
3. Controlled delay, loss and reordering of packets.
4. Leave the room and create a new one.

A lobby, a connection or an ACK is no proof that two simulations agree. Known field results: one desync at turn 2154 with the host role reversed; later the owner reported two matches of about 3 h without desync (build not recorded). With RC3.21 two real PCs reached a common lobby, without a finished match. LAN between two PCs was last checked with rc4.19.

## Open

- LAN on two PCs and an Internet match with rc4.20.
- Setup, launcher and helpers have no Authenticode signature. Windows can warn.
- An automatic check of the game after an update, with roll-back, does not exist.
