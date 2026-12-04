#pragma once
// Gold bot lab only: native AI plan classes added through the AI class factory.
//
// The factory maps a class name to a class id (vtable +0x14) and creates an
// object from an id (+0x10, which calls the stored creator's vtable +0x0C);
// +0x18 is a second id-based method. Each lab class name gets its own id.
//
// Report classes build an original CPlanUseReward and give the object a vtable
// copy whose validity method (entry 10) counts its calls, reports them through
// the lab memory channel (KFTEL blocks read by tools/ai-modding/lab_channel.py)
// and returns 0, so the plan never acts:
// - EAI::CPlanKingfredoNoop proves that the AI creates and evaluates a native class.
// - EAI::CPlanKingfredoProbe_<name> plans sit in probe goals with a validity
//   threshold: they are evaluated only while the goal's variable is above the
//   probe's threshold, so their counts show when and how high an AI variable is.
//
// EAI::CPlanKingfredoSurplus_<reserve> is the first acting class. It builds an
// original CPlanUseConsumer (which sets the trade offer of a consumer building
// that produces its ProducedGood) and gates it: the plan is valid only while
// the player holds more than <reserve> of its SurplusGood. It reads simulation
// state only and acts through the AI's own offer path, as the original plan does.
// Not part of any release adapter; saved games would reload these classes as
// their original base classes.

#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace GoldAiExtensions {
// RVAs in the verified Gold executable (preferred base 0x400000).
constexpr uintptr_t FactoryVtableRva = 0xb266b8;
constexpr uintptr_t CreateByIdRva = 0x24dc0;   // vtable +0x10 (factory, id) -> object
constexpr uintptr_t NameToIdRva = 0x24e00;     // vtable +0x14 (factory, name) -> id
constexpr uintptr_t OtherByIdRva = 0x24d50;    // vtable +0x18 (factory, id)
constexpr unsigned PlanEntries = 13;
constexpr unsigned ValidityEntry = 10, LoadEntry = 11, ExecuteEntry = 12;
constexpr uintptr_t UseRewardVtableRva = 0xb5f494;
constexpr uintptr_t UseRewardExpected[PlanEntries] = {
    0x71e060, 0x71e090, 0x244d0, 0x71e0b0, 0x71e0a0, 0x74e690, 0x74e6b0,
    0x6f4080, 0x74e920, 0x6f4090, 0x71e1f0, 0x71e150, 0x71e160,
};
constexpr uintptr_t UseConsumerVtableRva = 0xb5f3dc;
constexpr uintptr_t UseConsumerExpected[PlanEntries] = {
    0x71b670, 0x71b6a0, 0x244d0, 0x71b6c0, 0x71b6b0, 0x71b900, 0x74e6b0,
    0x71b660, 0x74e920, 0x71b840, 0x71bae0, 0x71b810, 0x71bad0,
};
// Globals: the AI data root ([+0x188] is the goods table the XML reader maps
// good names with) and the statistics root ([+0x16E0] is the object behind
// LogicStats.GetGoodCount, vtable +8).
constexpr uintptr_t AiDataRootRva = 0xcf835c;
constexpr uintptr_t GoodsTableOffset = 0x188;
constexpr uintptr_t StatsRootRva = 0xcf8404;
constexpr uintptr_t GoodStatsOffset = 0x16e0;
constexpr unsigned XmlReadEnumOffset = 0x60;  // node vtable: (out, table, key, 0)

constexpr char UseRewardName[] = "EAI::CPlanUseReward";
constexpr char UseConsumerName[] = "EAI::CPlanUseConsumer";
// Lab class names, added on first lookup. Class id = IdBase + index ('KF' + index), unused by the game.
constexpr char NoopName[] = "EAI::CPlanKingfredoNoop";
constexpr char ProbePrefix[] = "EAI::CPlanKingfredoProbe_";
constexpr char SurplusPrefix[] = "EAI::CPlanKingfredoSurplus_";
constexpr unsigned LabClassCount = 64, LabNameSize = 72;
inline char labNames[LabClassCount][LabNameSize] = {};
inline bool labSurplus[LabClassCount] = {};
inline int labReserve[LabClassCount] = {};
inline volatile LONG labNameCount = 0;
constexpr uintptr_t IdBase = 0x4b460000;

using FactoryCall = uintptr_t(__stdcall*)(void* factory, uintptr_t argument);
using PlanValidity = float(__thiscall*)(void* plan);
using PlanCall = uintptr_t(__thiscall*)(void* plan, void* argument);
using ReadEnum = int(__thiscall*)(void* node, void* out, uintptr_t table, const char* key, int flags);
using GoodCount = int(__thiscall*)(void* stats, unsigned good, unsigned player, int zero, int round);

