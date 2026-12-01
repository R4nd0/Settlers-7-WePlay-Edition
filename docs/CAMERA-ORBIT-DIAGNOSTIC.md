# Original-camera orbit diagnostic

This is a laboratory tool for obtaining a useful sun-facing view for material
comparisons. It is not a launcher feature or production capability. It supports
only the exact original Ubisoft History executable SHA256
`4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f`.
There is no Steam/Gold inference and no actual-game activation evidence yet.

Original sources explain why an instantaneous rotation key can have no effect:
`CamRotateCW`/`CamRotateCCW` are polled held actions, mapped to End/Delete. No
discrete rotation event alias was found. The original “Direct camera control”
option also eases horizontal orientation toward zero by 10 percent per update
outside middle-button rotation. After 60 updates only about 0.18 percent of the
angle remains. Disabling that option does not supply a missing held input.

The original GUI camera setters provide a better diagnostic boundary. Their
native calls were established from exact original registration initializers,
Lua number conversion, vector construction and setter bodies. The component
does not call Lua or emit Windows input.

| Original API | Registered callback RVA | Native callsite RVA | Native target RVA |
| --- | --- | --- | --- |
| `GUI.SetCamPos` | `0x45e4d0` | `0x45e55a` | `0x1e0f20` |
| `GUI.SetCamLookAt` | `0x45e7f0` | `0x45e87a` | `0x1e1010` |

Both native calls use the demonstrated x86 thiscall shape: camera in ECX, one
stack pointer to three float coordinates, callee `ret 4`; the caller ignores
the return. The position method writes the same `camera+0x28` fields read by
the original getter. Look-at writes `camera+0x34`, builds direction/right/up
from the actual position and target, and invokes the original renderer camera
refresh. That refresh builds its view matrix and derived direction vectors.
The diagnostic never writes shader matrices or warps a rendered image.

`native/camera_orbit_diagnostic.h/.cpp` replaces only those two exact E8
callsites, after the original mode gate and Lua conversion. Full original
setter/callback/refresh code hashes, relocations, registrations, source names,
object chain, return addresses and owner thread are checked. Initialization
holds the exact executable file read-only and pins the integrating module for
process lifetime. The host must admit the owned test copy and initialize before
any GUI callback can run; this is not a hot-attach or generic process injector.

The position callback always forwards the original vector, then stores an owned
12-byte copy. A matching look-at callback requires correct order, camera,
completed-frame serial and current position readback. It orbits the copied eye
135 degrees around that update's original target, preserving both heights,
range and pitch. It calls original position with the rotated copy, then original
look-at with the untouched caller target. The original engine computes view,
projection consumers, culling and picking. Final same-frame shader correlation
still needs actual-game proof. Caller argument memory is never modified or
retained as a borrowed pointer.

The internal API is deliberately narrow:

| API | Host contract |
| --- | --- |
| `Initialize(observe)` | OBSERVE only; exact Ubi profile; pre-entry installation. |
| `Request(Config*)` | Copy a 16-byte `size/version/enabled/max_frames` command. Fixed 135-degree angle; 1–600 frames. No coordinate, function, speed or PID selector. |
| `FrameBoundary(owner_tid, completed_present, world_ready)` | Once at the **end** of each owned Present, after its capture. It applies pending control to the next original update and clears an unpaired position. |
| `ReadStats` | Read actual callback-thread evidence, original/actual pose copies, requested/enabled/applied/verified flags and applied/restored native-frame labels. Busy reports return unavailable. |
| `Shutdown` | Stop further transforms. Unpatch only after original-pair restoration, with no active callback and the correct owner. A false result never means a clean restoration. |

World unavailability, source mismatch, foreign threads, nonfinite data, bad order
and contention preserve the original callbacks. Frame expiry and explicit off
stop transformations. They acknowledge restoration only after a verified
unmodified original pair. Shutdown first requests passthrough even when it
cannot yet uninstall. If the old world is no longer alive, it makes no forced
setter call through a stale object: `shutdown_blocked` and an un-restored pose
remain visible, and the pinned passthrough code stays mapped. The host must
request off and receive the original-pair acknowledgement before Save/exit.

Diagnostics preserve the original calls' post-call LastError and x87/SSE state.
Potential mutation is marked before invoking either original setter; an original
C++ exception propagates and cannot become a falsely verified/restored pose.
Nonblocking controls and reports avoid lock inversion through original engine
callbacks; a missed boundary invalidates the pending epoch.

The normal object compiles x86 `/W4 /WX /fp:strict`. Its separate authored CPU
fixture executes mapped E8 callsites with the same single-pointer `ret 4`
shape. It checks copied arguments/canaries, normal and large-world pitch/range,
pair order/frame/object/thread/source/world transitions, nonfinite input, frame
expiry, off acknowledgement, exceptions, reentrant/busy reports, partial-install
rollback and exact uninstall bytes. It never executes original S7 code or opens
a game/GPU. Eight exact original code/relocation guards also passed offline
checks at two simulated image bases, with no original code execution.

Private evidence:

- `work/camera-rotation-20261125/proof.private.json`
- `work/camera-rotation-20261125/component-profile-check.private.json`
- `work/camera-orbit-build-20261125-06`

Actual initialization, passive source/thread/pair observation, bounded orbit,
same-frame GUI/shader pose agreement and off/uninstall remain required before
using its view as actual material comparison evidence.
