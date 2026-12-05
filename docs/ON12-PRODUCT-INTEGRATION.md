# On12 product integration (P5, plan and progress, 2026-12-05)

Phase P5 of [ON12-PRESENTATION-REWORK.md](ON12-PRESENTATION-REWORK.md):
make the On12 renderer with FSR reconstruction and AMD frame generation (FG)
selectable in the launcher as **"On12 (experimental)"**, from the release
package, on Gold, Ubisoft History and Steam History.

Until this phase, On12 runs only through the lab chain
(`tools/graphics_lab/s7_play.py` -> `on12_game.py` -> `game.run`). That chain
needs a source checkout, private build folders under `work/` and the exact
Ubisoft History executable.

## License decision

| Component | Source | License | Shipping |
|---|---|---|---|
| D3D9On12 (patched, x86) | microsoft/D3D9On12 `9543ac63` + WePlay patches | MIT | Yes, with notice |
| D3D12TranslationLayer | microsoft/D3D12TranslationLayer `4b9c8f8a` | MIT | Linked into D3D9On12, notice |
| DirectX-Headers | microsoft/DirectX-Headers `9e393d6d` | MIT | Headers only, notice |
| dxwrapper 1.9.8700.25 (stub `d3d9.dll`, `dxwrapper.dll`) | elishacloud/dxwrapper | zlib (+ notices in its `License.txt`) | Yes, unmodified, with its `License.txt` |
| AMD FidelityFX DLLs (loader, upscaler, frame generation; signed) | AMD FidelityFX SDK | AMD binary redistribution license | Yes, unmodified, with the license text |
| `dxbcSigner.dll` | NuGet Microsoft.Direct3D.DxbcSigner 1.0.0 | Microsoft Software License Terms | **Not shipped** (see below) |
| NVIDIA DLSS (`nvngx_dlss.dll`) | lab only | NVIDIA license | **Not shipped** |
| Game shader data (motion assets, reactive roles) | player's own game archive | game EULA | **Not shipped**; generated on the player's PC |

**D3D9On12 README guidance.** The MIT license permits modifying and
redistributing D3D9On12 with the copyright and permission notice. The README of
the repository (guidance, not license text) says that shipping applications
should not override the OS version with their own builds, because the private
interface between the OS `d3d9.dll` and `d3d9on12.dll` may change with Windows
updates; overriding is welcomed for local testing and experimentation.

WePlay follows the license and addresses the reason behind the guidance:

- The runtime is **never** installed into Windows. It is an app-local file of
  the separate WePlay game copy, loaded only by that copy through dxwrapper,
  and only when the player explicitly selects "On12 (experimental)".
- The lab pinned the exact OS `d3d9.dll` hash. The product replaces the pin with
  a **compatibility check before every start**: a small x86 probe creates a
  D3D9On12 device through the app-local runtime with the player's OS `d3d9.dll`,
  requires the private interface version and the OS shader-signing callback,
  renders and presents one frame. If anything fails, the launcher starts the
  game with the default DXVK pipeline and says why. The selection is kept, so a
  later Windows or WePlay update can make On12 available again.
- The pipeline is labelled experimental, and the release notes and launcher
  text say that it uses a WePlay build of the Microsoft D3D9On12 mapping layer.

**Owner approval (2026-12-05).** The owner approved this licensing approach
for publication: app-local patched D3D9On12 under MIT with its notice, opt-in
On12 (experimental) only, compatibility probe with DXVK fallback before every
start, Windows untouched, no `dxbcSigner.dll` and no DLSS. No separate legal
review was done.

**dxbcSigner.dll is replaced.** D3D9On12 must sign the DXBC shaders it
generates: D3D12 accepts DXBC only with a valid container checksum. It uses an
OS callback (`pfnSignDxbcCB`) when the OS `d3d9.dll` passes one, and otherwise
delay-loads `dxbcSigner.dll`. On the lab PC (Windows build 26300) the callback
is not passed: the compatibility probe stopped with `0xC06D007E` (delay-load
failure) without the DLL and passed with it. Redistributing `dxbcSigner.dll`
would require an end-user agreement and an indemnity towards Microsoft, so the
product runtime computes the checksum itself
([`native/on12_dxbc_checksum.h`](../native/on12_dxbc_checksum.h)): MD5 over the
container after its 20-byte header with the DXBC-specific final block. The
fixture compares it with 200 shaders signed by the HLSL compiler (both final
block layouts) and, on the lab PC, with `dxbcSigner.dll` output for the same
shaders: all identical. The DLL is only used there as a local test reference.

