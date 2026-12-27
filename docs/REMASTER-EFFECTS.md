# Remaster effects

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). In the levels Subtle and Full of the launcher setting; off until a player chooses one.

Smoke, dust, fire, sky, rain and lightning beside the new ground, water and trees.
Replacement pixel programs, built on the player's PC and guarded like the materials.
Off by default. No extra draw, no other blending or order: only the pixel program of a
draw the game makes anyway is exchanged.

## 1. What the game does

- **Particles** (`Particle_*.ShaderLib`): one program with and one without the soft edge
  at the ground. Lit particles get one flat light for the whole picture (sky plus sun),
  so smoke is a grey sprite. Flames are added to the scene and overlap to flat yellow.
- **Sky** (`Cloud_*.ShaderLib`): one full-screen pass lays clouds from four plus four
  octaves of noise over a small sky picture. Its light comes from a half-size map; the
  edges are soft everywhere.
- **Rain** (`Rain_*.ShaderLib`): white lines on a cone around the camera, splashes and
  rings on the ground.
- **Lightning** (`Lightning.ShaderLib`): one plain colour for the bolt, its glow and a
  noisy flash in the clouds.

## 2. What the replacement does

`native/remaster_fx.hlsl`, own code. Each program runs the game's own first. All
strengths 0: the picture of the original (fixture: at most 1 of 255).

- **Smoke and dust:** the puff is lit as a ball, from the sun's direction as the camera
  sees it. Two more reads toward the sun compare density: less smoke there means light,
  more means shade. A third gives finer billows. Against the sun the thin rim lights up.
  Only grey, blended, lit pictures; leaves, stones, signs over buildings stay as they are.
  Where the lit puff is blue (the mist sheets of the swamp map, smoke under a moon) it keeps
  the colour and density the game gives it and only gets the shade side: whitened and
  thinned mist opened the view into the swamp.
- **Fire:** heat gives the colour, from dark red to nearly white; the faint rim glows
  orange. Only warm, added pictures; blue and green sparks stay.
- **Fire of burning houses, near (full level):** its flames showed coarse squares, for two
  reasons. The picture (`Particles/Fire1.dds`) has 256 by 128 texels for 8 by 2 flames, so one
  flame is 32 by 64 texels, each several pixels wide near the camera, and many are added up
  to hard contours. And the upscaler draws the raster of the 2:3 scaling into content that
  changes every frame (section 5). Not the reason: the filter (the game filters its
  particles, `effects_pointed` 0 in every run), an alpha test, a small particle target.
  The replacement cures the first: it reads the flame twice half a texel apart, lets the
  tongues sway more toward the tip, and splits them with a smaller, rising copy of the same
  flame. The clock is the number of the flame's picture, so the game's timing and pauses
  stay. Only added textures of 8 by 2 pictures (burning houses, the volcano), and only where
  a texel is larger than about a pixel; farther away the program is as before.
  Torches, fireplaces and smoke use pictures of 128 to 256 texels each and lack the first reason.
- **Sky:** folded noise gives cloud heads and valleys, two reads toward the sun light
  the flanks. Thin edges glow around the sun, the blue is deeper overhead. All of it follows
  the strength of the sun: full from luminance 1 (clear day 1.07), a quarter below .7
  (swamp map .72, night .23), so a covered or night sky keeps its cover.
- **Sky, second part** (`native/remaster_fx_sky.hlsl`, entries `FxSkyCover` and `FxSkyCopy`): the game draws its dome into
  a small 8 bit picture and lays that over the screen (`PSCloudCopyMain`). The clouds follow as a box whose program reads the same
  picture; the box ends a few degrees below the horizon, the dome lower still, in a stepped line. Both programs
  now read the picture through one tall filter (33 reads), so the steps go, the rim runs out softly and the two meet
  without an edge. The sun's disc is left as it is. A dither of less than one step hides bands. A warm sun
  spreads a faint glow low over the horizon.
  Tried and dropped: the map's haze over the low sky (dusk and night lost their colour) and a fade at the end of
  the cloud box alone (a new band on maps 3 and 7, because the copied dome goes on below it).
  Cost in the game, map 7, much sky, four turns: 2.49 -> 2.59 ms graphics time, the far ground's map edge included.
- **Rain:** two finer layers behind the first; lines and splashes take part of the light
  of the scene.
- **Lightning:** white at first, then blue, flaring up twice while it fades; a flash with a bright core. The mesh of a bolt has
  no coordinate across it, so its shape cannot change here.

Left original: the two glow programs of particles, the small sky picture itself, the sky
in water reflections, and the wet ground of rain (`PSRain*Main` of surfaces).

Constants c192 to c195, used by no pixel program of the game nor of the remaster (c196
and up belong to the other parts). No own sampler.

