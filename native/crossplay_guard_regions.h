#pragma once
#include <cstddef>
#include <cstdint>
// Original-code fingerprints and hook sites as data. A fingerprint (FNV-1a over an address range of the original
// game) only matches while no hook sits inside its range, so the order in which room hooks are installed and
// released follows from these tables (crossplay_room_hooks.h, crossplay_room_hook_tests.cpp).
namespace CrossplayGuardRegions {
struct Region {uintptr_t at;unsigned length;uint64_t hash;};
struct Site {uintptr_t at;unsigned size;};
// Original bytes a release is going to write back over one of its own hooks.
struct Restore {uintptr_t at=0;unsigned size=0;unsigned char bytes[12]{};};
constexpr bool Overlaps(const Region& region,const Site& site){
    return site.size && region.length && region.at<site.at+site.size && site.at<region.at+region.length;
}
}