## Lab chain -> product

| Lab piece | What it does | Product |
|---|---|---|
| `dxwrapper.Session` | Copies stub `d3d9.dll`, `dxwrapper.dll`, `dxwrapper.ini` (`D3d9on12=1`) next to the executable | Renderer `on12` in the graphics profile: the same three files plus `d3d9on12.dll`, swapped exactly like the DXVK `d3d9.dll` today |
| `on12_runtime.Session` | Copies the pinned lab `d3d9on12.dll` + `dxbcSigner.dll`, requires the exact OS `d3d9.dll` | Product runtime variant without signer; OS check replaced by the probe |
| `water_on12_probe.Probe` | Injects `WePlayWaterOn12Probe.dll` (water backend correction) | Loaded at owned child startup through the existing native loader |
| `on12_spatial.Session` | Injects the scene host (`WePlayOn12Spatial*`), reports `on12-spatial-live.private.json` | Same loader; production configuration without lab report paths |
| `on12_game_control.Controller` | Python observer that arms automatic motion once the scene is ready | Moves into the host: it arms itself once ready (no Python polling, no live file) |
| `on12_reconstruction.Session` | Starts the x64 FSR/FG worker, pipes, CPU affinity | Launcher backend starts the worker from `Launcher/On12`, same wire protocol |
| `s7_play.py` | Publishes grade, camera, FG commands before world load | Launcher writes one settings record before start; host reads it at its first frame |
| `on12_motion_scene` / `on12_reactive_sources` | Derive motion shader assets and reactive roles from `Gfx.bba` | Run by the installer/launcher on the player's own `Gfx.bba`, cached per archive hash and shader flavour |

## Edition facts (measured 2026-12-05)

- `vbase90.dll` and `vision90.dll` are byte-identical in Gold, Ubisoft History
  and Steam History. The host hooks only imports of these engine exports
  (`VVideo::GetD3DDevice`, `DeInitializeD3D`, `DeInitializeScreen`), so the
  hook points are the same in all editions.
- The WePlay instance executables are the unmodified originals
  (`4ef51632…` Ubisoft History, `8349ae65…` Steam History, `76ae5c8a…` Gold),
  the same pins as `native_graphics_runtime.ORIGINAL_EDITIONS`.
- Gold's `Gfx.bba` (`f7e05e73…`) differs from the History archive
  (`23ddd411…`), but not in the shader programs On12 uses (below).
- The scene inputs are identical in all three editions: motion assets
  `24e06c24…` (69 pairs) and reactive roles `bae281b7…` (22 pairs) from the
  Ubisoft History, Steam History and Gold `Gfx.bba` alike.
- The vendor shader flavours give the same inputs (`ATI_High`, `ATIx_High`,
  `NV_High`); only the shader quality changes them (`ATI_Medium`/`NV_Medium`
  give `0052d046…`). On12 therefore requires high shader quality, like the lab,
  and needs no per-vendor assets.

## Steps

| Step | Content | Exit |
|---|---|---|
| P5.1 | License decision, notices, product runtime variant without `dxbcSigner.dll` | Product runtime builds; game runs On12 + FG on the lab PC without the signer |
| P5.2 | Host and water DLL accept the three original executables; host arms scene inputs itself; production configuration without lab files | Fixture tests; lab game with the product host on Ubisoft History |
| P5.3 | Compatibility probe (x86) | Probe passes on the lab PC; fails cleanly with a wrong runtime |
| P5.4 | Scene inputs generated from the player's `Gfx.bba` for all three editions | Same or explained asset differences Gold vs History |
| P5.5 | Package: `Payload/On12` with pinned files and licenses; `build_package.py` and `check_package.py` | Package check passes; no lab switches, no DLSS, no signer |
| P5.6 | Launcher: renderer `on12` "On12 (experimental)", FG Off/On/Auto, FSR quality, start/stop of the worker, fallback | Launcher tests; Gold, Ubisoft History, Steam History start On12 |
| P5.7 | Clean install from the release package, On12 + FG; three-edition network game (T5 rules) | Recorded results; owner confirms UAC for firewall rules |

