#pragma once
// Guard for two crashes of the original game around the end of a room (docs/network/DESYNC-AND-CRASHES.md).
//
// A room is a session object. The game deletes it once the session's own counters are at zero, or, when
// the connection layer stops, at once. Two references to it survive that:
//  - the game's manager keeps the address (+0xa4c) and releases the session a second time;
//  - a request to the meeting server that was sent without a counter (CreateRendezVousSession after a
//    change of the host) keeps the session as the receiver of its answer. The answer, mostly a time-out
//    about half a minute later, then calls freed memory: "Pure virtual function call".
//
// When a session is deleted, the guard clears the first reference and gives every open request of that
// session a receiver that does nothing. The requests end as they always do. Nothing else changes, and a
// match is not touched. Gold has other network code without these classes.
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace SessionEndGuard {
struct Edition {
    uintptr_t session;     // method table of GameSessionHandler
    uintptr_t destroy;     // its first method: delete
    uintptr_t manager;     // address of the pointer to the game's manager
    uintptr_t registry;    // method table of the list of open requests
    uintptr_t request;     // third method of every request to the meeting server, and only of these
};
constexpr Edition Ubisoft{0x113fe90, 0x670d30, 0x1379e14, 0x10916ac, 0xd42110};
constexpr Edition Steam{0x113e3ac, 0x670910, 0x1376f04, 0x108f6dc, 0xd41930};
constexpr unsigned KeptSession = 0xa4c, Services = 0x5c + 0x14, OpenRequests = 0x2c, Receiver = 0x188, SessionSize = 0xc4;
constexpr unsigned MostServices = 64, MostRequests = 4096;  // a broken list must not hang the game

inline Edition edition{};
inline void (__cdecl* notify)(bool kept, unsigned requests) = nullptr;

inline bool Readable(uintptr_t at, size_t size) {
    MEMORY_BASIC_INFORMATION m{};
    if (at < 0x10000 || !VirtualQuery(reinterpret_cast<const void*>(at), &m, sizeof(m)) || m.State != MEM_COMMIT
        || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return at + size <= reinterpret_cast<uintptr_t>(m.BaseAddress) + m.RegionSize;
}
inline uintptr_t Word(uintptr_t at) { return Readable(at, 4) ? *reinterpret_cast<const uintptr_t*>(at) : 0; }

// The answer goes to slot 0x124 with two arguments; the requests call no other method of a receiver.
inline __declspec(naked) void Ignore() { __asm { ret 8 } }
constexpr unsigned AnswerSlot = 0x124 / 4, Slots = AnswerSlot + 1;
inline uintptr_t silent_table[Slots]{};
inline uintptr_t silent[1]{};

// A list of the game: first word is the end node; a node is next, previous, value.
template <class Each> inline void ForEach(uintptr_t end, unsigned most, Each each) {
    for (uintptr_t node = Word(end); node && node != end && most; node = Word(node), --most) {
        if (!Readable(node, 12)) return;
        each(*reinterpret_cast<const uintptr_t*>(node + 8));
    }
}

inline void __cdecl Ending(uintptr_t session) {
    const uintptr_t manager = Word(edition.manager);
    if (!manager || !Readable(manager, KeptSession + 4)) return;
    bool kept = false; unsigned requests = 0;
    auto* slot = reinterpret_cast<uintptr_t*>(manager + KeptSession);
    if (*slot == session) { *slot = 0; kept = true; }
    ForEach(Word(manager + Services), MostServices, [&](uintptr_t service) {
        if (Word(service) != edition.registry) return;
        ForEach(Word(Word(service + OpenRequests)), MostRequests, [&](uintptr_t request) {
            if (Word(Word(request) + 8) != edition.request || !Readable(request, Receiver + 4)) return;
            auto* receiver = reinterpret_cast<uintptr_t*>(request + Receiver);
            if (*receiver < session || *receiver >= session + SessionSize) return;
            *receiver = reinterpret_cast<uintptr_t>(&silent); ++requests;
        });
    });
    if (notify && (kept || requests)) notify(kept, requests);
}

inline __declspec(naked) void DestroyHook() {
    __asm {
        pushad
        push ecx
        call Ending
        add esp, 4
        popad
        jmp dword ptr [edition.destroy]
    }
}

// Changes one word of the method table, and only if it holds the expected method.
inline bool Install(const Edition& wanted) {
    if (Word(wanted.session) != wanted.destroy || !Readable(wanted.registry, 4) || !Readable(wanted.manager, 4)) return false;
    for (auto& entry : silent_table) entry = reinterpret_cast<uintptr_t>(&Ignore);
    silent[0] = reinterpret_cast<uintptr_t>(&silent_table);
    edition = wanted;
    DWORD previous = 0;
    auto* entry = reinterpret_cast<uintptr_t*>(wanted.session);
    if (!VirtualProtect(entry, sizeof(*entry), PAGE_READWRITE, &previous)) return false;
    *entry = reinterpret_cast<uintptr_t>(&DestroyHook);
    VirtualProtect(entry, sizeof(*entry), previous, &previous);
    return true;
}
}  // namespace SessionEndGuard
