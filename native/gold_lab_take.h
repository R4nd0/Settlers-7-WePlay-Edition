#pragma once
// Gold bot lab only: who may take a booked good that still lies in a storehouse?
//
// The original lets a request take the booking of another request only if its native rank is better
// (0x907d90). For a production job this rank is the position of its product in the player's list; it
// says nothing about whether the job can start. So a good stays with a job that waits for three other
// goods while a job that lacks only this good stands still.
//
// Lab rule: the smaller key takes. key = priority set by hand, other goods the job still lacks (at
// most 3; 0 for anything that is not a production job and for requests older than 3000 turns), rank.
// The conditions of the original stay in front: same good, not yet locked for a worker (+0x8a), still
// in the storehouse. Limits:
//   - a request that already has a source keeps the original rule,
//   - while a free good exists nobody takes, unless the original would also allow it,
//   - a request whose ordered production has begun takes nothing,
//   - a request that lost or won a good is left alone for the rest of the turn.
// Reads the state of the match only: no random numbers, no clock. The one-turn memory is rebuilt from
// the same calls on every computer.
//
// Install after RequestTaskGuard: the call at 0x91f159 keeps the guard behind this rule.
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include "request_task_guard.h"
#ifdef S7_GOLD_LAB_NEO
#include "gold_lab_neo.h"
#endif

