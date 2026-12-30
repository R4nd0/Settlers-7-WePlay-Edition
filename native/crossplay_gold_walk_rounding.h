#pragma once
// Two more places of the walk off the street where History rounds each step to
// float and Gold keeps the x87 value. Same style and same predicate as
// GoldCombatRounding, whose probe and writer this module uses:
//   0x72b1f0 random target of an animal around its spawn, 2r*q + (-r):
//            x at 0x72b2b1, y at 0x72b2da (Ubisoft 0x72f34a/0x72f352 and
//            0x72f360/0x72f364, Steam minus 0x230)
//   0x73cd30 heading of a CGridMovement, a*180/pi+90: 0x73cfe2 and 0x73cfee
//            (Ubisoft 0x73fa84/0x73fa8c/0x73fa94)
// The random draws, their number and the retry rule stay in the original code.
// Install after GoldCombatRounding, GoldAnimalPathPoints and
// GoldAnimalMovementTime: the last two still compare 0x73cd30 with the original.
#include "crossplay_gold_combat_rounding.h"

namespace GoldWalkRounding {
inline bool installed=false;
inline constexpr double degrees=180.0;
inline constexpr float turn=3.1415927410125732421875f;
#define S7_ROUND_ST0 __asm sub esp,4 __asm fstp dword ptr [esp] __asm fld dword ptr [esp] __asm add esp,4
// st0 = 2r, st1 = -r, [ebp-10h] = random share
__declspec(naked) inline void TargetX() {
    __asm call GoldCombatRounding::Probe
    __asm fmul dword ptr [ebp-0x10]
    __asm jz Native
    S7_ROUND_ST0
    __asm Native:
    __asm faddp st(1),st
    __asm fstp dword ptr [ebp-0x14]
    __asm ret
}
// [ebp-14h] = random share, [ebp-28h] = 2r as double, [ebp-8] = -r
__declspec(naked) inline void TargetY() {
    __asm call GoldCombatRounding::Probe
    __asm fld dword ptr [ebp-0x14]
    __asm fmul qword ptr [ebp-0x28]
    __asm jz Native
    S7_ROUND_ST0
    __asm Native:
    __asm fadd dword ptr [ebp-8]
    __asm fstp dword ptr [ebp-0x14]
    __asm ret
}
__declspec(naked) inline void HeadingProduct() {
    __asm call GoldCombatRounding::Probe
    __asm fmul qword ptr [degrees]
    __asm jz Native
    S7_ROUND_ST0
    __asm Native:
    __asm ret
}
__declspec(naked) inline void HeadingQuotient() {
    __asm call GoldCombatRounding::Probe
    __asm fdiv dword ptr [turn]
    __asm jz Native
    S7_ROUND_ST0
    __asm Native:
    __asm ret
}
#undef S7_ROUND_ST0
inline constexpr unsigned SiteCount=4;
inline const GoldCombatRounding::Site* Sites() {
    static const GoldCombatRounding::Site sites[SiteCount]={
        {0x72b2b1,8,&TargetX},{0x72b2da,12,&TargetY},{0x73cfe2,6,&HeadingProduct},{0x73cfee,6,&HeadingQuotient}};
    return sites;
}
inline bool Guard() {
    static constexpr unsigned char x[]={0xd8,0x4d,0xf0,0xde,0xc1,0xd9,0x5d,0xec};
    static constexpr unsigned char y[]={0xd9,0x45,0xec,0xdc,0x4d,0xd8,0xd8,0x45,0xf8,0xd9,0x5d,0xec};
    static constexpr unsigned char product[]={0xdc,0x0d,0x60,0x23,0xf6,0x00},quotient[]={0xd8,0x35,0x9c,0xce,0x0a,0x01};
    struct Region {uintptr_t address;unsigned size;uint64_t hash;};
    static constexpr Region regions[]={
        {0x72b1f0,334,0x2733d727c5479c0full},{0x73cfd0,67,0xc8168b41cc239079ull},
        {0xf62470,8,0x73c6c5e4e4a2b1b7ull},{0xf62250,4,0x4b72b77f9c5cede8ull},
        {0xf62360,8,0xfdebac349c709ad3ull},{0xf62510,8,0xfe218c349c9df3e3ull},{0x10ace9c,4,0xbe0c8c9099715296ull}};
    for(const auto& region:regions)
        if(SharedEngineMode::Hash(region.address,region.size)!=region.hash)return false;
    return !memcmp(reinterpret_cast<const void*>(0x72b2b1),x,sizeof(x)) && !memcmp(reinterpret_cast<const void*>(0x72b2da),y,sizeof(y))
        && !memcmp(reinterpret_cast<const void*>(0x73cfe2),product,sizeof(product)) && !memcmp(reinterpret_cast<const void*>(0x73cfee),quotient,sizeof(quotient));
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
