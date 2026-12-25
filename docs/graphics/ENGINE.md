# The game's own renderer

What is known about the Direct3D 9 renderer of The Settlers 7 (Vision engine, 32 bit) and how WePlay changes it.
State: the detail, shadow and interface patches below are in the shipped adapter. The native graphics module
(supersampling, own water and leaf shaders) is a lab tool; no build of it is admitted to a release.
The Direct3D 12 remaster has its own documents (`REMASTER-*`, `ON12-*`).

Words used here: *observed* = seen in the running game; *source* = read in the game's shader libraries or code;
*synthetic* = shown only by our own test programs. Addresses are virtual addresses at image base `400000`.

## Supported executables

| Edition | SHA256 of the executable |
|---|---|
| Ubisoft History | `4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f` |
| Steam History (packed on disk) | `8349ae6523dfb5c54feaaa61370ec65708d2cde6d1063c1c9cfbe030b2aab410` |
| Gold 1.12.1396, prepared by WePlay | `76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab` |

- `vBase90.dll` and `Vision90.dll` are the same files in all three editions. The executables differ, so every
  address needs its own mapping and byte guard.
- Steam's code is packed on disk. File bytes prove nothing there; use the decoded addresses in `native/steam_history.h`.
- The game and its engine files are all x86. Without the sources there is no x64 build. The executable is already
  large-address-aware, so 4 GB of address space is the limit.

## Order of a frame

1. Depth prepass into an R32F target of render size.
2. Shadow maps, one cascade after the other into the same texture, each followed by `Shadow/MaskShader`, which adds
   its result to a screen mask. `TerrainMaskShader` adds the shade of the terrain.
3. Ambient occlusion, if that option is on: half size, reads the full-size depth, then a blur pass.
4. Main colour into A8R8G8B8: terrain, terrain layers, decals, clutter, entities, mountains, cliffs, trees.
5. River and ocean, blended effects, glow and its blur chain, final composite.
6. Interface.

`REMASTER-FRAME-CONTRACT` describes the frame in more detail (targets, camera data, draw counts).

- Pause (`P`) may present the old back buffer again without drawing the world. After switching an effect, wait for a
  frame with new world geometry before you take a picture.
- The Vision main render context (`GetMainRenderContext`) is *not* the visible camera: its position stays zero and its
  field of view fixed. The visible camera is in the shader constants of the river draw (below).

## Shader libraries

The game keeps its programs in `gfx.bba` as `.ShaderLib` text files (181, plus 50 `.inc` includes, among 10,870 entries),
per graphics vendor (`ATI`, `ATIx`, `NV`) and quality (`High`, `Medium`, `Low`).

- Header `FILEVERSION = 2.3.0.0;` and `PLATFORM = DX9;`. Named `SHADER` records carry render states and constants.
- Programs are the fields `vs_bytecode[vs_3_0]` and `ps_bytecode[ps_3_0]`: hexadecimal text of a 4-byte
  little-endian length followed by the D3D9 program. The length is not part of the program.
- The vendor variants share most programs. A hash therefore names a program, not one vendor or material. Some records
  inherit a stage from another one.
- A vector that the include calls "fog" or "depth" can have another meaning after compilation. Use the constant table
  (CTAB) of the compiled program, not register names in an include.
- `Water_*_High`: 11 records, 21 programs. Shadow library: 5 records, 8 programs. `Entity` ATI High: 165 records,
  145 programs of their own.

Tools: `tools/material_shaders/inventory.py` (read-only archive listing), `shaderlib.py` (parser),
`semantics.py` (constant tables), `catalog.py` and `capture.py` (observer input). Reports go to `work/`.
Never commit or ship original programs or programs derived from them: they are made on the player's PC from the
player's own files. The repository carries only the change and the hashes.

### Known programs and constants