## Progress

- 2026-12-05: plan, license decision, edition facts.
- P5.1: product runtime variant (`on12_runtime_build --variant product`,
  `tools/graphics_lab/on12_product_patch.py`): own DXBC checksum instead of
  `dxbcSigner.dll`, `S7_LAB_PSO_TRIM` removed.
- P5.2 (part): host and water DLL accept the three original executables
  (`WaterOn12Identity::GameModule`).
- P5.3: compatibility probe `native/on12_compat_probe.cpp`
  (`on12_compat_probe_build.ps1`, which also runs the checksum fixture).
- P5.4: scene inputs compared across editions and flavours (see above).
- Release worker without NVIDIA NGX/DLSS: `native/on12_dlss_unavailable.cpp`,
  `native/on12_product_worker_build.ps1` (checks the AMD Authenticode
  signatures; no NGX symbol or DLSS file in the output).
- Launcher module `tools/installer/on12_pipeline.py` (payload pins, probe,
  scene inputs, renderer staging and recovery, startup attach, observer
  thread, worker start/reconnect, cleanup), `on12_generate.py` (generator entry
  run with the bundled Python), `on12_package.py` (payload assembly). Its
  packets are byte-identical to the lab chain's (`tests/test_on12_pipeline.py`).
- Start path: `platform_standalone.launch(renderer=('on12', session))`.
  Backend: renderer policy `on12` listed only with a qualified package payload;
  every start runs the probe and falls back to DXVK with the warning
  `on12_fallback`. Saving On12 sets high shader quality, turns the game's AA
  off and requires an explicit display size.
- Launcher UI: renderer "On12 (experimental)", frame generation Off/On/Auto,
  FSR Native/Quality (1.5x)/Performance (2x); self-test `TestOn12Ui`.
- Package: `build_package.py --on12-payload`, `Payload/On12`, `package.json`
  flag `on12`; the installer checks every pinned payload file.

### Game results (lab PC, 2026-12-05)

| Run | Parts | Result |
|---|---|---|
| Probe, product runtime, no `dxbcSigner.dll` | probe exe | device, converted shaders, readback, present: ok in 0.5 s |
| Probe, lab runtime, no signer | probe exe | `0xC06D007E` (delay-load) – Windows 26300 passes no signing callback |
| Payload end to end | `on12_pipeline.payload/compatibility/scene_inputs` | ok; generator with the bundled Python 3.14 in 12.9 s, cached afterwards |
| In-game, Ubisoft History lab copy, slot 68, FG on, FSR quality | product runtime, edition-agnostic host and water DLL, release worker | `reconstruction_ready`, FG active (FSR 4.0.2, hybrid pacing), 890 of 920 presents via the worker, exit 0, profiles and binaries unchanged |

The in-game run used builds made in the main checkout (the runtime hash
depends on the build path; the host pins the exact runtime). Release pins must
come from one release build of runtime, host, water DLL and worker.

### Hardening

- An interrupted On12 start (launcher crash) leaves a journal; every launch
  path and the backend restore DXVK first, remove dxwrapper, D3D9On12 and the
  session folder, and refuse to touch files with unknown hashes. Tested with
  authored fixtures (`RendererTests`).
- Observer failures switch off On12 features only; the game keeps running.
- A startup attach failure ends the start with `on12_start_failed`; the
  launcher's graphics startup guard restores the last working settings.

### Findings from the launcher-path game runs (2026-12-05)

- Ubisoft History and Steam History lab copies, started like the launcher
  (`launch_local.run` with the local config service, renderer `on12`): FSR
  4.1.2 and frame generation active within 20 s, about 10,500 presents in two
  minutes with 0 FG timeouts, game and worker exit 0, DXVK restored, no
  leftovers, no dxwrapper log.
- Gold: the Gold adapter pins `d3d9.dll` per renderer mode
  (`WEPLAY_D3D9_RENDERER`). It now has an `on12` mode that admits exactly the
  dxwrapper stub (adapter `d6cd0863…`, the new `GOLD` pin; `GOLD_AI_READY`
  stays admitted). Only this adapter may start On12 on Gold.