inline uintptr_t image = 0;
inline FactoryCall originalCreate = nullptr, originalNameToId = nullptr, originalOther = nullptr;
inline uintptr_t useRewardId = 0, useRewardVtable = 0, useConsumerId = 0, useConsumerVtable = 0;
inline PlanValidity consumerValidity = nullptr;
inline PlanCall consumerLoad = nullptr, consumerExecute = nullptr;
// vtable[-1] keeps the original RTTI locator so type queries still work.
inline uintptr_t labTable[PlanEntries + 1] = {};
inline uintptr_t surplusTable[PlanEntries + 1] = {};
inline volatile LONG evaluations[LabClassCount] = {}, executions[LabClassCount] = {};
inline volatile LONG reports = 0;
inline char* channel = nullptr;
// Lab objects, their class index and surplus good. Plan objects can be freed
// and their address reused, so lookups take the newest entry.
constexpr unsigned MaxObjects = 256;
constexpr unsigned NoGood = 0xffffffffu;
inline uintptr_t objects[MaxObjects] = {};
inline unsigned char objectClass[MaxObjects] = {};
inline unsigned objectGood[MaxObjects] = {};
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

inline bool StartsWith(const char* name, const char* prefix) { return strncmp(name, prefix, strlen(prefix)) == 0; }

// Name lookups run on the AI loading thread; new names are appended in order.
inline int ClassOfName(const char* name) {
    if (!name) return -1;
    const bool surplus = StartsWith(name, SurplusPrefix);
    if (!surplus && strcmp(name, NoopName) != 0 && !StartsWith(name, ProbePrefix)) return -1;
    const LONG count = labNameCount;
    for (LONG i = 0; i < count; ++i)
        if (strcmp(name, labNames[i]) == 0) return static_cast<int>(i);
    if (count >= static_cast<LONG>(LabClassCount) || strlen(name) >= LabNameSize) return -1;
    char* end = nullptr;
    const long reserve = surplus ? strtol(name + sizeof(SurplusPrefix) - 1, &end, 10) : 0;
    if (surplus && (!end || *end || reserve < 0)) return -1;
    strcpy_s(labNames[count], LabNameSize, name);
    labSurplus[count] = surplus;
    labReserve[count] = static_cast<int>(reserve);
    labNameCount = count + 1;
    return static_cast<int>(count);
}

inline int SlotOfObject(const void* object) {
    LONG count = objectCount;
    if (count > static_cast<LONG>(MaxObjects)) count = MaxObjects;
    for (LONG i = count - 1; i >= 0; --i)
        if (objects[i] == reinterpret_cast<uintptr_t>(object)) return static_cast<int>(i);
    return -1;
}

inline unsigned PlayerOf(const void* plan) { return *(static_cast<const unsigned char*>(plan) + 0x14); }

// thiscall float(): ecx = plan object; returns 0.0 in st0, so the plan never acts.
inline float __fastcall LabValidity(void* plan, void*) {
    const int slot = SlotOfObject(plan);
    const int index = slot >= 0 ? objectClass[slot] : 0;
    const LONG calls = InterlockedIncrement(&evaluations[index]);
    if (calls == 1 || (calls & 31) == 0) {
        char text[ReportSlotSize - 32];
        _snprintf_s(text, sizeof(text), _TRUNCATE, "native %s evaluated %ld (player %u)\n",
                    labNames[index] + 5, calls, plan ? PlayerOf(plan) : 0);
        Report(text);
    }
    return 0.0f;
}

inline int StockOf(unsigned good, unsigned player) {
    auto* stats = reinterpret_cast<void*>(*reinterpret_cast<uintptr_t*>(image + StatsRootRva) + GoodStatsOffset);
    const auto count = reinterpret_cast<GoodCount>((*reinterpret_cast<uintptr_t**>(stats))[2]);
    return count(stats, good, player, 0, 0);
}

