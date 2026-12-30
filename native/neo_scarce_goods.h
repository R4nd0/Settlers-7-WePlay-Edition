#pragma once
// Who gets a scarce good? The original gives it to the request that happens to
// ask next. Here a request whose job lacks other goods as well steps back while
// a request of the same player for the same good would make its job more
// complete. After 3000 turns it no longer steps back. A priority set by hand
// decides first. Reads the world only: no random numbers, no clock but the turn.
// One text for every edition; the layout names what differs (docs/LOGISTICS-REFERENCE.md).
#include <cstdint>

namespace neo_scarce_goods {
struct Layout {
    uintptr_t logic, replay;   // globals: logic world, replay manager
    uintptr_t request;         // table of functions of a request for a good
    uint32_t table;            // list of all requests and jobs in the task system
    uint32_t good;             // request: type of good
    uint32_t goods;            // job: list of its requests
    uint32_t kind;             // job: what it belongs to (Workyard, Site, ...)
};
constexpr Layout Gold(uintptr_t image) {
    return {image + 0xcf8354, image + 0xcf83f0, image + 0xb4c684, 0x164c, 0x4c, 0x40, 0x4c};
}
constexpr Layout Ubisoft(uintptr_t image) {
    return {image + 0xfa5220, image + 0xfa5200, image + 0xd48a68, 0x1134, 0x48, 0x3c, 0x48};
}
constexpr Layout Steam(uintptr_t image) {
    return {image + 0xfa2314, image + 0xfa22e8, image + 0xd46f90, 0x1134, 0x48, 0x3c, 0x48};
}
constexpr uint32_t Patience = 3000;  // turns
constexpr uint32_t Workyard = 0xd, Site = 0xf;
enum class Among : uint32_t { All, SameKind, Workyards };  // whose requests are compared

inline uint32_t Word(uintptr_t at) { return *reinterpret_cast<const uint32_t*>(at); }
inline bool Waits(uintptr_t request) {
    const auto state = Word(request + 4);
    return state == 0 || state == 4;  // no source, or a workyard was asked to make it
}
inline uint32_t Missing(const Layout& at, uintptr_t request) {  // other goods its job still lacks
    const uintptr_t job = Word(request + 0x38);
    if (!job) return 0;
    const uintptr_t first = Word(job + at.goods), last = Word(job + at.goods + 4);
    if (last < first || last - first > 256) return 0;
    uint32_t missing = 0;
    for (auto entry = first; entry < last; entry += 4) {
        const uintptr_t other = Word(entry);
        if (other && other != request && Word(other) == at.request && Waits(other)) ++missing;
    }
    return missing;
}
inline uint32_t Kind(const Layout& at, uintptr_t request) {
    const uintptr_t job = Word(request + 0x38);
    return job ? Word(job + at.kind) : 0;
}
template<class Intent>  // intent(request): 1 preferred by hand, 0 ordinary, -1 put back by hand
bool StepsBack(const Layout& at, uintptr_t request, Intent intent, Among among = Among::All) {
    if (!Waits(request)) return false;
    const auto kind = Kind(at, request);
    const auto missing = among == Among::Workyards && kind != Workyard ? 0 : Missing(at, request);
    const int own = intent(request);
    if ((!missing && own >= 1) || Word(Word(at.replay) + 0x2c) - Word(request + 0x2c) >= Patience) return false;
    const uintptr_t tasks = Word(Word(Word(at.logic) + 0x14c) + 4);
    const uintptr_t last = Word(tasks + at.table + 4);
    for (uintptr_t entry = Word(tasks + at.table); entry < last; entry += 8) {
        const uintptr_t other = Word(entry + 4);
        if (!Word(entry) || !other || other == request || Word(other) != at.request
            || Word(other + at.good) != Word(request + at.good)
            || (Word(other + 0x34) & 255u) != (Word(request + 0x34) & 255u) || !Waits(other)) continue;
        const int others = intent(other);
        if (others > own) return true;
        if (others == own && missing && Word(other + 0x38) && (among == Among::All || Kind(at, other) == kind) && Missing(at, other) < missing) return true;
    }
    return false;
}
inline void NoSource(uint32_t* result) {  // the original's empty answer
    for (int i = 0; i < 11; ++i) result[i] = 0;
    result[3] = result[4] = 0x7f7fffff;
}
// Gold makes its second choice in our own code (gold_startup.cpp). A mixed room
// sets this; without it Gold chooses as before.
inline bool (__cdecl* chooser)(uintptr_t request) = nullptr;
}