- The runtime's water fix (`On12WaterCompat`, zero-product rule for POW
  vertex programs) was gated on the Ubisoft History executable only; Gold and
  Steam History would have rendered black water. It now admits all three
  original editions, and the host reports `water_status`, `water_gate` and
  `water_zero_programs` in its live state.
- The lab's water observer is not part of the release path: the fix does not
  need it, it only waited for a river draw and then wrote shader copies. Its
  wait also blocked the scene host where no river is drawn (Gold main menu).
  The release path attaches the scene host directly at startup.

- Frame generation: with the host attached at startup, the first bind can
  come before D3D9On12 created its swap chain (`RuntimeKeptSwapChain`). The
  presentation policy now retries after 120 frames, at most 4 times
  (`on12_worker_presentation_fixture`, 30 checks).
- Gold reads its window size only from `Options.ini` (`[Quality]`
  `ScreenWidth`/`ScreenHeight`) and ignores `-width/-height`; the On12 start
  writes the chosen display size there (the scene host needs the exact size).

| Edition (lab copy, launcher path) | FSR | FG presents / timeouts | Water fix | Exit |
|---|---|---|---|---|
| Ubisoft History (`sg24`) | 4.1.2 | 5,778 / 0 in 60 s | status 15, gate 7 | 0, restored |
| Steam History (`sgs24`) | 4.1.2 | 5,818 / 0 in 60 s | status 15, gate 7 | 0, restored |
| Gold (`sgg24`, adapter `d6cd0863…`) | 4.1.2 | 69,558 / 0 in 90 s (menu) | status 3 (no water drawn), gate 7 | 0, restored |

Payload of these runs: `c1b18356…` (runtime `82229291…`, no water observer).

### Clean install from the test package (2026-12-05)

- Local test package `rc4.16-on12test.1` (not published; branch
  `claude/on12-p5-testpkg` adds only the version label and the qualified
  payload pin), Setup `b6149403…`, package `d21c8651…`: silent install into a
  new folder, `check_package.py` exit 0, `Payload/On12` present, the HKCU
  uninstall entry restored afterwards.
- The installed launcher created Gold, Ubisoft History and Steam History copies
  from the T5 sources; all three match the package's crossplay catalog.
  (A first build had dropped the AI pack from the Gold bundle; the local stage
  script now keeps it when the base package already ships it.)
- On12 start with only the installed package's code, payload and bundled
  Python (Ubisoft History lab copy with its network filter): probe ok, FSR
  4.1.2, frame generation 5,298 presents / 0 timeouts in 60 s, water status 15,
  exit 0, DXVK restored.
- The fresh copies themselves and the three-edition network game still need
  the owner's UAC confirmation for their temporary network filter
  (`mixed-policy.ps1`); the scripted run uses Codex's
  `tests/crossplay_acceptance.py` (branch `codex/crossplay-acceptance`) with an
  On12 room runner.

### Three-edition network game with On12 (2026-12-05)

Fresh launcher-installed copies of the test package (Gold, Ubisoft History,
Steam History), all three on On12 with FSR 4.1.2 and frame generation, one
local room through the package's crossplay broker, temporary network filter
from `mixed-policy.ps1`.

- Game: Gold host, Ubisoft and Steam guests, Monhaim Valley with one AI.
  121 common simulation turns, contiguous from turn 0, 0 CRC mismatches,
  2.5 turns/s; frame generation active on all three (`fg_state` 2, 0
  timeouts). Gold therefore loaded and ran a world with On12. The lobby was
  driven by scripted clicks; the room trace is the evidence.
- Reference: Codex's `tests/crossplay_acceptance.py` with the same copies on
  DXVK passes (Steam host, save, reload in a fresh room, 47/50 matching
  turns, `pass_=true`), so copies, broker and network filter are sound.
- On12-specific finding: an unfocused On12 window presents only 3-6 frames/s
  (focused about 70). Three clients on one PC therefore load the two
  background worlds very slowly; the simulation itself keeps its rate. Whether
  a player who switches away (Alt+Tab) slows the others is not yet measured.
- On12-specific finding: the Gold host left the room (regular exit 0) four
  times when the AI slot was set within about a second of the guests' roster
  readback; with a 15 s pause it never did. Not seen on DXVK.
