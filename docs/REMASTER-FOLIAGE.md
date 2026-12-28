# Remaster foliage

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). In the levels Subtle and Full of the launcher setting; off until a player chooses one.

Trees get light through their leaves, a readable crown and trunks that no longer
drown in shade. Replacement pixel programs, built on the player's PC and guarded like
the materials. Off by default. Alpha, silhouette, wind and LOD stay the game's: each
replacement returns the alpha of the original. Grass, small plants and corn: section 3.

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
- **Thick and light leaves (2026-12-28):** needles let through only 40 % of that light,
  very light leaves about 30 %. Pure yellow green is rolled off before it turns to neon
  and leans a tenth towards green; snow, haze and autumn red stay.
- **Drawing (2026-12-28, near trees only):** the light had filled the gaps between the
  twigs with one even green. The leaf picture is now set against its own mean over about
  eight texels, and shaded gaps stay dark, so twigs stand out one by one.
  Since 2026-12-28 it is read 0.7 levels finer. DXVK measures higher only at single pixels (29.4 to 25.2), which are its hard
  stairs; at twice the pixel size the remaster has more (34.6 to 31.2).
- **Soft self shadow:** a small share of the sun comes back on the sun side.
- **Warm and cool:** warm sun side, cooler far side.
- **Night:** the first four follow the strength of the sun, down to 35 % under a moon; the
  warm tint ends there. From a covered sky upward nothing changes.
- **Bark:** light from the ground and deeper relief from the shipped normal map.
- **Billboards:** the same formula, with facing and light from behind out of the baked
  light. The middle of the facing differs (0.07 against 0.44), so it is centred per
  program; this keeps near and distant trees equally bright.

Constants c208 and c209, used by no program of the game nor of the remaster. No own
sampler, no `shared_owner`. With all strengths at 0 the picture is the original's
(fixture: at most 1 of 255, from half precision).

## 3. Grass, small plants and corn

Switch values 2 and 3. Original programs, all in one atlas except corn:

| Program | Plants | What it lacked |
|---|---|---|
| `PSGrassMain` | patches of grass, low bushes, ferns | lit like the flat ground, in its colour: a meadow looks like felt |
| `PSDiffuseGrassMain` | bushes, reeds, tendrils, ferns, flower patches | light finished per vertex |
| `PSVegetationMain` | cattails, dune grass, box trees, thorn bushes | the same, and no shadow |
| `PSFieldMain` | corn fields | the same |

**What the pixel has to know.** None of them tells the pixel how high it is above the
root or which plant it belongs to, and the atlas does not either. So `with_place` in
`foliage.py` appends words to the game's compiled vertex program: one output, `TEXCOORD7`,
with the place of the instance and height times scale. Nothing before it changes, so
position and depth stay the same bits. This matters: the colour pass draws with the depth
test EQUAL against the depth pass, which keeps the game's program. Corn needs no change,
its picture has the roots at the lower edge of each row. Programs without instancing stay
original; none was seen drawing a plant.

**What is added** after the game's own program:

- **Foot:** darker towards the root and blended into the lit colour of the ground there.
  The ground colour is the game's map of the landscape, taken from the first grass draw of
  a frame and bound to a sampler of our own.
- **Depth inside a tuft:** the mip chain of the atlas' alpha tells how much is covered
  around a point. The dense middle gets less light, single tips more.
- **Light through the blades** in their own colour, strongest at thin tips and against the
  sun, within the sun's shadow. It fades where the picture is bright already.
- **Shade** (2026-12-27): 22 % darker in the sun's shadow, near only. The drawing of the blades hid the thin shadows of branches and poles.
- **Variation:** brightness and hue differ a little per plant, not at the root. Corn has
  soft patches of a few metres and single stalks instead.
- **Edge:** the outermost points of a blade take half the colour of the ground.
  Bright petals and ears are as thin as an edge everywhere, so they keep their own.

**Limits.** Real soft edges are not possible: the depth pass has decided the silhouette,
and what lies behind was never drawn. The wind is the game's; it moves these plants
already, in both passes, so no sway and no motion vectors were added. The grass keeps the
detail of the ground materials: with them on, one program holds both (the pair with `ff`
in place of the vertex program). `PSVegetationMain` never reads the shadow map, so its light
through the blades is reduced everywhere instead. Water lilies, clover, moss, ivy and
single flowers use standard programs of the game and stay original.

## 4. Host

