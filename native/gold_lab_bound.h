#pragma once
// MEASUREMENT ONLY, never for players: carriers without goods walk twenty times as fast, loaded ones at
// normal speed. This is what perfect decisions could reach at best: no empty way costs time, every loaded
// way stays real. The output of such matches is the ceiling for all rules that only choose better.
#include <windows.h>
#include <cstdint>

namespace GoldLabBound {
constexpr int Factor = 20;
using Step = int(__thiscall*)(uintptr_t movement, int time, void* result);
inline uintptr_t base = 0;
inline Step original = nullptr;

inline uint32_t Word(uintptr_t at) { return *reinterpret_cast<const uint32_t*>(at); }
inline int __fastcall Walk(uintptr_t movement, void*, int time, void* result) {
    const uintptr_t carrier = movement - 0x24;  // the walking object lies inside the settler
    if (time <= 0 || Word(carrier) != base + 0xb3df7c) return original(movement, time, result);
    int goods = 0;
    for (uintptr_t at = Word(carrier + 0x284), end = Word(carrier + 0x288); at && at < end; at += 8) goods += Word(at + 4);
    if (goods) return original(movement, time, result);
    return original(movement, time * Factor, result) / Factor;
}
inline bool Install(uintptr_t image) {
    base = image;
    const uintptr_t slot = base + 0xb3ee18;
    if (Word(slot) != base + 0x30d9e0) return false;
    original = reinterpret_cast<Step>(base + 0x30d9e0);
    DWORD previous = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(slot), 4, PAGE_READWRITE, &previous)) return false;
    *reinterpret_cast<uintptr_t*>(slot) = reinterpret_cast<uintptr_t>(&Walk);
    return VirtualProtect(reinterpret_cast<void*>(slot), 4, previous, &previous) != 0;
}
}  // namespace GoldLabBound
