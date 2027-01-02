#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "building_sites.h"
#include "footprint_check.h"
#include "grid_search.h"
#include "recent_list.h"
#include "street_influence.h"
// Cheaper calculations for the most expensive parts of a late turn with computer players. Each of them
// returns exactly what the original returns, so a copy with them may share a room with one without (docs/CORE-PERFORMANCE.md).
// Every part stands alone: if one byte of the functions it knows is different, this part stays with the original.
namespace TurnCost {
struct Code{uintptr_t at;unsigned size;uint64_t hash;};
struct Edition{
 Code sites[3],ways[4],far_ways[6],feet[6],nodes[3],near_streets[5];  // the replaced functions come first
 BuildingSites::Layout site_list;
 GridSearch::Layout way_search;uintptr_t closed_sectors;
 FootprintCheck::Layout footprint;
 uintptr_t remove_calls[2],remove,release;
 uintptr_t length_call;
 StreetInfluence::Layout influence;
};
inline constexpr Edition Ubisoft{
 {{0xa06160,436,0x2b0a0d43470131f5ull},{0xa06320,207,0x39a344b1266d5145ull},{0xa063f0,536,0xc6e2008a5b765b04ull}},
 {{0x99eb00,1887,0x71ab17295a4b8fa4ull},{0x99e020,50,0x21596bc24f055403ull},{0x99e090,152,0x7cd35e81f1718ca0ull},{0x72ed70,93,0x6948c08d542166e3ull}},
 {{0x9f6dc0,271,0x3b9494f419d19ccfull},{0x9f6fd0,259,0xbb29b6e3a6a18e5bull},{0x99e220,314,0x6afb652151723ec3ull},{0x99e3d0,424,0xd7ddd0fc6ec6823dull},{0x99e580,410,0x4c1396e8c9561c8aull},{0x99e9c0,176,0x598ed96a332d3d23ull}},
 {{0x7173e0,582,0xa717c695451c9cafull},{0x717310,195,0x10a9400f8aeb1a1dull},{0x9958e0,288,0x40242961392a6387ull},{0x995a60,328,0xef2829ae5e84fa16ull},{0x995bb0,273,0xab8b038175f3209ull},{0x9963f0,545,0xa91d69068184d6fbull}},
 {{0x6bc320,460,0xb0791a497029e567ull},{0x6bc4f0,448,0xa385bb57a1d74770ull},{0x6bce20,284,0xa9d4f2af6720a42dull}},
 {{0xa06910,853,0xf7e2ada21e0a516ull},{0x9fdfb0,176,0x61e825a904b01a75ull},{0x9fe190,275,0x4e694c34f1f97d81ull},{0x995cd0,448,0x15fcbb8d87d7f1b8ull},{0x995ea0,208,0xe2c4adebe1d1513aull}},
 {0x13a5220,0x13a56dc,0x1142e00,0x9a7dd0,0x9ad8c0,0x9ad510,0x7a2540},
 {0x99e020,0x99e090,0x72ed70,0x50a700},0x137a450,
 {0x13a5220,0x1111da8,0x1379cd0,0x9963f0,0x995bb0},
 {0x6bc380,0x6bc550},0x6bce20,0xa22d8c,
 0x9f6e88,
 {0x13a5220,0x13a56dc,0x1142e00,0x9a7dd0,0x9e3e00,0x9fdfb0,0}
};
inline constexpr Edition Steam{
 {{0xa055e0,436,0xf3e831e38bbaff21ull},{0xa057a0,207,0x25dc127315d1f20ull},{0xa05870,536,0x86d1a5bdc45c3fc0ull}},
 {{0x99e8d0,1887,0x43b29a7876b707eaull},{0x99ddf0,50,0xaf83ef3377939cd4ull},{0x99de60,152,0x7cd35e81f1718ca0ull},{0x72ea80,93,0x6948c08d542166e3ull}},
 {{0x9f6240,271,0x7271a3f240881ab2ull},{0x9f6450,259,0xb783b5b6ef6678a7ull},{0x99dff0,314,0x9659f082b48d1c24ull},{0x99e1a0,424,0x8c1331739d2b82feull},{0x99e350,410,0xf988bae7818e58d0ull},{0x99e790,176,0x4fc54508436f61a7ull}},
 {{0x7170f0,582,0x8301cf4a7419f4b6ull},{0x717020,195,0x3942c730e494e2cfull},{0x9956b0,288,0x38b03e3dc6d617c8ull},{0x995830,328,0xe53dc344ce9efa94ull},{0x995980,273,0xab8b038175f3209ull},{0x9961c0,545,0xf327cb986d0fedd9ull}},
 {{0x6bbf00,460,0x587d60a474625ac9ull},{0x6bc0d0,448,0x55327b9d1982ce49ull},{0x6bca00,284,0xed999bb8e5303f23ull}},
 {{0xa05d90,853,0x99d33ffef1654071ull},{0x9fd430,176,0x47d182e8041f4781ull},{0x9fd610,275,0x4e694c34f1f97d81ull},{0x995aa0,448,0x824e7f48a36e6515ull},{0x995c70,208,0x890548c7d9393cc4ull}},
 {0x13a2314,0x13a27c8,0x11413a8,0x9a7ba0,0x9ad690,0x9ad2e0,0x7a2310},
 {0x99ddf0,0x99de60,0x72ea80,0x509ca0},0x1377580,
 {0x13a2314,0x110fdf8,0x1376dc0,0x9961c0,0x995980},
 {0x6bbf60,0x6bc130},0x6bca00,0xa2230c,
 0x9f6308,
 {0x13a2314,0x13a27c8,0x11413a8,0x9a7ba0,0x9e37d0,0x9fd430,0}
};

// A computer player that wants to connect a new building measures the way to every one of its buildings and takes the
// shortest. A way is at least as long as the straight line: if the line is longer than the best way so far, the search of a
// millisecond cannot change the choice. The margin is far above the rounding of the summed up lengths.
inline uintptr_t way_length=0;
inline bool __fastcall TooFar(uintptr_t task,const float* p){
 const float best=*reinterpret_cast<const float*>(task+0x34);
 if(!(best<1e9f))return false;
 const double x=static_cast<double>(p[2])-p[0],y=static_cast<double>(p[3])-p[1],far_=best*1.001+1.0;
 return x*x+y*y>far_*far_;
}
inline __declspec(naked) void WayLength(){__asm{  // ecx the task, two points on the stack, result in xmm0
 push ecx
 lea edx,[esp+8]
 call TooFar
 pop ecx
 test al,al
 jne skip
 jmp way_length
skip:
 mov eax,7f7fffffh
 movd xmm0,eax
 ret 16
}}

inline uint64_t Hash(const Code& code){
 uint64_t value=14695981039346656037ull;
 for(unsigned i=0;i<code.size;++i)value=(value^reinterpret_cast<const unsigned char*>(code.at)[i])*1099511628211ull;
 return value;
}
template<size_t N> inline bool Known(const Code (&codes)[N]){for(const auto& code:codes)if(Hash(code)!=code.hash)return false;return true;}
inline bool Write(uintptr_t at,const void* bytes,unsigned size){
 DWORD protection=0,ignored=0;void* to=reinterpret_cast<void*>(at);
 if(!VirtualProtect(to,size,PAGE_EXECUTE_READWRITE,&protection))return false;
 memcpy(to,bytes,size);const bool flushed=FlushInstructionCache(GetCurrentProcess(),to,size)!=FALSE;
 return VirtualProtect(to,size,protection,&ignored)!=FALSE && flushed;
}
inline bool Jump(uintptr_t at,const void* to,unsigned char opcode=0xe9){  // also for the target of an existing call
 unsigned char code[5]{opcode};const int32_t delta=static_cast<int32_t>(reinterpret_cast<uintptr_t>(to)-(at+5));memcpy(code+1,&delta,4);
 return Write(at,code,sizeof(code));
}
inline uintptr_t Call(uintptr_t at){int32_t delta;memcpy(&delta,reinterpret_cast<const void*>(at+1),4);return at+5+delta;}
// The original behind a jump: its first instructions, which must not hold relative addresses, and the way back.
inline uintptr_t Keep(uintptr_t at,unsigned size){
 auto* code=static_cast<unsigned char*>(VirtualAlloc(nullptr,64,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));if(!code)return 0;
 memcpy(code,reinterpret_cast<const void*>(at),size);code[size]=0xe9;
 const int32_t delta=static_cast<int32_t>(at+size-(reinterpret_cast<uintptr_t>(code)+size+5));memcpy(code+size+1,&delta,4);
 DWORD ignored=0;if(!VirtualProtect(code,64,PAGE_EXECUTE_READ,&ignored))return 0;
 FlushInstructionCache(GetCurrentProcess(),code,64);return reinterpret_cast<uintptr_t>(code);
}
// Gold: the same calculations from another compiler. Its vectors begin one word later, and arguments come in other
// registers. The list of sites keeps the original for the part along the streets.
namespace Gold {
inline constexpr Code sites[]={{0xb6cfe0,347,0xe01f94bcf8fc493full},{0xb6d140,170,0x902e0e151760d19aull},{0xaf2590,88,0xb7dc2f99789686f1ull},{0xaf2600,68,0x2d6654bb3092508dull},{0xaf2360,145,0x1dcc86eac77ab516ull},{0xaf31a0,90,0x2be5e81d18fdf771ull},{0xae83e0,150,0x6513f5ffbc346522ull}};
inline constexpr Code ways[]={{0x747830,469,0x60caee2017a3cc14ull},{0x747a10,46,0x58e103e58b4c9b18ull},{0x747a40,699,0x9dd403f6c184992dull},{0x747d00,321,0x2f37a444ef24588full},{0x747e50,49,0x7b97625cf79346cdull},{0x747f70,92,0x99f8e17034758846ull},{0x747fe0,93,0x23a7683b2737ca86ull},{0x7469f0,50,0x6f1ee3ee762d2f75ull},{0x746a60,105,0x2488d597dc3e20e8ull},{0x72ad60,34,0xb4226372b9bdd16dull},{0x72ad00,87,0x3cacab42a509b549ull},{0x44a8b0,67,0x6a79552f5b9a7ed1ull}};
// Not listed: 0x746f40, which our rooms change for the last digit of animal paths; it keeps both ends of a way.
inline constexpr Code far_ways[]={{0xb55db0,291,0xe0037a54c178053full},{0xb55fd0,372,0x443e84640205ae0cull},{0x746db0,307,0x8eb9d18f6795e437ull},{0x747560,120,0x4926cbfe2db7efb1ull},{0x747060,176,0x4aed09079f248807ull}};
inline constexpr uintptr_t world=0x10f8354,players=0x10f8668,length_call=0xb55e90;
inline uintptr_t along_streets=0xb6d140,append_site=0xaf31a0,append_field=0x44a8b0,original_sites=0;
inline const float farthest=3.4028235e38f;

inline __declspec(naked) void __fastcall AppendField(GridSearch::Fields*,void*,const uint32_t*){__asm{
 pushad
 mov edi,[esp+36]
 lea edx,[ecx-4]
 call append_field
 popad
 ret 4
}}
inline int32_t __cdecl FindWay(GridSearch::Search* s,uintptr_t goals,const GridSearch::Position* start,uintptr_t out,uint32_t* total,uint32_t limit,
  GridSearch::Blocked blocked,GridSearch::Measure rest,GridSearch::Measure cost){
 return GridSearch::Find(s,nullptr,reinterpret_cast<const GridSearch::Positions*>(goals+4),start,reinterpret_cast<GridSearch::Fields*>(out+4),total,limit,blocked,rest,cost);
}
inline __declspec(naked) void Way(){__asm{  // eax the search, the rest on the stack
 push ebp
 mov ebp,esp
 push [ebp+36]
 push [ebp+32]
 push [ebp+28]
 push [ebp+24]
 push [ebp+20]
 push [ebp+16]
 push [ebp+12]
 push [ebp+8]
 push eax
 call FindWay
 mov esp,ebp
 pop ebp
 ret 32
}}
inline __declspec(naked) void Length(){__asm{  // the task and two points on the stack, result on the x87 stack
 mov ecx,[esp+4]
 add ecx,4
 lea edx,[esp+8]
 call TooFar
 test al,al
 jne skip
 jmp way_length
skip:
 fld farthest
 ret 20
}}
inline __declspec(naked) void __stdcall AddSite(uintptr_t,const BuildingSites::Point*){__asm{  // the vector of a list, the field
 pushad
 mov edi,[esp+36]
 mov edx,[esp+40]
 call append_site
 popad
 ret 8
}}
inline __declspec(naked) bool __fastcall OriginalSites(uintptr_t,void*){__asm{jmp original_sites}}
inline bool __fastcall Sites(uintptr_t self,void*){
 using BuildingSites::Field;
 const uintptr_t w=Field(world,0),grid=Field(w,0x20),all=Field(players,0);const uint8_t number=Field<uint8_t>(self,4);
 uintptr_t player=0;for(uintptr_t i=Field(all,0xc);i!=Field(all,0x10);i+=4)if(Field<uint8_t>(Field(i,0),5)==number){player=Field(i,0);break;}
 if(!player)return OriginalSites(self,nullptr);
 const uintptr_t sectors=Field(Field(w,0x194),4),row=sectors+0x5ac;const uint8_t own=Field<uint8_t>(player,5);
 bool mine[256]{};int32_t count=0;
 for(unsigned i=0;i<0x40;++i)count+=mine[i]=Field<uint8_t>(row,i*0x24) && Field<uint8_t>(row,i*0x24+0x10)==own;
 if(Field<int32_t>(self,0xc)==count && Field(self,8)==Field(grid,0x30))return true;
 const uintptr_t lists=player+0x1f0;uintptr_t known[256]{};
 for(uintptr_t i=Field(lists,4);i!=Field(lists,8);i+=4){const uintptr_t list=Field(i,0);uintptr_t& place=known[Field<uint8_t>(list,4)];if(!place)place=list;}
 for(unsigned i=0;i<0x40;++i)if(mine[i] && !known[i])return OriginalSites(self,nullptr);
 Field<int32_t>(self,0xc)=count;Field(self,8)=Field(grid,0x30);
 for(uintptr_t i=Field(lists,4);i!=Field(lists,8);i+=4)Field(Field(i,0),0x40)=Field(Field(i,0),0x3c);
 reinterpret_cast<void(__stdcall*)(uintptr_t)>(along_streets)(self);
 const int32_t width=Field<int32_t>(grid,0x10),height=Field<int32_t>(grid,0x14),stride=Field<int32_t>(sectors,0x3c);
 const uint8_t* const map=reinterpret_cast<const uint8_t*>(Field(sectors,0x12b0));const uintptr_t* const fields=reinterpret_cast<const uintptr_t*>(Field(grid,0x1c));
 for(int32_t y=0;y<height;y+=4)for(int32_t x=0;x<width;x+=4){
  // First whose ground it is, one byte after the other; the square lies anywhere in memory.
  const uint8_t sector=map[stride*(y+2)+x+2];if(!mine[sector])continue;
  const uintptr_t square=fields[width*y+x];if(!square || Field<int32_t>(square,0xc)<4)continue;
  const BuildingSites::Point point{x+2,y+2};BuildingSites::List* const list=reinterpret_cast<BuildingSites::List*>(known[sector]+0x3c);
  if(list->end && list->end!=list->limit)*list->end++=point;else AddSite(known[sector]+0x38,&point);
 }
 return false;
}
}
enum Part:uint32_t{Sites=1,Ways=2,FarWays=4,Feet=8,Nodes=16,NearStreets=32,All=63};
inline const Edition* Pin(uint32_t edition){return edition==2?&Ubisoft:edition==3?&Steam:nullptr;}  // as in player_colour_names.h
inline void Set(const Edition& e){
 BuildingSites::at=e.site_list;GridSearch::at=e.way_search;GridSearch::at.closed_sectors=reinterpret_cast<const uint8_t*>(e.closed_sectors);
 FootprintCheck::at=e.footprint;RecentList::release=e.release;StreetInfluence::at=e.influence;
}
inline uint32_t InstallGold(uint32_t parts){
 uint32_t done=0;GridSearch::at={0x7469f0,0x746a60,0x72ad60,reinterpret_cast<uintptr_t>(&Gold::AppendField),reinterpret_cast<const uint8_t*>(0x10e59b8),true};
 const bool sites=Known(Gold::sites),ways=Known(Gold::ways),far_ways=Known(Gold::far_ways);
 if(parts&Sites && sites){Gold::original_sites=Keep(Gold::sites[0].at,6);if(Gold::original_sites && Jump(Gold::sites[0].at,&Gold::Sites))done|=Sites;}
 if(parts&Ways && ways && Jump(Gold::ways[0].at,&Gold::Way))done|=Ways;
 if(parts&FarWays && far_ways && ways){way_length=Call(Gold::length_call);if(way_length==Gold::far_ways[1].at && Jump(Gold::length_call,&Gold::Length,0xe8))done|=FarWays;}
 return done;
}
// Returns the parts that run now.
inline uint32_t Install(uint32_t edition,uintptr_t image,uint32_t parts=All){
 if(edition==1 && image==0x400000)return InstallGold(parts);
 const Edition* const e=Pin(edition);if(!e || image!=0x400000)return 0;
 Set(*e);uint32_t done=0;
 const bool sites=Known(e->sites),ways=Known(e->ways),far_ways=Known(e->far_ways),feet=Known(e->feet),nodes=Known(e->nodes),near_streets=Known(e->near_streets);
 if(parts&Sites && sites && Jump(e->sites[0].at,&BuildingSites::Update))done|=Sites;
 if(parts&Ways && ways && Jump(e->ways[0].at,&GridSearch::Find))done|=Ways;
 if(parts&FarWays && far_ways && ways){way_length=Call(e->length_call);if(way_length==e->far_ways[1].at && Jump(e->length_call,&WayLength,0xe8))done|=FarWays;}
 if(parts&Feet && feet && Jump(e->feet[0].at,&FootprintCheck::Entry))done|=Feet;
 if(parts&Nodes && nodes && Call(e->remove_calls[0])==e->remove && Call(e->remove_calls[1])==e->remove
  && Jump(e->remove_calls[0],&RecentList::Remove,0xe8) && Jump(e->remove_calls[1],&RecentList::Remove,0xe8))done|=Nodes;
 if(parts&NearStreets && near_streets){StreetInfluence::at.original=Keep(e->near_streets[0].at,6);
  if(StreetInfluence::at.original && Jump(e->near_streets[0].at,&StreetInfluence::Update))done|=NearStreets;}
 return done;
}
}
