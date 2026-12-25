# On12: the reactive mask, motion vectors and what they cost

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md). Condensed from the studies of 2026-12-01 to 12-25, including the one about
> static blends; the full text is in the history of git.

FSR keeps a history per pixel. It needs to know how a pixel moved, and where the history is worth nothing: the *reactive mask*.
All figures: RX 9070 XT, 1920x1080. Flicker = share of pixels that change by more than 8 of 255 between frames.

## 1. The mask

| What | In the mask | Why |
|---|---|---|
| Smoke, fire, spray | difference of the picture before and after them, x4, times .5 | one pass instead of about 386 repeated draws (13.5 ms) |
| Water | not at all in the shipped mode; else a constant .25 | shore flicker 23 to 14.7 % |
| Terrain layers, roads, building decals (role `StaticBlend`) | nothing | they move exactly with the ground below; at a bridge fence flicker fell from 21 to 7 % |
| Trees and fences | nothing of their own | they only inherited the mark of the ground behind them |
| Sky | nothing; moved as a direction at infinity | ridges against the sky: 48 to 53 % down to .7 to .8 % |

Two traps that cost time:

- `Particle.SoftParticleShader` gives NaN, infinity and very bright glow. Colour that is not finite counts as the particle scale, never as 1.
- The picture "before" must be taken after the last opaque draw. Taken at the first blended one (a ground decal) it marked 45 to 76 % of some views as particles.
  An opaque draw into the scene now discards an earlier copy.

## 2. Motion

- Static things get the camera's motion from depth, in one pass. Vectors per draw for everything cost 12 ms, this about 1.
- Leaves in the wind have vectors of their own (bits 512 and 1024, 16 to 20 draws). Without them the upscaler smears crowns.
- Turning machines: bit 4096, [REMASTER-PARTICLES.md](REMASTER-PARTICLES.md). People have none: 2 ms and no visible gain.

Camera motion mode, `on12-camera-motion.private.command`:

| Bit | Meaning | | Bit | Meaning |
|---:|---|---|---:|---|
| 1 | no vectors for static draws | | 128 | no draws for blended tree cards |
| 2 | motion from depth and camera | | 256 | no water in the mask |
| 4 | people from the camera too | | 512 | vectors for wind programs |
| 16 | difference mask for particles | | 1024 | ... leaf cards only |
| 32 | vectors for people that moved | | 2048 | sky as a direction |
| 64 | cache of device state | | 4096 | vectors for turning machines |

Shipped: 2519 (off, subtle), 4055 (full, with leaves); with frame generation 6615 and 8151.

## 3. Cost

| State | Frame time |
|---|---:|
| Before, vectors per draw | +137 % |
| Mode 471 | +6.1 to 6.8 % |
| 2519 (with sky) | about +6 % |
| 4055 (with leaves) | +8.5 to 13 % without the remaster |

With the remaster at Full (2026-12-25) leaves cost 1 to 2 % GPU and nothing measurable on the processor, and near crowns match the current
picture better (.82 and .84 against .78 and .79). Therefore Full uses them. The upscaler itself is not what costs: 4.1 and 3.1 were equal in frame time.

`DrawPrimitiveUP` resets stream 0; whoever draws with it must put the stream back.

## 4. Left as it is

- Shadows of trees wobble in the wind: real movement.
- What moves in leaves and waves cannot be told from flicker by this measure; it overstates both.
- After the mask was corrected, single edge pixels alternate at rest. The hold in [ON12-STATIC-VIEW-STABILITY.md](ON12-STATIC-VIEW-STABILITY.md) removes that.