| Pass | Facts |
|---|---|
| River (High) | VS 2592 bytes `f190d66ee1ae43637341a76e5b644cc63bf3c2a5b5c94ea9286764e13f1c16c0`; PS 3740 bytes `dd65ba0b9d79c7c4d9ad9904404388230556b194eedb8cbdfbd4fa99f44eee5b`. VS c12-c15 view-projection, c16.xyz eye, c68/c69 fog and reflection for four depth classes, c87-c94 atmospheric scattering. PS c5.xyz sun direction, c7.rgb sun colour, c80 scroll timer. The reflection is a cube map; the planar reflection in the include is inactive. |
| Ocean colour | PS c102: x fog density, y depth density, z specular strength, w specular exponent. |
| Terrain Bump/Parallax | PS c33.y contrast of the fine detail, c33.z displacement; normal map on sampler 5. Normal detail and relief fade out between 2000 and 3200 units from the eye; the far layer between 15000 and 19200. |
| Leaf card | PS 1328 bytes. TEXCOORD7.y is the light through the leaf (view/sun angle to the fourth power). TEXCOORD1.z is the world normal, used only for the sky light `0.5 + 0.5*saturate(0.5z + 0.5)`. PS c76 diffuse scale, c6 sun colour. VS c20 sun, c16 eye. |
| `Shadow/MaskShader` | PS c57.xy one shadow texel (1/2048 at High), c33.xy kernel radius (2.75), c33.y also sets the frequency of the noise rotation, c47 fade, sampler 1 shadow map (D16). 16 samples. |
| `PostFX/SSAOShader` | VS 452 bytes, PS 5104 bytes. VS c68 target size, PS c81.x strength, s0 depth. Output `1 + s*(A-1)`. Strengths of 0.78 to 1.04 were seen, so the game itself goes above 1. |
| `PostFX/SSAOBlurShader` | VS c18 screen size, PS c37 target size, s0 depth, s1 occlusion. |
| `GUI/UIShader` | VS 484 bytes `0fafd8564b812ef5d8609329052df4be741f015c3c3b51b0946420e0fe6880f3`, PS 1108 bytes. VS c64-c67 matrix. Vertex stride 28. |
| `BlobShadow`, `BlobShadow_Terrain` | Multiply blend, depth test EQUAL. PS colour c2 and c7. Never seen in the observed draws. |

## Detail distances

The game sets one scale from the output height and uses its square for models, settlers and SpeedTree. WePlay replaces
the factor 1/300 in that calculation, so resolution and object quality still count. The same scale moves the distance at
which objects vanish. A higher render resolution therefore also changes the detail, not only the edges.

`native/visual_distance.h` holds the steps: 1.5, 2, 2.5, 3 and 5 times (`+50 %` to `+400 %`).

| Change | Ubisoft | Steam | Gold |
|---|---|---|---|
| Detail factor (operand) | `51178D` | `510D2D` | `5593CA`, `7A71AA` |
| Shadow map size (`MOV EAX,800h`) | `90CCF8` | `90CAC8` | `80C95F` |
| Same value in the memory estimate | `90DD06` | `90DAD6` | `80DB4F` |
| Cascade split weight 0.87 | `90EA6B` | `90E83B` | `80E85E` |
| Shadow range, span | `90EA39` | `90E809` | `80E821` |
| Shadow range, ratio | `90EA4B` | `90E81B` | `80E834` |
| End of the detailed cascades 12800 | `90EAA1` | `90E871` | `80E878` |
| End of the far cascade 51200 | `90EAB1` | `90E881` | `80E891`, culling volume `80EA42` |
| Shadow sampling step (call) | `911A01` | `9117D1` | `81155C` |
| Pointer to the shadow renderer | `137A030` | `1377120` | `10E6E3C` |
| Depth bias (global) | `1318B88` | `1315BE0` | `10BF494` |
| Its two readers | `9115C9`, `911DCD` | `911399`, `911B9D` | `8110C8`, `81196E` |
| Slope bias (global, unchanged) | `1318B84` | `1315BE4` | `10BF498` |

- Gold computes the detail factor in two places (setter, and inlined at world start). Both must agree, or loading a
  world resets the detail.
- Tree wind needs no switch of its own: distant trees in full geometry keep moving. Fog, occlusion and the view still hide things.
- Never tie this option to a global negative mip bias again (see "Shadows and mip bias" below).

