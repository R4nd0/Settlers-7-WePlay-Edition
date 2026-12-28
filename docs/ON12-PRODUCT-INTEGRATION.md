# On12 in the product: launcher, package, licences

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). Condensed from the plan and log of 2026-12-05; the full text is in
> the history of git.

On12 (D3D9On12, FSR, frame generation) can be chosen in the launcher in Gold, Ubisoft History and Steam History.
DXVK stays the mode of a new installation and the fallback of every start. The remaster on top of it is in no released package yet.

Since 2026-12-26 players see the name **"D3D12 Remaster (recommended)"**; On12 stays the technical name.

## License decision

| Component | Source | License | Shipping |
|---|---|---|---|
| D3D9On12 (patched, x86) | microsoft/D3D9On12 `9543ac63` + WePlay patches | MIT | Yes, with notice |
| D3D12TranslationLayer | microsoft/D3D12TranslationLayer `4b9c8f8a` | MIT | Linked into D3D9On12, notice |
| DirectX-Headers | microsoft/DirectX-Headers `9e393d6d` | MIT | Headers only, notice |
| dxwrapper 1.9.8700.25 (stub `d3d9.dll`, `dxwrapper.dll`) | elishacloud/dxwrapper | zlib (+ notices in its `License.txt`) | Yes, file unmodified (one faulty write is left out in memory, see ON12-HOOK-MODULES.md), with its `License.txt` |
| AMD FidelityFX DLLs (loader, upscaler, frame generation; signed) | AMD FidelityFX SDK | AMD binary redistribution license | Yes, unmodified, with the license text |
| `dxbcSigner.dll` | NuGet Microsoft.Direct3D.DxbcSigner 1.0.0 | Microsoft Software License Terms | **Not shipped** (see below) |
| NVIDIA DLSS (`nvngx_dlss.dll`, `nvngx_dlssg.dll`, signed) | NVIDIA/DLSS 310.9.16 | NVIDIA license | Yes, unmodified, with the license text (`-DlssBuild`, `--dlss`); owner decision 2026-12-28 |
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

**NVIDIA DLSS (2026-12-28).** The owner decided to ship NVIDIA's two DLLs. The license allows it inside an application with functions of its
own, in object form, on NVIDIA cards. It asks for the attribution in the launcher (text under the D3D12 Remaster options, CREDITS.md) and for
a notice to NVIDIA before a commercial release; this project is free. Its text also asks for NVIDIA's marks on splash screens and in credits,
and for NVIDIA's approval of a logo: only the names are used, no logo. No legal review was done and DLSS was tested in the game on one RTX 4070 notebook (ON12-ALL-GPUS.md).

**Changed since (2026-12-26).** The owner renamed the mode and dropped the word "experimental", which the approval above names. Unchanged: the player has
to choose the mode, the probe and the fallback run before every start, Windows is not touched, and the launcher text still names the WePlay build of D3D9On12.
The owner confirmed on 2026-12-26 that the patched D3D9On12 may also ship with the mode labelled "recommended".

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

## Parts

| Part | Where |
|---|---|
| Payload `Payload/On12`, every file pinned; accepted only if its manifest hash is in `QUALIFIED_PAYLOADS` | `tools/installer/on12_package.py`, `on12_pipeline.py` |
| Probe before every start: device, converted shader, one frame | `native/on12_compat_probe.cpp` |
| Motion data and mask roles, made from the player's `Gfx.bba` with the package's Python | `tools/installer/on12_generate.py` |
| Host hook, attached at startup by the native loader | `native/on12_spatial_hook*` |
| Worker without NVIDIA parts; the build checks AMD's signatures | `native/on12_product_worker_build.ps1` |
| Own checksum for converted shaders instead of `dxbcSigner.dll` | `native/on12_dxbc_checksum.h` |
| Launcher page | `tools/desktop/MainForm.On12.cs` |
| Start and restore | `platform_standalone.launch(renderer=('on12', session))` |

The hash of the runtime depends on the path it was built in, and the host pins the exact runtime: take host, runtime and worker from one release build.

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

## How a start behaves

- The probe fails: the game starts with DXVK, the launcher shows `on12_fallback`, the choice stays saved.
- The attach at startup fails: the start ends with `on12_start_failed`, and the launcher restores the last working graphics settings.
- Something fails while the game runs: On12 functions switch off, the game goes on.
- An interrupted start leaves a journal. Every later start first restores DXVK, removes dxwrapper, D3D9On12 and the session folder, and does not touch files
  with an unknown hash.
- Saving On12 sets high shader quality, turns the game's own anti-aliasing off and needs a fixed display size.
- After the game nothing is left in the game folder. `LocalData/On12` stays: data made from the player's archive and the DXVK copy for restoring.

## Lasting findings

- **Gold** pins `d3d9.dll` per renderer; only adapters that know the mode `on12` may start it. Gold reads its window size from `Options.ini` only and
  ignores `-width` and `-height`.
- **Water**: the rule for zero products in POW vertex programs (`On12WaterCompat`) must cover all three executables, otherwise water is black. Live fields
  `water_status`, `water_gate`, `water_zero_programs`.
- **First present**: with the host attached at startup the first binding can come before the runtime has a swap chain. That counts as nothing to release.
- **Frame cap**: On12 without a cap starved other clients on the same PC and stalled the transfer of a save in a room.
  See [ON12-FRAME-GENERATION.md](ON12-FRAME-GENERATION.md), section 2.
- **`WePlayOn12SpatialLab.dll`** in the payload is the product host; only its name still says "Lab".

## Proven in the game

- 2026-12-05, before the remaster: clean installation from a package; each edition started through the launcher with FSR 4.1.2 and frame generation, exit 0,
  DXVK restored. One room of three editions, all on On12, each edition as host once: match, save, reload, no turn checksum different.
- 2026-12-25, with the remaster: [REMASTER.md](REMASTER.md), section 9, and [REMASTER-PACKAGE.md](REMASTER-PACKAGE.md), section 5.

## Open

- Only one graphics card and one Windows build. The probe catches an incompatible Windows at the start, not a fault of card or driver while playing.
- An access violation (`0xC0000005`) when leaving a world, seen once in a run of 30 minutes in December 2026; cause unknown.
- Gold left a room early or ended itself at the On12 start a few times on 2026-12-05; rare, cause unknown.
- Gold: frame generation turned off after the window was maximised (2026-12-05). Later work on window sizes was tested on Ubisoft History only.
- A start through the launcher window with the remaster.
