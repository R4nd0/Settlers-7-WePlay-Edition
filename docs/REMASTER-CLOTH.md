# Remaster windows, cloth, building sites and ruins

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). In the levels Subtle and Full of the launcher setting; off until a player chooses one.

One feature with three switch bits. Replacement pixel programs, built on the player's PC and
guarded like the materials. Off by default. Alpha, clipping, movement and fog stay the
game's: no vertex program is replaced, no draw or pass is added.

## 1. What the game does

All programs are in `Entity_{ATI,ATIx,NV}_High.ShaderLib`; the three vendors share the
same words. Medium uses the High programs, Low stays original.

- **Windows** (`PSWindowMain`): a small picture of a room behind the glass, moved a little
  with the view, a fixed grey reflection and a flat yellow for the light from inside.
  The angle to the sky or the sun does not matter: its Fresnel term is always 1.15.
- **Glowing parts** (`PSGlowMain`): an ordinary lit surface. The glow is a second picture that
  is blurred and added.
- **Cloth** (`PSFabric*Main`): lit like stone; the lower side of an awning is dark.
  Flags have no shadow and no normal map, and the wind moves them without changing their normals,
  so waves cannot be seen by their light.
- **Building sites** (`PSConstructionSiteMain`): plain light, the relief weaker than on remastered houses.
- **Ruins** (`PSRubble*Main`): where a part still burns, the surface turns black
  with pure red cracks.

## 2. What the replacement does

`native/remaster_cloth.hlsl`, own code. Each program runs the game's own first and mixes its
result in.

- **Glass** mirrors the sky from the light cube of the map, stronger at a flat angle, with the clouds of
  the window mask, and the sun as a soft and a sharp highlight. The camera looks
  down, so a true mirror would show only the street: the sky is folded up from there.
- **Light from inside** has a lamp in the depth of the room, orange at the edge and pale in the
  middle. Coloured church panes tint it. The frame around a lit pane gets a soft light
  from the smaller levels of the mask.
- **Glowing parts** shine in their own colour, with a soft edge from the smaller mask levels.
- **Cloth** lets light through when the sun is behind it, in its own colour. Folds: the
  shipped normal map, for flags also the painted folds and the real shape of the
  moved surface. A weave appears at near zoom and fades before it could shimmer.
- **Sites and ruins** get the relief of the remastered houses and a crisper surface. Burning parts keep
  their form as charcoal with pale ash where the wood looks up; the cracks go from dark red over
  orange to yellow and breathe slowly. Soot stays in the hollows of what no longer burns.
- **Flags** keep the exact hue of the player's colour: folds, waves and light change only the brightness, between 0.6 and 1.4 times.
- Bright colours bend towards white late and keep their hue (`ClothSoft`), so cloth
  does not turn pale.

Left original on purpose: the transparent building while placing (`PSGhostMain`),
work yard slots and placement colours (information), the glow pictures (`PS*PostMain`, another
target). `PSGlowAlphaMain` has the same words as a building material and is replaced there.

## 3. Host

`native/remaster_cloth.h` (class, tested without the host) and
`native/on12_spatial_hook_cloth.h` (feature). Switch: `on12-cloth.private.command`, sequence key
`cloth_sequence`: 1 windows and glowing parts, 2 cloth, 4 sites and ruins, plus 8 for the cheaper
programs; 0 off, 7 everything. Programs: `on12-cloth-programs.private.bin`, the format of the
materials; its second half holds the cheaper programs.

Constants c188 to c191, used by no other part of the remaster; the pixel programs of the game end at c115. No own sampler.

| Constant | x | y | z | w | Default |
|---|---|---|---|---|---|
| c188 glass | whole effect | sky and sun | light from inside | light on the frame | 1, 1, 1, 1 |
| c189 cloth | light through | folds | weave | repeats of the weave | 1, 1, 1, 260 |
| c190 sites | relief | crisp surface | embers | charcoal | 0.8, 0.35, 1, 1 |
| c191 glow | glowing parts | their soft light | - | - | 1, 1 |

## 4. Build and test

    python tools/remaster/cloth.py build --archive <Gfx.bba> --output work/cloth/build-01
    python tools/remaster/test_cloth.py
    python tools/remaster/lease.py run --holder C2 -- python tools/remaster/cloth_fixture.py \
        --archive <Gfx.bba> --runtime <On12 folder> --output work/cloth/fixture-01

`cloth.bin` and the fixture folder contain programs of the game: private, never commit or ship them.

## 5. State and figures

- Seen in the game (menu, Forest Realm save): windows, lamps, awnings, flags, building sites in their
  first stage. Light from windows at dusk has not been seen in the game.
- Burning and collapsing houses, seen 2026-12-25 in save 69: glowing cracks run along the beams instead of
  a flat red patch, plaster and charred wood are crisper. The pale yellow shine over the hottest
  beams is the game's own glow picture (`PSRubble*PostMain`, another target) and stays.
- To bring them on screen through the Lua bridge (an entity is a pair of category and number):
  `village.getBuildings(GUI.GetCurrentPlayer())` lists `{category, id}`, `Entities.GetPos(category, id)`
  gives the place, `GUI.KnockDownBuilding(category, id)` sets the house on fire; it burns for about
  120 turns (12 s) and falls into dust. The game has to run (`Game.ResumeGame()`), and nothing may be saved afterwards.
- Fixture, RX 9070 XT, 1707 x 960 (the 1440p quality level), the whole picture filled with one
  material: at most 0.034 ms more. Processor: 0.21 microseconds per replaced draw, 10 to 60 such
  draws per picture in the tested views.