### Switches

Environment variables of the game process, read by the adapter at the start. The launcher sets them; other values are refused.

| Variable | Meaning |
|---|---|
| `S7_EXTENDED_DETAIL` | 0 to 5, step of the detail distance |
| `S7_EXTENDED_SHADOW_RANGE` | 0 to 5, step of the shadow range |
| `S7_DETAILED_SHADOWS` | 1: shadow maps 1024/2048/4096 (low/medium/high) instead of 512/1024/2048 |
| `S7_ULTRA_SHADOWS` | 1: 2048/4096/8192 and split weight 0.92 |
| `S7_ORIGINAL_SHADOW_BIAS` | 1: keep the original depth bias, for comparison |
| `S7_SHADOW_CASTERS` | 1: every caster in every cascade |

`S7_LOD_DISSOLVE`, `S7_KEEP_PROPS`, `S7_FINE_GROUND` and `S7_ROCK_SHADING` belong to the remaster (`REMASTER-LOD`).

All patches change memory only, after the file hash, and check the instruction and its operand first. A mismatch
rejects the whole set before anything is written. None touches the simulation, saves or the network, so players with
different choices can play together (451 of 451 turn checksums equal over 500 turns, two copies on one PC).

## Shadow maps

- Four near cascades and one far, near plane 100. At High quality the map was observed as D16 with 2048x2048 texels; the
  frame in `REMASTER-FRAME-CONTRACT` shows a G16R16F map of 1024. The splits mix a logarithmic and a linear series (weight 0.87).
- Splits at High: 100 / 718 / 1823 / 4562 / 12800 / 51200. With +50 %: 100 / 958 / 2460 / 6363 / 19200 / 76800.
  With +50 % and Ultra: 100 / 732 / 2047 / 5899 / 19200 / 76800.
- A longer range spreads the same map over more ground. Use the larger maps with it.
- The map position is snapped to whole texels in X and Y (observed). The depth offset is not snapped.
- The terrain has a separate shadow map with about 59 units per texel. It cannot cause fine patterns.

### Acne on rocks and buildings: depth bias

*Sign:* fine diagonal hatching on lit rock, tent and house walls. It stands still with a still camera and flips when
the camera or a temporal filter moves.

*Cause:* the caster programs add no bias. The only bias is the render state `D3DRS_DEPTHBIAS` = 1e-5, less than one
D16 step (1/65536). D3D9On12 converts it with `(INT32)(bias * 65536)`, which gives **0**; DXVK keeps 0.655 steps.
So surfaces at a slant shade themselves, most visibly under On12.

*Cure:* the bias is four exact D16 steps, 2^-14 = 6.1035156e-5, a whole number in every renderer. On by default.

| Bias, On12 with FSR jitter, paused | Flickering pixels |
|---|---|
| 2 steps (rc4.16) | 0.363 % / 0.366 % |
| 4 steps | 0.208 % |
| 4 steps and slope factor 2 | 0.213 %, no gain |

- A slope factor of 2 alone removes only a part.
- The rest is shimmer of the FSR jitter; the On12 host holds the jitter on a still camera.
- Trees are not affected (measured again 2026-12-25). Gold was checked statically and with fixtures only.
- The dark zigzag bands on rocks are no shadow. They are the detail texture of the `Cliff` shader.

### Straight edge that runs ahead of the camera: missing casters

`8B68B0` collects the map cells for the cascades from the nearest one on. A cell that lies wholly inside one cascade is
marked (renderer `+134Ch`) and left out of all later ones, although its shadow can reach into them. House shadows then
ended 57 to 63 m from the camera. The original game has this fault.

`native/shadow_casters.inc` writes 0 instead of 1 in five places. The mark is cleared each frame and has no other reader.

| Edition | Operand addresses |
|---|---|
| Ubisoft | `8B6C11`, `8B6D4F`, `8B6E8D`, `8B6FCB`, `8B729E` |
| Steam | `8B69E1`, `8B6B1F`, `8B6C5D`, `8B6D9B`, `8B706E` (pairs in `native/steam_lod.h`) |
| Gold | `7B12F3`, `7B1343`, `7B1393`, `7B13E3`, `7B14B2` |

