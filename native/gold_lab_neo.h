#pragma once
// Gold bot lab only: NEO logistics (oldest order first, individual priorities) for offline lab matches.
//
// The rule itself is the shared one of the crossplay rooms (crossplay_logistics_policy.h). The hooks of
// the rooms (crossplay_gold_logistics_sort.h, _inline.h, crossplay_logistics_intent.h) expect the image
// at 0x400000; the lab container gets it elsewhere. This header holds the same three hooks with moved
// addresses, and checks the same original code regions after undoing the relocation.
// Differences to a room: always on, and it starts with the first compared order, not at turn 0 or 1.
#include "crossplay_logistics_intent.h"
#ifdef S7_GOLD_LAB_HELP
#include "gold_lab_help.h"
#endif
#ifdef S7_GOLD_LAB_URGENT
#include "gold_lab_urgent.h"
#endif

namespace GoldLabNeo {
namespace Binding = CrossplayLogisticsBinding;
using Notify = void (*)(const char*);
constexpr uintptr_t Preferred = 0x400000, SortEntry = 0x91ad00, SortCaller = 0x93b5f3, InlineSite = 0x91b747,
                    IntentEntry = 0x90abf0, IntentCaller = 0x9002e3, IntentRecursive = 0x90ae04, ReplayRoot = 0x10f83f0;
inline uintptr_t base = 0, sortResume = 0, inlineResume = 0, intentResume = 0;
inline CrossplayLogistics::Ledger ledger{};
inline volatile LONG owner = 0;
inline bool begun = false;
inline uint32_t reported = 0;
inline uint64_t comparisons = 0, changes = 0, excluded = 0, marks = 0, foreign = 0;
inline Notify notify = nullptr;

inline uintptr_t At(uintptr_t address) { return address - Preferred + base; }

struct Region { uintptr_t at; unsigned size; uint64_t hash; };
// Hash of the original bytes: relocated addresses inside the region are moved back first.
inline bool Original(const Region& region) {
    std::vector<unsigned char> bytes(region.size);
    memcpy(bytes.data(), reinterpret_cast<const void*>(At(region.at)), region.size);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    if (!directory.VirtualAddress || !directory.Size) return false;
    const uintptr_t begin = At(region.at), end = begin + region.size;
    for (uintptr_t block = base + directory.VirtualAddress, last = block + directory.Size; block + 8 <= last;) {
        const auto* header = reinterpret_cast<const IMAGE_BASE_RELOCATION*>(block);
        if (header->SizeOfBlock < 8) break;
        const uintptr_t page = base + header->VirtualAddress;
        const auto* entries = reinterpret_cast<const WORD*>(block + 8);
        if (page < end && page + 0x1003 > begin)
            for (unsigned i = 0; i < (header->SizeOfBlock - 8) / 2; ++i) {
                if (entries[i] >> 12 != IMAGE_REL_BASED_HIGHLOW) continue;
                const uintptr_t field = page + (entries[i] & 0xfff);
                if (field + 4 <= begin || field >= end) continue;
                const uint32_t value = *reinterpret_cast<const uint32_t*>(field) - static_cast<uint32_t>(base - Preferred);
                for (unsigned part = 0; part < 4; ++part)
                    if (field + part >= begin && field + part < end)
                        bytes[field + part - begin] = static_cast<unsigned char>(value >> (8 * part));
            }
        block += header->SizeOfBlock;
    }
    uint64_t hash = 14695981039346656037ull;
    for (const unsigned char byte : bytes) hash = (hash ^ byte) * 1099511628211ull;
    return hash == region.hash;
}

// The regions of the room hooks, once each.
constexpr Region Regions[] = {
    {0x91ad00, 97, 0x2956b0e7ba3ef981ull},   {0x91fe00, 204, 0x9333d9ae3bba87c4ull},
    {0x947d80, 453, 0x9248d8db35cffa49ull},  {0x946890, 175, 0x4ba6b3ea3d1b32d4ull},
    {0x946990, 137, 0x3afc134793772ff0ull},  {0x9516e0, 68, 0x44eddc6941ed31b6ull},
    {0x93b5b0, 173, 0x49de90d233f29311ull},  {0x8ff160, 225, 0xf43266e185212a10ull},
    {0x919690, 616, 0xec164b87ea99fa91ull},  {0xf317e0, 8, 0x3dee5dbb30aed89ull},
    {0xf4bb0c, 8, 0x841afd756dc6f69dull},    {0xf4beb4, 8, 0x7427e3a6bffa8fc4ull},
    {0xf4c684, 8, 0x52fdfffce53cde18ull},    {0xf4c74c, 8, 0x9072d3ecc45e4809ull},
    {0x91afe0, 7122, 0xfcd04c8ce166c68bull}, {0x90abf0, 689, 0xaf1df6416dce3a78ull},
    {0x9002de, 5, 0x70e22ad13093ce6dull},    {0x907c80, 139, 0xc18ff12347d5f431ull},
};

inline bool Begin(Binding::World& world) {
    if (!Binding::CaptureWorld(world)) return false;
    const LONG thread = static_cast<LONG>(GetCurrentThreadId());
    const LONG first = InterlockedCompareExchange(&owner, thread, 0);
    if (first && first != thread) { ++foreign; return false; }
    uint32_t root = 0, turn = 0;
    if (!Binding::Word(At(ReplayRoot), root) || !Binding::Word(root + 0x2c, turn) || turn == UINT32_MAX) return false;
    if (!begun || !ledger.Live(world) || turn < ledger.turn) {
        ledger.Clear();
        ledger.world = world;
        ledger.enabled = true;
        begun = true;
        reported = 0;
    }
    ledger.turn = turn;
    if (notify && turn >= reported) {
        char line[96];
        _snprintf_s(line, sizeof(line), _TRUNCATE, "neo turn %u compared %llu changed %llu kept %llu marks %llu\n",
                    turn, comparisons, changes, excluded + foreign, marks);
        notify(line);
        reported = turn - turn % 2000 + 2000;
    }
    return true;
}

// The individual priority of a request: its own mark or the nearest one above it (as in Ledger::Key).
inline int TaskIntent(uintptr_t task) {
    for (unsigned depth = 0; task && depth < 32; ++depth) {
        const uint32_t id = *reinterpret_cast<const uint32_t*>(task + 8);
        const auto& mark = ledger.marks[id & 65535u];
        if (ledger.enabled && mark.Matches(id, *reinterpret_cast<const uint32_t*>(task + 0x2c), static_cast<uint32_t>(task)))
            return static_cast<int>(mark.intent);
        task = *reinterpret_cast<const uint32_t*>(task + 0x38);
    }
    return 0;
}

#ifdef S7_GOLD_LAB_URGENT
// 0 or 1 when the two goods differ in urgency and no individual priority decides, otherwise 2.
inline uint32_t Urgency(const Binding::World& world, const Binding::Request& left, const Binding::Request& right) {
    neo_fifo::Key a{}, b{};
    if (!left.ordinary_request || !right.ordinary_request || !ledger.Key(left, a) || !ledger.Key(right, b)
        || a.intent != neo_fifo::Intent::Ordinary || b.intent != neo_fifo::Intent::Ordinary) return 2;
    GoldLabUrgent::Refresh(world.priority + Binding::pin.task_registry, ledger.turn);
    if (ledger.turn >= GoldLabUrgent::reported && notify) {
        char line[96];
        _snprintf_s(line, sizeof(line), _TRUNCATE, "urgent turn %u yards %u first %llu normal %llu later %llu decided %llu\n", ledger.turn,
                    static_cast<unsigned>(GoldLabUrgent::yards.size()), GoldLabUrgent::asked[0], GoldLabUrgent::asked[1],
                    GoldLabUrgent::asked[2], GoldLabUrgent::decided);
        notify(line);
        GoldLabUrgent::reported = ledger.turn - ledger.turn % 4000 + 4000;
    }
    const uint32_t first = GoldLabUrgent::Rank(left.task, left.birth, ledger.turn), second = GoldLabUrgent::Rank(right.task, right.birth, ledger.turn);
    if (first == second) return 2;
    ++GoldLabUrgent::decided;
    return first < second ? 1u : 0u;
}
#endif

inline uint32_t Decide(const Binding::World& world, const Binding::Request& left, const Binding::Request& right, bool consumer) {
#ifdef S7_GOLD_LAB_URGENT
    const uint32_t urgent = Urgency(world, left, right);
    if (urgent < 2) { ++comparisons; ++changes; return urgent; }
#endif
    const uint32_t result = ledger.Compare(world, left, right, consumer);
    if (result > 1) { ++excluded; return 2; }
    ++comparisons;
    if ((result != 0) != (static_cast<int32_t>(left.priority) < static_cast<int32_t>(right.priority))) ++changes;
    return result;
}

inline void __stdcall PrepareSort(const uint32_t* frame, uint32_t* decision) {
    Binding::ErrorScope error;
    *decision = 2;
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    const uintptr_t native = frame[2];
    if (native < low + 0x80 || native > high - 16 || reinterpret_cast<uintptr_t>(frame) != native - 52
        || frame[7] < low || frame[7] > high - 4 || *reinterpret_cast<const uint32_t*>(native + 8) != At(SortCaller)) return;
    Binding::World world{};
    Binding::Request left{}, right{};
    uint32_t wrapper = 0, first = 0, second = 0;
    if (!Begin(world)) return;
    if (!Binding::Word(frame[7], wrapper) || wrapper != world.transfers + Binding::pin.wrapper_value
        || !Binding::Word(frame[5], first) || !Binding::Word(*reinterpret_cast<const uint32_t*>(native + 12), second)
        || !Binding::CaptureRequest(world, first, left) || !Binding::CaptureRequest(world, second, right)) { ++excluded; return; }
    *decision = Decide(world, left, right, neo_consumer_sort::Gold(base, native, frame[7], {low, high}));
}

inline bool TaskRequest(const Binding::World& world, uint32_t task, Binding::Request& out) {
    uint32_t reservation = 0;
    return task && Binding::Word(task + 0x70, reservation) && Binding::CaptureRequest(world, reservation, out)
        && out.ordinary_request && out.task == task;
}

inline uint32_t __stdcall PrepareInline(const uint32_t* frame) {
    Binding::ErrorScope error;
    Binding::World world{};
    Binding::Request left{}, right{};
    if (frame[3] != reinterpret_cast<uintptr_t>(frame) + 32 || !Begin(world)) return 2;
#ifdef S7_GOLD_LAB_HELP  // the destination is already fixed: the carrier is away and will go home
    if (frame[9 + 0x2c / 4]) { ++GoldLabHelp::awayKept; return 0; }
#endif
    if (!TaskRequest(world, frame[4], left) || !TaskRequest(world, frame[7], right)) { ++excluded; return 2; }
    return Decide(world, left, right, false);
}

// CrossplayLogisticsIntent::Track with moved return addresses.
inline bool Track(const Binding::World& world, uint32_t id, uint32_t relative, uintptr_t caller, uintptr_t outer) {
    using Binding::Word;
    uint32_t task = 0, player = 0, group = 0;
    if (!id || id == relative || !Binding::Task(world, id, task) || !Word(task + 0x34, player) || !Word(task + 0x1c, group)) return false;
    player &= 255u;
    if (player >= 25 || group >= 8) return false;
    auto intent = neo_fifo::Intent::Ordinary;
    if (caller == At(IntentRecursive)) {
        ULONG_PTR low = 0, high = 0;
        GetCurrentThreadStackLimits(&low, &high);
        uint32_t parentCaller = 0, parentId = 0, parentTask = 0, parentBirth = 0;
        if (outer < low || outer > high - 12 || !Word(outer + 4, parentCaller) || parentCaller != At(IntentCaller)
            || !Word(outer + 8, parentId) || !Binding::Task(world, parentId, parentTask) || !Word(parentTask + 0x2c, parentBirth)) return false;
        const auto& mark = ledger.marks[parentId & 65535u];
        if (!mark.Matches(parentId, parentBirth, parentTask)) return false;
        intent = mark.intent;
    } else if (caller != At(IntentCaller)) return false;
    const int position = CrossplayLogisticsIntent::Position(world, task, player, group);
    if (position < 0) return false;
    if (intent == neo_fifo::Intent::Ordinary) {
        if (!relative) intent = neo_fifo::Intent::Defer;
        else {
            uint32_t target = 0, targetPlayer = 0, targetGroup = 0;
            if (!Binding::Task(world, relative, target) || !Word(target + 0x34, targetPlayer) || (targetPlayer & 255u) != player
                || !Word(target + 0x1c, targetGroup) || targetGroup != group) return false;
            const int targetPosition = CrossplayLogisticsIntent::Position(world, target, player, group);
            if (targetPosition < 0) return false;
            intent = position > targetPosition ? neo_fifo::Intent::Prefer : neo_fifo::Intent::Defer;
        }
    }
    return ledger.Mark(id, intent);
}

inline void __cdecl Observe(const uint32_t* frame) {
    Binding::ErrorScope error;
    Binding::World world{};
    if (frame[3] != reinterpret_cast<uintptr_t>(frame) + 32 || !Begin(world) || frame[6] != world.priority) return;
    if (Track(world, frame[10], frame[11], frame[9], frame[2])) ++marks;
}

// The three bridges are those of the room hooks.
__declspec(naked) inline void SortReplay() {
    __asm {
        push ebp
        mov ebp,esp
        mov ecx,[eax]
        jmp dword ptr [sortResume]
    }
}
inline uintptr_t sortOriginal = reinterpret_cast<uintptr_t>(&SortReplay);
__declspec(naked) inline void SortBridge() {
    __asm {
        pushfd
        push ebp
        mov ebp,esp
        sub esp,16
        mov [ebp-4],eax
        mov [ebp-8],edx
        mov [ebp-12],ecx
        pushfd
        pushad
        cld
        mov edx,esp
        sub esp,528
        and esp,0xfffffff0
        fxsave [esp]
        lea eax,[ebp-16]
        push eax
        push edx
        call PrepareSort
        fxrstor [esp]
        lea esp,[ebp-52]
        popad
        popfd
        push dword ptr [ebp+12]
        mov eax,[ebp-4]
        mov edx,[ebp-8]
        mov ecx,[ebp-12]
        push dword ptr [ebp+4]
        popfd
        call dword ptr [sortOriginal]
        pushfd
        cmp dword ptr [ebp-16],2
        jae Keep
        mov al,byte ptr [ebp-16]
    Keep:
        popfd
        mov esp,ebp
        pop ebp
        lea esp,[esp+4]
        ret 4
    }
}
__declspec(naked) inline void InlineBridge() {
    __asm {
        pushfd
        pushad
        cld
        mov ebp,esp
        sub esp,528
        and esp,0xfffffff0
        fxsave [esp]
        push ebp
        call PrepareInline
        mov [ebp+12],eax
        fxrstor [esp]
        mov esp,ebp
        popad
        popfd
        mov ebx,[ebx+14h]
        cmp ebx,[eax+14h]
        setl al
        pushfd
        cmp dword ptr [esp-20],2
        jae Keep
        mov al,byte ptr [esp-20]
    Keep:
        popfd
        jmp dword ptr [inlineResume]
    }
}
__declspec(naked) inline void IntentBridge() {
    __asm {
        pushfd
        pushad
        cld
        mov edi,esp
        sub esp,528
        and esp,0xfffffff0
        fxsave [esp]
        push edi
        call Observe
        add esp,4
        fxrstor [esp]
        mov esp,edi
        popad
        popfd
        push ebp
        mov ebp,esp
        and esp,0xfffffff8
        jmp dword ptr [intentResume]
    }
}

inline bool Jump(uintptr_t site, const unsigned char* expected, unsigned size, const void* target) {
    auto* code = reinterpret_cast<unsigned char*>(At(site));
    if (memcmp(code, expected, size)) return false;
    unsigned char patch[16];
    memset(patch, 0x90, sizeof(patch));
    patch[0] = 0xe9;
    const int32_t distance = static_cast<int32_t>(reinterpret_cast<uintptr_t>(target) - (At(site) + 5));
    memcpy(patch + 1, &distance, 4);
    DWORD previous = 0;
    if (!VirtualProtect(code, size, PAGE_EXECUTE_READWRITE, &previous)) return false;
    memcpy(code, patch, size);
    VirtualProtect(code, size, previous, &previous);
    FlushInstructionCache(GetCurrentProcess(), code, size);
    return true;
}

// Before the game's entry point, while no other thread runs its code. A mismatch changes nothing.
inline bool Install(uintptr_t image, Notify report) {
    base = image;
    notify = report;
    for (const auto& region : Regions) if (!Original(region)) return false;
    auto pin = Binding::Pin(Crossplay::Edition::Gold);
    pin.global = At(pin.global);
    for (uint32_t* table : {&pin.logic, &pin.main, &pin.priority, &pin.request, &pin.production})
        *table = static_cast<uint32_t>(At(*table));
    Binding::pin = pin;
    CrossplayLogisticsIntent::pin = CrossplayLogisticsIntent::Pin(Crossplay::Edition::Gold);  // offsets for Position
#ifdef S7_GOLD_LAB_URGENT
    GoldLabUrgent::productionTable = pin.production;
    GoldLabUrgent::requestTable = pin.request;
#endif
    sortResume = At(SortEntry) + 5;
    inlineResume = At(InlineSite) + 9;
    intentResume = At(IntentEntry) + 6;
    constexpr unsigned char sort[] = {0x55, 0x8b, 0xec, 0x8b, 0x08};
    constexpr unsigned char list[] = {0x8b, 0x5b, 0x14, 0x3b, 0x58, 0x14, 0x0f, 0x9c, 0xc0};
    constexpr unsigned char intent[] = {0x55, 0x8b, 0xec, 0x83, 0xe4, 0xf8};
    return Jump(SortEntry, sort, sizeof(sort), &SortBridge) && Jump(InlineSite, list, sizeof(list), &InlineBridge)
        && Jump(IntentEntry, intent, sizeof(intent), &IntentBridge);
}
}  // namespace GoldLabNeo
