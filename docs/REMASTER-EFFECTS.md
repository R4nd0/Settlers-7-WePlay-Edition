# Remaster effects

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
- **Fire:** heat gives the colour, from dark red to nearly white; the faint rim glows
  orange. Only warm, added pictures; blue and green sparks stay.
- **Sky:** folded noise gives cloud heads and valleys, two reads toward the sun light
  the flanks. Thin edges glow around the sun, the blue is deeper overhead.
- **Rain:** two finer layers behind the first; lines and splashes take part of the light
  of the scene.
- **Lightning:** cooler bolt and glow, a flash with a bright core. The mesh of a bolt has
  no coordinate across it, so its shape cannot change here.

Left original: the two glow programs of particles, the small sky picture itself, the sky
in water reflections, and the wet ground of rain (`PSRain*Main` of surfaces).

Constants c200 to c205, used by no program of the game nor of the remaster (c208 and up
belong to foliage, materials and water). No own sampler.

## 3. Host

`native/remaster_fx.h` (class; `remaster_effects.h` is the older name of the pass
settings) and `native/on12_spatial_hook_effects.h` (feature). Switch:
`on12-effects.private.command`, 0 off, 1 light (no extra texture reads), 2 full; sequence
key `effects_sequence`. Programs: `on12-effects-programs.private.bin`, the format of the
materials, from `effects.bin`. Unknown shader pair or damaged file: original.

The class reads the camera (vertex c12 to c15) and the light (pixel c5 to c8) once per
frame at the first particle, and the size of one picture in the texture (vertex c40, c41)
per particle draw.

## 4. Build and test

    python tools/remaster/effects.py build --archive <Gfx.bba> --output work/effects/build-01
    python tools/remaster/test_effects.py
    python tools/remaster/effects_fixture.py --archive <Gfx.bba> --runtime <On12 folder> --output work/effects/fixture-01

`effects.bin` and the fixture folder contain programs of the game: private, never commit
or ship them.
