# Direct3D 9 looks: DXVK, ReShade, Midsummer, water

How the shipped graphics options below the remaster work, what they cost, and which settings must stay as they are.
State: DXVK 3.1.1 is the standard; SMAA, Midsummer and the ReShade options are shipped. The On12 pipeline and the
remaster have their own documents (`ON12-*`, `REMASTER-*`). For players: [VISUAL-QUALITY.md](../VISUAL-QUALITY.md).

## Graphics modes

| Launcher choice | File | Needs | SHA256 of `d3d9.dll` |
|---|---|---|---|
| DXVK (compatible graphics) | DXVK 3.1.1 x86 | modern Vulkan driver | `265888c31ca78dffa290c39cb7e50bfb02762590e41927906e46fb32f01497fa` |
| Older drivers | DXVK-GPLAsync 2.6.2-1 | Vulkan 1.3 | `69f9138500b6d2ecaa6fa8a00fcb6fed12a84cdaf0dd4135c6e17461223db289` |
| Older cards | DXVK-Async 1.10.3 | Vulkan 1.1 | `6998849aaec530c2e4fdae4a7ae6416e5c1157ccb45f92a143f33443989850b8` |
| D3D9 (legacy) | Direct3D 9 of Windows | – | – |
| D3D12 Remaster (On12) | dxwrapper + D3D9On12 + FSR | see "DXWRAPPER" below | – |

- The official DXVK 3.1.1 archive is `40565b4a724aadc4433fa4e010b4b23916d9b1f1baeee64e17186db94f54e608` (zlib licence).
  Its profile is called `dxvk-3.1.1-d3d9-60-v1`.
- The choice reaches the game as `WEPLAY_D3D9_RENDERER`; `LocalData/d3d9-launch.json` records a start that must be undone.
- The older modes pick the graphics card themselves. ReShade looks are paused there. SMAA alone may still work: the
  launcher probes it (`compat_smaa_probe`) and otherwise uses the game's own antialiasing.
- 1.10.3 reads a configuration file but no inline settings.

### DXVK settings

Set only in the environment of the game process, after all inherited `DXVK_CONFIG` names were removed.