`native/remaster_foliage.h` (class, tested without the host) and
`native/on12_spatial_hook_foliage.h` (feature). Switch: `on12-foliage.private.command`,
0 off, 1 trees, 2 trees and small plants, 3 the same without the depth inside a tuft (one
texture read less, for weaker cards), sequence key `foliage_sequence`. Programs:
`on12-foliage-programs.private.bin`, the format of the materials; group 1 trees, 2 plants, 4 vertex programs.
Constants c208 to c214, sampler s15. The class puts both programs of the game back after
each draw. `foliage_plant_draws` counts plants.

The colour motion of blended billboards names the original program to the native layer.
The shipped camera motion mode skips it (bit 7). If someone switches it on, all foliage
stays original (`foliage_blocked`), near trees too, so no tree changes on its way.

## 5. Build and test

    python tools/remaster/foliage.py build --archive <Gfx.bba> --output work/foliage/build-01
    python tools/remaster/test_foliage.py
    python tools/remaster/foliage_fixture.py --archive <Gfx.bba> --runtime <On12 folder> --output work/foliage/fixture-01

`foliage.bin` and the fixture folder contain programs of the game: private, never
commit or ship them. `--lab` adds diagnostic views and needs a lab host.

## 6. Measured, trees (2026-12-24, 1920x1080, upscaling quality)

Observed in the game, one still view each unless noted:

| | Result |
|---|---|
| Mean brightness of trees, on/off | leaf cards 1.13 to 1.22, own models 1.21 to 1.22, billboards 1.13 to 1.24 |
| Same with all remaster effects | 1.10 to 1.34 against off; without foliage 0.93 to 1.17, so the two only multiply |
| Points at full white | at most 1.5 % of the leaves (town, all effects) |
| Changeover to billboards, 100 to 170 m | near and distant within 0.05 of each other, same shift of hue; own models 1.21 to 1.22 against 1.18 to 1.20 |
| The same tree as model and then as billboard (2026-12-25, places of 7 m, Lab, billboard - leaves, with the remaster) | see "Model and billboard" below |
| Maps | autumn (Forest Realm), green (Whitewater Falls), Glacier Vale, Blazing Heat: red/green and blue/green of the trees move by 0.06 at most |
| Flicker at rest (town, forest, far) | unchanged, alone and with all effects |
| GPU | no difference above the noise of the bench (0.1 to 0.17 ms) |
| Game thread | town 0.0, forest -0.5 to -0.7 (another thread +0.8 to +1.0), far +0.28 +- 0.06 ms; all threads +0.1 to +0.4 ms |

**Model and billboard.** The leaf colour of both agrees (under 1 of 100 in Lab). The light does not: trees in full sun were 3 to 5 too dark as
billboards on a green map, trees in shade right. The billboard now takes 45 % more of the baked sun, its form is .9 of the leaves' and its
warm and cool sides .83, all of it times the strength, so strength 0 is the original.
Mean difference billboard - leaves per kind of tree (kinds by leaf colour), Lab:

| | before | after |
|---|---|---|
| save 69, autumn, 9 kinds | L -4.3 to 1.0, a -.1 to 1.7 | L -4.1 (9 trees of 803; the other kinds -.5 to 1.2), a -.2 to .5 |
| campaign map 7, green | L -4.9 to .3, a -.9 to .5 | L -3.4 to .6 (three kinds of small trees in full sun beyond -2), a -.2 to .8 |
| contrast within a tree, billboard / leaves | 1.09 and 1.06 | 1.13 and 1.08 |

Autumn was filmed at a gain of .91, the final value is .92 (about .4 in L).

The single tree still differs by about 3 to 4 in L (median; 9 to 12 for one in ten). That is not a matter of colour: the billboard's four baked
directions hardly foretell which model stands in the light (correlation .4 over trees), and the shadows of neighbours on a crown (.5) are not in it. Turning
the mix by the tree's own rotation was tried in all signs and eight offsets and does not help, nor does the mean of all four.

The far view is a little above the 0.2 ms planned for this part. There are about 170
tree draws in a forest image. The likely reason is that D3D9On12 looks up its state
again after each change of program; that was not measured separately.

The changeover was measured before the last change to the curve of the own models. That
change was measured on Blazing Heat; the other programs did not change.

