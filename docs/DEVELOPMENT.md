# WePlay development

Where things are in this repository, how the parts are built, and which rules apply.
State: rc4.20. What changed in which release is in the [changelog](../CHANGELOG.md).

The repository holds sources, tests, build inputs and technical documentation. Game files, credentials, signing keys, generated packages and personal agent instructions are not part of it. Intermediate files belong in `work/`, packages in `outputs/`; both are ignored. Public screenshots belong in `docs/screenshots/`.

## Folders

| Folder | Content |
| --- | --- |
| `Source/` | .NET 10 local service for History (login, sessions, lobbies) and the original patcher |
| `native/` | Guarded x86 adapters for History and Gold. Read [native boundaries](NATIVE-LOCAL-START.md) first |
| `tools/desktop/` | Launcher (WinForms) and Inno Setup script, package builder |
| `tools/installer/` | Launcher backend: game copies, settings, lobbies, broker, updates |
| `tools/windows/` | Windows helper and update helper |
| `tools/updates/` | Signing of releases |
| `tools/easytier/` | Pinned EasyTier build and its corresponding source ([instructions](../tools/easytier/README.md)) |
| `tools/discord-worker/` | Lobby directory and Discord service |
| `tools/gold/`, `tools/offline-ui/`, `tools/game-directory/`, `tools/multiplayer-resume/`, `tools/neo-logistics/`, `tools/ai-modding/` | Lua and menu changes, Gold services, AI pack |
| `tools/linux/` | Linux package ([guide](LINUX.md)) |
| `tools/graphics_lab/`, `tools/remaster/`, `tools/d3d11/` | Graphics tools and laboratory |
| `tools/local-pair/`, `tools/lan_lab/`, `tools/lua-debugger/`, `tools/platform-standalone/`, `tools/testing/` | Test tools ([laboratory](launcher/LAB.md)) |
| `tests/` | Synthetic tests and optional Windows integration tests |

Topic documents: [launcher](launcher/LAUNCHER.md), [installation and updates](launcher/INSTALL-AND-UPDATE.md), [laboratory](launcher/LAB.md), [release channels](RELEASE-CHANNELS.md), [signed updates](UPDATES.md), [platform independence](PLATFORM-STANDALONE.md).

## Tools you need

- .NET SDK 10, Visual Studio C++ build tools (x86 and x64), Python 3
- Inno Setup 7.1.1 x64
- CPython 3.14.10 embeddable amd64 ZIP, SHA-256 `90905e64a840557d8c1bc4f5b74db3d7ee85e3ffb217611cac1c7813acea4159`
- DXVK 3.1.1 x32 `d3d9.dll`, SHA-256 `265888c31ca78dffa290c39cb7e50bfb02762590e41927906e46fb32f01497fa`
- The EasyTier runtime and source from `tools/easytier`

## Build the parts

All output folders must be new.

```powershell
dotnet publish tools/desktop/S7Launcher.csproj -c Release -o work/desktop-app
tools/desktop/build-probe.ps1 -OutputDirectory work/desktop-native
python -B tools/windows/build_helpers.py --dotnet <dotnet.exe> --output work/windows-helpers
native/build_memory_scan.ps1 -OutputDirectory work/memory-scan-build
native/build_standalone.ps1 -Target All -GameDirectory <game> -NeoLogistics -CrossplayRoom -OutputDirectory work/<new> -MilesOriginal <original-dll>
```

`native/build.ps1` and `native/build_gold.ps1` build single adapters and laboratory variants. Their options are listed in the scripts. Adapters are pinned by hash; a new one needs the steps in [adapter migration](launcher/INSTALL-AND-UPDATE.md#adapter-migration).

## Build the package

`tools/desktop/build_rc2.py` builds the stage and `Setup.exe` (the name is historical). Version, sequence and channel are constants at its top and in `S7Launcher.csproj`. `--help` lists all options.

- Required: `--stage` (below `work/`), `--output` (below `outputs/`), `--desktop-publish`, `--dotnet`, `--probe`, `--compiler`, `--easytier-runtime`, `--easytier-source`, `--windows-helpers`.
- Parts of a full release: `--platform-runtime`, `--gold-package`, `--gold-adapter`, `--crossplay-catalog`, `--alternate-renderers`, `--memory-scanner`, `--midsummer-profile`, `--neo-logistics`, `--game-directory`.

A release is signed with `tools/updates/build_release.py`; see [signed updates](UPDATES.md) and [release channels](RELEASE-CHANNELS.md). A build is not a publication.

## Tests

- `python tools/testing/run_offline.py` runs the source tests without network, registry and child processes (Windows). More commands: [laboratory](launcher/LAB.md#offline-tests-and-launcher-tests).
- `.github/workflows/Linux.yml` runs on pull requests, on pushes to `main` and by hand: launcher and native code on Windows, the host on Ubuntu 22.04 and 24.04. `Build-Publish.yml` belongs to the old v1 tags only.

## Rules

- Do not change the original game and do not overwrite a loaded adapter. Use a separate copy.
- Keep the guards: EXE hash, exact call-site bytes, ownership, lifetime and ABI. A changed byte refuses the whole patch set before anything is written.
- Laboratory options and diagnostic hooks never go into a release build.
- Say what was seen in the game and what was only tested synthetically. A menu, a tunnel or an ACK does not prove that a match stays in sync.
- Do not commit game files, disassembly, credentials, runtime configuration, local identities or packet contents.
- Players' packages contain no PowerShell. Build tools may use it.
