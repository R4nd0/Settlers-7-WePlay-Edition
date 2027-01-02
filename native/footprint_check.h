#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
// Before something is placed, the game looks at every field under its rectangle (History 0x7173e0): is one of them blocked
// or foreign ground? The computer players ask this for every place they weigh. The original allocates memory for the two
// sides of the rectangle and looks up the map again for every field.
//
// This module keeps the sides on the stack and the map in registers. The edges themselves are still walked by the
// original functions, so every field is visited in the same order with the same result (docs/CORE-PERFORMANCE.md).
namespace FootprintCheck {
struct Layout{uintptr_t world=0,ground=0,border=0,edge=0,next=0;};  // pointers to the world, two tables by kind, edge functions
inline Layout at{};
struct Point{float x,y;};
struct Points{const Point* begin;const Point* end;const Point* limit;};
struct Edge{uint8_t done,first;uint16_t pad;int32_t sx,sy;float dx,dy,tx,ty;int32_t x,y,end_x,end_y;};
static_assert(sizeof(Edge)==0x2c);
template<class T=uint32_t> inline T& Field(uintptr_t base,unsigned offset){return *reinterpret_cast<T*>(base+offset);}
inline bool __cdecl Blocked(const Point* p,uint32_t kind,uint32_t blocked,uint32_t owner,uint32_t anyone,uint32_t* seen){
 const auto edge=reinterpret_cast<void(__thiscall*)(Edge*,const Point*,const Point*,uint32_t)>(at.edge);
 const auto next=reinterpret_cast<bool(__stdcall*)(Edge*,uint32_t*,const Points*)>(at.next);
 unsigned top=p[1].y>p[0].y?1:0;if(p[2].y>p[top].y)top=2;if(p[3].y>p[top].y)top=3;
 const Point a[2]{p[(top+1)&3],p[(top-2)&3]},b[2]{p[(top-1)&3],p[(top-2)&3]};
 const Points left{a,a+2,a+2},right{b,b+2,b+2};uint32_t i=0,k=0;Edge from{},to{};
 edge(&from,p+top,a,1);edge(&to,p+top,b,0);
 const uintptr_t sectors=Field(Field(Field(at.world,0),0x190),4),grid=Field(sectors,0x550);
 const int32_t width=Field<int32_t>(grid,0),height=Field<int32_t>(grid,4);const uint32_t* const fields=reinterpret_cast<const uint32_t*>(Field(grid,8));
 const uint32_t ground=Field(at.ground,kind*4),border=Field(at.border,kind*4);
 const uint8_t* const map=reinterpret_cast<const uint8_t*>(Field(sectors,0xfac));const int32_t stride=Field<int32_t>(sectors,0x3c);
 for(int32_t x=from.x,y=from.y;i<2;){
  if(x>=0 && x<width && y>=0 && y<height){
   const uint32_t* const field=fields+2*(width*y+x);*seen|=field[0];
   if(field[0]&blocked || field[0]&ground && (field[1]&border)==border)return true;
   if(!(anyone&0xff) && map[stride*y+x]!=static_cast<uint8_t>(owner))return true;
  }
  if(++x>to.x && next(&from,&i,&left) && next(&to,&k,&right)){x=from.x;y=from.y;}
 }
 return false;
}
// The original takes the rectangle in ecx and the kind in edx; its caller removes the other four arguments.
inline __declspec(naked) void Entry(){__asm{
 push ebp
 mov ebp,esp
 push [ebp+20]
 push [ebp+16]
 push [ebp+12]
 push [ebp+8]
 push edx
 push ecx
 call Blocked
 mov esp,ebp
 pop ebp
 ret
}}
}