One film with a step of 3 m between pictures: changed pixels 386 without, 162 with it. Main thread 6.25 ms against
6.38 ms, below the noise. Graphics time was not measured. Off by default; the remaster's Full level switches it on.

### Hard edges of far shadows on large maps

A larger map makes the sampling step smaller (1/4096, 1/8192), so the soft edge shrinks. `native/shadow_filter.inc`
gives cascades 2 and 3 the original step of 1/2048. It acts only on the right renderer object, a map of 4096 or 8192 and
the exact inverse size. Do not enlarge the kernel radius instead: it also changes the noise pattern. Gold needs its own
bridge, because the cascade number is on the stack and the vector in ECX.

The change softens far edges. It is no general cure for flicker: measured brightness steps were 0.772 against 0.754 at a
wall and 2.165 against 2.139 far away.

### Shadows and mip bias

An early version of the longer detail option also set `d3d9.samplerLodBias=-1.0` and `clampNegativeLodBias=False` in
DXVK. At a castle wall the mean brightness step was 9.485 with it and 1.036 without; pixels with at least four
reversals 14,468 against 1,287. The bias was removed. **Do not bring back a global negative mip bias.**

When you compare shadows, switch off the mouse-over highlight and the tooltip: they light up the castle in the measured area.

## Depth of field came back by itself

*Sign:* the option is off, yet the menu shows it on again later.
*Cause:* the option has an active value and a pending value for the next start; the menu shows the pending one. Six
camera transitions call `GFX.ToggleDepthOfField`, which writes the pending value.
*Cure:* `tools/midsummer/camera_preferences.lua` wraps the call, reads the player's choice each time and puts it back.
The change is in the menu archive, so all players need the same package.

## Local display options

- The engine takes only the first two adapters for `-screenNumber`; it does not choose a graphics card with it.
- `-fullScreen` counts as "on" whenever it is present, even with `false` behind it. Leave it out for a window.
- `-vSynch` and `-noMapInMainMenu` work by their presence alone.

## Interface rotation at large widths

Code name: UI rotation center fix. It is in the shipped adapter.

*Sign:* with a picture wider than 3276 pixels the minimap's crosshairs and connecting lines are missing or displaced, and
paired black streaks lie on the ground.

*Cause:* the interface vertex stores the centre of a rotation as signed 16-bit tenths of a pixel. Beyond 3276.7 pixels
the number wraps, and the element turns around a wrong point, into the world picture.

*Proof (observed, Ubisoft History, 3840x2160 drawn, 1920x1080 shown):* in one frame of 8,689 draws the streak appears
with draw 8,676, an interface draw. With the correction off, on, off, on it is there, gone, there, gone, while camera
and light are identical. At 1920x1080 it does not occur.

*Cure:* the vertex program is corrected. A negative wrapped X centre is unwrapped when the distance from vertex to
centre is larger than 3276.7 pixels and the element is really rotated. The period of the stored number is 65536/32767.
Y, ordinary centres and elements without rotation stay bit-identical (synthetic).

| | |
|---|---|
| Shipped code | `native/ui_rotation_engine.h`, `native/ui_rotation_program.h` |
| Place | the one `CreateVertexShader` call in `vBase90.dll`, offset `6FBA4`, guard bytes from `6FB9C`, time stamp `4B767B9B` |
| Original program | 484 bytes, hash in the table above |
| Corrected program | 672 bytes, `ffa1684dd31f91e2c371f0263109d32bbaad5e05559600c6eca276a2ef1e7304` |
| On refusal | any mismatch keeps the original program; the game starts anyway |

Under On12 the adapter leaves the call alone, because the host recognises the interface pass by the original program.
The host (`native/remaster_ui.h`) knows both programs. The earlier version `native/ui_rotation_fix.cpp` swaps the program
per draw and belongs to the lab module. The proof in the game is from that version, on Ubisoft History with DXVK.

## Black river under Direct3D 12 and DXVK

Both come from the same kind of shader arithmetic in the High river program.

