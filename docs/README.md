# WePlay Edition: documentation

Find your topic below. What changed in which version: [changelog](../CHANGELOG.md) (German and English).
Download and first steps: [start page](../README.md).

## For players / Für Spieler

| I want to … | Read | Language |
|---|---|---|
| use the launcher, set it up, get help / Launcher bedienen, einrichten, Hilfe | [Launcher guide](LAUNCHER-GUIDE.md) | Deutsch |
| play with five to eight players, new maps / mit fünf bis acht spielen, neue Karten | [Big matches](BIG-MATCHES.md) · [Große Partien](GROSSE-PARTIEN.md) | English · Deutsch |
| play on the home network / im Heimnetz spielen | [LAN players](LAN-PLAYERS.md) · [LAN-Spieler](LAN-SPIELER.md) | English · Deutsch |
| play over the Internet / über das Internet spielen | [WePlay Online in the start page](../README.md) · [latest release notes](RC4.23-RELEASE-NOTES.md) | both |
| save and continue a multiplayer match / Mehrspielerpartie fortsetzen | [Saved games](network/SAVED-GAMES.md#for-players) | English |
| choose the picture settings / Grafik einstellen | [Picture quality](VISUAL-QUALITY.md) | English |
| choose the game's language / Spielsprache wählen | [Game language](GAME-LANGUAGE.md) | English |
| know what the remaster does / das Remaster kennenlernen | [Remaster guide](REMASTER-GUIDE.md) | both |
| repair an update / ein Update reparieren | [Update recovery](UPDATE-RECOVERY.md) | English |
| play on Linux / unter Linux spielen | [Linux](LINUX.md) | English |
| change or build a computer opponent / KI-Gegner ändern | [Modding AI](MODDING-AI.md) | English |

## For developers

Start with [development](DEVELOPMENT.md): folders, build, tests, rules. Then one topic:

| Topic | Documents |
|---|---|
| **Remaster and Direct3D 12** | [Remaster](REMASTER.md) is the entry point. It lists every `REMASTER-*` and `ON12-*` document |
| **Game adapter** | [native boundaries](NATIVE-LOCAL-START.md) |
| **WePlay Online** | [public crossplay lobby](PUBLIC-CROSSPLAY-LOBBY.md) (decision and protocol) · [usability plan](CROSSPLAY-USABILITY-PLAN.md) · [open rooms](OPEN-ROOMS-PLAN.md) (plan and lab diary, long) |
| **Network** | [LAN and Internet](network/LAN-AND-INTERNET.md) · [lobby service](network/LOBBY-SERVICE.md) · [saved games, map variants, castles](network/SAVED-GAMES.md) · [desyncs and crashes](network/DESYNC-AND-CRASHES.md) · [the original protocol](network/PROTOCOL.md) and its [addresses](network/PROTOCOL-ADDRESSES.md) · [local sessions](network/LOCAL-SESSIONS.md) |
| **Gold and mixed rooms** | [Gold edition](gold/EDITION.md) · [Gold transport](gold/TRANSPORT.md) · [mixed rooms](gold/MIXED-ROOMS.md) · [bridge between the engines](gold/HISTORY-BRIDGE.md) · [one world: arithmetic and positions](gold/HISTORY-WORLD.md) |
| **Graphics before the remaster** | [the game's renderer](graphics/ENGINE.md) (detail distance and shadows: valid for every graphics mode) · [Direct3D 9 looks](graphics/DX9-LOOKS.md) · [lab results](graphics/LAB-RESULTS.md) |
| **Launcher and installation** | [launcher](launcher/LAUNCHER.md) · [installation and updates](launcher/INSTALL-AND-UPDATE.md) · [platform independence](PLATFORM-STANDALONE.md) (German) · [Discord](DISCORD-INTEGRATION.md) |
| **Tests** | [laboratory](launcher/LAB.md) · [lessons from the release notes](launcher/HISTORY-NOTES.md) (faults that could come back) |
| **Releases** | [channels](RELEASE-CHANNELS.md) · [signed updates](UPDATES.md) · [reload gate](RC4-RELOAD-RELEASE-GATE.md) |
| **New maps** | [new multiplayer maps](MAPS.md): decision, map file formats, `tools/mapsmith`. [Plan for up to 8 players](EIGHT-PLAYERS-PLAN.md) and maps for 5, 6 and 8 |
| **Computer opponents** | [the game's AI and logistics](ai/ENGINE-AI.md) · [the five WePlay AIs](ai/WEPLAY-AIS.md) · [release of the AI pack](WEPLAY-AIS-RELEASE.md) · [Lua tools](ai/LUA-TOOLS.md) |

A fault you have seen before? Look first in [desyncs and crashes](network/DESYNC-AND-CRASHES.md) and
[lessons from the release notes](launcher/HISTORY-NOTES.md).

## Rules for this folder

- One document per topic. Add a finding to the document that exists; do not start a new file for a single test.
- Write down what lasts: addresses, formats, causes, limits, what was tried and failed. Test logs, receipts and build
  hashes of a run stay in `work/`, which Git ignores.
- A new version gets a section in [CHANGELOG.md](../CHANGELOG.md). Only the notes of the latest Stable stay as a file, because the
  package builder copies them (`RELEASE_GUIDE` in `tools/desktop/build_rc2.py`).
- No personal names, private paths, addresses of real computers, keys or tokens.
- Some paths are fixed, because released versions, tools or tests open them: `RC-GRAPHICS.md` (copied into packages),
  `receipts/platform-standalone-20261112.json` (test), and the short pointers `LAUNCHER-LOBBY-FLOWS.md`, `RC2.1-QA.md`,
  `PUBLIC-LOBBY-SERVICE.md` and `RC3.11-MULTIPLAYER-SAVES.md` (old release pages link to them).
- Older notes are in the Git history: `git log --diff-filter=D --name-only -- docs`.
