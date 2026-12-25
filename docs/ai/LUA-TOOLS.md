# Lua tools and older helpers

Ways to look into the game's Lua: a bridge that runs Lua in a running lab client, a line debugger, the map editor fix, and what still applies from the old S7Patcher.
State: bridge and debugger are laboratory tools and never part of a release. The map editor fix ships. S7Patcher is only kept as a diagnostic program.
AI scripting traps are in [WEPLAY-AIS.md](WEPLAY-AIS.md#lua-in-the-lab).

- [Lua bridge](#lua-bridge)
- [Lua debugger investigation](#lua-debugger-investigation)
- [Map editor with the simple main menu](#map-editor-with-the-simple-main-menu)
- [Old patcher](#old-patcher)

## Lua bridge

`WePlayLuaBridgeLab.dll` runs Lua chunks in the UI state of a lab copy and answers through files in the case folder. No mouse, keyboard or focus is needed. It works for Ubisoft History 1.12.1395, Steam History (decoded image) and Gold 1.12.1396. Never use it in a player's copy.

```powershell
powershell -File native/lua_bridge_build.ps1 -OutputDirectory work/lua-bridge-build
python -m tools.graphics_lab.s7_lua_bridge <case> inject work/lua-bridge-build
```

| Command after `<case>` | Use |
| --- | --- |
| `saves`, `load "<name>"` | list saves, load one |
| `eval "<expression>"`, `query "return …"` | run Lua; `query` returns JSON |
| `ui`, `find --name <name>`, `activate <widget-id>` | visible widget tree, search, press |
| `quit` | normal exit through `system.exitApi()` |

From Python: `Bridge(case).eval`, `.query`, `.load_save`, `.ui_tree`, `.find`, `.activate`, `.quit`. Lua runs in the real game, so calls have real effects. Errors come back as `runtime-error` or `syntax-error`; the game continues.

`python -m tools.graphics_lab.s7_measure --output <new folder> --bridge-build <build> --variant colour:on --variant colour:off --repeat 2` uses the bridge for a full graphics measurement: start, load the save, wait 64 frames, 15 s PresentMon capture per variant, exit.

### How it works

- Injection uses the executable's own `LoadLibraryW` and `GetProcAddress` imports (Ubisoft `0x1051218`, `0x1051194`). PID, creation time, path and SHA-256 of the client are checked first.
- The DLL selects its profile by PE time stamp and size, checks original bytes at every address, and then replaces one import slot (`PeekMessageW`). Shutdown restores it.
- When the main loop finds an empty message queue (between two frames, outside Lua) it runs one pending chunk under `lua_pcall` and restores the exact stack top. Nothing runs while a script reload is pending; the state is read again every frame, so a loaded save is survived.
- File work belongs on the worker thread. A first version polled files on the main thread and cost about 8 ms per frame (13.53 instead of about 15 FPS).
- Request `lua-bridge.private.request` (`S7LB`, version, sequence, code), answer `lua-bridge-<sequence>.private.response` (`S7LR`, status, type, value), life sign `lua-bridge-live.private.json`.

| Edition | `PeekMessageW` slot | Main-loop return | Application | Local state / reload flag |
| --- | --- | --- | --- | --- |
| Ubisoft | `0x105156C` | `0xEC7577` | `[0x13789A4]` | `+0x1B8` / `+0x1C0` |
| Steam (decoded) | `0x104F5A4` | `0xEC6C67` | `[0x1375A94]` | `+0x1B8` / `+0x1C0` |
| Gold | `0xEBF940` | `0x40D412`, `0x40D442` | `[0x10F8310]` | `+0x1BC` / `+0x1C4` |

### The game's UI state

- Available: `Game`, `UI`, `GUI`, `Network`, `state`, `system`, `ui`, `desktop`, `require`, `loadstring`. `debug.getinfo` is missing.
- `pcall` is a stub that raises "Call to unsupported function". Avoid native getters that raise, for example `ui.getChildren` on something that is not a frame; build the tree from `ui.widgetList[id].parent`.
- Saves: `Game.GetSaveGames(first, count)`. Slots 30 and 31 are quick and automatic saves, named saves start at 51. `state.restartWithSaveGame(slot)` takes the number; a table raises an error in `boot.lua`.
- A button acts through `ui.widgetList[id].method(parameter)`. Most HUD buttons have names but no text.

## Lua debugger investigation

**Result:** the retail games have no hidden debugger to switch on. They do contain the complete LuaJIT debug library and working hooks. The debugger in [tools/lua-debugger](../../tools/lua-debugger/README.md) is built on those.

What is left of the original debugger:

- The scripts still advertise "Lua Debugger [F9]" (`local/menu/panel/devUtil.lua`), connect `OnActionDebugBreak` to `Game.ShowDebugger` (`local/ui/profile.lua`) and offer `system.showDebugger` and `system.stop` (`local/core.lua`).
- The native side is empty: the debugger's callbacks do nothing, and `ShowDebugger`, `DebugBreak` and `DebugShowExecuteLineDialog` return without calling a debugger. Development mode cannot bring back code that was compiled out.
- The debugger DLL of Settlers 6 has no way in: no loader, no named Lua exports, no imported Lua DLL (searched in the three executables and all 16 modules of the Ubisoft `Base/Bin`).
- `debug.traceback` returning `*RETAIL*` comes from a fallback in `localState.lua` and says nothing about the native code.
- Scripts do not see the debug library because the state setup (Ubisoft `0x5B9710`) opens five libraries and not `luaopen_debug`.
- The native `debug.debug` is LuaJIT's console on stdin. Calling it in the game can block.

All builds contain **LuaJIT 2.0.0-beta4** ([upstream commit 23189fa4](https://github.com/LuaJIT/LuaJIT/tree/23189fa40d8cda4fa039a44b1211771b3d34fc7b)). Function names use length-prefixed registration data, so a search for zero-terminated names misses them.

### Addresses

Steam addresses belong to the decoded image (SHA-256 `b45794aef1ddef76fea13501fa7630023f0c11653c2f644a06c0ae86cb0812b4`), not to the packed Steam file. Ubisoft: `4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f`. Gold: `ec27c7fab2c83a1444f043eb4730f0065393ca2e91607f71e5fd78ee5a5c7c94`.

| Debugger remains | Ubisoft | Steam | Gold |
| --- | --- | --- | --- |
| Debugger vtable | `0x113414C` | `0x1132654` | `0xF32C54` |
| Empty callbacks | `0x53B6A0`, `0x53B6B0`, `0x4C5990` | `0x53AC90`, `0x53ACA0`, `0x4C5AC0` | `0x5A75B0`, `0x5A75C0`, `0x5A75D0` |
| `ShowDebugger` handler | `0x544C40` | `0x544230` | `0x5B0420` |
| `luaopen_debug` | `0x46C3F0` | `0x46C400` | `0xBF6220` |

| Lua C API function | Ubisoft | Steam | Gold |
| --- | --- | --- | --- |
| `newstate` | `0x458170` | `0x458180` | `0xBE1550` |
| `close` | `0x44BF90` | `0x44BFA0` | `0xBD4910` |
| `sethook` | `0x445EA0` | `0x445EB0` | `0xBCD6D0` |
| `getstack` | `0x444CE0` | `0x444CF0` | `0xBCC360` |
| `getinfo` | `0x45AF70` | `0x45AF80` | `0xBE45B0` |
| `getlocal` | `0x44CFC0` | `0x44CFD0` | `0xBD59E0` |
| `settop` | `0x44C570` | `0x44C580` | `0xBD4F00` |
| `load` | `0x4714D0` | `0x4714E0` | `0xBFB350` |
| `reader` | `0x44B3C0` | `0x44B3D0` | `0xBD3A50` |
| `pcall` | `0x446500` | `0x446510` | `0xBCE030` |

(`reader` is the string reader passed to `lua_load`.)

| Lua `debug.…` | Ubisoft | Steam | Gold |
| --- | --- | --- | --- |
| `getregistry` | `0x44BA50` | `0x44BA60` | `0xBD42F0` |
| `getmetatable` | `0x456330` | `0x4562A0` | `0xBDF4C0` |
| `setmetatable` | `0x457230` | `0x457240` | `0xBE0560` |
| `getfenv` | `0x456370` | `0x4562E0` | `0xBDF500` |
| `setfenv` | `0x4563A0` | `0x456310` | `0xBDF530` |
| `getinfo` | `0x464810` | `0x464820` | `0xBEE400` |
| `getlocal` | `0x464B00` | `0x464B10` | `0xBEE6F0` |
| `setlocal` | `0x464C00` | `0x464C10` | `0xBEE7F0` |
| `getupvalue` | `0x464D00` | `0x464D10` | `0xBEE980` |
| `setupvalue` | `0x464D80` | `0x464D90` | `0xBEEA00` |
| `sethook` | `0x464F00` | `0x464F10` | `0xBEEB80` |
| `gethook` | `0x465020` | `0x465030` | `0xBEECA0` |
| `debug` | `0x4719F0` | `0x471A00` | `0xBFB870` |
| `traceback` | `0x465130` | `0x465140` | `0xBEEDB0` |

`tools/research/audit_lua_debugger.py` finds and checks all of this again, read-only, and runs the original hook code in emulation. It needs `pefile`, `capstone`, `unicorn` and a new output file below `work/`:

```powershell
python tools/research/audit_lua_debugger.py --ubisoft <exe> --steam-analysis <decoded exe> --gold <exe> work/lua-debugger-audit.json
```

### What the debugger was proven to do

In real games, not in emulation:

| Edition | Result |
| --- | --- |
| Ubisoft (lab copy), Gold | 11 stops each: 3 in the original `Script/profiles.lua` (lines 1, 3, 5) and 8 in a test script |
| Steam with the genuine Steam SDK | failed: `SteamAPI_Init` returned false and the game left before any Lua state existed, also without the debugger |
| Steam with WePlay's local platform layer | 11 stops, also with no Steam client running |
| Portable copies of all three editions | 11 stops each; afterwards each loaded a saved world and ended normally |

- The test script covers breakpoint (line 8), step in (3), step over (4), step out (9), next (10), local values, stepping over a whole call, and a stop without an answer that continues by itself after five seconds.
- After each run the stacks were balanced and the original hooks, settings, saves and game files unchanged. Old stop numbers are rejected.
- **Not proven:** breakpoints in a running world, long sessions, other threads, and any pause in multiplayer. A pause stops the simulation and the network pump; use it only in an isolated local game.

## Map editor with the simple main menu

With the simple main menu (`-noMapInMainMenu`) the Kartograph used to open with sector borders and an empty edit panel. The menu opens MapForge at once, but its entity and UI setup needs the menu world.

The fix (`tools/offline-ui/cartographer-context.json`, applied by the installer with pinned hashes) delays the action, asks the game to load its background map, and opens the editor once `Game.InMapMode()` is true. Repeated clicks load nothing twice, and another menu choice cancels it. The menu world then stays loaded until the game closes. Checked in the real editor: edit, save, leave, load again. Test: `tests/test_cartographer_context.py`.

The rule behind it: **anything in the simple menu that needs entities or the full UI must first wait for a loaded world.** A related fault kept the loading screen open in Internet rooms, see [HISTORY-NOTES](../launcher/HISTORY-NOTES.md#loading-screen-that-does-not-close).

## Old patcher

The repository began as a fork of the MIT-licensed [S7Patcher](https://github.com/Eisenmonoxid/S7Patcher). Players no longer need it; the WePlay installer replaces it. The .NET program in `Source/` still builds (`dotnet build -c Debug`) and has diagnostic commands:

| Command | Use |
| --- | --- |
| `S7Patcher.exe --inspect <exe or folder>` | JSON with SHA-256, version and nearby network libraries; changes nothing. Exit code 0 known Ubisoft build, 1 read error, 2 invalid input, 3 unknown executable |
| `S7Patcher.exe --lan-experiment prepare <folder> --output <new folder>` | early menu experiment, Ubisoft only, "not playable"; writes a copy of the archive, installs nothing |
| `S7Patcher.exe --local-config-server` | offline test service for the first login steps; loopback unless `--lan-address`, `--lan-peer` and `--content-id` are given |

`--local-config-server` serves `http://127.0.0.1:9110/public/rendezvous/v1/configuration` with a fresh P-256 key per run. Options: `--seconds 1..86400`, `--http-port`, `--udp-port` (0 = free port). The probe switches build on each other: `--handshake-metadata`, `--syn-probe`, `--connect-probe`, `--data-ack-probe`, `--data-crypto-probe`, `--local-login-probe`, `--local-keepalive-probe`, `--local-session-display-probe`, `--local-catalogue-probe`. Exit codes: 0 stopped, 1 bind or key error, 2 invalid arguments. It logs no keys, payloads or addresses and is not a multiplayer server.

Known inputs: Ubisoft executable as above; original `Interface.bba` `766ae21ef06709309a68fb5bb792b0fd56373c668f02140122eef181917b0b94`.

Tests: `python -B -m unittest discover -s tests -p test_lan_tools.py -v`; `dotnet run --project tests/InspectionTests -- <dotnet.exe> <S7Patcher.dll>` (same arguments for `ConfigServerTests`); without arguments `PrudpDecoderTests`, `PrudpControlDecoderTests`, `ReliableMessageAssemblerTests`, `LoginRpcCodecTests`, `LoginRpcArgumentShapeTests`, `LocalLoginRpcEngineTests`.

Facts about the game from that time:

- Executable: Gold `Data\Base\_Dbg\Bin\Release\Settlers7R.exe`, History `Base\Bin\Settlers7R.exe` (some copies `Data\Base\Bin`). The original Steam executable is packed.
- Development mode keys: `CTRL+G` UI, `CTRL+C` free camera (WASD, right mouse button, Q, E), `CTRL+SHIFT+T` terrain, `CTRL+SHIFT+W` water, `CTRL+SHIFT+C` grass, `F11` development menu, `F10` AI menu. It is off in LAN games.
- `-debug` for the patcher restores `UI.WriteToLog` and `UI.WriteToConsole`, Gold only.
- The game runs badly on logical processors; three or four physical cores are best. The WePlay launcher does this by itself.
