#pragma once
// Guard for a crash of the original game (docs/WEPLAY-AIS.md, "A rare crash of the game itself").
//
// A transport order (ELLog::CRequestTask) may take a house or a workplace that another order has
// reserved. The game then resets the other order, and a reset deletes all its sub-orders. It only
// compares priorities before; it does not check whether the other order is a parent of the one that
// asks. In that case the asking order is deleted while its own update still runs, and the update
// continues with freed memory (Gold: call at 0x94a145).
//
// The functions that take a reservation call a comparison first. These calls now also refuse a
// parent of the asking order, which then tries again later, as after any other refusal. The check
// reads only the parent pointers of the orders, which are part of the synchronised game state, and
// changes nothing in a game that does not take from a parent.
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace RequestTaskGuard {
enum class Edition { Gold, UbisoftHistory, SteamHistory };
// How a call passes the order to take from and the asking order, and the answer that refuses.
enum class Call {
    GoldPriority,     // eax, ecx: 0 refuses
    GoldSameRoot,     // eax, edi: 1 refuses
    HistoryPriority,  // edx, ecx: 0 refuses
    HistorySameRoot,  // ecx, edx: 1 refuses
};
constexpr unsigned ParentOffset = 0x38, IdOffset = 0x08;
constexpr int MaxDepth = 64;

struct CallSite { uintptr_t rva; uintptr_t target; Call call; };
struct Sites { const CallSite* rows; unsigned count; };

constexpr CallSite GoldSites[] = {
    {0x51f159, 0x51efd0, Call::GoldSameRoot},  // house, order for goods
    {0x51f476, 0x507d90, Call::GoldPriority},  // workplace, order for goods
    {0x51f84c, 0x507d90, Call::GoldPriority},  // building, order for a production
    {0x51fb17, 0x507d90, Call::GoldPriority},  // workplace, order for a production
};
constexpr CallSite UbisoftSites[] = {
    {0x3945fc, 0x394450, Call::HistorySameRoot},
    {0x394947, 0x37f6e0, Call::HistoryPriority},
    {0x394d0b, 0x37f6e0, Call::HistoryPriority},
    {0x395039, 0x37f6e0, Call::HistoryPriority},
    {0x395059, 0x37f6e0, Call::HistoryPriority},
};
// The same code 0x230 bytes earlier.
constexpr CallSite SteamSites[] = {
    {0x3943cc, 0x394220, Call::HistorySameRoot},
    {0x394717, 0x37f4b0, Call::HistoryPriority},
    {0x394adb, 0x37f4b0, Call::HistoryPriority},
    {0x394e09, 0x37f4b0, Call::HistoryPriority},
    {0x394e29, 0x37f4b0, Call::HistoryPriority},
};

inline Sites SitesOf(Edition edition) {
    if (edition == Edition::Gold) return {GoldSites, _countof(GoldSites)};
    if (edition == Edition::UbisoftHistory) return {UbisoftSites, _countof(UbisoftSites)};
    return {SteamSites, _countof(SteamSites)};
}

using Notify = void (*)(uint32_t from, uint32_t asking);
inline Notify notify = nullptr;
inline uintptr_t priorityBelow = 0, sameRoot = 0;

inline bool IsParent(const unsigned char* from, const unsigned char* asking) {
    const auto* order = asking;
    for (int depth = 0; depth < MaxDepth && order; ++depth) {
        order = *reinterpret_cast<const unsigned char* const*>(order + ParentOffset);
        if (order && order == from) return true;
    }
    return false;
}

inline int __cdecl RefuseParent(const unsigned char* from, const unsigned char* asking) {
#ifdef S7_REQUEST_TASK_GUARD_OBSERVE
    // Lab: shows that the hooked comparisons run at all; reported as "from 0", asking = calls so far.
    static uint32_t calls = 0, next = 1;
    if (++calls == next) { next *= 4; if (notify) notify(0, calls); }
#endif
    if (!IsParent(from, asking)) return 0;
    if (notify) notify(*reinterpret_cast<const uint32_t*>(from + IdOffset),
                       *reinterpret_cast<const uint32_t*>(asking + IdOffset));
#ifdef S7_REQUEST_TASK_GUARD_OBSERVE  // lab: report only, to prove what precedes the crash
    return 0;
#else
    return 1;
#endif
}

// The game's compiler chose the registers, so every register except eax is kept.
#define S7_REQUEST_TASK_HOOK(name, from, asking, original, refusal) \
    inline __declspec(naked) void name() {                          \
        __asm pushad                                                \
        __asm push asking                                           \
        __asm push from                                             \
        __asm call RefuseParent                                     \
        __asm add esp, 8                                            \
        __asm test eax, eax                                         \
        __asm popad                                                 \
        __asm jne refuse                                            \
        __asm jmp dword ptr [original]                              \
        __asm refuse:                                               \
        __asm mov eax, refusal                                      \
        __asm ret                                                   \
    }
S7_REQUEST_TASK_HOOK(GoldPriorityHook, eax, ecx, priorityBelow, 0)
S7_REQUEST_TASK_HOOK(GoldSameRootHook, eax, edi, sameRoot, 1)
S7_REQUEST_TASK_HOOK(HistoryPriorityHook, edx, ecx, priorityBelow, 0)
S7_REQUEST_TASK_HOOK(HistorySameRootHook, ecx, edx, sameRoot, 1)
#undef S7_REQUEST_TASK_HOOK

inline uintptr_t HookOf(Call call) {
    switch (call) {
        case Call::GoldPriority: return reinterpret_cast<uintptr_t>(&GoldPriorityHook);
        case Call::GoldSameRoot: return reinterpret_cast<uintptr_t>(&GoldSameRootHook);
        case Call::HistoryPriority: return reinterpret_cast<uintptr_t>(&HistoryPriorityHook);
        default: return reinterpret_cast<uintptr_t>(&HistorySameRootHook);
    }
}

inline bool IsCallTo(uintptr_t site, uintptr_t target) {
    const auto* code = reinterpret_cast<const unsigned char*>(site);
    int32_t distance = 0;
    memcpy(&distance, code + 1, sizeof(distance));
    return code[0] == 0xe8 && site + 5 + distance == target;
}

// Changes nothing unless every call site of the edition is exactly as expected.
inline bool Install(Edition edition, uintptr_t base) {
    const Sites sites = SitesOf(edition);
    for (unsigned i = 0; i < sites.count; ++i)
        if (!IsCallTo(base + sites.rows[i].rva, base + sites.rows[i].target)) return false;
    for (unsigned i = 0; i < sites.count; ++i) {
        const auto& site = sites.rows[i];
        const bool root = site.call == Call::GoldSameRoot || site.call == Call::HistorySameRoot;
        (root ? sameRoot : priorityBelow) = base + site.target;
        const auto distance = static_cast<int32_t>(HookOf(site.call) - (base + site.rva + 5));
        auto* operand = reinterpret_cast<unsigned char*>(base + site.rva + 1);
        DWORD previous = 0;
        if (!VirtualProtect(operand, sizeof(distance), PAGE_EXECUTE_READWRITE, &previous)) return false;
        memcpy(operand, &distance, sizeof(distance));
        VirtualProtect(operand, sizeof(distance), previous, &previous);
        FlushInstructionCache(GetCurrentProcess(), operand, sizeof(distance));
    }
    return true;
}
}  // namespace RequestTaskGuard