namespace GoldLabTake {
using Notify = void (*)(const char*);
constexpr uint32_t OldAge = 3000, Refuse = 0, Allow = 1, Native = 2;
inline uintptr_t base = 0;
inline bool freeGood = false;  // set by LocalTaskChoice while it searches bookings beside a free good
inline Notify notify = nullptr;
inline uint32_t lastTurn = 0, settledCount = 0, settled[512]{};
inline uint32_t takes = 0, beyondNative = 0, refusedNative = 0, again = 0, urgent = 0, reported = 0;
inline std::unordered_map<uint32_t, uint32_t> settledAt;  // request -> turn, for the counter only
inline uintptr_t originalRoot[3]{}, originalRank[2]{};

inline uint32_t Word(uintptr_t at) { return *reinterpret_cast<const uint32_t*>(at); }
inline uint32_t Turn() { return Word(Word(base + 0xcf83f0) + 0x2c); }
inline bool IsRequest(uintptr_t task) { return task && Word(task) == base + 0xb4c684; }
inline bool IsProduction(uintptr_t task) { return task && Word(task) == base + 0xb4c74c; }

inline uint32_t Lacks(uintptr_t task, uint32_t turn) {
    const uintptr_t job = Word(task + 0x38);
    if (!IsProduction(job) || turn - Word(task + 0x2c) >= OldAge) return 0;
    const uintptr_t first = Word(job + 0x40), last = Word(job + 0x44);
    if (last < first || last - first > 256) return 0;
    uint32_t count = 0;
    for (uintptr_t at = first; at < last; at += 4) {
        const uintptr_t other = Word(at);
        if (other != task && IsRequest(other) && (Word(other + 4) == 0 || Word(other + 4) == 4)) ++count;
    }
    return count < 3 ? count : 3;
}
inline int Intent(uintptr_t task) {
#ifdef S7_GOLD_LAB_NEO
    return GoldLabNeo::TaskIntent(task);
#else
    (void)task;
    return 0;
#endif
}
inline bool OrderBegun(uintptr_t task) {  // the workyard already makes this good for the request
    const uintptr_t first = Word(task + 0x40), last = Word(task + 0x44);
    if (last < first || last - first > 256) return true;
    for (uintptr_t at = first; at < last; at += 4) {
        const uintptr_t job = Word(at);
        if (IsProduction(job) && (Word(job + 0x58) || Word(job + 4) == 4 || Word(job + 4) == 5)) return true;
    }
    return false;
}
inline bool RankBelow(uintptr_t asker, uintptr_t holder) {
    const uintptr_t compare = base + 0x507d90;  // eax holder, ecx asker
    unsigned char below = 0;
    __asm {
        mov eax, holder
        mov ecx, asker
        call compare
        mov below, al
    }
    return below != 0;
}
inline uint32_t Decide(uintptr_t holder, uintptr_t asker) {
    if (!IsRequest(holder) || !IsRequest(asker)) return Native;
    const uint32_t state = Word(asker + 4);
    if (state != 0 && state != 4) return Native;
    const uint32_t turn = Turn();
    if (turn != lastTurn) { lastTurn = turn; settledCount = 0; }
    const auto* a = reinterpret_cast<const unsigned char*>(asker);
    const auto* h = reinterpret_cast<const unsigned char*>(holder);
    if ((Word(asker + 0x38) && Word(asker + 0x38) == Word(holder + 0x38)) || RequestTaskGuard::IsParent(h, a)
        || RequestTaskGuard::IsParent(a, h)) return Refuse;
    if (state == 4 && OrderBegun(asker)) return Refuse;
    if (settledCount + 2 > 512) return Refuse;
    for (uint32_t i = 0; i < settledCount; ++i)
        if (settled[i] == Word(holder + 8)) return Refuse;
    const int intentA = Intent(asker), intentH = Intent(holder);
    if (intentA != intentH) return intentA > intentH ? Allow : Refuse;
    const uint32_t lacksA = Lacks(asker, turn), lacksH = Lacks(holder, turn);
    if (lacksA != lacksH) return lacksA < lacksH ? Allow : Refuse;
    return RankBelow(asker, holder) ? Allow : Refuse;
}
// First question of the game. 1 refuses, 0 goes on to the second, 2 asks the original.
inline uint32_t __cdecl First(uintptr_t holder, uintptr_t asker) {
    const uint32_t answer = Decide(holder, asker);
    if (answer == Refuse) return 1;
    return answer == Native || freeGood ? 2u : 0u;
}
// Second question. 1 allows, 2 asks the original. Where booking is set the good is taken for certain.
inline uint32_t __cdecl Second(uintptr_t holder, uintptr_t asker, uint32_t booking) {
    const uint32_t answer = Decide(holder, asker);
    const bool native = RankBelow(asker, holder);
    if (answer != Allow || freeGood) {
        if (booking && answer == Refuse && native) ++refusedNative;
        return 2;
    }
    if (booking) {
        const uint32_t turn = Turn(), loser = Word(holder + 8), winner = Word(asker + 8);
        settled[settledCount++] = loser;
        settled[settledCount++] = winner;
        ++takes;
        if (!native) ++beyondNative;
        if (Intent(asker) != Intent(holder)) ++urgent;
        // The good moves on: the loser had won or lost one shortly before.
        const auto found = settledAt.find(loser);
        if (found != settledAt.end() && turn - found->second < 500) ++again;
        settledAt[loser] = settledAt[winner] = turn;
        if (notify && turn - reported >= 2000) {
            reported = turn;
            char text[160];
            snprintf(text, sizeof(text), "take turn %u takes %u beyond native %u urgent %u again within 500 turns %u\n",
                     turn, takes, beyondNative, urgent, again);
            notify(text);
        }
    }
    return 1;
}

#define S7_LAB_TAKE_FIRST(name, index)                                     \
    inline __declspec(naked) void name() { /* eax holder, edi asker */     \
        __asm pushad                                                       \
        __asm push edi                                                     \
        __asm push eax                                                     \
        __asm call First                                                   \
        __asm add esp, 8                                                   \
        __asm cmp eax, 1                                                   \
        __asm popad                                                        \
        __asm je refuse                                                    \
        __asm ja original                                                  \
        __asm xor eax, eax                                                 \
        __asm ret                                                          \
        __asm original:                                                    \
        __asm jmp dword ptr [originalRoot + index * 4]                     \
        __asm refuse:                                                      \
        __asm mov eax, 1                                                   \
        __asm ret                                                          \
    }
#define S7_LAB_TAKE_SECOND(name, index)                                    \
    inline __declspec(naked) void name() { /* eax holder, ecx asker */     \
        __asm pushad                                                       \
        __asm push index                                                   \
        __asm push ecx                                                     \
        __asm push eax                                                     \
        __asm call Second                                                  \
        __asm add esp, 12                                                  \
        __asm cmp eax, 1                                                   \
        __asm popad                                                        \
        __asm je allow                                                     \
        __asm jmp dword ptr [originalRank + index * 4]                     \
        __asm allow:                                                       \
        __asm mov eax, 1                                                   \
        __asm ret                                                          \
    }
S7_LAB_TAKE_FIRST(FirstSelect, 0)
S7_LAB_TAKE_FIRST(FirstBook, 1)
S7_LAB_TAKE_SECOND(SecondSelect, 0)
S7_LAB_TAKE_SECOND(SecondBook, 1)
#undef S7_LAB_TAKE_FIRST
#undef S7_LAB_TAKE_SECOND

inline uintptr_t TargetOf(uintptr_t site) {
    int32_t distance = 0;
    memcpy(&distance, reinterpret_cast<const void*>(site + 1), 4);
    return *reinterpret_cast<const unsigned char*>(site) == 0xe8 ? site + 5 + distance : 0;
}
inline bool Redirect(uintptr_t site, uintptr_t hook) {
    const auto distance = static_cast<int32_t>(hook - (site + 5));
    DWORD previous = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(site + 1), 4, PAGE_EXECUTE_READWRITE, &previous)) return false;
    memcpy(reinterpret_cast<void*>(site + 1), &distance, 4);
    VirtualProtect(reinterpret_cast<void*>(site + 1), 4, previous, &previous);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(site), 5);
    return true;
}
inline bool Install(uintptr_t image, Notify report) {
    base = image;
    notify = report;
    const uintptr_t selectRoot = base + 0x520673, selectRank = base + 0x520680, bookRoot = base + 0x51f159, bookRank = base + 0x51f16b;
    if (TargetOf(selectRoot) != base + 0x51efd0 || TargetOf(selectRank) != base + 0x507d90 || TargetOf(bookRank) != base + 0x507d90
        || TargetOf(bookRoot) != reinterpret_cast<uintptr_t>(&RequestTaskGuard::GoldSameRootHook)) return false;
    originalRoot[0] = TargetOf(selectRoot);
    originalRoot[1] = TargetOf(bookRoot);
    originalRank[0] = originalRank[1] = base + 0x507d90;
    return Redirect(selectRoot, reinterpret_cast<uintptr_t>(&FirstSelect)) && Redirect(selectRank, reinterpret_cast<uintptr_t>(&SecondSelect))
        && Redirect(bookRoot, reinterpret_cast<uintptr_t>(&FirstBook)) && Redirect(bookRank, reinterpret_cast<uintptr_t>(&SecondBook));
}
}  // namespace GoldLabTake
