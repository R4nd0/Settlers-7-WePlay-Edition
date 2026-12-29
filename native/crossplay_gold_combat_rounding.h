#pragma once
// Gold/History arithmetic of damage, hit points, healing, work and travel time.
// History stores every step of these products as float and then cuts it to an
// integer; Gold cuts the unrounded x87 product (50 x 0.9f: 45 there, 44 here).
// While the owned crossplay world is active, the original instructions run with
// a float store after each step. Otherwise they run unchanged. No random draw,
// clock, event or checksum is touched.
#include "crossplay_shared_engine_mode.h"

namespace GoldCombatRounding {
inline uintptr_t to_integer=0xbaf0e0;
inline DWORD owner=0;
inline bool (*ready)()=nullptr;
inline bool installed=false;
// Bit-identical to Gold's qword constants, which the guard covers.
inline constexpr double fifth=0.2f,four_fifths=0.8f,five=5.0,one=1.0;

inline bool __cdecl Active() {
    const DWORD error=GetLastError();
    const bool active=owner==GetCurrentThreadId() && ready && ready();
    SetLastError(error);
    return active;
}
// Returns ZF=0 while the correction applies. Every register, the x87 stack and
// the SSE state stay as they were.
__declspec(naked) inline void Probe() {
    __asm {
        pushfd
        pushad
        mov ebp,esp
        sub esp,528
        and esp,0xfffffff0
        fxsave [esp]
        fninit
        call Active
        and dword ptr [ebp+32],0xffffffbf
        test al,al
        jnz Done
        or dword ptr [ebp+32],0x40
    Done:
        fxrstor [esp]
        mov esp,ebp
        popad
        popfd
        ret
    }
}
#define S7_ROUND_ST0 __asm sub esp,4 __asm fstp dword ptr [esp] __asm fld dword ptr [esp] __asm add esp,4

// call 0xbaf0e0 after a single multiplication or division
__declspec(naked) inline void Single() {
    __asm call Probe
    __asm jz Native
    S7_ROUND_ST0
    __asm Native:
    __asm jmp dword ptr [to_integer]
}
// 0x71d1ff: hit points after a technology, two factors
__declspec(naked) inline void Technology() {
    __asm call Probe
    __asm jz Native
    __asm fmul dword ptr [ebp-0x28]
    S7_ROUND_ST0
    __asm fmul dword ptr [ebp-0x1c]
    S7_ROUND_ST0
    __asm jmp dword ptr [to_integer]
    __asm Native:
    __asm fmul dword ptr [ebp-0x28]
    __asm fmul dword ptr [ebp-0x1c]
    __asm jmp dword ptr [to_integer]
}
// 0x66c584 and 0x66c6f6: healing cost per ware, cut inline by the caller
__declspec(naked) inline void HealingWare() {
    __asm call Probe
    __asm fmul dword ptr [ebp-0x14]
    __asm jz Native
    S7_ROUND_ST0
    __asm Native:
    __asm fnstcw word ptr [ebp-0x1a]
    __asm ret
}
__declspec(naked) inline void HealingOtherWare() {
    __asm call Probe
    __asm fmul dword ptr [ebp-0x18]
    __asm jz Native
    S7_ROUND_ST0
    __asm Native:
    __asm fnstcw word ptr [ebp+0x0a]
    __asm ret
}
// 0x8c61d1: health step of a unit, x * 5 + 1
__declspec(naked) inline void HealthStep() {
    __asm call Probe
    __asm jz Native
    __asm fmul qword ptr [five]
    S7_ROUND_ST0
    __asm fadd qword ptr [one]
    S7_ROUND_ST0
    __asm jmp dword ptr [to_integer]
    __asm Native:
    __asm fmul qword ptr [five]
    __asm fadd qword ptr [one]
    __asm jmp dword ptr [to_integer]
}
// 0x70ef44: the difference 1 - x before the count is loaded
__declspec(naked) inline void Remainder() {
    __asm call Probe
    __asm jz Native
    S7_ROUND_ST0
    __asm Native:
    __asm fild dword ptr [edx+0xc4]
    __asm ret
}
// 0x70ef61 and 0x71ca73: product before an inline cut
__declspec(naked) inline void Product() {
    __asm call Probe
    __asm fmulp st(1),st
    __asm jz Native
    S7_ROUND_ST0
    __asm Native:
    __asm or eax,0x0c00
    __asm ret
}
// 0x658f10: hit points regained per turn; the caller stores the sum as float
__declspec(naked) inline void Regeneration() {
    __asm call Probe
    __asm fmul dword ptr [ebp-4]
    __asm jz Native
    S7_ROUND_ST0
    __asm Native:
    __asm fadd dword ptr [esi+0x408]
    __asm ret
}
// 0x70ac9f: damage share when several attack one target, 1 / x * 0.8 + 0.2
__declspec(naked) inline void DamageShare() {
    __asm call Probe
    __asm fld1
    __asm fdivrp st(1),st
    __asm jz Native
    S7_ROUND_ST0
    __asm fmul qword ptr [four_fifths]
    S7_ROUND_ST0
    __asm fadd qword ptr [fifth]
    S7_ROUND_ST0
    __asm ret
    __asm Native:
    __asm fmul qword ptr [four_fifths]
    __asm fadd qword ptr [fifth]
    __asm ret
}
// 0x70acb6: both ends of the damage range, with and without that share. The
// caller restores esi, edi and ebx directly afterwards.
__declspec(naked) inline void DamageRange() {
    __asm call Probe
    __asm jz Native
    __asm fild dword ptr [ebp-0x18]
    __asm fmul dword ptr [ebp-4]
    S7_ROUND_ST0
    __asm fld st(0)
    __asm fmul dword ptr [ebp+8]
    S7_ROUND_ST0
    __asm mov esi,dword ptr [ebp+0x10]
    __asm call dword ptr [to_integer]
    __asm mov dword ptr [esi],eax
    __asm fild dword ptr [ebp-0x14]
    __asm fmul dword ptr [ebp-4]
    S7_ROUND_ST0
    __asm fld st(0)
    __asm fmul dword ptr [ebp+8]
    S7_ROUND_ST0
    __asm call dword ptr [to_integer]
    __asm mov dword ptr [esi+4],eax
    __asm jmp Plain
    __asm Native:
    __asm fild dword ptr [ebp-0x18]
    __asm fmul dword ptr [ebp-4]
    __asm fld st(0)
    __asm fmul dword ptr [ebp+8]
    __asm mov esi,dword ptr [ebp+0x10]
    __asm call dword ptr [to_integer]
    __asm mov dword ptr [esi],eax
    __asm fild dword ptr [ebp-0x14]
    __asm fmul dword ptr [ebp-4]
    __asm fld st(0)
    __asm fmul dword ptr [ebp+8]
    __asm call dword ptr [to_integer]
    __asm mov dword ptr [esi+4],eax
    __asm Plain:
    // st0 = second product, st1 = first product, both without the share
    __asm mov esi,dword ptr [ebp+0x14]
    __asm call dword ptr [to_integer]
    __asm mov dword ptr [esi+4],eax
    __asm call dword ptr [to_integer]
    __asm mov dword ptr [esi],eax
    __asm ret
}
#undef S7_ROUND_ST0

struct Site {uintptr_t at;unsigned size;void (*bridge)();};
inline constexpr unsigned SiteCount=16;
inline const Site* Sites() {
    static const Site sites[SiteCount]={
        {0x70ac9f,16,&DamageShare},{0x70acb6,62,&DamageRange},
        {0x70a717,5,&Single},{0x71d1ff,11,&Technology},{0x658f10,9,&Regeneration},
        {0x66c584,6,&HealingWare},{0x66c5cc,5,&Single},{0x66c6f6,6,&HealingOtherWare},{0x66c744,5,&Single},
        {0x8c61d1,17,&HealthStep},{0x70ef44,6,&Remainder},{0x70ef61,7,&Product},{0x71ca73,7,&Product},
        {0xa32bdc,5,&Single},{0xa32c8c,5,&Single},{0x70dc04,5,&Single},
    };
    return sites;
}
inline bool Guard() {
    struct Region {uintptr_t address;unsigned size;uint64_t hash;};
    static constexpr Region regions[]={
        {0x70a9c0,854,0x60464071d8b4247bull},
        {0x70a670,176,0x520376358556e6dull},
        {0x71cb60,2344,0x5e21dbbf8517bd55ull},
        {0x66c510,754,0xf9227201360cf8bbull},
        {0xa32b50,161,0x5d5e7d6919afd77bull},
        {0xa32c00,161,0xbbe267afd59e9453ull},
        {0x8c5ad0,2628,0xe8454016177beaa4ull},
        {0x70ef30,97,0xb0b6d3128e02d5c9ull},
        {0x71c960,505,0x772f85647888b6eeull},
        {0x658eb0,161,0xaf370d2cd2011d83ull},
        {0x70dba0,1824,0x7e8b3808234ff5cbull},
        {0xf624f8,8,0x9d542d81f08bd0cfull},
        {0xf62aa0,8,0x9dc0ad81f0e7c92full},
        {0xf624c0,8,0xa884403227e0e751ull},
        {0xf62248,8,0xaab1693229ba1db8ull},
        {0xbaf0e0,171,0x4846720ec908da45ull},
    };
    for(const auto& region:regions)
        if(SharedEngineMode::Hash(region.address,region.size)!=region.hash)return false;
    return true;
}
// Writes one call plus padding, or puts the saved bytes back.
inline bool Write(uintptr_t at,const unsigned char* bytes,unsigned size) {
    DWORD protection=0,ignored=0;
    if(!VirtualProtect(reinterpret_cast<void*>(at),size,PAGE_EXECUTE_READWRITE,&protection))return false;
    memcpy(reinterpret_cast<void*>(at),bytes,size);
    const bool flushed=FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(at),size)!=0;
    return VirtualProtect(reinterpret_cast<void*>(at),size,protection,&ignored)!=0 && flushed;
}
inline bool Apply(const Site* sites,unsigned count) {
    unsigned char saved[SiteCount][64]{};
    if(count>SiteCount)return false;
    for(unsigned i=0;i<count;++i) {
        if(sites[i].size<5 || sites[i].size>64)return false;
        memcpy(saved[i],reinterpret_cast<void*>(sites[i].at),sites[i].size);
    }
    for(unsigned i=0;i<count;++i) {
        unsigned char patch[64];
        memset(patch,0x90,sizeof(patch));
        patch[0]=0xe8;
        const int32_t delta=static_cast<int32_t>(reinterpret_cast<uintptr_t>(sites[i].bridge)-(sites[i].at+5));
        memcpy(patch+1,&delta,sizeof(delta));
        if(!Write(sites[i].at,patch,sites[i].size)) {
            // A half corrected world would drift; without the old bytes the process must not go on.
            for(unsigned j=0;j<=i;++j) {
                Write(sites[j].at,saved[j],sites[j].size);
                if(memcmp(reinterpret_cast<void*>(sites[j].at),saved[j],sites[j].size))__fastfail(7);
            }
            return false;
        }
    }
    return true;
}
inline bool Install(DWORD thread,bool (*predicate)()) {
    const DWORD error=GetLastError();
    const bool done=!installed && to_integer==0xbaf0e0 && thread==GetCurrentThreadId() && predicate && Guard()
        && Apply(Sites(),SiteCount);
    if(done){owner=thread;ready=predicate;installed=true;}
    SetLastError(error);
    return done;
}
}
