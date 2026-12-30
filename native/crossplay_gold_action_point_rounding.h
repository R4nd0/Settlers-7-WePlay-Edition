#pragma once
// Action points of planted trees and animals: History rounds angle*pi to float
// before it divides by 180, Gold divides the x87 product. Same style and same
// predicate as GoldCombatRounding, whose probe and writer this module uses:
//   0x72148b in 0x721340  random place of a new tree (Ubisoft 0x73c150)
//   0x72170e in 0x721620  path goals around that place (Ubisoft 0x73c4d0)
//   0x73b7e7 in 0x73b770  work point of the forester (Ubisoft 0x734ad0)
//   0x724fb0 in 0x724f00  action points of an animal (Ubisoft 0x747170)
// Not covered: the middle point of deer and boar, a sum of two products.
// The shared routine 0x5de490 stays as it is: GoldBuildingMath compares it and
// it has more than 20 other callers. Random draws and searches stay original.
// Install after GoldCombatRounding.
#include "crossplay_gold_combat_rounding.h"

namespace GoldActionPointRounding {
inline bool installed=false;
inline uintptr_t rotation=0x5de490,rotation_store=0x5de4a4;
inline constexpr double half_turn=180.0;
inline constexpr float turn=3.1415927410125732421875f;
#define S7_ROUND_ST0 __asm sub esp,4 __asm fstp dword ptr [esp] __asm fld dword ptr [esp] __asm add esp,4
// Replaces "call 0x5de490": degrees at [esp+4], esi = matrix, callee cleans 4 bytes.
__declspec(naked) inline void Rotation() {
    __asm call GoldCombatRounding::Probe
    __asm jz Native
    __asm push ebp
    __asm mov ebp,esp
    __asm push ecx
    __asm fld dword ptr [turn]
    __asm push ecx
    __asm fmul dword ptr [ebp+8]
    S7_ROUND_ST0
    __asm fdiv qword ptr [half_turn]
    __asm jmp dword ptr [rotation_store]
    __asm Native:
    __asm jmp dword ptr [rotation]
}
// 0x724fb0: fmul dword [esp+10h]; fdiv qword 180. The call adds 4 to esp.
__declspec(naked) inline void AnimalRadians() {
    __asm call GoldCombatRounding::Probe
    __asm fmul dword ptr [esp+0x14]
    __asm jz Native
    S7_ROUND_ST0
    __asm Native:
    __asm fdiv qword ptr [half_turn]
    __asm ret
}
#undef S7_ROUND_ST0
inline constexpr unsigned SiteCount=4;
inline const GoldCombatRounding::Site* Sites() {
    static const GoldCombatRounding::Site sites[SiteCount]={
        {0x72148b,5,&Rotation},{0x72170e,5,&Rotation},{0x73b7e7,5,&Rotation},{0x724fb0,10,&AnimalRadians}};
    return sites;
}
inline bool Guard() {
    struct Region {uintptr_t address;unsigned size;uint64_t hash;};
    static constexpr Region regions[]={
        {0x721340,729,0x6e1cd1e75f008c81ull},{0x721620,551,0x9c585e6e5cbc674ull},{0x73b770,327,0xecbfb1f02d39a58eull},
        {0x724f00,470,0x5a855f99893e147aull},{0x5de490,83,0x94a8fc7985b41c66ull},
        {0x109fdf4,4,0xbe0c8c9099715296ull},{0xf62360,8,0xfdebac349c709ad3ull}};
    for(const auto& region:regions)
        if(SharedEngineMode::Hash(region.address,region.size)!=region.hash)return false;
    return rotation==0x5de490 && rotation_store==0x5de4a4;
}
inline bool Install(DWORD thread,bool (*predicate)()) {
    const DWORD error=GetLastError();
    const bool done=!installed && thread==GetCurrentThreadId() && predicate && GoldCombatRounding::installed
        && GoldCombatRounding::owner==thread && GoldCombatRounding::ready==predicate && Guard()
        && GoldCombatRounding::Apply(Sites(),SiteCount);
    if(done)installed=true;
    SetLastError(error);
    return done;
}
}