| Setting | Value | Reason |
|---|---|---|
| `d3d9.floatEmulation` | `Strict` | **required**. With `Auto` rivers are black; a lower water quality does not help. |
| `d3d9.maxFrameRate` | 60 | in `dxvk.conf`; smooth, quiet, enough for the simulation |
| `d3d9.samplerAnisotropy` | 16, optional | sharper ground at an angle; no new light or geometry |
| `d3d9.samplerLodBias` | do not set | a global -1.0 makes shadows and distant plants flicker ([measured](ENGINE.md#shadows-and-mip-bias)) |
| `d3d9.maxFrameLatency`, `dxvk.latencySleep` | default | no measured reason to change |
| `d3d9.forceSampleRateShading` | off | does not create multisampling by itself |
| `d3d9.forceSwapchainMSAA`, `d3d11.*` | – | not read by the D3D9 part of 3.1.1 |

DXVK brings no new light or texture by itself. In the first comparisons the visible gain came from switching the game's
depth of field off, then from high object detail and the filter. All variants held 60 pictures per second, p95 about
16.8 ms, 1,466 to 1,537 MiB of process memory.

## Start of graphics

What the launcher stores and hands over when the game starts (`tools/installer/graphics_choice.py`,
`graphics_profile.py`, `display_settings.py`, `quality_settings.py`).

- The choice is in `LocalData/graphics-choice.json`, format `s7-graphics-choice-v1`; the levels of the game's own menu
  are in `LocalData/graphics-quality.json`. Unknown fields or wrong types are refused, not guessed.
- All of it is local to the PC. It is **not** part of the compatibility identity: players with other settings, cards or
  modes can play together. The renderer file is normalised in the network identity (`s7-play-content-v3`). Without that a
  guest without DXVK was refused.
- The graphics card is stored by model name. Two equal cards count as one group. A card that is gone falls back to automatic.
  Windows Direct3D 9 cannot be told a card; `-screenNumber` picks only the screen, and only among the first two.
- The adapter probe must accept several entries: one card appeared twice, and "exactly one" was wrong.

**Simple main menu.** `-vSynch -noMapInMainMenu` starts without the 3D world behind the menu. On one PC the menu then
used 0.089 instead of 1.585 processor cores and 290 instead of 1,081 MiB.

**Display.** Window or borderless only.

- Exclusive fullscreen was dropped: it changed the main screen of Windows. `-fullScreen` counts even with the value
  `false`, so the launcher leaves it out and clears `Quality/FullScreen` in `Options.ini`.
- Borderless takes the size of the desktop. The launcher places the window after checking process and file path.
- Up to 3840x2160 pixels.

**Stutter in the menu (2026-10-28).** With Windows Direct3D 9: 118 intervals over 50 ms and six over one second in eight
minutes. With DXVK on the separate graphics card the tester found it smooth. The network pump was not the cause (at most
989 microseconds). The integrated graphics unit of that PC reached about 28 pictures per second.

**Quality values.** Only listed keys of `[Quality]` and `[Effects]` in `Options.ini` are changed, only while the game is
closed. Other lines, the encoding and the player's saves stay. Copies of S7 on one PC share this file.

**Install and restore the renderer by hand** (developer use):

```powershell
python -B tools/installer/graphics_profile.py install --bundle <game copy> --dll-source <official d3d9.dll>
python -B tools/installer/graphics_profile.py restore --bundle <game copy>
```

The original file is kept with its hash; restore refuses if somebody else changed the file in between.

### Presets

| Preset | Sets |
|---|---|
| Clear landscape | textures, light, shadow, water high; objects medium; no depth of field |
| Highest object detail | the same with objects high |
| WePlay recommended | the highest one, model detail +50 %, shadow maps 4096 with +50 % range, SMAA, 16x filter |
| ReShade Maximum | recommended plus 8192 shadows, gentle colours and the cinematic effects |

Presets fill the page only; "Save" applies them at the next start. The patches behind detail and shadows are in
[ENGINE.md](ENGINE.md#detail-distances).

## ReShade

- ReShade 6.8.0, bundled in the package as `Runtime/Graphics/ReShade-Quiet-6.8.0.zip` with pinned hashes
  (`tools/installer/reshade_runtime.py`). It is built without its overlay (`RESHADE_GUI` undefined), so no window or key
  can appear in the game. Nothing is downloaded and there is no fallback to another build.
- Build: `tools/gold/build_reshade_hooks.ps1 -SourceDirectory … -OutputDirectory … -BuildRuntime -DisableOverlay`, then
  `tools/gold/bundle_quiet_reshade.py`; package option `--quiet-reshade`. **Never mix object files of a build with and
  one without the overlay: the structures differ and the game crashes.**
- It loads as a Vulkan layer that only the started game process sees. No registry entry, no global layer, no `d3d9.dll` of its own.
- Profiles are in `LocalData/ReShade-Visual-v2` (Gold: `LocalData/ReShade-Gold-Visual-v2`), one folder per combination
  and version. A running game never has its files replaced. ReShade rewrites its preset on exit; the launcher accepts only the known form.
- Effects need `PerformanceMode=0`. Depth effects read `bufready_depth` and do nothing if there is no depth.
- ReShade works on the finished picture, so it changes the interface too. A strip or rectangle that spares the interface was
  tried and removed: its edges were visible.
- Checked in two-player matches on one PC with the overlay-free build: Gold with Steam 1,971 and Gold with Ubisoft 1,695
  equal turn checksums, none different.

### SMAA

The only ReShade effect that is on by default. The owner took back his approval of the cinematic look on 2026-11-08.

| Setting | Value |
|---|---|
| Edge detection | colour, no depth |
| Threshold | 0.075 |
| Search steps / diagonal | 64 / 20 |
| Corner rounding | 25 |
| Files | `SMAA.fx`, `SMAA.fxh`, `ReShade.fxh`, `ReShadeUI.fxh`, `AreaTex.png`, `SearchTex.png` |

The launcher uses exactly one method: off, the game's, or SMAA. SMAA does not cure hard shadow edges or soft distant plants;
those have other causes ([shadows](ENGINE.md#shadow-maps)).

### Other effects

| Option | What it does |
|---|---|
| Gentle colours and highlights | lifts shadows, calms saturation and highlights; no depth, no blur |
| Fine contact shading | 16 samples, at most 6 pixels wide, at most 22 % darker |
| ReShade Maximum | indirect light in screen space (DH_UBER_RT 0.20.6, half size, 4 rays, 8 filter samples), bloom, grading, haze and heat shimmer. Only with DXVK 3.1.1, not in Gold. |

Do not compare a haze or colour effect with the light changing: hold the light clock.

## Supersampling

Drawing the world larger than the window (1.5 or 2 times per axis) works in the lab on all three editions, but is not in a
release. The launcher hides the option as long as no build is qualified. Why shrinking the window is not enough:
[ENGINE.md](ENGINE.md#drawing-larger-than-the-window); results: [LAB-RESULTS.md](LAB-RESULTS.md#supersampling). For more pixels or
steadier edges today, use the FSR options of On12.

## Midsummer light

A fifth weather choice (German "Mittsommer") in the game under Options, Gameplay, Environment. It is a pure game resource and needs no
ReShade. It repeats warm twilight and clear day and never gets dark.

| Value | |
|---|---|
| Period | 1,200,000 ms (20 minutes) |
| Height of the sun | 14 to 48 degrees |
| Direction | five keys, 0 / 90 / 180 / 270 / 360 degrees |
| `HDRExposure` | 2.45 to 2.85 (the game's night: about 0.196) |

- `tools/midsummer/profile.py` builds `Config/Environment/WePlayMidsummer.xml` from the player's own `Neutral.xml` and
  appends it to `shr.bba`. No game file is distributed. Package option `--midsummer-profile`.
- **Trap:** the archive's file table is a CRC32 hash with linear probing. An entry in just any free slot can be read back by
  our own tools, but the game does not find it and silently uses `Neutral`.
- All players of a match need the same package, because the archive changes. Which weather each one picks is a local choice.
- The weather is mode 5. While it is active, ordinary campaign weather cues are suppressed. The phase is not part of a save.
- The untouched archive stays in `RepairSource/Base/BBA/shr.bba` for repair.

### Haze and heat with the sun: atmosphere phase

`native/atmosphere_addon.cpp` is a read-only ReShade add-on that tells the effects where the sun is. It runs only with Maximum.

- One period runs from 0 to 1. Haze: starts .015 to .07, full until .18, gone at .31. Heat: starts .32 to .42, full until .65,
  gone at .76, at most 0.85 pixels of refraction.
- It checks the executable, the name of the environment, the period, the five direction keys and the object tables. Anything
  unexpected switches haze and heat off. In Gold the registry, environment and key lists have 4 extra bytes in front.
- It saves and restores the floating point state of the game thread.
- Build: `native/build_atmosphere.ps1 -OutputDirectory <new folder> [-Gold] [-GoldPreUI] [-Lab]`; package option `--atmosphere-addon`.

## What it costs

Ryzen 7 9800X3D, Radeon RX 9070 XT, 1920x1080, limit of 60 pictures per second, same save, simulation held, 15 seconds each
(2026-11-07). Busy time of the graphics card, median:

| Profile | Near | Medium | Far | Dedicated memory |
|---|---:|---:|---:|---:|
| Before, 4096 shadows | 4.192 ms | 4.042 ms | 4.174 ms | 1789.3 MiB |
| Recommended with effects, 4096 | 4.266 ms | 4.144 ms | 4.242 ms | 1800.6-1805.2 MiB |
| The same with Ultra 8192 | 5.010 ms | 4.903 ms | 4.822 ms | 2055.6-2060.0 MiB |
| ReShade Maximum | 7.2244 ms | – | – | 2123.09 MiB |

Ultra costs 0.58 to 0.76 ms and about 250 MiB. That is why 4096 is recommended. One PC, one run per value; the limit hides how
much more the card could do.

## Water

The river is the pass where most changes were tried. State: the original water with the Strict setting is what
DXVK players see. The remaster has its own water (`REMASTER-WATER`), which replaces the recipes below.

| Recipe | Reflection | Colour by depth | Generated program |
|---|---|---|---|
| Original | cube map, about 4 to 22 % | linear | 3740 bytes |
| A `river-depth-fresnel-v1-candidate` | 0.02 to 0.85 | `L²(3-2L)` | `8a27791a9907f73d4f42c847bc74a0a25b57da48b81f8e9cb566eca59bfcf0d1` |
| B balanced `river-depth-fresnel-v2-balanced` | 0.05 to 0.78 | `L²(3-2L)` | `a8a591b346911622bfc9899fa28cbb022a42152df41ed822ef3cfff7c254e2f4` |
| Clear bank `river-palette-clear-bank-v3` | 0.035 to 0.70 | `L²(2.4-1.4L)` | `0bf632f2862eb635c25131e575b4c2d5c35ba9fa73cb3aa01591f9afaecd543c` |
| Calm gloss `river-palette-calm-gloss-v4` | 0.075 to 0.58 | `L²(3-2L)` | `5d027025eb77c23d902c8ccdbc4cddde70064f387e0c34bd4039ee1cf52c6c70` |

- Reflection follows `low + (high-low) * (1 - N·V)^5`, times the game's factor for the depth class. The highlight powers go from
  256/96 to 96/32 with the peak scaled by 128/352, so it is broader but not brighter.
- No recipe adds a texture read (15 in all), waves or screen reflections. The programs have 3840 bytes and about 192 of 512 instruction slots.
- They replace the pixel program of the river only, about 120 draws per frame. Lakes and sea are other programs.
- The owner chose B on 2026-11-25 and Clear bank on 2026-11-26. None was released.
- Changing only the constants c68/c69 (fog and reflection per depth class) was tried before. It gives a barely visible change.

Tools: `tools/material_shaders/water.py`, `water_balanced.py`, `water_palette.py`, `water_variants.py`.
Black water has its own section: [ENGINE.md](ENGINE.md#black-river-under-direct3d-12-and-dxvk).

## DXWRAPPER

dxwrapper is the small DLL that lets the game's Direct3D 9 run on Microsoft's D3D9On12. It is the base of the On12 mode in the
launcher (`tools/installer/on12_pipeline.py`); the product is described in `ON12-PRODUCT-INTEGRATION`.

| File | SHA256 |
|---|---|
| Release 1.9.8700.25, `dxwrapper.zip` | `e6aa4fc685115c8f73dee4ea2d446b6a1f8b57dd04db9889d2c6d1b6d7b8c825` |
| `dxwrapper.dll` | `23a2889e0785a02f17f1ee764254bf22b937fc5bdc6ed6374201a9f50cc7b43d` |
| Its stub `d3d9.dll` | `b8b878e29c2931d6a8d064665c4c93edb28a0105152e7247f8f543c1603985c3` |

Upstream commit `d77702d55f1725eeae15a6466091db4b998d89b4`.

- Settings: `[Compatibility]` with `D3d9on12=1` and `EnableD3d9Wrapper=1`. The name `ForceDirect3D9On12` in the project's wiki
  is out of date for this version. Conversion to D3D9Ex, antialiasing, filter and plug-ins stay off.
- A loaded `d3d12.dll` proves nothing. Ask the device for `IDirect3DDevice9On12`: `S_OK` means On12, `E_NOINTERFACE` means plain Direct3D 9.
- With plain Direct3D 9 the wrapper changes nothing visible; the memory peak was 1,709 / 1,717 / 1,718 MiB (native, wrapper,
  wrapper with On12).
- The first verdict on 2026-11-26 was "do not use", because rivers were black. After the cause was found it became the base of On12.
- First speed comparison with the water correction: Direct3D 9 92.23 pictures per second (10.84 ms), On12 75.01 (13.33 ms), so
  18.7 % less; one run each. Newer numbers are in the `ON12-*` documents.

Lab start, for a separate and backed-up test copy only:

```powershell
python -B -m tools.graphics_lab.dxwrapper run --bundle <copy> --output <new folder> --mode dxwrapper-d3d9on12 --package <dxwrapper.zip>
python -B -m tools.graphics_lab.dxwrapper recover --case <folder>
```

Modes: `native`, `dxwrapper-d3d9`, `dxwrapper-d3d9on12`. `recover` puts the files back after an interrupted run. `device-fixture`
checks the bridge without the game. Lab probes that hook Direct3D must not release its objects in global destructors:
the first one ended with `C0000409`, most likely for this reason.

## Gold graphics port

- Gold has the same options as History: `native/gold_visual.inc` for detail and shadows, Midsummer, SMAA, contact shading.
  Addresses are in [ENGINE.md](ENGINE.md#detail-distances). The menu archives of Gold differ, so `tools/gold/graphics_assets.py`
  changes them separately and accepts only the exact original files.
- **ReShade Maximum is blocked in Gold** (`gold_maximum_unavailable`). It drew a pale, shifted second outline of the castle
  over the menus, and did so again in the integrated trial for RC3.28.
- A separate add-on (`-GoldPreUI`, `tools/gold/pre_ui_runtime.py`) draws the effects before the interface. It worked at
  1920x1080 on one PC: clean menus and a full light cycle (77 samples, 360.4 degrees in 1,201.6 seconds). It stays a trial.
- Found on the way, in `tools/gold/reshade_state.patch` (upstream commit `18deaa52de0c425a78b329e9cb3c497281cd00ec`): ReShade 6.8
  does not report the newer Vulkan calls for viewport, scissor, descriptors and push constants that DXVK uses. A cache of
  finished command lists also filled up, so new ones lost their shader names. Entries must expire on close, reset and destruction.
- **Turning camera in Gold:** the original script adds the growing counter `game.turnsExecuted` to the rotation at each update. The
  builder removes exactly this addition.
- Open: the very first start with SMAA once hung before the menu; later starts did not. The cause is unknown.
