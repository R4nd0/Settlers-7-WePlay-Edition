# Gold Edition: how WePlay supports it

The Gold Edition is the Ubisoft release 1.12.1396 of The Settlers 7, older than both History Editions. WePlay prepares a separate copy with an offline unlock, a cleaned menu, its own native adapter and its own profile.
Current state: Gold is part of the normal WePlay Setup, for single-player and for rooms with Ubisoft History and Steam History.
Related: [Gold transport, login and sessions](TRANSPORT.md), [Gold and History engine bridge](HISTORY-BRIDGE.md), [rooms with several editions](MIXED-ROOMS.md), [platform isolation](../PLATFORM-STANDALONE.md).

Addresses: **VA** is the address at the preferred base `0x400000`; **RVA** = VA - `0x400000`. The adapter source mostly uses RVAs. Each table says which one it lists.

## Builds and hashes

| What | Value |
| --- | --- |
| Layout | `S7Gold/Settlers 7/Data/Base/_Dbg/Bin/Release/Settlers7R.exe`; the tools accept `Settlers 7` or its `S7Gold` parent |
| Version, type | 1.12.1396.0, x86 PE32, 14,141,768 bytes, `SizeOfImage` `0xDC4000`, timestamp `0x4D8744D4` |
| Original executable | `ec27c7fab2c83a1444f043eb4730f0065393ca2e91607f71e5fd78ee5a5c7c94` |
| Prepared executable (offline unlock) | `76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab` |
| Original `Data/Base/BBA/Interface.bba` | `5f335b7ebdf0707079009abda7334ecf5d83cfd3039776d2e775f39718255215` |
| Original `Data/Base/BBA/Shr.bba` | `736077c195660aa90edc601049672b64ac335dcc10870c78c2ddf93901a26655` |
| History original `Interface.bba`, for comparison | `766ae21ef06709309a68fb5bb792b0fd56373c668f02140122eef181917b0b94` |

These hashes name the tested build. They are not a publisher signature, and other Gold distributions may differ. The pins live in `tools/gold/prepare.py` and `tools/gold/installer.py`; the accepted adapter hashes are in `tools/installer/platform_standalone.py`. `S7Patcher --inspect` recognises the build, read-only. A folder that looks like both Gold and History is refused.

### Differences from History

- Gold does not import the History `uplay_r1_loader.dll`. It loads the legacy `ubiorbitapi_r2.dll` and tries to start a launcher as a child process. A History adapter copied next to Gold therefore never starts.
- `Interface.bba` of both editions has 284 files; 230 are identical, 54 differ (session creation and list, host lobby, network status, profiles, castle forge and others). History archive pins and text replacements do not fit Gold.
- 720 of 732 shared resource payloads and 797 of 800 map payloads are byte-identical. Two maps contain differing payloads.
- The History storm connectivity facade does not exist in Gold, and several session and transport vtables have another number of slots. History addresses must never be reused.

## Offline unlock