- Gold host exit, evidence from the three room traces (attempts 6-8): each
  time slot 1 (Gold) closed its own connection (`eof` true, 0 broker
  rejections) 18.6-20.1 s after joining, after the same 16 room events; the
  last new ones were the host's `config-offer` and both guests'
  `config-readback` for a configuration with slot 4 in state 1 (Against
  computer clicked, AI dialog open). The process then ended with exit code 0
  and the game's regular shutdown log (memory-leak report, no error, no
  minidump). The adapter's own termination paths (`gold_startup.cpp:67`,
  `network_guard.cpp:851/888`, `offline_bootstrap.cpp:149`,
  `standalone_profile.cpp:88/129`, `local_platform.cpp:47`) all use non-zero
  codes, so the exit took the game's regular quit path. Which game code
  triggers it is not established (needs disassembly); not reproduced with a
  15 s pause or with manual clicks, not seen on DXVK.
- Leftovers after all On12 runs (2026-12-05), checked in the three installed
  copies and the installation folder:
  - absent: `LocalData/On12Session`, `LocalData/on12-renderer.json`
    (journal), `dxwrapper.log`/`dxwrapper.ini`/`dxwrapper.dll`/
    `d3d9on12.dll` in any game folder, `*.dxbc` or shader dumps, lab bridge
    files; no `S7_*`/`WEPLAY_*`/`DXVK_*` variable is inherited by a game start
    (the launcher strips them and sets only `WEPLAY_D3D9_RENDERER=on12`, the
    product adapter's renderer switch); the release `dxwrapper.ini` sets
    `DisableLogging=1`.
  - present by design: `LocalData/On12` (scene inputs generated from the
    player's own archive, the DXVK copy kept for restoration), the DXVK state
    cache, `mixed-history-*-server.jsonl`/`-errors.txt` (crossplay session
    logs of `history_session.py`, written by every network game, not On12),
    `native-status.txt`.
  - present, not from these runs: two minidumps from 2026-11-28 in the History
    profile folders, copied with the T5 source copies before On12 existed.
  - naming: the installed host DLL is `Payload/On12/WePlayOn12SpatialLab.dll`;
    it is the product host (hash-pinned), but its file name still says "Lab".
- Test-driver issues, not product faults (local acceptance copy only):
  clicks during a menu transition are dropped (Continue, Create session,
  START: retried until the room confirms `root-committed`); the German
  Ubisoft client's OCR reads only "erstellen"/"computer"; a client reports a
  non-1024x768 client area while starting.

### Product finding, fixed by the 60 fps cap: unfocused On12 client blocked the save transfer

Scripted acceptance attempt 23 (2026-12-05, Steam History host, all three
clients On12 with frame generation, network filter active):

- First room passed: lobby, start, 57 contiguous common turns, 0 CRC
  mismatches, save written.
- Reload room (trace `mixed-room-3-1796472351657495800.private.jsonl`): the
  host transferred the 24.25 MB save to the guests. Gold's On12 present
  counter stopped at 8,160 from about 111 s to the end (498 s) while its
  `fg_state` stayed 2 and it kept receiving and acknowledging packets
  (game loop alive); Ubisoft presented ~90/s, the host Steam ~950/s.
  Transfer to Gold ran at ~16 packets/s (5,992 of 23,683 packets, 25 %, after
  387 s); Ubisoft had received none. At 498 s the host closed its room
  connection itself (process kept running until the test closed it).
- DXVK reference with the same copies and script
  (`mixed-room-3-1796464454095120500.private.jsonl`): both guests in parallel,
  ~86 packets/s each, 23,683 packets per guest done in ~275 s, `pass_=true`.
- Consequence for players: a guest that is not in the foreground while the
  host transfers a save (Alt+Tab during loading) can stall the transfer for
  everyone until the host gives up. The test driver can rotate the focus, but a
  run passed that way does not prove the product.

Diagnosis (2026-12-05, Gold test copy alone, launcher path, frame generation
on, a helper window takes the foreground after 20-50 s):

| dxwrapper `LimitPerFrameFPS` | focused | unfocused |
|---|---:|---:|
| 0 (release so far) | ~1,250 presents/s | ~1,250 presents/s |
| 144 | ~150/s | ~140-150/s |
| 60 | 60/s | 60/s |

Losing the focus alone does not slow an On12 client. The release On12
configuration had no frame cap at all, while the DXVK pipeline caps the game
at 60 (`graphics_profile.CONFIG`, `d3d9.maxFrameRate = 60`). Three uncapped
clients on one PC (the host at ~950/s) left the background client almost no
GPU/CPU time. Change: the On12 `dxwrapper.ini` now caps at 60 game frames/s
like DXVK (vsync emulation stays off; frame generation unaffected, 0 timeouts).
The scripted three-edition acceptance without focus help must confirm it.

Rebuilt test package (`fff6eb4`, Setup `a779404f…`, clean install
`check_package` 0): three-client room, Steam host, no input, 90 s: all three
clients at a steady 60 presents/s, focused or not, frame generation active;
the same with DXVK. Gold stayed in the room in all observation runs.

### Test driver: Lua bridge instead of OCR (findings, 2026-12-05)

The lab Lua bridge (`tools/graphics_lab/s7_lua_bridge.py`,
`WePlayLuaBridgeLab.dll`) injects into the launcher-installed test copies
(executable pins match `EDITIONS`):

- Ubisoft and Steam History: runs (about 60 ticks/s). Host steps verified on
  Steam: "Create session" is the action widget with text " Create session"
  (`button39`); the map list is native, so the map is chosen through Lua
  (`mapBrowser.selectedId = 4`,
  `mapBrowser.filename = mapBrowser.maps[4].fileName`; Monhaim Valley is
  entry 4) and confirmed with the "OK" widget (`button75`), which opens the
  lobby on Monhaim; the slot-4 "Against computer" widget is the one with the
  largest y from `UI.WidgetGetAbsolutePosition` and opens the AI dialog.
  Open: the AI dialog's drop-down, entries and OK carry no Lua text; Ready,
  START, save with name and load.
- Gold: the bridge reports "installed" but counts 0 ticks in the crossplay
  room (on On12 and on DXVK, before and after the profile screen). It ticks
  only on an empty-queue `PeekMessageW` from `0x40D412`/`0x40D442`
  (`native/lua_bridge_lab.cpp:185`), which the product Gold copy does not
  reach there. Gold needs a runtime look at its main loop before the bridge
  can drive it.

### Scripted three-edition acceptance with On12: passed (2026-12-05)

Codex's `tests/crossplay_acceptance.py` (local copy with test-driver fixes,
below) on the clean-installed test package `rc4.16-on12test.1` (source
`fff6eb4`, Setup `a779404f…`, package `7381ee38…`, 60 fps cap built in), all
three clients on On12 with FSR 4.1.2 and frame generation, no diagnostic
overrides, no focus help. Each host role: start Monhaim Valley with one AI,
30 s of synchronized turns, save through the game menu, close, reload the new
save in a fresh room with fresh processes, 30 s of synchronized turns.

| Host | First room | After reload | Run, traces |
|---|---|---|---|
| Steam History | 142 turns, 0 CRC mismatches, contiguous | 66 matching turns | final-05: `mixed-room-3-1796478013629516600`, `…3-1796478139491742500` |
| Gold | 172 turns, 0 CRC, contiguous | 79 matching turns | final-05: `mixed-room-1-1796478598331241300`, `…1-1796478731605150600` |
| Ubisoft History | 59 turns, 0 CRC, contiguous | 60 matching turns, 0 CRC | final-07 receipt `pass_=true`: `mixed-room-2-1796479129454559100`, `…2-1796479279109675800` |

final-05 failed after the Steam and Gold roles in the Ubisoft-host lobby (the
Gold guest dropped its room connection 3 s after the profile screen while its
process kept running); final-07 repeated the Ubisoft role alone and passed.
The temporary network rules were removed afterwards (`failures 0, active 0`).

Test-driver fixes in the local acceptance copy (not product changes): retry
clicks dropped during menu transitions (Continue, Create session, START until
`root-committed`), `ON12_LOBBY_SETTLE=15` (15 s pause before the AI slot,
Gold-host finding above), `ON12_WORLD_PATIENCE=600` (longer turn timeout),
open the game menu with a click on the book icon at client (15,15) (HUD widget
`custom265`; Escape in a world only closes a selection), German labels and AI
names with a first-list-entry fallback, tolerate the transient non-1024x768
client while a game starts, installed-copy save folder, action log and
pre-click screenshots (`ON12_UI_LOG`).

Remaining observations, not blocking the acceptance:

- In a running three-client game the two unfocused guests present about
  5 frames/s (focused host ~45/s), with frame generation on or off and the GPU
  3D engine at ~20 %; in menus and with a single client the cap of 60 holds,
  focused or not. Not yet compared with DXVK (needs PresentMon).
- Gold self-exit at the On12 start (final-02: 1 present, reconstruction never
  ready, exit 0 after 5.3 s, no input from the driver); rare, not reproduced
  in the observation runs without the test driver.
- Gold guest dropped its room connection once (final-05, Ubisoft-host phase,
  `eof` true, 3 s after the profile screen) while its process kept running.
- Maximizing the Gold window (double click on its title bar) turns frame
  generation off; Gold keeps running.
- The Gold test copy's `Profiles.xml` now also holds the profiles
  `WePlayGoldLocal` and `Idle1` from standalone diagnostic starts; left as is
  (a player who starts Gold alone first has the same state).

### Release-package end-to-end and one combined acceptance receipt (2026-12-05)

Test package rebuilt with the launcher fix `098e25e` (testpkg `15ffbad8`, Setup
`188ba725…`, package `7baf702a…`), clean install (`check_package` 0).

- End to end through the launcher only: per edition a launcher (copy of the
  installed App) installs a fresh game copy from the owned source, "On12
  (experimental)" with frame generation on and FSR quality is saved in the
  launcher, the game starts through "play" (one UAC for the copy's own network
  rule on its first start). After 60-70 s: Gold 2,300 presents, Ubisoft History
  1,240, Steam History 1,500; frame generation active (`fg_state` 2), 0
  timeouts, 0 failures; regular exit 0; afterwards no `On12Session`, no
  renderer journal, no dxwrapper/D3D9On12 files in the game folders.
- The first attempt found a launcher bug: every On12 save rolled back with
  `preferences_invalid` (the transaction planned `enhanced_aa` at the end while
  `save_choice` writes canonical key order). Fixed in `098e25e` with a
  regression test.
- One combined acceptance run on these product-installed copies (Codex's driver
  with the fixes above, `--hosts 2 3 1`, receipt `pass_=true`, temporary rules
  removed `failures 0, active 0`):

| Host | First room | After reload | Traces |
|---|---|---|---|
| Ubisoft History | 69 turns, 0 CRC, contiguous | 46 matching turns, 0 CRC | `mixed-room-2-1796486065946646400`, `…2-1796486212575126100` |
| Steam History | 71 turns, 0 CRC, contiguous | 53, 0 CRC | `mixed-room-3-1796486692069374100`, `…3-1796486825104254200` |
| Gold | 69 turns, 0 CRC, contiguous | 157, 0 CRC | `mixed-room-1-1796487288109139900`, `…1-1796487429953878800` |

  Earlier attempts on these copies failed in the test driver only (START click
  without focus, OCR misreading the typed save name; save names now avoid
  l/i/o/0/1). In one run the Ubisoft host's world showed a ~300 px black band
  on the left with three overlapping windows and the book-icon click hit the
  world; the same copy renders normally alone. Observed once, not pursued
  (owner: ignore).

### Not yet proven (risks)

1. Gold water with On12 in a world is loaded but not yet checked visually.
2. Only RX 9070 XT and Windows 26300; the probe catches an incompatible
   Windows build at start, not GPU or driver faults during play.
3. The lab path's known crash when leaving a world (`0xC0000005`, once in the
   30-minute soak) is not fixed.

### Open

- Unfocused On12 guests at ~5 frames/s in a three-client game (suspected:
  the game's own inactive-window pacing in multiplayer): compare with DXVK
  (PresentMon) before deciding.
- Gold leaving a room early (self-exit at the On12 start, or a dropped room
  connection); rare, cause unknown.
- Frame generation turns off after the window is maximized.
- The lab Lua bridge does not tick in the product Gold copy (test tooling).