// Loads the original configuration (ProducedGood) and then SurplusGood with the
// same reader call the original uses for ProducedGood.
inline uintptr_t __fastcall SurplusLoad(void* plan, void*, void* node) {
    const uintptr_t result = consumerLoad(plan, node);
    unsigned good = NoGood;
    const uintptr_t table = *reinterpret_cast<uintptr_t*>(*reinterpret_cast<uintptr_t*>(image + AiDataRootRva)
                                                          + GoodsTableOffset);
    const auto read = reinterpret_cast<ReadEnum>((*reinterpret_cast<uintptr_t**>(node))[XmlReadEnumOffset / 4]);
    read(node, &good, table, "SurplusGood", 0);
    const int slot = SlotOfObject(plan);
    if (slot >= 0) objectGood[slot] = good;
    char text[ReportSlotSize - 32];
    _snprintf_s(text, sizeof(text), _TRUNCATE, "native %s loaded good %u\n",
                slot >= 0 ? labNames[objectClass[slot]] + 5 : "?", good);
    Report(text);
    return result;
}

// The original validity runs inside a structured exception guard: match 44
// ended with an access violation, so a fault there is reported and the plan
// stays invalid instead of ending the lab match.
inline volatile LONG originalCalls = 0, originalFaults = 0;
inline float GuardedConsumerValidity(void* plan, DWORD* code, uintptr_t* address) {
    __try {
        return consumerValidity(plan);
    } __except (*code = GetExceptionCode(),
                *address = reinterpret_cast<uintptr_t>(GetExceptionInformation()->ExceptionRecord->ExceptionAddress),
                EXCEPTION_EXECUTE_HANDLER) {
        return -1.0f;
    }
}

// Valid only while the player holds more than the class's reserve of its
// surplus good; then the original UseConsumer validity decides.
inline float __fastcall SurplusValidity(void* plan, void*) {
    const int slot = SlotOfObject(plan);
    if (slot < 0 || objectGood[slot] == NoGood) return 0.0f;
    const int index = objectClass[slot];
    const unsigned player = PlayerOf(plan);
    const int stock = StockOf(objectGood[slot], player);
    float validity = 0.0f;
    if (stock > labReserve[index]) {
        DWORD code = 0;
        uintptr_t address = 0;
        const LONG call = InterlockedIncrement(&originalCalls);
        validity = GuardedConsumerValidity(plan, &code, &address);
        char text[ReportSlotSize - 32];
        if (code) {
            InterlockedIncrement(&originalFaults);
            validity = 0.0f;
            _snprintf_s(text, sizeof(text), _TRUNCATE, "native %s FAULT %08lx at +%06lx good %u stock %d\n",
                        labNames[index] + 5, code, static_cast<unsigned long>(address - image),
                        objectGood[slot], stock);
            Report(text);
        } else if (call <= 8 || (call & 15) == 0) {
            _snprintf_s(text, sizeof(text), _TRUNCATE, "native %s above reserve good %u stock %d valid %.2f #%ld\n",
                        labNames[index] + 5, objectGood[slot], stock, validity, call);
            Report(text);
        }
    }
    const LONG calls = InterlockedIncrement(&evaluations[index]);
    if (calls == 1 || (calls & 31) == 0) {
        char text[ReportSlotSize - 32];
        _snprintf_s(text, sizeof(text), _TRUNCATE, "native %s good %u stock %d valid %.2f evaluated %ld (player %u)\n",
                    labNames[index] + 5, objectGood[slot], stock, validity, calls, player);
        Report(text);
    }
    return validity;
}

