#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

// The game keeps the names of its player colours in a list with seven entries (Grey ... Magenta) and reads it with the
// colour number of each seat while a map is set up. Seats 7 and 8 have the colours 7 and 8: History then reads the number
// 1 as a text and crashes, Gold takes a foreign text. Colours 7 and 8 are Orange and White (Config/PlayerColors.xml in
// Shr.bba, tools/eight-players/shr_patch.py). The only place that reads the list gets a longer one.
namespace PlayerColourNames {
struct Place {uintptr_t site, table; unsigned char code[3];};  // relative to the image; the list's address follows the code
constexpr Place Pin(uint32_t edition) {
    return edition == 1 ? Place{0x5c9242, 0xc9b780, {0x8b, 0x04, 0x85}}   // Gold
        : edition == 2 ? Place{0x1e9d6a, 0xd11c00, {0x8b, 0x34, 0xb5}}    // Ubisoft
        : edition == 3 ? Place{0x1e97ca, 0xd0fc50, {0x8b, 0x34, 0xb5}}    // Steam
        : Place{};
}
constexpr const char* Original[] = {"Grey", "Red", "Yellow", "Green", "Blue", "Cyan", "Magenta"};
inline const char** List() {
    static const char* names[256];  // the number is one byte
    if (!names[0]) for (size_t i = 0; i < 256; ++i) names[i] = i < 7 ? Original[i] : i == 7 ? "Orange" : i == 8 ? "White" : "Grey";
    return names;
}
// Checks the instruction and the seven names, then replaces the address. False: nothing was changed.
inline bool Install(uint32_t edition, uintptr_t image) {
    const auto place = Pin(edition);
    if (!place.site || !image) return false;
    auto* site = reinterpret_cast<unsigned char*>(image + place.site);
    const auto table = static_cast<uint32_t>(image + place.table);
    uint32_t current{}; memcpy(&current, site + 3, 4);
    if (memcmp(site, place.code, 3) || current != table) return false;
    const auto* const* names = reinterpret_cast<const char* const*>(image + place.table);
    for (size_t i = 0; i < 7; ++i) if (strcmp(names[i], Original[i])) return false;
    const auto longer = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(List()));
    DWORD protection{}, ignored{};
    if (!VirtualProtect(site + 3, 4, PAGE_EXECUTE_READWRITE, &protection)) return false;
    memcpy(site + 3, &longer, 4);
    VirtualProtect(site + 3, 4, protection, &ignored);
    FlushInstructionCache(GetCurrentProcess(), site, 7);
    return true;
}
}