Medium shares its programs with High; Low stays original (REMASTER-MATERIALS.md, "Shader
quality"). Not covered or not proven: a moving picture of one
tree during its changeover, a highlighted tree, wind at simulation speed, other GPUs.

## 7. Tree cards from the models (`on12-cards.private.command`, off by default)

Beyond the distance of the last model the game draws a tree as an upright picture, the card. It
makes these pictures itself, from the tree models: all 320 (kinds by directions) in one frame when a map
opens, afterwards one per frame, over and over. With High quality a card has 113x113 texels
of a 2048 atlas, the light from four sides stands in the four channels of a second atlas; with Low
it is 56 of 1024. Each model is drawn into a small target and then copied without filter, as a
view from the side. The player looks from above, so at the change the round, lit crown turned
into a lumpy mushroom.

`remaster_cards.h` uses the game's own draws for a better card. Nothing derived from the game is
shipped or stored:

- **Finer.** Every draw of a model into a card target runs a second time into an own target of
  512x512. That gives 4.5 times the samples in each direction. Averages of it, down to the level needed, are
  kept in own atlases with coverage in alpha (colour 2048 with five levels, light 1024 with four).
  The alpha test of the game's card shader then cuts leaves instead of lumps.
- **From above.** For colour and light the view is turned down 30 degrees about the foot of the
  tree and stretched by 1/cos 30, so that the picture is right on the upright card. The depth
  from the light keeps the game's view. The angle is fixed: one that followed the camera would
  change the cards while it moves.
- **Fitted.** From above a round crown can reach over the top of its card (97 of 320 did). Its
  upper half is then pressed together until it fits. Other trees and all lower halves keep their place.
- **Crisp as the model.** Level one finer than one texel per pixel; light strength 0.75, fitted on
  Forest Realm (autumn) and Storm over the Meadows (green).

The exchange happens around the draw, by the pixel program that reads the atlas. So
colour, depth, shadow, the change by pattern and the coverage motion all see the same card. Own cards
are used once all are drawn: at once when the command comes before the map opens,
otherwise after a full round of about 320 frames. After eight failures the module frees
everything and the game's cards stay. Memory: 27 MiB kept, about 9 MiB for drawing.

Test: `native/remaster_cards_fixture.cpp` (both sizes, place, area, colour, light, view from above,
fitting, restored state, device reset).

Send the command before a map opens, as the launcher does. Seen in the game (2026-12-25): with the command sent in the
menu, save 69 and a second map had all 320 cards from the frame that opens the map. Sent later, every card changes at one moment after
5 to 6 seconds: films must send it first or wait for `cards_ready` 1.

Once all cards are there, a finished one is made again only one time in seven (`Rest`); its colour pass runs
always, so that a new map is noticed with its first card.

Measured 2026-12-25 in the game (cards on against off):

| | game's card | own card |
|---|---|---|
| Save 69, trees turning into cards on the zoom path (388 and 383): median colour distance to the model | 10.3 | 9.3 |
| the same, lightness on average (at strength 0.75; 0.8 is the final value) | -1.2 | -1.6 |
| Same place near and far, small sunlit green trees, L (strength 0.82): save 69 / Storm over the Meadows | -5.1 / -6.0 | +0.4 / -3.1 |
| Dark trees there (green), L | +6.4 / +2.7 | +7.5 / +4.2 |
| Second difference between shown frames in motion, 2560x1421, zoom / pan | 3.39 / 3.91 | 3.58 / 4.09 |
| Graphics time a frame, widest view, 2560x1421 FSR Quality, GPU at full clock | 4.61 ms | 4.66 ms |

At half the clock the difference was about 0.2 ms. The outline as an area does not overlap better than before
(0.87 both): the gain is in its leafy edge and in the inner form. The distance of the change is the
same with S7_EXTENDED_DETAIL=5 (REMASTER-LOD.md), so there is no second distance to judge.

Not proven: the cost of the frame in which a map opens, turn checksums, winter and desert maps, other
GPUs, Low and Medium quality in the game (the fixture covers their card size).

## 8. Measured, plants (2026-12-24, one short run, 1920x1080 native)

Observed in the game, value 2 against value 1 (trees only), three blocks each:

| | town | near |
|---|---|---|
| GPU, game process | 1.92 against 1.93 ms | 1.88 against 1.86 ms |
| Game thread | -0.14 (spread 0.17) | +0.02 (spread 0.14) ms |

So the cost is below the noise; 1440p was not measured. The fixture gives 0.013 to
0.024 ms for one plant program over a full picture of 1707x960; patches overlap. At rest
no pixel of a meadow changes by more than 8 of 255 between frames, on or off. With the
game running and wind, single points of the grass now stand out as they move: 0.15 % of
the points change by more than 8 per frame against 0.06 %, points that go back and forth
0.006 % against 0.002 %. Seen on Forest Realm (autumn) and Glacier Vale (green), with and
without the ground materials.

Not proven: corn while it grows or is cut, winter and desert maps, other GPUs, turn
checksums with value 2 (nothing is read back into the game).