**Mist keeps its colour.** Particles that are bluer than red count as mist and keep the map's tint. Since 2026-12-27 green
counts like blue, and the tint is taken before white cuts it off: the turquoise mist of Monhaim Valley had gone cream
(mean of the upper right quarter: DXVK 160/179/175, before 171/177/161, now 158/176/161).

## 3. Host

`native/remaster_fx.h` (class; `remaster_effects.h` is the older name of the pass
settings) and `native/on12_spatial_hook_effects.h` (feature). Switch:
`on12-effects.private.command`, 0 off, 1 light (no extra texture reads), 2 full; sequence
key `effects_sequence`. Programs: `on12-effects-programs.private.bin`, the format of the
materials, from `effects.bin`. Unknown shader pair or damaged file: original.

The class reads the camera (vertex c12 to c15) and the light (pixel c5 to c8) once per
frame at the first particle, and the size of one picture in the texture (vertex c40, c41)
per particle draw. If the game magnifies a particle without a filter (point), the full
level filters it and puts the game's state back; `effects_pointed` counts these draws.

## 4. Build and test

    python tools/remaster/effects.py build --archive <Gfx.bba> --output work/effects/build-01
    python tools/remaster/test_effects.py
    python tools/remaster/effects_fixture.py --archive <Gfx.bba> --runtime <On12 folder> --output work/effects/fixture-01

`effects.bin` and the fixture folder contain programs of the game: private, never commit
or ship them.

The fixture draws under a clear warm day, where the change must be plain (more than 8 of 255), and
smoke and sky once more under weak blue light, where they must stay close to the map's own mood
(at most 12): the correction for swamp haze and night of 2026-12-25 is meant to be weak there.

## 5. Measured (2026-12-24, 1920x1080, upscaling quality, one PC)

| | Result |
|---|---|
| Seen in the game (save 69) | chimney smoke, torches and forge fire, clouds from three sides, rain, the red sky of the volcano weather |
| Only in the fixture | lightning (three programs), splashes and rings of rain |
| Lightning hunt, 2026-12-25 | not seen: four runs of save 69 (`weather.set(weather.rainy, ..)` with and without the map script's own `weather.update`, `GFX.EnvSetBlend` with the id of `Rain`), every jump in brightness was a message of the game |
| Game, both processes, full look | GPU +0.03 ms with much sky (error 0.02), +0.01 to +0.03 ms with smoke; within the noise |
| Game thread, full look | no difference above the noise (light: -0.04 +- 0.05 ms) |
| Fixture, one full picture | sky 0.04 -> 0.10 ms, particle 0.014 -> 0.041 ms, rain 0.007 -> 0.019 ms |
| Fixture, two near fires of a burning house, 120 flames, RX 9070 XT | original 0.14 ms, light 0.28 ms, full 0.35 ms |
| Fixture, game thread | 0.24 us per replaced draw, 20 to 95 draws in a picture: about 0.02 ms |

### The raster of the render pixels in near fire (2026-12-25, fixed)

Near fire showed rows of dots, one render pixel wide, with upscaling and a camera that stands.

| Question | Answer from recorded frames (save 69, burning house, 1280x720 to 1920x1080) |
|---|---|
| Is the fire in the mask? | yes, in every one of 68 frames (0.5 or 1.0). The test value 0 also gives 1.0, so mask 0 was never tried |
| `particle_snapshot_discards` | harmless: ground decals come before the objects, the first opaque object discards that snapshot, all particles come after it |
| Is the game's picture dotted? | no, a plain enlargement of it is smooth |
| Where do the dots come from? | mainly the still view (`on12_fsr_still.hlsl`): it limits the old picture to the colours around the *nearest* render pixel, and that limit jumps from one render pixel to the next. FSR 4.1 adds a raster of its own where fire has no past |

That is why neither the strength of the mask nor showing the current picture helped: the limit comes after both.
Now the colours are weighted around the exact place, and marked pixels that really change show the current picture.

Steps between neighbouring pixels at the border of a render pixel, compared with those inside (1.0 = no raster; two fires):

| | before | after | plain enlargement |
|---|---|---|---|
| FSR 4.1.2 | 1.34, 1.36 | 1.05, 1.07 | 1.02, 1.01 |

A second run with the fix in the game (another moment of the fire, blocks at the rim of the flames, 310 samples):
the old shader gives 1.16 on these frames, the new one 1.03, the game itself 1.04; with a moving camera, 1.04 in the game.
Change from frame to frame beside particles stays the same at the house (3.74 before, 3.72 after, of 255) and grows
slightly at a small camp fire (1.27 to 1.32). Not checked for this fix: volcano, native resolution, FSR 2 and 3 in the game.

Pixels without particles nearby are identical to before. `on12_fsr_still_fixture` checks this raster (before 1.28, now 1.01).

Not checked: flicker in numbers, 1440p in the game, other GPUs, a battle with many
explosions, night, other maps. The light level does not change clouds as much as the full
one: it has no heads and valleys.
