# Remaster: people, soldiers, animals, carts and ships

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). In the levels Subtle and Full of the launcher setting; off until a player chooses one.

New light for people and for what the game draws without a normal map. Off by default
(`on12-units.private.command`: 0 off, 1 subtle, 2 full). Animation, geometry, silhouettes, alpha
and game logic stay as they are.

## Which programs draw what

All of them come from `Entity.inc`. Measured in save 69 with class colours.

| Programs of the game | Draws | Here |
| --- | --- | --- |
| `PSSkin*` (8), skinned and single | people, soldiers, clerics, traders, marauders, horses, pigs; nothing else was seen | `UnitsSkin*` |
| `PSDiffuse*` without `Normal` (8), skinned, single, instanced | deer, sheep, boar, wolves, birds, goods, tools, the cannon; **also whole houses, walls and ruins from a distance** | `UnitsSurface*` |
| `PSDiffuseNormal*` | carriages, merchant carts, ships, houses | `materials.py` (stone group), not taken here |
| `PSGhostMain`, `PSConstructionSiteMain` | ghosts of dead soldiers, building sites | the game's |

Cards near the camera with a normal map and far away without one change between the third and the
second row. So the second row has to look like the third one, not like people.

## People (`UnitsLight`)

The program of the game runs first; its light is then shaped:

- **Body**: a bright side toward the sun and a deep one, soft at the edge between them, reddish
  inside skin. The warm and cool sides are those of the ground and the trees.
- **Folds**: people have no normal maps. The painted folds of the colour map become relief, over
  the step of one pixel, so nothing finer than a pixel can flicker.
- **Material** by the game's mask and by colour: metal (mask) reflects sky and ground and has a
  small highlight that widens where the surface bends within a pixel; dark brown is leather with
  one dull light; the rest is cloth, whose fibres catch light where the eye grazes them.
- **Edges**: a thin warm line where the sun stands behind the unit, a weaker one toward the sky.
- **Contact**: surfaces that look down get less light, and that is warm.

- **Shade**: faces and what lies in shadow already are darkened less, and no part of a unit
  below two thirds of the game's light (faces: 84 %).

- **Light from below**: the sunny ground sends warm light back to what looks away from the sky,
  so white aprons and faces do not turn grey in their own shade.
- **Near view**: seams, eyes and buckles are drawn finer against the mean of the colour map around
  them; threads of cloth show only while one covers two pixels or more. Metal has a bright band
  where it mirrors the horizon and shines less in painted dents; leather and hair have a second,
  narrow light on worn places; skin has a soft sheen.

Kept: a player's colour gets no tint and no material of its own, only light, shade and a quarter
of the folds. A
highlighted or selected unit (`m_ColorMark`) keeps exactly the picture of the game.

Edges and fibres fade from 2.5 to 7 map units per pixel, so units at normal zoom stay calm.

## Everything else (`UnitsSurface`)

One neutral surface for walls, goods and animals: the highlight and the sky reflection are the
formulas of `native/remaster_material.hlsl` with the same strengths, so a house does not change
when the game switches to its version without a normal map. Relief from the colour map stands in
for that normal map at half strength. No tint, no rim, no fibres.

Animals share these programs, but only they are small and round: their normal turns quickly over
the way on the surface. That curvature gives them a coat, light that goes around the body and
catches the edge, and white wool bends down instead of burning out in the sun (full level only); walls (flat) and towers (wide) keep 0. Small barrels and jars get a little of it.

With bit 32 of the material switch these programs also show the own drawn surfaces of the houses
(docs/REMASTER-MATERIALS.md, "Surfaces"): `units.py` takes the block between the marks `surfaces: begin` and
`surfaces: end` out of `remaster_material.hlsl`, and `Materials::Lend` binds samplers 13, 14 and c223 before the draw.
c206.w says whether they are bound, so a value left over from an earlier frame does nothing. Known pictures only:
animals are in no class map and stay as they are. The way along the picture comes from its derivatives, as there is
no tangent. Check: `materials_fixture.py --mode surfaces`, picture `d_tools_goods`.

## Levels

| | Subtle | Full |
| --- | --- | --- |
| body, contact, edges, fibres, warm and cool | about half | full |
| relief, metal, leather (they read the colour map three times more) | off, skipped by a branch | on |
| walls and goods: highlight and sky | as the houses | as the houses |

Subtle is therefore also the version for weaker cards.

## Files

| File | Role |
| --- | --- |
| `native/remaster_units.hlsl` | own code, appended to the player's shader source |
| `tools/remaster/units.py` | generator, `units.bin` (format of `materials.bin`); never commit or ship its output |
| `native/remaster_units.h`, `native/on12_spatial_hook_units.h` | table and switch in the host |
| `tools/remaster/test_units.py`, `units_fixture.*` | tests |

Constants c204 to c207; no own sampler. The three vendor variants of the game are identical here:
40 pairs, 16 programs. Medium shares the programs of High, Low stays original.

The fixture draws every program with the replacement on the product's runtime: strength 0 equals the
original within 1 of 255, a highlighted unit equals the original, alpha is untouched, damaged files
are refused.

The adapter is chosen by name (`--card`, see `tools/remaster/fixture_card.py`); the test card only with the lease.

## Measured (RX 9070 XT, save 69)

- One start of the bench, 1920x1080, upscaler on Quality, all other parts on, Full against off:
  graphics card -0.11 to +0.08 ms (noise 0.13), game thread -0.3 to +1.0 ms (noise 1.1 to 2.0; no
  difference can be shown), flicker the same in both views. This was before the last change to the shade.
- In the game, 2026-12-25, town of save 69, everything on, this part and the cloth part switched together
  (132 and 32 draws in a picture): game thread 14.89 -> 15.08 ms, single values spread by 1.6 ms.
- Fixture, RX 9070 XT under the lease, 2026-12-25, a picture of 1707x960 (what 1440p renders on Quality)
  covered completely: people 0.016 to 0.026 -> 0.074 to 0.098 ms, other surfaces 0.015 to 0.023 -> 0.051 to
  0.073 ms. Real units cover a small part of that. Processor 0.27 us per replaced draw.
- Change of a wall to its version without a normal map while zooming: brightness +2.3 %, as between
  the neighbouring steps and as in the original (+2.0 %).
- Not measured: 1440p in the game, other graphics cards.

## Limits

- No contact shadow of its own under feet: a pixel program knows neither the height above the ground
  nor the ground beside the foot, and a drawn blob per person would cost calls on the game thread.
  The ambient occlusion of the remaster works on the depth picture and includes people.
- Merchant carts, carriages and big ships near the camera: `materials.py`, see "Carts and ships" in `docs/REMASTER-MATERIALS.md`.
