#pragma once
// Gold bot lab only: native AI plan classes added through the AI class factory.
//
// The factory maps a class name to a class id (vtable +0x14) and creates an
// object from an id (+0x10, which calls the stored creator's vtable +0x0C);
// +0x18 is a second id-based method. Each lab class name gets its own id.
// Creating it builds an original CPlanUseReward and gives the object a vtable
// copy whose validity method (entry 10) counts its calls, reports them through
// the lab memory channel (KFTEL blocks read by tools/ai-modding/lab_channel.py)
// and returns 0, so the plan never acts.
//
// EAI::CPlanKingfredoNoop proves that the AI creates and evaluates a native
// class. EAI::CPlanKingfredoProbe_<name> plans sit in probe goals with a
// validity threshold: they are evaluated only while the goal's variable is
// above the probe's threshold, so their counts show when and how high an AI
// variable is.
// Not part of any release adapter; saved games would reload them as CPlanUseReward.

#include <windows.h>
#include <cstdio>
#include <cstring>

namespace GoldAiExtensions {
// RVAs in the verified Gold executable (preferred base 0x400000).
constexpr uintptr_t FactoryVtableRva = 0xb266b8;
constexpr uintptr_t CreateByIdRva = 0x24dc0;   // vtable +0x10 (factory, id) -> object
constexpr uintptr_t NameToIdRva = 0x24e00;     // vtable +0x14 (factory, name) -> id
constexpr uintptr_t OtherByIdRva = 0x24d50;    // vtable +0x18 (factory, id)
constexpr uintptr_t UseRewardVtableRva = 0xb5f494;
constexpr unsigned UseRewardEntries = 13;
constexpr unsigned ValidityEntry = 10;
constexpr uintptr_t UseRewardExpected[UseRewardEntries] = {
    0x71e060, 0x71e090, 0x244d0, 0x71e0b0, 0x71e0a0, 0x74e690, 0x74e6b0,
    0x6f4080, 0x74e920, 0x6f4090, 0x71e1f0, 0x71e150, 0x71e160,
};
constexpr char UseRewardName[] = "EAI::CPlanUseReward";
// Lab class names: the noop plan plus any probe name with ProbePrefix, added on
// first lookup. Class id = IdBase + index ('KF' + index), unused by the game.
constexpr char NoopName[] = "EAI::CPlanKingfredoNoop";
constexpr char ProbePrefix[] = "EAI::CPlanKingfredoProbe_";
constexpr unsigned LabClassCount = 64, LabNameSize = 72;
inline char labNames[LabClassCount][LabNameSize] = {};
inline volatile LONG labNameCount = 0;
constexpr uintptr_t IdBase = 0x4b460000;

using FactoryCall = uintptr_t(__stdcall*)(void* factory, uintptr_t argument);

inline FactoryCall originalCreate = nullptr, originalNameToId = nullptr, originalOther = nullptr;
inline uintptr_t useRewardId = 0, useRewardVtable = 0;
// vtable[-1] keeps the original RTTI locator so type queries still work.
inline uintptr_t labTable[UseRewardEntries + 1] = {};
inline volatile LONG evaluations[LabClassCount] = {};
inline volatile LONG reports = 0;
inline char* channel = nullptr;
// Lab objects and their class index (a plan object may be reused, so the map is small and fixed).
constexpr unsigned MaxObjects = 128;
inline uintptr_t objects[MaxObjects] = {};
inline unsigned char objectClass[MaxObjects] = {};
inline volatile LONG objectCount = 0;

// Writes one KFTEL block with a fresh origin into a ring of 32 slots, so the lab
// channel (which reads every three seconds) keeps recent updates.
constexpr unsigned ReportSlots = 32, ReportSlotSize = 128;
inline void Report(const char* text) {
    if (!channel) return;
    const LONG report = InterlockedIncrement(&reports);
    const int length = static_cast<int>(strlen("debug\n") + strlen(text));
    char* slot = channel + (static_cast<unsigned>(report) % ReportSlots) * ReportSlotSize;
    _snprintf_s(slot, ReportSlotSize, _TRUNCATE, "KFTEL|fe%06lx|1|%d|debug\n%s", report & 0xffffff, length, text);
}

// Name lookups run on the AI loading thread; new names are appended in order.
inline int ClassOfName(const char* name) {
    if (!name || (strcmp(name, NoopName) != 0 && strncmp(name, ProbePrefix, sizeof(ProbePrefix) - 1) != 0))
        return -1;
    const LONG count = labNameCount;
    for (LONG i = 0; i < count; ++i)
        if (strcmp(name, labNames[i]) == 0) return static_cast<int>(i);
    if (count >= static_cast<LONG>(LabClassCount) || strlen(name) >= LabNameSize) return -1;
    strcpy_s(labNames[count], LabNameSize, name);
    labNameCount = count + 1;
    return static_cast<int>(count);
}

inline int ClassOfObject(uintptr_t object) {
    const LONG count = objectCount;
    for (LONG i = 0; i < count && i < static_cast<LONG>(MaxObjects); ++i)
        if (objects[i] == object) return objectClass[i];
    return 0;
}

// thiscall float(): ecx = plan object; returns 0.0 in st0, so the plan never acts.
inline float __fastcall LabValidity(void* plan, void*) {
    const int index = ClassOfObject(reinterpret_cast<uintptr_t>(plan));
    const LONG calls = InterlockedIncrement(&evaluations[index]);
    if (calls == 1 || (calls & 31) == 0) {
        char text[ReportSlotSize - 32];
        const unsigned player = plan ? *(static_cast<const unsigned char*>(plan) + 0x14) : 0;
        _snprintf_s(text, sizeof(text), _TRUNCATE, "native %s evaluated %ld (player %u)\n",
                    labNames[index] + 5, calls, player);
        Report(text);
    }
    return 0.0f;
}

// The UseReward id is only known once the factory exists; resolve it on demand.
inline uintptr_t ResolveUseReward(void* factory) {
    if (!useRewardId) useRewardId = originalNameToId(factory, reinterpret_cast<uintptr_t>(UseRewardName));
    return useRewardId;
}

inline uintptr_t Adopt(uintptr_t object, unsigned index) {
    if (object && *reinterpret_cast<uintptr_t*>(object) == useRewardVtable) {
        *reinterpret_cast<uintptr_t*>(object) = reinterpret_cast<uintptr_t>(&labTable[1]);
        const LONG slot = InterlockedIncrement(&objectCount) - 1;
        if (slot < static_cast<LONG>(MaxObjects)) {
            objectClass[slot] = static_cast<unsigned char>(index);
            objects[slot] = object;
        }
        char text[ReportSlotSize - 32];
        _snprintf_s(text, sizeof(text), _TRUNCATE, "native %s created\n", labNames[index] + 5);
        Report(text);
    }
    return object;
}

inline bool IsLabId(uintptr_t id) { return id >= IdBase && id < IdBase + static_cast<uintptr_t>(labNameCount); }

inline uintptr_t __stdcall NameToIdHook(void* factory, uintptr_t name) {
    const int index = ClassOfName(reinterpret_cast<const char*>(name));
    if (index >= 0) return IdBase + index;
    return originalNameToId(factory, name);
}

inline uintptr_t __stdcall CreateHook(void* factory, uintptr_t id) {
    if (!IsLabId(id)) return originalCreate(factory, id);
    return Adopt(originalCreate(factory, ResolveUseReward(factory)), static_cast<unsigned>(id - IdBase));
}

inline uintptr_t __stdcall OtherHook(void* factory, uintptr_t id) {
    if (!IsLabId(id)) return originalOther(factory, id);
    return Adopt(originalOther(factory, ResolveUseReward(factory)), static_cast<unsigned>(id - IdBase));
}

inline bool Patch(uintptr_t* slot, uintptr_t value) {
    DWORD previous = 0;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &previous)) return false;
    *slot = value;
    VirtualProtect(slot, sizeof(*slot), previous, &previous);
    return true;
}