inline uintptr_t GuardedConsumerExecute(void* plan, void* argument, DWORD* code, uintptr_t* address) {
    __try {
        return consumerExecute(plan, argument);
    } __except (*code = GetExceptionCode(),
                *address = reinterpret_cast<uintptr_t>(GetExceptionInformation()->ExceptionRecord->ExceptionAddress),
                EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

inline uintptr_t __fastcall SurplusExecute(void* plan, void*, void* argument) {
    DWORD code = 0;
    uintptr_t address = 0;
    const uintptr_t status = GuardedConsumerExecute(plan, argument, &code, &address);
    if (code) {
        char text[ReportSlotSize - 32];
        _snprintf_s(text, sizeof(text), _TRUNCATE, "native execute FAULT %08lx at +%06lx\n", code,
                    static_cast<unsigned long>(address - image));
        Report(text);
    }
    const int slot = SlotOfObject(plan);
    const int index = slot >= 0 ? objectClass[slot] : 0;
    const LONG calls = InterlockedIncrement(&executions[index]);
    if (calls <= 4 || (calls & 15) == 0) {
        char text[ReportSlotSize - 32];
        _snprintf_s(text, sizeof(text), _TRUNCATE, "native %s executed %ld status %u (player %u)\n",
                    labNames[index] + 5, calls, static_cast<unsigned>(status), PlayerOf(plan));
        Report(text);
    }
    return status;
}

// Original class ids are only known once the factory exists; resolve them on demand.
inline uintptr_t BaseId(void* factory, unsigned index) {
    if (labSurplus[index]) {
        if (!useConsumerId) useConsumerId = originalNameToId(factory, reinterpret_cast<uintptr_t>(UseConsumerName));
        return useConsumerId;
    }
    if (!useRewardId) useRewardId = originalNameToId(factory, reinterpret_cast<uintptr_t>(UseRewardName));
    return useRewardId;
}

inline uintptr_t Adopt(uintptr_t object, unsigned index) {
    const uintptr_t expected = labSurplus[index] ? useConsumerVtable : useRewardVtable;
    if (object && *reinterpret_cast<uintptr_t*>(object) == expected) {
        const uintptr_t* table = labSurplus[index] ? surplusTable : labTable;
        const LONG slot = InterlockedIncrement(&objectCount) - 1;
        if (slot >= static_cast<LONG>(MaxObjects)) return object;  // stays an unchanged original plan
        objectClass[slot] = static_cast<unsigned char>(index);
        objectGood[slot] = NoGood;
        objects[slot] = object;
        *reinterpret_cast<uintptr_t*>(object) = reinterpret_cast<uintptr_t>(&table[1]);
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
    const unsigned index = static_cast<unsigned>(id - IdBase);
    return Adopt(originalCreate(factory, BaseId(factory, index)), index);
}

inline uintptr_t __stdcall OtherHook(void* factory, uintptr_t id) {
    if (!IsLabId(id)) return originalOther(factory, id);
    const unsigned index = static_cast<unsigned>(id - IdBase);
    return Adopt(originalOther(factory, BaseId(factory, index)), index);
}

inline bool Patch(uintptr_t* slot, uintptr_t value) {
    DWORD previous = 0;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &previous)) return false;
    *slot = value;
    VirtualProtect(slot, sizeof(*slot), previous, &previous);
    return true;
}

inline bool CopyVtable(uintptr_t base, uintptr_t rva, const uintptr_t (&expected)[PlanEntries],
                       uintptr_t (&copy)[PlanEntries + 1]) {
    const auto* table = reinterpret_cast<const uintptr_t*>(base + rva);
    for (unsigned i = 0; i < PlanEntries; ++i)
        if (table[i] != base + expected[i]) return false;
    copy[0] = table[-1];
    for (unsigned i = 0; i < PlanEntries; ++i) copy[i + 1] = table[i];
    return true;
}

// Lab crash reports: lab matches 44 and 45 ended with access violations and the
// game leaves no crash report. A vectored handler reports the first few access
// violations (code, faulting RVA, return addresses into the executable found on
// the stack) through the lab channel and waits a few seconds so the runner,
// which reads the channel every three seconds, receives them before the
// process ends. Faults inside the guarded plan calls are reported the same way.
inline volatile LONG faultReports = 0;
inline LONG CALLBACK FaultReporter(EXCEPTION_POINTERS* info) {
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    const LONG number = InterlockedIncrement(&faultReports);
    if (number > 4) return EXCEPTION_CONTINUE_SEARCH;
    const uintptr_t text = image + 0x1000, end = image + 0xb00000;
    const auto address = reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress);
    char line[ReportSlotSize - 32];
    _snprintf_s(line, sizeof(line), _TRUNCATE, "fault %ld av at %s+%06lx (%s %08lx) esp %08lx\n", number,
                address >= image && address < end ? "exe" : "abs",
                static_cast<unsigned long>(address >= image && address < end ? address - image : address),
                info->ExceptionRecord->ExceptionInformation[0] ? "write" : "read",
                static_cast<unsigned long>(info->ExceptionRecord->ExceptionInformation[1]),
                static_cast<unsigned long>(info->ContextRecord->Esp));
    Report(line);
    const auto* stack = reinterpret_cast<const uintptr_t*>(info->ContextRecord->Esp);
    int length = _snprintf_s(line, sizeof(line), _TRUNCATE, "fault %ld stack", number);
    int found = 0;
    for (int i = 0; i < 256 && found < 12; ++i) {
        uintptr_t value = 0;
        __try { value = stack[i]; } __except (EXCEPTION_EXECUTE_HANDLER) { break; }
        if (value < text || value >= end) continue;
        ++found;
        length += _snprintf_s(line + length, sizeof(line) - length, _TRUNCATE, " %lx",
                              static_cast<unsigned long>(value - image));
        if (found == 6) {
            Report((strcat_s(line, "\n"), line));
            length = _snprintf_s(line, sizeof(line), _TRUNCATE, "fault %ld stack+", number);
        }
    }
    strcat_s(line, "\n");
    Report(line);
    Sleep(7000);
    return EXCEPTION_CONTINUE_SEARCH;
}

