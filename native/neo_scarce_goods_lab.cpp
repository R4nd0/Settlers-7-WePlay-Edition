// Laboratory library: the rule of neo_scarce_goods.h in an owned Ubisoft test
// copy, switched on from a given turn, so that one recorded match can be played
// with and without it. Never part of a package. The other threads rest while it
// is put in place; it refuses when one of them stands inside the changed bytes.
#include <windows.h>
#include <tlhelp32.h>
#include <vector>
#include <cstdio>
#include <cstring>
#include "neo_scarce_goods.h"

namespace {
#pragma pack(push, 1)
struct Config { uint32_t size, start, limit, among, fast; char report[260]; };  // fast: see Walk; limit: the rule ends after so many cases
#pragma pack(pop)
constexpr uintptr_t Image = 0x400000;  // the edition is not relocated
constexpr auto At = neo_scarce_goods::Ubisoft(Image);
Config config{};
unsigned asked = 0, back = 0, faults = 0;

void Report(uint32_t turn) {
    if (FILE* file = nullptr; !fopen_s(&file, config.report, "a") && file) {
        fprintf(file, "turn %u found goods %u stepped back %u faults %u\n", turn, asked, back, faults);
        fclose(file);
    }
}
void __stdcall Choose(uintptr_t request, uint32_t* result) {
    if (!result[2]) return;
    __try {
        const auto turn = neo_scarce_goods::Word(neo_scarce_goods::Word(At.replay) + 0x2c);
        if (turn < config.start || back >= config.limit) return;
        ++asked;
        if (neo_scarce_goods::StepsBack(At, request, [](uintptr_t) { return 0; },
                static_cast<neo_scarce_goods::Among>(config.among))) {
            neo_scarce_goods::NoSource(result);
            ++back;
        }
        if (asked % 5000 == 1) Report(turn);
    } __except (EXCEPTION_EXECUTE_HANDLER) { ++faults; Report(0); }
}
uintptr_t own_stock = 0x7a6f10, found = 0x7a7fca, order = 0x7a7dd7;
__declspec(naked) void OwnStock() {  // ecx: request, stack: result
    __asm {
        push esi
        mov esi, ecx
        push dword ptr [esp + 8]
        call dword ptr [own_stock]
        push dword ptr [esp + 8]
        push esi
        call Choose
        pop esi
        ret 4
    }
}
__declspec(naked) void Found() {  // esi: request, edi: result
    __asm {
        push edi
        push esi
        call Choose
        cmp dword ptr [edi + 8], 0
        jne taken
        jmp dword ptr [order]
    taken:
        jmp dword ptr [found]
    }
}
// MEASUREMENT ONLY, never for players: what transport costs at all. 1: carriers without goods walk
// twenty times as fast, so no empty way costs time; 2: all carriers walk ten times as fast.
using Step = int(__thiscall*)(uintptr_t movement, int time, void* result);
constexpr uintptr_t StepSlot = 0x1145ef8, StepCode = 0x73dfa0, Carrier = 0x11438b8;
int __fastcall Walk(uintptr_t movement, void*, int time, void* result) {
    using namespace neo_scarce_goods;
    const auto original = reinterpret_cast<Step>(StepCode);
    const uintptr_t carrier = movement - 0x24;
    int factor = 1;
    if (time > 0 && Word(carrier) == Carrier && Word(Word(At.replay) + 0x2c) >= config.start) {
        uint32_t goods = 0;
        for (uintptr_t at = Word(carrier + 0x270), end = Word(carrier + 0x274); at && at < end; at += 8) goods += Word(at + 4);
        factor = config.fast == 2 ? 10 : goods ? 1 : 20;
    }
    return original(movement, time * factor, result) / factor;
}
bool Write(uintptr_t at, const unsigned char* bytes, size_t length) {
    DWORD before = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(at), length, PAGE_EXECUTE_READWRITE, &before)) return false;
    memcpy(reinterpret_cast<void*>(at), bytes, length);
    VirtualProtect(reinterpret_cast<void*>(at), length, before, &before);
    return FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), length) != 0;
}
class Rest {  // every other thread of the game stands still
    std::vector<HANDLE> threads;
public:
    bool clear = true;
    Rest() {
        const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 entry{sizeof(entry)};
        std::vector<DWORD> ids;
        for (BOOL more = Thread32First(all, &entry); more; more = Thread32Next(all, &entry))
            if (entry.th32OwnerProcessID == GetCurrentProcessId() && entry.th32ThreadID != GetCurrentThreadId()) ids.push_back(entry.th32ThreadID);
        CloseHandle(all);
        threads.reserve(ids.size());  // nothing is allocated while the others rest
        for (const auto id : ids) {
            const HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, id);
            if (!thread) continue;
            SuspendThread(thread);
            threads.push_back(thread);
            CONTEXT context{};
            context.ContextFlags = CONTEXT_CONTROL;
            if (GetThreadContext(thread, &context) && context.Eip > 0x7a7d57 && context.Eip < 0x7a7dd7) clear = false;
        }
    }
    ~Rest() { for (const auto thread : threads) { ResumeThread(thread); CloseHandle(thread); } }
};
}
extern "C" __declspec(dllexport) DWORD __stdcall WePlayLuaBridgeInitialize(const Config* given) {  // the lab injector's name
    const unsigned char call[] = {0x57,0x8b,0xce,0xe8,0xb4,0xf1,0xff,0xff,0x83,0x7f,0x08,0x00};
    const unsigned char test[] = {0x83,0x7f,0x08,0x00,0x0f,0x85,0xf3,0x01,0x00,0x00,0x57};
    const unsigned char entry[] = {0x55,0x8b,0xec,0x51,0xa1,0x20,0x52,0x3a,0x01};
    if (!given || given->size != sizeof(Config) || given->among > 2 || given->fast > 2 || !memchr(given->report, 0, sizeof(given->report))) return 3;
    if (memcmp(reinterpret_cast<void*>(0x7a7d54), call, sizeof(call)) || memcmp(reinterpret_cast<void*>(0x7a7dcd), test, sizeof(test))
        || memcmp(reinterpret_cast<void*>(0x7a6f10), entry, sizeof(entry))) return 4;
    if (neo_scarce_goods::Word(StepSlot) != StepCode) return 4;
    config = *given;
    unsigned char first[5] = {0xe8}, second[10] = {0xe9,0,0,0,0,0x90,0x90,0x90,0x90,0x90};
    const auto one = reinterpret_cast<uintptr_t>(&OwnStock) - 0x7a7d5c, two = reinterpret_cast<uintptr_t>(&Found) - 0x7a7dd2;
    memcpy(first + 1, &one, 4);
    memcpy(second + 1, &two, 4);
    const Rest rest;
    if (!rest.clear) return 5;
    const auto walk = reinterpret_cast<uintptr_t>(&Walk);
    if (config.fast && !Write(StepSlot, reinterpret_cast<const unsigned char*>(&walk), 4)) return 5;
    if (!config.limit) return 1;
    return Write(0x7a7d57, first, 5) && Write(0x7a7dcd, second, 10) ? 1u : 5u;
}
