#pragma once
#include <cstdint>
// Switches and counters of the runtime's loading aids. The scene host names
// the file of known pipelines; without a call the pipeline store stays closed.
namespace On12Loading {
enum : std::uint32_t { Buffers = 1, Uploads = 2, FreshLocks = 4, Pipelines = 8, All = 15 };
#pragma pack(push, 1)
struct Packet {
    std::uint32_t size, version, set, flags; // set: 1 = take flags over
    wchar_t path[260];                       // empty: leave the store as it is
    std::uint32_t heaps, clean, placed, live, missed, cleared, buffer_failures, fresh_locks;
    std::uint32_t loaded, ready, served, waited, fresh, failed, dropped, saved;
    std::uint64_t ahead_us, own_us, waited_us;
};
#pragma pack(pop)
}