// Runs before the game's static initializers: the factory singleton does not
// exist yet, so the class ids are resolved lazily on first use.
inline bool Install(uintptr_t image) {
    auto* table = reinterpret_cast<uintptr_t*>(image + FactoryVtableRva);
    if (table[4] != image + CreateByIdRva || table[5] != image + NameToIdRva || table[6] != image + OtherByIdRva)
        return false;
    const auto* reward = reinterpret_cast<const uintptr_t*>(image + UseRewardVtableRva);
    for (unsigned i = 0; i < UseRewardEntries; ++i)
        if (reward[i] != image + UseRewardExpected[i]) return false;
    channel = static_cast<char*>(VirtualAlloc(nullptr, ReportSlots * ReportSlotSize, MEM_COMMIT | MEM_RESERVE,
                                              PAGE_READWRITE));
    useRewardVtable = image + UseRewardVtableRva;
    labTable[0] = reward[-1];
    for (unsigned i = 0; i < UseRewardEntries; ++i) labTable[i + 1] = reward[i];
    labTable[ValidityEntry + 1] = reinterpret_cast<uintptr_t>(&LabValidity);
    originalCreate = reinterpret_cast<FactoryCall>(table[4]);
    originalNameToId = reinterpret_cast<FactoryCall>(table[5]);
    originalOther = reinterpret_cast<FactoryCall>(table[6]);
    const bool patched = Patch(&table[4], reinterpret_cast<uintptr_t>(&CreateHook))
        && Patch(&table[5], reinterpret_cast<uintptr_t>(&NameToIdHook))
        && Patch(&table[6], reinterpret_cast<uintptr_t>(&OtherHook));
    Report(patched ? "native extensions installed\n" : "native extensions failed\n");
    return patched;
}
}  // namespace GoldAiExtensions
