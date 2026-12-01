# Static blends no longer write the reactive mask (On12 TAA)

## Problem

After the tree-billboard coverage path, near trees and the bridge fence still
flickered. A per-pixel classification of captured bursts showed that 40–50 %
of the flickering edge pixels there were marked *reactive*, which makes FSR
drop temporal history, although only 17–20 % of all edges were reactive.

A read-only attribution in the lab host (`on12-reactive-attribution.private.json`,
shader keys mapped to `Gfx.bba` ShaderLib records) showed who writes the mask:

| Draws per ~70 s | Shader (pixel) | Kind |
|---:|---|---|
| 546,480 | `Terrain.LayerShader` | terrain texture layers |
| 143,034 | `Particle.SoftParticleShader` | particles |
| 129,600 | `Water.RiverColor` | water |
| 42,120 ×2 | `Decal.InnerShader` / `OuterShader` | roads, paths |
| 29,160 | `Entity.DecalShader` | building decals |
| 15,120 each | `Terrain.ParallaxLayerShader`, `Entity.DetailDecal…`, `Entity.Waterfall…` | |

Neither SpeedTree nor the fence's Entity alpha shaders write the mask. Nothing
clears the mask when a later opaque draw covers a pixel, so tree and fence
edges drawn over layered terrain inherited the terrain layers' reactive mark.

(An earlier hypothesis — leaf colour passes drawn with SrcAlpha blending and a
constant alpha of 1 — was tested and rejected: no such draw occurred.)

## Change

`ReactiveSources` gets role `StaticBlend = 4` for blended passes onto static
geometry: `Terrain` `LayerShader`, `ParallaxLayerShader`, `BumpLayerShader`;
`Decal` `InnerShader`, `OuterShader`; `Entity` `DecalShader`,
`DecalInstancingShader`, `DetailDecalShader`, `DetailDecalInstancingShader`.
Their colour moves exactly with the opaque base pass that already wrote the
motion vectors, so they skip only the reactive-mask write. Selection and
frame-validity logic are unchanged. Particles, water and waterfalls stay
reactive. Build the roles with
`on12_reactive_sources --colour-motion --static-blend`; the lab host switches
the behaviour live via `on12-static-blend.private.command` (`s7_measure
--variant static:on|static:off`).

## Measurement, 2026-12-01

Same scene, 1080p native, FSR 4.1, four cores, unfocused (background pacing
patch), static camera, two rounds each, 4-frame bursts. Edge flicker = share
of edge pixels changing by more than 8/255 between frames.

| Region | Flicker off | Flicker on | Reactive edges off → on |
|---|---:|---:|---:|
| Bridge fence | 21.0 / 21.7 % | **7.2 / 7.7 %** | 18–19 % → 5 % |
| Distant trees | 9.8 / 10.5 % | **2.1 / 2.5 %** | 10.6 % → 1.5 % |
| Full frame | 11.1 / 11.5 % | **5.3 / 5.8 %** | 10.7 % → 4.2 % |
| Near trees | 19.1 / 20.2 % | 19.4 / 20.3 % | 17 % → 15 % |

FPS unchanged (on 15.02/15.18, off 14.98/15.15). The temporally averaged
image is about 3 % softer at the fence (edge energy 16.4 vs 17.0; the
per-frame spatial reference itself is 18.0–18.3), the same kind of trade-off
accepted for the billboard coverage path.

Remaining: near-tree "flicker" is unchanged and is mostly real motion, not an
error. With a static camera, the non-reactive flickering pixels there carry
non-zero motion vectors (median 0.47 px, 90th percentile 1.35 px per frame)
while stable pixels carry zero — the SpeedTree wind animation *is* captured
by the motion vectors; the leaves genuinely move. Their remaining reactive
share comes from particles, which correctly stay reactive. The edge-change
metric cannot tell wind animation from aliasing, so it overstates near-tree
"flicker" (`work/tree_motion_check_20261201_claude.private.py`).