// Stale entity guard. Lab matches 44, 45 and 48 ended with a null read at
// RVA 0x520421: the logic function at RVA 0x520130 walks a list, looks up
// each entry's entity and then a second entity, and dereferences the lookup
// result even when the entity no longer exists (both "not found" paths set
// ecx to 0). Both paths now jump to the loop's next entry (RVA 0x520441), so a
// vanished entity is skipped. The patch is deterministic, but a multiplayer
// game would need it on every client and edition; it stays in the lab until then.
struct CodePatch { uintptr_t rva; unsigned char before[4]; unsigned char after[4]; unsigned size; };
constexpr CodePatch StaleEntityPatches[] = {
    {0x5203c9, {0x33, 0xc9, 0xeb, 0x12}, {0xeb, 0x76, 0xeb, 0x12}, 4},  // xor ecx,ecx; jmp -> jmp next entry
    {0x52041f, {0x33, 0xc9}, {0xeb, 0x20}, 2},                          // xor ecx,ecx -> jmp next entry
};

inline bool PatchStaleEntityLookups(uintptr_t base) {
    for (const auto& patch : StaleEntityPatches)
        if (memcmp(reinterpret_cast<const void*>(base + patch.rva), patch.before, patch.size) != 0) return false;
    for (const auto& patch : StaleEntityPatches) {
        auto* code = reinterpret_cast<unsigned char*>(base + patch.rva);
        DWORD previous = 0;
        if (!VirtualProtect(code, patch.size, PAGE_EXECUTE_READWRITE, &previous)) return false;
        memcpy(code, patch.after, patch.size);
        VirtualProtect(code, patch.size, previous, &previous);
        FlushInstructionCache(GetCurrentProcess(), code, patch.size);
    }
    return true;
}

// Runs before the game's static initializers: the factory singleton does not
// exist yet, so the class ids are resolved lazily on first use.
inline bool Install(uintptr_t base) {
    auto* table = reinterpret_cast<uintptr_t*>(base + FactoryVtableRva);
    if (table[4] != base + CreateByIdRva || table[5] != base + NameToIdRva || table[6] != base + OtherByIdRva)
        return false;
    if (!CopyVtable(base, UseRewardVtableRva, UseRewardExpected, labTable)
        || !CopyVtable(base, UseConsumerVtableRva, UseConsumerExpected, surplusTable))
        return false;
    image = base;
    channel = static_cast<char*>(VirtualAlloc(nullptr, ReportSlots * ReportSlotSize, MEM_COMMIT | MEM_RESERVE,
                                              PAGE_READWRITE));
    useRewardVtable = base + UseRewardVtableRva;
    useConsumerVtable = base + UseConsumerVtableRva;
    labTable[ValidityEntry + 1] = reinterpret_cast<uintptr_t>(&LabValidity);
    consumerValidity = reinterpret_cast<PlanValidity>(surplusTable[ValidityEntry + 1]);
    consumerLoad = reinterpret_cast<PlanCall>(surplusTable[LoadEntry + 1]);
    consumerExecute = reinterpret_cast<PlanCall>(surplusTable[ExecuteEntry + 1]);
    surplusTable[ValidityEntry + 1] = reinterpret_cast<uintptr_t>(&SurplusValidity);
    surplusTable[LoadEntry + 1] = reinterpret_cast<uintptr_t>(&SurplusLoad);
    surplusTable[ExecuteEntry + 1] = reinterpret_cast<uintptr_t>(&SurplusExecute);
    originalCreate = reinterpret_cast<FactoryCall>(table[4]);
    originalNameToId = reinterpret_cast<FactoryCall>(table[5]);
    originalOther = reinterpret_cast<FactoryCall>(table[6]);
    const bool patched = Patch(&table[4], reinterpret_cast<uintptr_t>(&CreateHook))
        && Patch(&table[5], reinterpret_cast<uintptr_t>(&NameToIdHook))
        && Patch(&table[6], reinterpret_cast<uintptr_t>(&OtherHook));
    AddVectoredExceptionHandler(0, &FaultReporter);
    Report(PatchStaleEntityLookups(base) ? "stale entity guard installed\n" : "stale entity guard failed\n");
    Report(patched ? "native extensions installed\n" : "native extensions failed\n");
    return patched;
}
}  // namespace GoldAiExtensions
