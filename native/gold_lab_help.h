#pragma once
// Gold bot lab only: carriers do not walk past waiting goods.
//
// Measured in AI matches: about a quarter of all carriers stands idle and a fifth walks home empty, while
// three quarters of the waiting goods lie at storehouses whose own carriers are all out. In the original a
// carrier in a foreign storehouse X takes only goods whose next stop is its home, and an idle carrier
// helps a neighbour only with such goods.
//
// Rule 1 (GoldLabNeo::PrepareInline): away from home, a pick-up at a building never ends the search in the
// queue. The carrier could not serve that pick-up; the original sends it home empty.
// Rule 2 (0x91bd1e, end of the loading loop): away from home and nothing for home: take the first waiting
// good, in transport order, whose next stop S lies well enough on the way home, cost(S,home) <=
// cost(X,home) + cost(X,S) / 2, or any S while no good waits at home. Then the native loop runs once more
// with destination S and loads up to three goods.
// Rule 3 (0x91c94d, help for a storehouse without a free carrier): goods for other stops count too, if
// the empty way there is at most twice the loaded one or another carrier stays idle at home.
// Rule 4 (same places, 0x91caa2): away from home and nothing to take at all: look for a storehouse Y that
// needs help, as an idle carrier does, instead of walking home empty. Condition: the longer way
// X-Y-S-home instead of X-home costs at most the loaded part Y-S, or twice that while no good waits at
// home. If there is no such storehouse, the carrier goes home as in the original.
//
// Untouched: walking speed, three goods per carrier, room in storehouses, priorities set by hand.
// Everything is read from the state of the match; no random numbers, no clock.
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace GoldLabHelp {
using Notify = void (*)(const char*);
using NextStop = uintptr_t(__stdcall*)(uintptr_t main, uintptr_t here, uintptr_t goal, uintptr_t carrier, uintptr_t avoid);
using PathCost = bool(__cdecl*)(uint32_t from, uint32_t to, float* cost, uintptr_t profile, uint32_t player);
inline uintptr_t base = 0, loopAgain = 0, loopDone = 0, helpStage = 0, finish = 0;
inline NextStop nextStop = nullptr;
inline Notify notify = nullptr;
inline uintptr_t second = 0;   // carrier whose loading loop runs a second time
inline float wayHome = 0;      // rule 4: cost from here to home, and whether no good waits there
inline bool homeQuiet = false;
inline uint32_t helpStop = 0;  // next stop of the goods booked so far in the running help decision
inline uint32_t awayKept = 0, away = 0, emptyQueue = 0, nearer = 0, quiet = 0, booked = 0, unfit = 0, noRoom = 0, helps = 0, helpsRefused = 0, chained = 0, chainAsked = 0, reported = 0;

inline uint32_t Word(uintptr_t at) { return *reinterpret_cast<const uint32_t*>(at); }
inline uint32_t Byte(uintptr_t at) { return *reinterpret_cast<const unsigned char*>(at); }
inline uintptr_t Logic() { return Word(base + 0xcf8354); }
inline uintptr_t Entry(uintptr_t table, uint32_t id) {  // table: begin, end of (id, pointer) pairs
    const uintptr_t first = Word(table), last = Word(table + 4), at = first + (id & 0xffff) * 8;
    return id && at < last && Word(at) == id ? Word(at + 4) : 0;
}
inline uintptr_t Storehouse(uint32_t id) { return Entry(Word(Logic() + 0x3c) + 0x24, id); }
inline uintptr_t Queue(uintptr_t main, uint32_t storehouse) {  // end node of its waiting goods
    const uintptr_t first = Word(main + 0x14), at = first + (storehouse & 0xffff) * 16;
    return first && at < Word(main + 0x18) && Word(at) == storehouse ? Word(at + 8) : 0;
}
inline uintptr_t Profile(uintptr_t carrier) {
    const uintptr_t function = base + 0x2ed0d0;
    uintptr_t result = 0;
    __asm {
        mov edx, carrier
        call function
        mov result, eax
    }
    return result;
}
inline uint32_t Node(uintptr_t storehouse) {  // place in the street net, virtual function 54
    uint32_t place = 0;
    using Function = uint32_t*(__thiscall*)(uintptr_t, uint32_t*);
    return *reinterpret_cast<Function>(Word(Word(storehouse) + 0xd8))(storehouse, &place);
}
inline bool Cost(uintptr_t from, uintptr_t to, uintptr_t carrier, float& cost) {
    cost = 0;
    if (from == to) return true;
    const uint32_t a = Node(from), b = Node(to);
    return a && b && reinterpret_cast<PathCost>(base + 0x514cc0)(a, b, &cost, Profile(carrier), Byte(carrier + 8));
}
// Storehouse a waiting good wants to reach, 0 if no carrier of this storehouse could load it now.
inline uintptr_t Goal(uintptr_t main, uintptr_t here, uintptr_t node, uint32_t carrierId, bool& own) {
    const uintptr_t good = Entry(main + 0x19c, Word(node + 8));
    if (!good) return 0;
    const uint32_t holder = Word(good + 0x14);
    own = holder && holder == carrierId;
    if (holder && !own) return 0;
    const uintptr_t task = Entry(Word(Word(Logic() + 0x14c) + 4) + 0x164c, Word(good + 8));
    if (!task || Word(task) != base + 0xb4c684 || Byte(task + 0x28)) return 0;
    const uintptr_t goal = Storehouse(Word(task + 0x90));
    return goal == here ? 0 : goal;
}
inline bool Waiting(uintptr_t main, uintptr_t storehouse) {
    const uintptr_t end = Queue(main, Word(storehouse + 0x234));
    if (!end) return false;
    int step = 0;
    bool own = false;
    for (uintptr_t node = Word(end); node != end && step < 400; node = Word(node), ++step)
        if (Goal(main, storehouse, node, 0, own)) return true;
    return false;
}
inline bool OtherIdle(uintptr_t storehouse, uintptr_t carrier) {
    const uintptr_t table = Word(Logic() + 0xd4) + 0x24;
    const uint32_t count = Word(storehouse + 0x2d0);
    for (uint32_t i = 0; i < count && i < 16; ++i) {
        const uintptr_t other = Entry(table, Word(Word(storehouse + 0x2c0) + i * 0x14 + 0xc));
        if (!other || other == carrier) continue;
        const uint32_t state = Word(other + 0x138);
        if (!state || (state == 2 && !Word(other + 0x17c))) return true;
    }
    return false;
}
inline void Tell() {
    const uint32_t turn = Word(Word(base + 0xcf83f0) + 0x2c);
    if (!notify || (turn >= reported && turn - reported < 2000)) return;
    reported = turn;
    char text[112];  // a report holds 128 characters with its header
    snprintf(text, sizeof(text), "help turn %u away %u empty %u nearer %u quiet %u own %u unfit %u no room %u\n",
             turn, away, emptyQueue, nearer, quiet, booked, unfit, noRoom);
    notify(text);
    snprintf(text, sizeof(text), "help turn %u helps %u refused %u chained %u of %u pick-ups passed %u\n",
             turn, helps, helpsRefused, chained, chainAsked, awayKept);
    notify(text);
}
// End of the loading loop. frame: the dispatcher's stack, up: its ebp.
// 0 = go on, 1 = run the loop again, 2 = go on with the help for other storehouses.
inline uint32_t __cdecl LoopEnd(uint32_t* frame, const uint32_t* up) {
    const uintptr_t carrier = frame[0x3c / 4], here = frame[0x14 / 4], main = up[2];
    const uint32_t homeId = Word(carrier + 0x2f8), loaded = frame[0x44 / 4];
    if (second) {
        second = 0;
        if (!loaded) { frame[0x28 / 4] = 0xe; frame[0x2c / 4] = homeId; ++noRoom; }
        return 0;
    }
    if (loaded || !homeId || homeId == up[4] || frame[0x2c / 4] != homeId) return 0;
    const uintptr_t home = Storehouse(homeId), end = frame[0x38 / 4];
    if (!home || !here) return 0;
    ++away;
    Tell();
    float back = 0;
    if (!Cost(here, home, carrier, back)) return 0;
    const bool idleHome = !Waiting(main, home);
    uint32_t refused[8]{}, refusals = 0;
    bool any = false;
    int step = 0;
    for (uintptr_t node = Word(end); node != end && step < 400; node = Word(node), ++step) {
        bool own = false;
        const uintptr_t goal = Goal(main, here, node, up[3], own);
        const uintptr_t stop = goal ? nextStop(main, here, goal, carrier, 0) : 0;
        if (!stop || stop == here || stop == home) continue;
        any = true;
        const uint32_t id = Word(stop + 0x234);
        bool known = false;
        for (uint32_t i = 0; i < refusals; ++i) known |= refused[i] == id;
        if (known && !own) continue;
        float rest = 0;
        float carry = 0;
        const bool closer = !own && !idleHome && Cost(stop, home, carrier, rest) && Cost(here, stop, carrier, carry) && rest <= back + carry / 2;
        if (!own && !idleHome && !closer) {
            if (refusals < 8) refused[refusals++] = id;
            continue;
        }
        ++(own ? booked : idleHome ? quiet : nearer);
        frame[0x28 / 4] = 0xe;
        frame[0x2c / 4] = id;
        frame[0x20 / 4] = 0;
        second = carrier;
        return 1;
    }
    ++(any ? unfit : emptyQueue);
    // Rule 4. The native code clears the carrier's bookings here, which the jump leaves out.
    step = 0;
    for (uintptr_t node = Word(end); node != end && step < 4000; node = Word(node), ++step) {
        const uintptr_t good = Entry(main + 0x19c, Word(node + 8));
        if (good && Word(good + 0x14) == up[3]) *reinterpret_cast<uint32_t*>(good + 0x14) = 0;
    }
    frame[0x28 / 4] = frame[0x2c / 4] = frame[0x20 / 4] = 0;
    wayHome = back;
    homeQuiet = idleHome;
    return 2;
}
// Next stop of a good at a storehouse that needs help. entry: return address, five arguments, dispatcher's stack.
// The native code books the good if the answer is the storehouse where the carrier stands now.
inline uintptr_t __cdecl HelpStop(uintptr_t stop, const uint32_t* entry, const uint32_t* up) {
    const uintptr_t there = entry[2], carrier = entry[4];
    if (!stop || stop == there) return 0;
    const uint32_t count = entry[6 + 0x20 / 4], id = Word(stop + 0x234), hereId = up[4], homeId = Word(carrier + 0x2f8);
    const uintptr_t here = Storehouse(hereId), home = Storehouse(homeId);
    if (count) return id == helpStop ? here : 0;
    helpStop = id;
    if (!here || !home) return 0;
    float walk = 0, carry = 0;
    if (hereId != homeId) {
        ++chainAsked;
        float rest = 0;
        if (there == home || !Cost(here, there, carrier, walk) || !Cost(there, stop, carrier, carry) || !Cost(stop, home, carrier, rest)) return 0;
        if (walk + carry + rest - wayHome > (homeQuiet ? 2 * carry : carry)) return 0;
        ++chained;
        return here;
    }
    if (id == homeId) return stop;
    if (!OtherIdle(home, carrier) &&
        (!Cost(home, there, carrier, walk) || !Cost(there, stop, carrier, carry) || walk > 2 * carry)) { ++helpsRefused; return 0; }
    ++helps;
    return here;
}
inline __declspec(naked) void LoopBridge() {
    __asm {
        pushad
        lea eax, [esp + 32]
        push ebp
        push eax
        call LoopEnd
        add esp, 8
        cmp eax, 1
        popad
        mov edx, [esp + 48h]
        je Again
        ja Help
        mov edi, [edx + 4]
        jmp dword ptr [loopDone]
    Again:
        mov esi, [edx + 4]
        mov esi, [esi]
        jmp dword ptr [loopAgain]
    Help:
        xor eax, eax
        xor edi, edi
        jmp dword ptr [helpStage]
    }
}
inline __declspec(naked) void FinishBridge() {  // no destination found away from home: go home
    __asm {
        mov ecx, [esp + 3ch]
        test eax, eax
        jnz Done
        mov edx, [ecx + 2f8h]
        cmp edx, [ebp + 10h]
        je Done
        test edx, edx
        jz Done
        mov eax, edx
        mov dword ptr [esp + 28h], 0eh
        mov [esp + 2ch], eax
    Done:
        mov edx, [esp + 28h]
        jmp dword ptr [finish]
    }
}
inline __declspec(naked) void HelpBridge() {
    __asm {
        mov eax, esp
        push dword ptr [eax + 20]
        push dword ptr [eax + 16]
        push dword ptr [eax + 12]
        push dword ptr [eax + 8]
        push dword ptr [eax + 4]
        call dword ptr [nextStop]
        mov ecx, esp
        push ebp
        push ecx
        push eax
        call HelpStop
        add esp, 12
        ret 20
    }
}
inline bool Write(uintptr_t site, const unsigned char* bytes, size_t size) {
    DWORD previous = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(site), size, PAGE_EXECUTE_READWRITE, &previous)) return false;
    memcpy(reinterpret_cast<void*>(site), bytes, size);
    VirtualProtect(reinterpret_cast<void*>(site), size, previous, &previous);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(site), size);
    return true;
}
inline bool Install(uintptr_t image, Notify report) {  // after GoldLabNeo, which checks this code region
    base = image;
    notify = report;
    nextStop = reinterpret_cast<NextStop>(base + 0x5286b0);
    loopAgain = base + 0x51b6d0;
    loopDone = base + 0x51bd25;
    helpStage = base + 0x51c6b5;
    finish = base + 0x51caaa;
    const uintptr_t end = base + 0x51bd1e, help = base + 0x51c94d, last = base + 0x51caa2;
    const unsigned char expected[] = {0x8b, 0x54, 0x24, 0x48, 0x8b, 0x7a, 0x04}, again[] = {0x8b, 0x7d, 0x08, 0x83, 0x7c, 0x24, 0x44, 0x03},
        leave[] = {0x8b, 0x54, 0x24, 0x28, 0x8b, 0x4c, 0x24, 0x3c}, stage[] = {0x3b, 0xc7, 0x0f, 0x85};
    int32_t distance = 0;
    memcpy(&distance, reinterpret_cast<const void*>(help + 1), 4);
    if (memcmp(reinterpret_cast<const void*>(end), expected, 7) || memcmp(reinterpret_cast<const void*>(loopAgain), again, 8) ||
        memcmp(reinterpret_cast<const void*>(last), leave, 8) || memcmp(reinterpret_cast<const void*>(helpStage), stage, 4) ||
        Byte(help) != 0xe8 || help + 5 + distance != base + 0x5286b0) return false;
    unsigned char jump[7] = {0xe9, 0, 0, 0, 0, 0x90, 0x90}, call[5] = {0xe8}, out[8] = {0xe9, 0, 0, 0, 0, 0x90, 0x90, 0x90};
    distance = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&LoopBridge) - (end + 5));
    memcpy(jump + 1, &distance, 4);
    distance = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&HelpBridge) - (help + 5));
    memcpy(call + 1, &distance, 4);
    distance = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&FinishBridge) - (last + 5));
    memcpy(out + 1, &distance, 4);
    return Write(last, out, 8) && Write(help, call, 5) && Write(end, jump, 7);
}
}  // namespace GoldLabHelp
