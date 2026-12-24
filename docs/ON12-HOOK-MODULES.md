# Modules of the On12 host hook

`native/on12_spatial_hook.cpp` is one translation unit. It includes the modules
below in this order; each may use the ones above it, never one below. That keeps
the per-draw code inlinable and the state in plain variables: a module is a file
with clear ownership, not an interface.

| `native/on12_spatial_hook_*.h` | Owns (state) | Functions |
|---|---|---|
| `host` | admitted device, owner thread, frame context, sizes, failure and counters, stop state, cached device state | `Scope`, `Stats`, `CachedTarget/Viewport/Shaders`, `Command` |
| `scene` | scene targets, boundary, saved device functions, extent, game's own AA | `SceneOwn`, `SceneAccess`, `SceneOriginal` |
| `presentation` | presentation policy, limiter, frame copies | `FramePresent`, `CaptureHudless`, `FrameGenerationCommand` |
| `materials` | material table and switch | `MaterialDraw`, `MaterialCommand` |
| `temporal` | jitter links, scene camera, still-camera hold, reject reasons | `PrepareGameTemporal` |
| `reconstruction` | worker connection, device generation, rest hold, scene light | `ReconstructionCommand`, `RestHoldCommand` |
| `remaster` | wanted worker passes | `RemasterCommand`, `RemasterPasses` |
| `motion` | pose probe, lifetimes, bindings, mailbox, automatic motion client, camera motion mode | commands, `ObserveMotionPose`, `NativeMailboxBeforeDraw` |
| `reactive` | mask, source roles, particle snapshots, colour motion, static blend, attribution | `ReactiveBeforeDraw`, `ParticleDiff`, commands |
| `capture` | temporal input probe, capture burst | file captures, only on command |
| `frame` | nothing; the one place that writes across temporal, motion, reactive and capture | `AutomaticCommand`, `AutomaticBeforeDraw`, `NativeBegin/Ui`, `ReleaseAutomatic`, `GameTemporalInput` |
| `device` | state block functions | every replaced scene function, `SceneBeforeDraw`, `DrawHooks` |
| `report` | nothing | `Live` |
| `lifecycle` | nothing | `HookPresent`, `HookReset`, `Stop` |
| `install` | nothing | guards, `Attach`, import hooks |

The `.cpp` keeps the exports and the fixture entry points.

## Rules
- A new variable goes into the module that writes it. A write from another
  module belongs in `frame` or `lifecycle`.
- Direct3D objects are released in `Stop` and before `HookReset`. An object that
  still holds one at exit must not be destroyed by a static destructor (exit
  crash 0xC0000409): keep it behind a reference to `*new`, as `materials`.
- `On12Invalid` takes a fixed number here (`900489`, `901212`, `901762`), not
  `__LINE__`: the live report shows it as `invalid_line`, and lines of several
  files would collide. Give a new place a free number above 902000.
- A new file also goes into `$names` of `on12_spatial_build.ps1` and `SOURCES` of
  `tools/graphics_lab/on12_spatial.py`; the build manifest is checked against both.

## Proof of the split (2026-12-24)
Old and new source were compiled at the same path with the product flags. All
functions, with their relocation targets, are byte-identical (411,207 bytes of
code, and the same for the fixture build). Only their order in the DLL and the
order of independent static initialisers differ.