`tools/gold/prepare.py` applies the Gold default block of `Definitions/Definitions.bin` from the upstream [S7Patcher](https://github.com/Eisenmonoxid/S7Patcher). It unlocks local content. It restores no online service and creates no Ubisoft credentials. It includes the upstream developer-mode change; the optional debug and affinity blocks are not applied.

```console
python -B tools/gold/prepare.py inspect "C:/Games/S7Gold"
python -B tools/gold/prepare.py prepare "C:/Games/S7Gold" "work/gold/Game" --dxvk path/to/d3d9.dll
```

- It checks the executable, the definitions, both archives and 16 original byte sites before it patches.
- It copies only `Data`. Links, reparse points, overlapping paths and existing targets are refused. Originals stay in `Backup`.
- A failed copy keeps `PREPARATION-INCOMPLETE.txt` and must not be started.
- `--dxvk` takes an existing DLL with the pinned hash. Nothing is downloaded.
- The command starts no game, edits no profile and creates no starter. A separate executable alone does not isolate the Windows Documents profile.

### Loader relocations must follow the edits

The first output of the tool crashed or misbehaved because the edits replaced two absolute operands and added one, while the relocation table still described the old code. Windows then corrupted a relative call and a jump. The tool now removes the HIGHLOW records at RVA `0xE00F` and `0x1AF279`, adds one at `0x6979D3`, and recalculates the PE checksum. The other 291,964 records stay unchanged. Any new edit of an absolute operand needs the same care.

## Native adapter and startup

`native/build_gold.ps1` builds `weplay_gold_startup.dll` with one export, `GoldInitialize`. The starter creates the game suspended, calls the export before the entry point (never from `DllMain`) and restores the entry bytes.

| Switch | Meaning |
| --- | --- |
| `-LocalSimulation` | local turn and logistics handling, see [below](#local-simulation) |
| `-PlatformIndependent` | product build with portable profile; requires `-LocalSimulation`, excludes the login switches |
| `-CrossplayRoom` | rooms with other editions; requires `-PlatformIndependent` |
| `-LocalLogin`, `-AccountLogin` | laboratory logins, see [TRANSPORT.md](TRANSPORT.md#laboratory-login-builds) |
| `-IsolatedLabExecutable` | adds the hash of one laboratory executable below `work/` |

The shipped adapter uses `-PlatformIndependent -LocalSimulation -CrossplayRoom`.

`GoldInitialize` checks the executable hash and PE identity, then every original call site. It installs all patches or rolls all back. An unexpected thread, caller or object later ends the process with code `0xE05370A1` (3763564705): this is a WePlay guard, not a game crash.

| RVA | Original | What the adapter does |
| --- | --- | --- |
| `0x1042C`, `0x12B9` | Orbit SDK start and getter | keeps the Orbit record (96 bytes: module, unavailable flag, 22 function pointers) empty and unavailable |
| `0x181F`, `0x40F41` | cloud enumeration | returns at once, there is no session that could answer |
| `0x185B`, `0x40F58` | cloud upload after saving | see [offline saving](#offline-saving) |
| `0xE577` | identity strings | sets the local name with the game's own string functions; the ticket stays empty |
| `0xDEF8` | question about startup options | answers No |
| `0x133FDE`, `0x1352FB`, `0x135600` | the three profile path references | own profile folder |
| `0xB24FC4` | mutex `Global\Settlers7` | own mutex per copy |
| `0x1A696E` | 50 ms sleep without window focus | skipped |

The network guard allows loopback only, plus what a room explicitly opens. It denies child processes and shell calls, and answers the WinINet cookie calls with "nothing".

### Profile

- Product copies use `LocalData/ProfileRoot/Profiles` inside the copy.
- Older single-player packages used `Documents/WePlay/Gold/<id>`, with an id made from the executable path.
- Existing shared Gold or History profiles are neither read nor migrated. An existing `Options.ini` is kept.
- A new profile has no title catalogue. The menu then offers only the neutral "No Title" (type 28, rank 0) and selects it; without this, Continue fails until the player clicks a card. No title or rank is invented.

### Renderer

The adapter pins `d3d9.dll` next to the executable, normally DXVK 3.1.1 x86. A product build also accepts the pinned Async, GPLAsync and On12 files and Windows D3D9, but only when the launcher selects them. An unknown or missing file stops the start; there is no silent fallback.

`dxvk.conf` needs `d3d9.enumerateByDisplays = True`. With physical adapters only, Gold fails to create the device with `D3DERR_INVALIDCALL` on a PC with two displays. A successful factory probe does not prove that device creation works.

## Installation

The normal WePlay Setup carries the Gold package as `Payload/Gold` (`tools/installer/gold_support.py`). `tools/gold/build_installer.py` with `Setup.iss` builds the stand-alone `WePlay-Gold-Setup.exe`, which has its own application id, folder and shortcut. It contains no game data.

```console
python -B tools/gold/build_installer.py --stage work/gold-installer --output outputs/WePlay-Gold --adapter path/to/weplay_gold_startup.dll --python-zip path/to/python-3.14.10-embed-amd64.zip --dxvk path/to/d3d9.dll --dxvk-license path/to/LICENSE --compiler path/to/ISCC.exe --platform-runtime path/to/platform-runtime
```

Stage and output must be new folders below `work/` and `outputs/`. All inputs must have the pinned hashes. `--platform-runtime` is required: public packages without platform isolation are refused.

Rules of installation and start:

- The source must be unchanged Gold 1.12.1396. An existing `Game` folder is never reused or overwritten. A failed preparation is not published.
- Setup exit codes: 7 = existing game or overlapping paths (before any file is written), 2 = preparation failed.
- `tools/gold/start.py --app <folder> --check-only` verifies package and game without starting.
- Uninstalling removes the program files and keeps the game copy and the saves.
- The start is refused only when Windows has at most 1 GiB of commit left. The older rule of 4 GiB free RAM is gone; it refused starts on PCs with enough memory.
- The older starter limits Gold to at most four physical cores, one logical CPU each.
- A child process may be ended only before native initialisation, and only after its PID, parent, path and hash were checked.

## Menu

| Builder in `tools/gold` | Result |
| --- | --- |
| `profile_interface.py` | local profile label, "No Title", no disconnect message in local games |
| `menu_interface.py` | quiet menu (includes the above) |
| `release_interface.py` | normal single-player menu with graphics options, SHA-256 `9f8e4c7a4d26732dccff437df09028656c7dd198bc1ce065e243016fd560f928` |
| `mixed_interface.py` | menu with WePlay Online, built on top; the current hash is `MIXED_MENU_SHA256` in `prepare.py` |

Each builder starts from pinned bytes, looks for unique text anchors, checks every archive member after writing and never edits an installation. `menu_interface.py` changes 40 of the 284 files; the Lua constant table headers stay. A build that starts from an older package needs that package's menu hash in `SOURCE_MENU_PINS`.

What the quiet menu does:

- No intro films, no camera flight, no click blocker; black main menu without the castle map.
- No store, Uplay, Facebook, My City, My Realm, Expansions, redeem, news or online box. Eleven shop and community pages are inert and their actions are redirected.
- The player card shows only portrait and name.
- No tracking or browser callbacks, no template vote, no publish button in the Map Forge, no shop currency at the end of a game.
- All twelve campaign missions and the five Chronicles missions can be chosen. The campaign uses the game's own `GetUnlockedCampaignMaps(true)` (binding VA `0x5B5E40`, enumerator VA `0x5B5770`). Completion, rewards and progress in the saves are not changed.
- Map lists use Gold's `local.ui.listControl`. The old global factory does not exist, which left the lists and the difficulty dropdown empty.
- Credits and copyright stay.

**Castle Forge** needs the background map. `-mapInMainMenu` loads it and shows the button; `-noMapInMainMenu` wins over it. The launcher sets these through its simple-menu option. Editing and saving castles in Gold was not tested here.

**Startup question.** The patch replaces only the call at VA `0x40DEF8` to `0x41C400` (`E8 03 E5 00 00` becomes `32 C0 83 C4 04`: return false and remove one argument). `Startup.tag` can survive a normal menu-only session, so the question would come back. Other message boxes are untouched.

Trap: opening and cancelling the original Settings dialog writes `DepthOfField` and `System` defaults into the profile. The patch does not change that.

If a test copy shows intro films or the startup question again, it uses an old archive or an initializer without `StartupOptionsPatches`. This happened when a crossplay laboratory restored its older copy.

## Local simulation

A plain offline Gold start showed the map but stayed at turn 0. There were two separate waits, and a third fault appeared in mixed matches.

1. **Turn 0.** The launcher facade waits for its former online controller before it calls the native message handler. The adapter calls that handler in the owned local world (`LocalReady`, `LocalAdvance`). Gold still decides readiness and advances the turn; the wrapper writes neither.
2. **Turn 241.** Logistics requests (`ELLog::CRequestTask`) wait for a controller answer. Gold's readiness delay is 18 turns and the wait blocks after 80 more; requests from turn 142 therefore stop the game at 241 (`241 - 18 - 142 = 81`). Gold contains the transport searches itself, and History calls them locally. The adapter does the same, after Gold's own owner and parent checks: existing transport, new transport, cheaper alternative, fallback.
3. **Storehouse order.** A storehouse order also requests one delivery at once. History creates that task itself; Gold only wrote message `0x35` for the old controller. The task was missing and the turn checksums of a mixed match differed. The adapter replaces that write with the native creation.

| RVA | Role |
| --- | --- |
| `0xB247DC` | facade vtable entry replaced by `LocalReady` (original `0x1470`) |
| `0x40EC0`, `0x42B30` | native Ready and Advance; the call at `0x40ED4` is replaced |
| `0x54943F` | request task: entry into the local search |
| `0x548940`, `0x548A50`, `0x548D60`, `0x548250` | existing transport, new transport, alternative, fallback |
| `0x438AB`, `0x508490` | storehouse message write, native task creation |
| `0xCF8310`, `0xCF8354` | global game object, logic object |

Diagnosis: a turn counter that stands still at 0 or near 241 while requests stay in the outgoing queue points to a missing `-LocalSimulation` build or a failed patch.

Seen in the game on Monhaim Valley with three AIs: more than 12,300 turns, completed buildings and deliveries, save and reload after a restart. Other maps were not checked in that test.

## Offline saving

Local saves were complete, but the game then waited for a cloud answer. The `OrbitClient` method at VA `0x449F30` (void, two stack arguments) polls up to 5,001 times with `Sleep(2)`, so every save or autosave froze the game for that time and then recovered.

The adapter replaces the two calls at RVA `0x185B` and `0x40F58`. It checks caller, thread, facade and the empty Orbit record, then returns. It reports no cloud success; the local writer and the archive stay original. Any other context ends the process.

A manual save returned to the game within 3,134 ms including test overhead. Manual save, autosave and reload were checked on one map.

## Displaced or doubled menu text (UI ghosting)

Doubled labels on Send and Start and a duplicate castle in the menu were reported with the experimental **Maximum** effects, which were applied after the UI was drawn.

- The launcher refuses Maximum for Gold (`gold_maximum_unavailable`), and `tools/gold/visual_runtime.py` refuses it for test profiles. Only `allow_unqualified_maximum=True` reproduces it.
- DXVK with SMAA, tone and contact shading but without Maximum showed clean labels. SMAA alone is therefore not the established cause. The exact shader was never identified.
- A laboratory candidate draws the effects before the UI (`tools/gold/pre_ui_runtime.py`). It removed the overlay in the menus and ran through one full 1,200-second light cycle, on one GPU at 1920x1080. Resizing, other GPUs and speed were not tested.

## NEO layout: task fields

Gold and History tasks do not differ by a constant shift. Common base fields keep their offsets, some fields move by 4 bytes, later ones by 8 or 12. The two History builds are identical here. Offsets in hex; single letters are the game's own serializer tags.

| Task, field | Gold | History |
| --- | --- | --- |
| both, base `A` to `N` | `04` to `34` | same |
| Request `a` | `4C` | `48` |
| Request `g`, `h` | `54`, `58` | `50`, `54` |
| Request `c`, `d`, `f` | `88`, `89`, `8A` | `84`, `85`, `86` |
| Request `i`, `n` | `8C`, `90` | `88`, `8C` |
| Request `q` | `E4` | `D8` |
| Production `Running`, `Finished` | `58`, `59` | `54`, `55` |
| Production `OfferID` | `5C` | `58` |
| Production `BoostMultiplier` | `64` | `60` |
| Production `StartToRunTurn` | `7C` | `74` |

The full list is `tests/fixtures/gold-native-logistics-fields.json`. This tool runs the original serializers in an emulator and compares them with the fixture:

```console
python tools/gold/emulate_logistics_fields.py --gold <gold-original.exe> --ubisoft <history-original.exe> --steam-analysis <steam-analysis.exe> work/logistics-fields.private.json
```

It needs `pefile` and Unicorn, a new output file below `work/`, and your own images. It proves field offsets only, not container contents, allocation sizes or behaviour in a world. The Gold hooks built on this layout are in `native/crossplay_gold_logistics_*.h`.

## Lua marker capture

The Lua debugger can record chosen text markers that a Gold script writes with `UI.WriteToLog` or `UI.WriteToConsole`. It is off by default, observes only, sets no Lua line hooks and runs no Lua. Arguments, results and the Lua stack stay unchanged.

| Binding | VA | Size | Binding row |
| --- | --- | ---: | --- |
| `UI.WriteToLog` | `0x984210` | 65 bytes | `0x10ABDD8` |
| `UI.WriteToConsole` | `0x9842A0` | 65 bytes | `0x10ABDE8` |

Both are `int __cdecl(lua_State*)` and return zero. Row size is 16 bytes; the check-string helper is at VA `0xBE4C90`. With ASLR use `module.base + (VA - 0x400000)`.

```powershell
python tools/lua-debugger/launch.py --bundle work/portable-gold --output work/gold-marker-run --gold-marker 'WEPLAY_GOLD_CAPTURE_V1 startup'
python tools/lua-debugger/launch.py --bundle work/portable-gold --output work/gold-marker-selftest --self-test-gold-markers
python tools/lua-debugger/verify_gold_capture.py --image work/owned-gold/Settlers7R.exe --output work/gold-capture-guards.json
```

- The bundle must be a closed, portable Gold copy below `work/`; the output folder must be new.
- 1 to 16 different ASCII markers, each with the prefix `WEPLAY_GOLD_CAPTURE_V1 ` and at most 128 bytes. The script must write exactly this string. Values are not converted.
- The output holds marker numbers and channel names, never message text, and at most 128 records.
- Write from the original core script, for example `e.UI.WriteToConsole(...)`. In a separately loaded chunk, `_G.UI` may be another table.
- `--gold-channel log` or `console` hooks only that callback. Use `log` when the crossplay laboratory already wraps the console. Never put a second hook on an unknown one.
- The self-test temporarily adds a fragment to `Script/local/core.lua`. It accepts only the reviewed menu archives listed in `gold_marker_test.py`, so current mixed-room menus are refused. Close the game normally: this restores the archive. Unexpected newer bytes are kept, not overwritten.

It was checked at startup and in the menus, not for multiplayer pauses, speed or world state.

## Test rules for Gold

- Check the PID, parent, path and hash of a process before you stop it. Never replace an archive or adapter that a running game has loaded.
- Do not minimise Gold during a mixed-room test. In one run the game went back to the main menu with error 28 after it was minimised; the cause of that timeout was not proven.
- Test with the quiet menu. With the old animated menu one Gold run ended with "Pure virtual function call" before the players were admitted.
- Exit code 0 is not proof of a playable start: the original Gold launcher path also ends with 0 without showing a window.
- Frida's helper raised a Windows security warning. It is a private diagnostic tool, not part of WePlay.

## Open points

- Castle editing in Gold, saves on many maps and long economies have no systematic check.
- The Maximum effects stay disabled for Gold.
