# Remaster foliage

Trees get light through their leaves, a readable crown and trunks that no longer
drown in shade. Replacement pixel programs, built on the player's PC and guarded like
the materials. Off by default. Alpha, silhouette, wind and LOD stay the game's: no
vertex program is replaced, and each replacement returns the alpha of the original.

## 1. What the game does

`SpeedTree_{ATI,ATIx,NV}_High.ShaderLib` holds seven visible tree programs, shared by
all vendors: leaf cards, bark and fronds of SpeedTree models, the same three of the
game's own tree models, and the billboard of a distant tree. Why crowns look like a
dark mass:

- **Leaf cards turn to the camera**, which mostly has the sun behind it. Their facing to
  the sun has a median of 0.44 (-1 to 1) and spans one tuft, not the crown.
- **The shadow map shades a crown with its own leaves** as if they were boards. What is
  left there is flat sky light. Nothing passes through a leaf.
- **A light through leaves exists**, but only when the camera looks into the sun, and it
  turns every colour to yellow.
- **Billboards** carry baked light of four sun directions (s5), mixed by c80. The
  opposite directions of the same mix are the light from behind; the game ignores them.
- **Trunks** stand in the shade of their crown and get blue sky light only.

## 2. What the replacement does

`native/remaster_foliage.hlsl`, own code. Each program runs the game's own first and
then adds to its colour:

- **Form:** the sun side of a tuft is lifted, the far side lowered. The lift fades out
  where the leaf is bright already, so light leaves do not clip.
- **Light through leaves:** grazed and averted leaves glow in their own colour, squared
  and normalised. So a green leaf stays green and an autumn leaf keeps its hue.
- **Soft self shadow:** a small share of the sun comes back on the sun side.
- **Warm and cool:** warm sun side, cooler far side.
- **Bark:** light from the ground and deeper relief from the shipped normal map.
- **Billboards:** the same formula, with facing and light from behind out of the baked
  light. The middle of the facing differs (0.07 against 0.44), so it is centred per
  program; this keeps near and distant trees equally bright.

Constants c208 and c209, used by no program of the game nor of the remaster. No own
sampler, no `shared_owner`. With all strengths at 0 the picture is the original's
(fixture: at most 1 of 255, from half precision).

Grass and small plants are not covered. Their programs get finished light per vertex,
with its own light from behind, and have neither a normal map nor a direction to the
sun; the method has nothing to work with. The visible grass belongs to the ground group
of the materials.

## 3. Host

`native/remaster_foliage.h` (class, tested without the host) and
`native/on12_spatial_hook_foliage.h` (feature). Switch: `on12-foliage.private.command`,
0 off, 1 on, sequence key `foliage_sequence`. Programs:
`on12-foliage-programs.private.bin`, the format of the materials.

The colour motion of blended billboards names the original program to the native layer.
The shipped camera motion mode skips it (bit 7). If someone switches it on, all foliage
stays original (`foliage_blocked`), near trees too, so no tree changes on its way.

## 4. Build and test

    python tools/remaster/foliage.py build --archive <Gfx.bba> --output work/foliage/build-01
    python tools/remaster/test_foliage.py
    python tools/remaster/foliage_fixture.py --archive <Gfx.bba> --runtime <On12 folder> --output work/foliage/fixture-01

`foliage.bin` and the fixture folder contain programs of the game: private, never
commit or ship them. `--lab` adds diagnostic views and needs a lab host.

## 5. Measured (2026-12-24, 1920x1080, upscaling quality)

Observed in the game, one still view each unless noted:

| | Result |
|---|---|
| Mean brightness of trees, on/off | leaf cards 1.13 to 1.22, own models 1.21 to 1.22, billboards 1.13 to 1.24 |
| Same with all remaster effects | 1.10 to 1.34 against off; without foliage 0.93 to 1.17, so the two only multiply |
| Points at full white | at most 1.5 % of the leaves (town, all effects) |
| Changeover to billboards, 100 to 170 m | near and distant within 0.05 of each other, same shift of hue; own models 1.21 to 1.22 against 1.18 to 1.20 |
| Maps | autumn (Forest Realm), green (Whitewater Falls), Glacier Vale, Blazing Heat: red/green and blue/green of the trees move by 0.06 at most |
| Flicker at rest (town, forest, far) | unchanged, alone and with all effects |
| GPU | no difference above the noise of the bench (0.1 to 0.17 ms) |
| Game thread | town 0.0, forest -0.5 to -0.7 (another thread +0.8 to +1.0), far +0.28 +- 0.06 ms; all threads +0.1 to +0.4 ms |

The far view is a little above the 0.2 ms planned for this part. There are about 170
tree draws in a forest image. The likely reason is that D3D9On12 looks up its state
again after each change of program; that was not measured separately.

The changeover was measured before the last change to the curve of the own models. That
change was measured on Blazing Heat; the other programs did not change.

Medium shares its programs with High; Low stays original (REMASTER-MATERIALS.md, "Shader
quality"). Not covered or not proven: a moving picture of one
tree during its changeover, a highlighted tree, wind at simulation speed, other GPUs.
