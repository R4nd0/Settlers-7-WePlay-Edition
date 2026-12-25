# Picture quality: which option does what

For players. All options are in the launcher under **Settings > Graphics**. They take effect after **Save**, at the next
start of the game. They change only your picture: everyone in a match can choose differently. The German names are in brackets.

## In short

1. Press **WePlay recommended** (WePlay empfohlen), then **Save**. It suits almost every PC.
2. Too slow? Choose **Clear landscape** (Klare Landschaft), then switch off higher-resolution shadows.
3. The game does not start or the picture is wrong? See "If something goes wrong" below.

## Presets

| Preset | What you get |
|---|---|
| Clear landscape (Klare Landschaft) | High textures, light, shadow and water; medium object detail; no depth of field |
| Highest object detail (Höchste Objektdetails) | The same with high object detail |
| WePlay recommended (WePlay empfohlen) | Highest detail, longer view of fine models, sharper shadows that reach farther |
| ReShade Maximum (cinematic / filmisch) | Recommended, plus the largest shadows, gentle colours and cinematic light. Needs a strong graphics card. Not in Gold. |

A preset keeps your screen, resolution, graphics card and menu choice.

## Graphics mode

| Mode | When |
|---|---|
| Standard, DXVK 3.1.1 | For almost everyone |
| For older graphics drivers, DXVK-GPLAsync 2.6.2-1 | If Standard does not start (needs Vulkan 1.3) |
| For older graphics cards, DXVK-Async 1.10.3 | Next try (needs Vulkan 1.1) |
| Without Vulkan, Direct3D 9 from Windows | Last try |
| Experimental, On12 | Direct3D 12 with AMD FSR and frame generation. Development versions also offer the **Remaster**: Off, Subtle or Full ([guide](REMASTER-GUIDE.md)). |

The three modes for older PCs pick the graphics card themselves and pause the ReShade effects.

The remaster adds detail to ground, rock and houses, livelier water, light through the leaves, and richer light and shadow. Subtle
keeps water calm and light closer to the original. On12 needs a fixed resolution and "Lighting" on High. If it cannot run on your
PC, WePlay starts with the standard mode and keeps your choice.

## Single options

| Option | Effect | Cost |
|---|---|---|
| Antialiasing (Kantenglättung): Off, Standard, SMAA | SMAA smooths edges best. It works on the finished picture, also on the interface. | small |
| Sharper landscape textures, 16x | Clearer ground at a low angle. Only with DXVK 3.1.1. | small |
| Keep high detail longer when zooming out | Fine models stay fine farther away, in steps from +50 % to +400 % | rises with each step |
| Link shadow distance to model detail | Shadows reach as far as the fine models | small to medium |
| Higher-resolution dynamic shadows | Shadow maps of 4096 instead of 2048 points at high shadow quality | graphics memory |
| Show shadows farther away | +50 % distance. Best together with larger shadow maps. | small |
| Ultra shadows | 8192 points, more detail near you | about 250 MB graphics memory and 0.6 to 0.8 ms per picture on a Radeon RX 9070 XT |
| Gentle colours and highlights | Slightly calmer colours, softer highlights | small |
| Fine contact shading | Slightly darker where things touch the ground | small |
| ReShade Maximum effects | Indirect light, bloom, morning haze and heat shimmer | high: about 3 ms on the same card |
| Depth of field (Tiefenunschärfe) | Blurs what is far away. Off gives the clearest view. | – |
| Simple main menu + VSync | No 3D world behind the menu, much less work for the PC there | saves power |

SMAA cannot remove every shimmer of distant leaves in motion. The FSR of On12 is better at that.

## Midsummer: bright days without night

In the game, open **Options > Gameplay > Environment** (Optionen > Spielelemente > Umwelt) and choose **Midsummer** (Mittsommer).
The sun circles the map in 20 minutes, from warm twilight to clear day and back, and it never gets dark. It works with every graphics
mode. It replaces the weather, also in campaign maps; pick another environment to get it back.

## If something goes wrong

- **The game does not start after a change:** WePlay goes back to the last graphics that worked. You can also press **Restore last working graphics**.
- **Still no start:** try the graphics modes in the order of the table above.
- **Rivers are black:** start with the WePlay launcher, not the game file directly. The launcher sets the value that the water needs.
- **Jerky picture:** switch off Ultra shadows, ReShade Maximum and the higher steps of model detail, in this order.
- **The menu shows depth of field as on:** switch it off once in the launcher and save.

## More

How it works and what was measured: [looks and settings](graphics/DX9-LOOKS.md), [the renderer](graphics/ENGINE.md),
[experiments](graphics/LAB-RESULTS.md). The launcher itself: [launcher guide (German)](LAUNCHER-GUIDE.md).
Licences of the effects: [third-party notes](../tools/midsummer/effects/THIRD-PARTY.md).
