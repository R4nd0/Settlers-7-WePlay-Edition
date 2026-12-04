#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <array>
#include <cstdint>

namespace CameraOrbitDiagnostic {
struct Vector {float x=0,y=0,z=0;};
static_assert(sizeof(Vector)==12,"Original setter vector ABI changed");
struct Config {DWORD size=sizeof(Config),version=1,enabled=0,max_frames=120;};
static_assert(sizeof(Config)==16,"Diagnostic camera command ABI changed");
struct Stats {
    DWORD size=sizeof(Stats),version=1,initialized=0,installed=0,observe=0;
    DWORD requested=0,enabled=0,applied_pose=0,pending=0,world_ready=0,owner_thread=0;
    DWORD last_failure=0,source_rejections=0,order_rejections=0,foreign_rejections=0;
    DWORD shutdown_requested=0,shutdown_blocked=0,pose_verified=0;
    DWORD last_position_thread=0,last_look_thread=0;
    std::uint64_t completed_frame=0,expiry_frame=0,position_calls=0,look_calls=0,pairs=0;
    std::uint64_t applications=0,restorations=0,last_applied_frame=0,last_restored_frame=0;
    std::uint64_t observed_position_calls=0,observed_look_calls=0;
    Vector original_position{},original_look{},actual_position{},actual_look{};
};

// Ubi History4ef516 only, exact original callsites/code/registrations. The host
// must have admitted its owned test process and pinned EXE/DXVK/module build.
// Install PREENTRY while no original GUI callback can execute. Diagnostic
// OBSERVE is mandatory. The DLL is pinned for process lifetime; no unload race.
bool Initialize(bool observe) noexcept;
// Copies only a bounded fixed135-degree request; no coordinates, PID, function,
// speed or projection selector. Apply is deferred to FrameBoundary.
// Returns false if a callback is busy/reentrant; the host may retry its queue.
bool Request(const Config* config) noexcept;
// Once AFTER owned frame capture/Present: serial is that completed native
// Present count. Establish the actual GUI/render owner, clear an unpaired Pos,
// apply queued control for the NEXT original update. world_ready is host proof.
void FrameBoundary(DWORD owner_thread,std::uint64_t completed_present,bool world_ready) noexcept;
bool ReadStats(Stats* output) noexcept;
// Queue off and observe a restored original pair before shutdown. Refuses an
// active pose/callback or foreign owner; then restores BOTH exact original E8s.
// A false result never authorizes module unload or a clean-restore claim.
bool Shutdown() noexcept;

#ifdef S7_CAMERA_ORBIT_FIXTURE
using Setter=void (__thiscall*)(void*,const Vector*);
struct FixtureBindings {
    void* camera=nullptr;Setter position=nullptr,look=nullptr;
    unsigned char* position_call=nullptr;unsigned char* look_call=nullptr;
};
// Authored mapped-callsite/thiscall CPU stand-ins only; not present in normal
// production object code. Uses the same install, pairing and rollback logic.
bool FixtureInitialize(const FixtureBindings& bindings) noexcept;
bool FixtureSourceAvailable(bool available) noexcept;
#endif
}
