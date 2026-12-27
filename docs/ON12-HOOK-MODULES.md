# Modules of the On12 host hook

> **Status: current**, 2026-12-26. Part of the [remaster documentation](REMASTER.md).

`native/on12_spatial_hook.cpp` is one translation unit. It includes the modules
below in this order; each may use the ones above it, never one below. That keeps
the per-draw code inlinable and the state in plain variables: a module is a file
with clear ownership, not an interface.

| `native/on12_spatial_hook_*.h` | Owns (state) | Functions |
|---|---|---|
| `host` | admitted device, owner thread, frame context, sizes, failure and counters, stop state, cached device state | `Scope`, `Stats`, `CachedTarget/Viewport/Shaders`, `Command` |
| `scene` | scene targets, boundary, saved device functions, extent, game's own AA | `SceneOwn`, `SceneAccess`, `SceneOriginal` |
| `start` | timers of the first frames of a world | `StartScope`, `StartFrame`, `StartReport` |
| `presentation` | presentation policy, limiter, frame copies | `FramePresent`, `CaptureHudless`, `FrameGenerationCommand` |
| `temporal` | jitter links, scene camera, still-camera hold, reject reasons | `PrepareGameTemporal` |
| `reconstruction` | worker connection, device generation, rest hold, scene light | `ReconstructionCommand`, `RestHoldCommand` |
| `motion` | pose probe, lifetimes, bindings, mailbox, automatic motion client, camera motion mode | commands, `ObserveMotionPose`, `NativeMailboxBeforeDraw` |
| `reactive` | mask, source roles, particle snapshots, colour motion, static blend, attribution | `ReactiveBeforeDraw`, `ParticleDiff`, commands |
| `capture` | temporal input probe, capture burst | file captures, only on command |
| `frame` | nothing; the one place that writes across temporal, motion, reactive and capture | `AutomaticCommand`, `AutomaticBeforeDraw`, `NativeBegin/Ui`, `ReleaseAutomatic`, `GameTemporalInput` |
| `features` | the list of features | includes `materials` and `remaster` |
| `materials` | material table and switch | `MaterialFeature` |
| `remaster` | wanted worker passes | `RemasterFeature` |
| `geometry`, `geometry_mesh` | denser rock meshes, their switch, the pool thread work that makes them | `GeometryFeature`, `GeometryDraw` |
| `cover` | share of the scene still seen behind smoke, fog and falls | `CoverFeature::Draw`, `FinishCover` |
| `ui` | side fill of ultrawide screens, goods over carriers in generated frames | `UiFeature`, `WorldMarks` |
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
- dxwrapper writes into freed surface objects while the device goes away, when
  the last reference to a texture was one to its inner surface (this host holds
  such references). It crashed the game while closing on 2026-12-27.
  `on12_wrapper_teardown.h` leaves that one write out in memory after the file
  hash and the bytes around it are checked; the file on disk stays unmodified.
  Fixture: `native/on12_wrapper_teardown_build.ps1` (shows the fault first,
  then none). Live report: `wrapper_teardown` is 1.
- `On12Invalid` takes a fixed number here (`900489`, `901212`, `901762`), not
  `__LINE__`: the live report shows it as `invalid_line`, and lines of several
  files would collide. Give a new place a free number above 902000.
- The build takes every `native/on12_spatial_hook_*.h`. A header of another name
  goes into `$names` of `on12_spatial_build.ps1` and `SOURCES` of
  `tools/graphics_lab/on12_spatial.py`; the build manifest is checked against both.

## Adding a feature
A feature is a switch file, counters and, if needed, a hook around the draws
(terrain, water). It lives in its own `native/on12_spatial_hook_<name>.h`; the
work itself belongs in a header that a fixture can test without the host.

1. Write a struct derived from `On12Graphics::HookFeature` (`on12_hook_feature.h`
   says when each function runs) and hide what is needed.
2. In `on12_spatial_hook_features.h` include the file and add the struct to the list.

```cpp
#pragma once
namespace {
RemasterWater::Water& water=*new RemasterWater::Water;bool water_active=false,water_opened=false;DWORD water_sequence=0,water_enabled=0;
struct WaterFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-water.private.command",packet)||packet.enabled>1||packet.sequence<=water_sequence)return;
        water_sequence=packet.sequence;water_enabled=packet.enabled;water_active=water_enabled&&(water_opened=true);}
    static void Rebind()noexcept{if(water_active)water.Frame();}
    static void Release(IDirect3DDevice9* device)noexcept{if(water_opened)water.Release(device);}
    static void Stop(IDirect3DDevice9* device)noexcept{water_active=false;Release(device);}
    static void Report(std::ostringstream& text){text<<",\"water_sequence\":"<<water_sequence<<",\"water_draws\":"<<water.draws;}
    struct Draw{
        bool replaced=false;
        explicit Draw(IDirect3DDevice9* d)noexcept{if(water_active)Begin(d);}
        ~Draw(){if(replaced){Guard guard;Scope scope;water.End(context->NativeDevice());}}
        void Begin(IDirect3DDevice9* d)noexcept;  // as MaterialDraw::Begin
    };
};
}
```

- `Draw` runs for several thousand draws per frame: test the own switch first,
  inline; no lock, no allocation. `SceneGeometryDraw` and `SceneColourDraw` are
  the two tests that every replacement of a scene draw needs.
- Before the first `Guard` of a draw ask `ForeignTarget()`: a `Guard` costs about
  20 ns (60 ns before 2026-12-25), and about 2,000 draws of a frame go to the depth targets.
- Inside `Draw` and `Command` use `context->NativeDevice()`, in `Guard` and
  `Scope`. Two features must not claim the same shader pair. With the draw cache
  on (as shipped) `CachedShaders` gives the game's own shaders even after a feature
  before has replaced the program; with the cache off that is not tested.
- A feature without a line `FeatureHold` in `on12_spatial_hook_features.h` ends the held exchange with every draw.
  If it changes nothing around a world draw, name it `idle`; if it exchanges only the pixel program and
  its choice depends on the program pair alone, `possible`. The proof belongs into `ON12-HOOK-CPU.md`.
- Every state changed in `Begin` is put back in `End`. Samplers and constants of
  your own are listed in `REMASTER-MATERIALS.md`, section 5; take others.
- Off by default. The sequence key and all counters appear in the live report;
  the bench then needs only `command:<file>:<sequence key>=<n>`, and `<name>_ticks`
  shows up as milliseconds. Add the off value to `SHIPPED` in `bench.py`.
- More pairs of the existing kind (pixel program for a known shader pair) need no
  feature: they go into the material table.

## Proof of the split (2026-12-24)
Old and new source were compiled at the same path with the product flags. All
functions, with their relocation targets, are byte-identical (411,207 bytes of
code, and the same for the fixture build). Only their order in the DLL and the
order of independent static initialisers differ.

## Proof of the feature list (2026-12-24)
`SceneDraw` and `SceneDrawIndexed` compile to the same code as before. The live
report has the same 402 keys; the `rest_hold_*` keys now stand before `material_*`.
The water example above compiled as a third feature. It has not run in the game.
