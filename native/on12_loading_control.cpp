#include "pch.h"
#include "on12_buffer_stock.h"
#include "on12_loading_control.h"
#include "on12_loading_switches.h"
#include "on12_pipeline_store.h"

extern "C" DWORD WINAPI WePlayOn12Loading(void* opaque) {
    using namespace On12Loading; Packet p; SIZE_T bytes = 0; const auto self = GetCurrentProcess();
    if (!opaque || !ReadProcessMemory(self, opaque, &p, sizeof(p), &bytes) || bytes != sizeof(p) || p.size != sizeof(p) || p.version != 1 || p.set > 1 || (p.flags & ~All) || p.path[259]) return 1;
    auto& store = On12PipelineStore::Known();
    if (p.set) { On12BufferStock::Enabled = (p.flags & Buffers) != 0; KeepUploads = (p.flags & Uploads) != 0; SkipFreshReads = (p.flags & FreshLocks) != 0; store.enabled = (p.flags & Pipelines) != 0; }
    if (p.path[0]) store.Open(p.path);
    const auto b = On12BufferStock::Report(); p.heaps = b.heaps; p.clean = b.clean; p.placed = b.placed; p.live = b.taken; p.missed = b.missed; p.cleared = b.cleared; p.buffer_failures = b.failed; p.fresh_locks = FreshLockCount;
    const auto s = store.Report(); p.loaded = s.loaded; p.ready = s.ready; p.served = s.served; p.waited = s.waited; p.fresh = s.fresh; p.failed = s.failed; p.dropped = s.dropped; p.saved = s.saved; p.ahead_us = s.ahead_us; p.own_us = s.own_us; p.waited_us = s.waited_us;
    p.flags = (On12BufferStock::Enabled ? Buffers : 0u) | (KeepUploads ? Uploads : 0u) | (SkipFreshReads ? FreshLocks : 0u) | (store.enabled ? Pipelines : 0u);
    return WriteProcessMemory(self, opaque, &p, sizeof(p), &bytes) && bytes == sizeof(p) ? 0u : 1u;
}
