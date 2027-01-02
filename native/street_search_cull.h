#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
// The game's search for the street nearest to a point measures the distance to every street of the grid cells around it
// (History 0x6e4a10, Gold 0x64d5b0). The computer players ask it dozens of times per turn for every building site they
// weigh. This module puts a cheap test before the measurement: a street whose bounding box is farther away than the best
// street so far can never win, so the original jumps straight to the next one. Every street that could win still goes
// through the original arithmetic: same street, same distance, same bits (docs/CORE-PERFORMANCE.md).
//
// The margin of one game unit (a hundredth of a cell) is far above the rounding of the original, which works with single
// precision on coordinates below 100,000. Reads only what the original reads next; an unknown object takes the original way.
namespace StreetSearchCull {
struct Layout {
 uintptr_t site=0,resume=0,skip=0,vtable=0;   // the jump's place, the way back into the measurement, the next street, CStreet
 const unsigned char* expected=nullptr;unsigned length=0;  // the original bytes at the jump's place
};
inline uintptr_t resume=0,skip=0,street=0;inline Layout active{};inline bool installed=false;
// Lab only: 0 measures every street again, for comparisons in the same process.
inline uint32_t enabled=1;
__declspec(align(16)) inline const float margin[4]{1,1,1,1};

// History: [esi] streets of the cell, edi index, [ebp+8] the point, [esp+14h] best squared distance so far.
inline __declspec(naked) void HistoryBridge(){__asm{
 cmp enabled,0
 je original
 mov eax,[esi]
 mov ecx,[eax+edi*4]
 mov eax,street
 cmp [ecx],eax
 jne original
 movss xmm4,dword ptr [esp+14h]
 push ebx
 push esi
 mov edx,[ecx+58h]
 mov ebx,[edx+44h]
 mov edx,[edx+48h]
 sub edx,ebx
 sar edx,3
 mov esi,[ecx+28h]
 mov ecx,[ecx+24h]
 movzx eax,cx
 cmp eax,edx
 jae unknown
 cmp [ebx+eax*8],ecx
 jne unknown
 mov ecx,[ebx+eax*8+4]
 movzx eax,si
 cmp eax,edx
 jae unknown
 cmp [ebx+eax*8],esi
 jne unknown
 mov eax,[ebx+eax*8+4]
 pop esi
 pop ebx
 mov edx,[ebp+8]
 movq xmm0,qword ptr [ecx+8]
 movq xmm1,qword ptr [eax+8]
 movq xmm2,qword ptr [edx]
 movaps xmm3,xmm0
 minps xmm0,xmm1
 maxps xmm1,xmm3
 subps xmm0,xmm2
 subps xmm2,xmm1
 maxps xmm0,xmm2
 subps xmm0,margin
 xorps xmm1,xmm1
 maxps xmm0,xmm1
 mulps xmm0,xmm0
 movaps xmm1,xmm0
 shufps xmm1,xmm1,1
 addss xmm0,xmm1
 comiss xmm0,xmm4
 jbe original
 jmp skip
unknown:
 pop esi
 pop ebx
original:
 lea ecx,[esp+5Ch]
 mov dword ptr [esp+4Ch],0
 jmp resume
}}
inline constexpr unsigned char HistoryBytes[]={0x8d,0x4c,0x24,0x5c,0xc7,0x44,0x24,0x4c,0,0,0,0};

// Gold: [edi+4] streets of the cell, ebx index, [ebp+8] the point, [ebp-8] best squared distance; 0.0 lies on the x87 stack.
inline __declspec(naked) void GoldBridge(){__asm{
 cmp enabled,0
 je original
 mov eax,[edi+4]
 mov ecx,[eax+ebx*4]
 mov eax,street
 cmp [ecx],eax
 jne original
 push ebx
 push esi
 mov edx,[ecx+58h]
 mov ebx,[edx+4Ch]
 mov edx,[edx+50h]
 sub edx,ebx
 sar edx,3
 mov esi,[ecx+28h]
 mov ecx,[ecx+24h]
 movzx eax,cx
 cmp eax,edx
 jae unknown
 cmp [ebx+eax*8],ecx
 jne unknown
 mov ecx,[ebx+eax*8+4]
 movzx eax,si
 cmp eax,edx
 jae unknown
 cmp [ebx+eax*8],esi
 jne unknown
 mov eax,[ebx+eax*8+4]
 pop esi
 pop ebx
 mov edx,[ebp+8]
 movq xmm0,qword ptr [ecx+8]
 movq xmm1,qword ptr [eax+8]
 movq xmm2,qword ptr [edx]
 movaps xmm3,xmm0
 minps xmm0,xmm1
 maxps xmm1,xmm3
 subps xmm0,xmm2
 subps xmm2,xmm1
 maxps xmm0,xmm2
 subps xmm0,margin
 xorps xmm1,xmm1
 maxps xmm0,xmm1
 mulps xmm0,xmm0
 movaps xmm1,xmm0
 shufps xmm1,xmm1,1
 addss xmm0,xmm1
 comiss xmm0,dword ptr [ebp-8]
 jbe original
 jmp skip
unknown:
 pop esi
 pop ebx
original:
 mov edx,[edi+4]
 fst dword ptr [ebp-28h]
 jmp resume
}}
inline constexpr unsigned char GoldBytes[]={0x8b,0x57,0x04,0xd9,0x55,0xd8};

inline bool Write(uintptr_t at,const unsigned char* bytes,unsigned size){
 DWORD protection=0,ignored=0;void* to=reinterpret_cast<void*>(at);
 if(!VirtualProtect(to,size,PAGE_EXECUTE_READWRITE,&protection))return false;
 memcpy(to,bytes,size);const bool flushed=FlushInstructionCache(GetCurrentProcess(),to,size)!=FALSE;
 return VirtualProtect(to,size,protection,&ignored)!=FALSE && flushed;
}
struct Place{uintptr_t function;unsigned size;uint64_t hash;Layout at;};  // the whole search, as it must be found
inline Place Pin(uint32_t edition){  // 1 Gold, 2 Ubisoft, 3 Steam, as in player_colour_names.h
 if(edition==1)return {0x64d5b0,567,0xe5f08c1704382b59ull,{0x64d6f9,0x64d6ff,0x64d794,0xf3bcb4,GoldBytes,sizeof(GoldBytes)}};
 if(edition==2)return {0x6e4a10,792,0x37bd9f4f9178515bull,{0x6e4bf3,0x6e4bff,0x6e4cb9,0x1142e00,HistoryBytes,sizeof(HistoryBytes)}};
 if(edition==3)return {0x6e45c0,792,0x51435490a09bc03cull,{0x6e47a3,0x6e47af,0x6e4869,0x11413a8,HistoryBytes,sizeof(HistoryBytes)}};
 return {};
}
inline uint64_t Hash(uintptr_t at,unsigned size){
 uint64_t value=14695981039346656037ull;
 for(unsigned i=0;i<size;++i)value=(value^reinterpret_cast<const unsigned char*>(at)[i])*1099511628211ull;
 return value;
}
inline bool Install(const Layout& value,void (*bridge)()){
 if(installed || !value.site || !value.resume || !value.skip || !value.vtable || value.length<5 || value.length>16
  || memcmp(reinterpret_cast<const void*>(value.site),value.expected,value.length))return false;
 resume=value.resume;skip=value.skip;street=value.vtable;
 unsigned char patch[16];memset(patch,0xcc,sizeof(patch));patch[0]=0xe9;
 const int32_t delta=static_cast<int32_t>(reinterpret_cast<uintptr_t>(bridge)-(value.site+5));memcpy(patch+1,&delta,4);
 if(!Write(value.site,patch,value.length))return false;
 active=value;installed=true;return true;
}
// Any byte of the search that is not the known one: nothing is installed and the original keeps measuring every street.
// The result is the same either way, so a copy without this test may share a room with one that has it.
inline bool Install(uint32_t edition,uintptr_t image){
 auto place=Pin(edition);if(!place.function || image!=0x400000 || Hash(place.function,place.size)!=place.hash)return false;
 return Install(place.at,edition==1?&GoldBridge:&HistoryBridge);
}
}
