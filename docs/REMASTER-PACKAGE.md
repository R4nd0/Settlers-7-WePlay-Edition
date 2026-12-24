# Remaster data on the player's PC

Status 2026-12-24: works in the lab copy. No qualified payload contains it, and
every remaster switch of the host is still off by default.

## 1. What is made where

| File | Made | Size | Contents |
|---|---|---|---|
| `materials.bin` | first On12 start | 44 KB | changed programs of the player's own archive |
| `water.bin` | first On12 start | 26 KB | own programs, SHA-256 of the game's pairs |
| `foliage.bin` | first On12 start | 11 KB | changed programs of the player's own archive |
| `rock.bin`, `grass.bin`, `soil.bin` | when the payload is assembled | 5.3 MB each | own pictures, no game data |
| `water-detail.bin` | when the payload is assembled | 1.3 MB | own picture, no game data |

The four pictures are **not** made on the player's PC. They are calculated with
numpy, which the package does not carry (its Python is the embeddable one,
standard library only), and they are the same for everybody. They hardly
compress: with LZMA 17.3 MB become 15.0 MB, which is about what the installer grows.

## 2. One table

`PARTS` in `tools/remaster/build_data.py` is the only place to add a part:

```python
'foliage.bin': Part('on12-foliage-programs.private.bin', programs('foliage'),
                    ('tools/remaster/foliage.py', 'native/remaster_foliage.hlsl')),
```

name in the cache, name beside the host, what makes it, and the files of this
part alone. `own=True` marks a picture made with the payload. Packaging, cache
key, start and tests follow from the entry. An archive part may use the standard
library and the generator's modules only.

`on12_package.generator()` writes the table as `Generator/remaster.json` for the
launcher. It is pinned by the payload manifest like every other file.

## 3. Start

`on12_pipeline.scene_inputs` runs `build_remaster` beside the motion data, in a
second process: the package's Python with `-I -B`, `d3dcompiler_47.dll` of
Windows, at most 120 s. `Session.prepare` copies what `remaster_files` returns.

- **Key** of a part: path, size and time of `Gfx.bba`, the SHA-256 of every
  Python file of the generator, and of the part's own files. A changed shader
  rebuilds its part, a changed tool or archive rebuilds all.
- **No half files**: the generator writes to a fresh folder; the launcher checks
  SHA-256 and moves each file into place, then writes the state. A file is only
  loaded if key and SHA-256 match the state, so files left there by hand or by
  an older version are ignored. A killed build leaves a folder that the next build removes.
- **Failure**: On12 starts without that part. `LocalData/On12/remaster.json` names
  the reason, without local paths. A final failure (another archive shape, a
  program that does not fit) is not repeated until the key changes. One that may
  pass (compiler or file not there, no memory, out of time) is tried at three starts.
- **Motion data** keeps its strict check: unknown data still ends the On12 start.
- A payload without `Generator/remaster.json` builds and loads nothing.
- `scene_inputs(..., progress=f)`: `f(names)` is called once, from another
  thread, before a build. The launcher does not use it yet.

## 4. Payload additions

Below `Generator/`: `remaster.json`, `data/{rock,grass,soil,water-detail}.bin`,
`native/remaster_{material,water,foliage}.hlsl`, and `tools/remaster/`
`{build_data,materials,water,foliage,assets_inventory,assets_formats}.py`.
Everything else they import was already there (`tools/lan/bba.py`,
`tools/graphics_lab/on12_*`, `recover.py`, `tools/material_shaders`,
`tools/shadow_detail/profile_guard.py`). No new third-party package or program.
`assets_inventory.py` and `assets_formats.py` name Pillow and numpy only inside
functions the generator does not call; a test checks that no module loads them on import.

Assembling a payload now needs numpy on the build PC and takes about 9 s longer.

## 5. Measured

On the development PC, with the package's own Python 3.14.10:

| | Time |
|---|---|
| First start, motion data alone (as before) | 11.5 s |
| First start, motion and remaster data | 11.6 s |
| Remaster data alone after an update (motion data cached) | about 9 s |
| Every later start | 5 ms, plus 0.6 ms to check the files in `prepare` |

The Windows compiler takes about two thirds of the longest part (materials: 63
programs, 6.5 of 10 s under the profiler); reading the archive's directory takes
1.3 s per part. The first start already took more than five seconds without a message.

| Edition | Motion data | Remaster data |
|---|---|---|
| History, Ubisoft | as pinned | identical to the hand-made files |
| History, Steam (same archive as Ubisoft) | as pinned | identical |
| Gold (another archive) | as pinned | identical |

The copies were only read. "Identical" means byte for byte for all three archive
parts; the four pictures are identical too.

In the game (History, 1920x1080, one start of the lab copy with files left there
by hand in an older version): the old files were replaced, all seven parts lay
beside the host, and with the switches on the live report counted
275,360 material, 51,680 water and 19,840 foliage draws, `*_failed` 0, `failure` 0.

## 6. Not proven

- Another PC: a slower processor, an older `d3dcompiler_47.dll`. Another compiler
  version may give other bytes; every program is checked against the original's
  registers and inputs, not against a fixed hash.
- A start through the launcher window, and Gold or the Steam edition in the game.
- An archive changed by another mod. Fixtures cover a damaged archive, a missing
  compiler, a timeout and an interrupted build.