- **DXVK:** black with automatic float handling, right with `d3d9.floatEmulation = Strict`, black again after going back.
  Lower water quality does not help. Every DXVK start sets Strict (see [DX9-LOOKS.md](DX9-LOOKS.md#start-of-graphics)).
- **D3D9On12:** with scattering switched off (VS c87-c94 all zero) the program still computes two negative powers of
  zero, multiplies them with an angle and then with zero. Infinity times zero is NaN, and NaN is drawn black.

Reproduced on the graphics card with `pow(base,-1.5) * 2 * base + 0.25`: at base 0 Direct3D 9 gives 0.25, On12 gives NaN
(bits `FFC00000`). At base 1 both give 2.25.

The lab correction adds one constant and two `MIN` instructions that limit the products to the largest float, only for
the exact shader pair and only while all 32 scattering values are zero. Limiting the power alone is not enough: the next
multiplication overflows again. Corrected program: 2648 bytes,
`73b69274865f33023aef23132694d73544994153d348acd3e51d7de01e800814`. In the product the same rule sits in the WePlay
build of the D3D9On12 runtime (`native/on12_water_compat.cpp`). Not covered: other water programs and active scattering.

## Reading the camera and the light

- `native/graphics_observation.h`: read-only getters of `Vision90.dll`, 124-byte record with a bit per available value.
  Its camera is the dummy context named above. Sun height, exposure and game turn are not available there.
- `native/atmosphere_clock.h`: sun angle and clock of the Midsummer environment, all three editions.
- `tools/graphics_lab/camera_read.py`: position and target through the addresses behind `GetCamTranslation` and
  `GetCamLookAt`.
- River shader constants in the captured frame are the only proven source for "same camera, same light".

Camera setters (Ubisoft History only, offsets from the image base):

| Lua name | Callback | Call | Target |
|---|---|---|---|
| `GUI.SetCamPos` | `45E4D0` | `45E55A` | `1E0F20`, writes `camera+28h` |
| `GUI.SetCamLookAt` | `45E7F0` | `45E87A` | `1E1010`, writes `camera+34h` and refreshes the view |

Both are thiscall with a pointer to three floats, `ret 4`. `CamRotateCW` and `CamRotateCCW` are held keys (End, Delete):
a single event does nothing. The option "Direct camera control" also pulls the angle back by 10 % per update.

## Native graphics module

`native/supersampling_hook.cpp` with its parts is a separate DLL for the lab. It draws the world larger than the window
and can swap water, leaf, terrain, shadow and ambient occlusion programs. The launcher side exists
(`tools/installer/native_graphics_*.py`), but `QUALIFIED_BUILDS` is empty, so the options never appear.

The owner accepted one look on 2026-11-26: scale 200 %, water "Klareres Ufer" and leaves "Blatt B", everything else off
(`tools/installer/native_graphics_release_preset.py`). It was not released: the remaster took over this work.
A maximised window whose size differs from the configured output bypasses the filtered picture.

### Rules of the hook

1. Take the documented method slots of the device class table; never the object's own table pointer or private fields.
2. Recognise the original shader pair by hash and size *before* anything is bound. Check target, viewport, format and blend state.
3. Keep the original, swap, draw exactly once, restore, read back. Do this also after a failed draw or an exception.
4. If restoring fails, retry in the same call. If it still fails, stop drawing. Do not call that a fallback.
5. Wrong hashes must not fill the cache. An early version kept them and never saw the river program.
6. Change settings only between frames. A picture counts for a setting only if world geometry was drawn with it.
7. Program order: comparison, terrain/leaf, water, original draw, then back in reverse. The read-only observer runs last.

### Lifetime of shaders

| Moment | Original shader references | Own shader objects | Program bytes |
|---|---|---|---|
| End of frame | release | keep | keep |
| Every external `Release` of the device | release | release | keep |
| `Reset`, also a failed one | release | release | keep |
| Switching off | release | release | keep |
| Shutdown | release | release | release |

- The number that `Release` returns does not prove that the device is gone.
- Creating the programs anew each frame cost three creations per frame; with this table 13,973 changed draws in 89 frames
  needed none.
- Clean up before the engine's own teardown: exports `VVideo::DeInitializeD3D` (`vBase90+862E0`) and
  `DeInitializeScreen` (`vBase90+87A90`).
- Keep the output swapchain across ordinary releases. Dropping it each time made 70 swapchains in one game.

### Interfaces

Each command goes to the running DLL in its own call; the worker's buffer holds 8192 bytes.

| Export or block | Bytes / version |
|---|---|
| `WePlaySupersamplingInitialize` | 1048 / 1, 3132 / 2, 3136 / 3 (combined lab mode) |
| `WePlayNativeGraphicsConfigureObservation` | 952 |
| `WePlayNativeGraphicsConfigureEffects` | 4132 / 1, 6180 / 2, 7204 / 3, 4120 / 4, 24 / 5 |
| `WePlayNativeGraphicsConfigureWater` | 1076 / 1, 3096 / 2 |
| `WePlayNativeGraphicsConfigureComparison` | 12 (lab only) |
| `WePlayNativeGraphicsRequestCapture` | 12 |
| Draw trace request | 44 / 2 |

- Read size and version first, then copy exactly that many bytes. Never read a short old block as a longer new one.
- Flags of the module (1 observe, 2 water, 4 terrain, 8 vegetation, 16 shadows) are not the flags of the material part
  (1 river, 2 terrain, 4 leaf).
- Layouts are in `native/supersampling_hook_config.h`, `material_shader_config_v2.h` to `_v5.h`, `water_shader_config_palette.h`.

### Drawing larger than the window

- Making the window smaller is not enough. The game answers with a `Reset` to the small size, and the world is drawn small.
- A direct Present of a large back buffer into a small window does not filter: a fine black and white pattern came out
  black instead of grey (error up to 127.5 of 255). An explicit `StretchRect` with linear filter is right to 0.5.
- The game must be told the large size. The module answers `GetClientRect`, `ScreenToClient`, `ClientToScreen`,
  `WM_SIZE` and mouse messages for the game's own window and callers only.
- Windows limits a window to the screen. A 4K start got a client of 3840x1421 and the engine reset itself to it before the
  first world draw. Move to the output size directly after the device is known.
- Highest render size 3840x2160. 1.5 times per axis means 2.25 times the pixels, 2 times means 4 times.

## Memory and processor

- The 32-bit process is the limit, not the graphics memory. A Direct3D 11 wrapper (dgVoodoo2) ran out of address space
  near 3.7 GB on every map; see [the Direct3D 11 experiment](../../tools/d3d11/README.md).
- With DXVK the private memory peaks were 1.5 to 2.1 GB in all runs.
- The game starts on up to four physical cores, one logical processor each. Hybrid processors use the fast cores first.
  The mask is set while the main thread is still suspended (`tools/installer/isolated_process.py`,
  `native/cpu_affinity.cpp`). It replaces the engine's own pinning to processor 0. Never copy a fixed mask to another PC.
- `native/build.ps1 -MaximumPhysicalCores 2` builds the two-core variant for diagnosis.
- Measurements: [LAB-RESULTS.md](LAB-RESULTS.md#processor-cores).

### Other History patches from the same audit

They are not graphics, but were found and guarded together (`native/offline_bootstrap.cpp`, Ubisoft addresses).

| Place | Purpose |
|---|---|
| `53E5FB` `SETNE` to `SETE` | developer mode; only with an explicit local flag, never in a LAN game |
| `ED02EE`, `ED05DF` (calls of `ED0300`) | locked-content question answers "not locked" after the item was found |
| `770915` jumps to `770906` | reward of a known offer counts as unlocked; missing offers stay missing |
| `54A3B0`, `54A3FD` | the engine's own branch for all campaign maps (`GetUnlockedCampaignMaps(true)`) |

The old patcher's definition file had for the Ubisoft executable (file offsets): developer mode `13D9FC` = `94`, debug `AC5D4A` (two NOPs),
processor pinning `458BAB`, `D31AD0`, `AC6505`. Gold's reward and crash patches do not fit at History offsets.
