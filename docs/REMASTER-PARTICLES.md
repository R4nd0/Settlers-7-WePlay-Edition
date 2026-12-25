# Moving things and particles

> **Status: current**, 2026-12-26; the findings about leaves were revised, see section 1. Part of the [remaster documentation](REMASTER.md).

What moves by itself, and smoke, dust and mist. One switch came out of it: motion vectors for the
turning machines of buildings (Subtle and Full with frame generation). All other classes stay as they are, with the
reason below, except leaves: Full gives them vectors since 2026-12-25 ([why](ON12-REACTIVE-GRADING-TAA-COST.md)).

## 1. Moving things, class by class

FSR and frame generation get camera motion for every pixel (`camera_motion_mode` 2519).
What moves by itself has no vector. Vectors for all skinned draws exist (2515), as do
those for leaf cards (4055).

**Measure.** Window capture also records the generated frames; they alternate with the
real ones. For every 24 pixel block that moves, optical flow finds where the generated
frame shows it between its two real neighbours. *Error* is the distance from the exact
middle, relative to the right step: 0 is right, 1 means the generated frame repeats a
neighbour. With frame generation off the shown picture is compared with the spatial
reference of the same frame. Modes alternate in short pairs at the same place, because
machines stop and people walk away. All captures: Forest Realm, 1920x1080, FSR quality.

| Class | Error now | With vectors | Cost of the vectors | Decision |
|---|---:|---:|---:|---|
| Turning machines (windmill) | 0.38 (0.31-0.44, 5 captures) | 0.15 (0.14-0.16) | 0.1-0.2 ms | own switch, bit 4096 |
| Working and walking people | 0.23 (6 captures) | 0.23 (8 captures) | about 2 ms | left alone, no gain |
| Leaves in the wind, camera still | 0.11 | 0.11 | 0.15-0.25 ms | left alone, no fault above the noise |
| Leaves, camera moving | 0.15 | 0.17 | 0.15-0.25 ms | left alone |
| Fire, smoke, mist | 0.09-0.10 | none exist | - | left alone, no fault |
| Distant tree billboards, camera moving | 0.08 | none exist | - | left alone, no fault |

What the windmill looks like: without vectors the spars fray and split in every
generated frame. With them they stay whole.

People do not gain because their limbs change shape more than they shift, and the blocks
are as large as a person. The remaining 0.23 is not proven to be visible or invisible.

With frame generation off:

- Leaves follow the true movement to 80 % in the forest and 73 % in the town, with
  vectors 84 % and 81 %. The movement is about a quarter of a pixel per frame.
- People follow to 89 %, with vectors to 90 %.
- Particles differ from the reference no more than their surroundings (2.9 against 3.0
  grey levels, detail kept 83 against 82 %). The difference mask does its work.

## 2. Vectors for machines only

Bit 12 (4096) of the camera motion mode, to be used with 2519: **6615**. A skinned draw
counts as a machine with at most 12 bones and at least 100 vertices. In the survey people
had 19 bones and more, flags 32 vertices. Of those draws only the short bone set is read
and hashed. The full pose is read and sent only when it differs from the frame before.

| View | Machine draws checked | Moving | Check | Motion pass (0.01 ms before) | Pose upload |
|---|---:|---:|---:|---:|---:|
| Windmill, near | 42 | 6-7 | 0.013 ms | 0.10-0.15 ms | 0.04-0.06 ms |
| Farms | 107 | 3 | 0.04 ms | 0.07-0.11 ms | 0.04-0.07 ms |
| Town | 64 | 2-6 | 0.017 ms | 0.03-0.10 ms | 0.01-0.06 ms |

Counters: `machine_checked`, `machine_moving`, `machine_ticks`. A bone set sent in several
parts counts as "not a machine", so a mistake falls back to today's behaviour. The first
frame of a movement has no previous pose and uses camera motion.

**Ten minutes in the game** (all materials, water and passes of wave 3, frame generation
on, mode 6615, camera moving between five views): no host, material, water or mask failure,
one frame generation reset, at switching on, and no frame without generation. 44.7 real
frames per second at a cap of 45. Memory of the game 1566 to 1663 MiB. All 6057 turn
checksums equal two earlier runs without the switch, and 630 of them a run without any effect.

## 3. Smoke, dust and mist: nothing to soften

The plan expected hard edges in ground and houses. The game does not have them: all
world particles go through its own soft particle program. It already fades them by the
depth difference and gives smoke and mist the light of sky and sun.

| Fade of the game | What | Light of the scene |
|---:|---|---|
| 6 and 30 cm | flames, sparks, torches | no |
| 6 and 30 cm | their smoke | yes |
| 60-100 cm | spray and splashes | yes |
| 1500 cm | mist | yes |

Commit 97a732c holds an own program with a fade eight times as long, at most 250 cm, for
lit particles. It worked (190 draws per frame at most, no failure, 0.05 ms) and showed nothing:

- A marker program painted every pixel that loses at least an eighth of full opacity.
  28 places in two saves had none.
- With the world paused, pictures with and without it are the same at eight close views of
  fires and of the mist forest: 0.02-0.08 grey levels on average, nothing to be seen.

By the rule "visible at normal zoom or no-go" it was taken out again in the next commit.

**The dust rectangle** (seen on 2026-12-01) no longer
occurs. The mask then redrew each particle draw (mode without bit 16). Switched back to
that method, the ground patches under houses and yards write a solid 1 with straight
edges, 6.9 % of the farm view. So it was most likely the ground of the building site and
not its dust. The shipped difference mask leaves the same patches at 0. None of
the 38 masks recorded with it holds a filled rectangle.

## 4. Not proven

- The leaf shading of V1 was not part of the ten minutes.
- Dust of a building site and of battles did not occur in the two saves.
- Other machines than the windmill were counted, not looked at.
- Players' eyes: all judgements come from captures of one map at 1080p.
- The cost figures are the host's timers added up; no frame time comparison was made.
