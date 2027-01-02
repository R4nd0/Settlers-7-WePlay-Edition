#pragma once
#include <windows.h>
#include <emmintrin.h>
#include <cstdint>
#include <cstring>
// Every computer player keeps a list of places for buildings per own sector: a point every 300 units along the streets and
// every fourth field of the building grid that has room for four fields (docs/AI-NATIVE-REFERENCE.md, BuildingSites).
// The original makes the list again after every change of the grid and looks through the whole map for it: for each of
// 173,000 fields it follows a pointer to the free square before it asks whose sector the field lies in.
//
// This module makes the same list in the same order, but asks for the owner first. That is a byte of a small table, and
// most fields belong to somebody else. Same points, same order, same bits (docs/CORE-PERFORMANCE.md).
namespace BuildingSites {
struct Layout {  // History only
 uintptr_t world=0,players=0,street=0;   // pointers to the world and to the computer players, vtable of CStreet
 uintptr_t player=0,clear=0,sector=0,append=0;  // find a player, empty all lists, list of a sector, append a point
};
inline Layout at{};
struct Point{int32_t x,y;};
struct List{Point* begin;Point* end;Point* limit;};
template<class T=uint32_t> inline T& Field(uintptr_t base,unsigned offset){return *reinterpret_cast<T*>(base+offset);}

struct Lists {  // the lists of one player by sector number, looked up once
 uintptr_t owner;List* known[256]{};
 explicit Lists(uintptr_t player):owner(player+0x1b8){}
 void Add(uint8_t sector,Point point){
  List*& list=known[sector];
  if(!list)list=reinterpret_cast<List*>(reinterpret_cast<uintptr_t(__thiscall*)(uintptr_t,uint32_t)>(at.sector)(owner,sector)+0x34);
  if(list->end!=list->limit && list->end)*list->end++=point;
  else reinterpret_cast<void(__thiscall*)(List*,const Point*)>(at.append)(list,&point);
 }
};
// The position of a street's end: the entity with this number, as in the original.
inline const float* End(uintptr_t entities,uint32_t number){
 const uintptr_t rows=Field(entities,0x44);const uint32_t count=static_cast<int32_t>(Field(entities,0x48)-rows)>>3,i=number&0xffff;
 const uintptr_t entity=i<count && Field(rows,i*8)==number?Field(rows,i*8+4):0;
 return reinterpret_cast<const float*>(entity+8);
}
inline bool Owned(uintptr_t sectors,unsigned sector,uint8_t player){
 const uintptr_t row=sectors+0x554+(sector+3)*0x1c;return Field<uint8_t>(row,0) && Field<uint8_t>(row,0xc)==player;
}
inline void AlongStreet(Lists& lists,uintptr_t sectors,uint8_t player,const float* a,const float* b){
 const __m128 ax=_mm_load_ss(a),ay=_mm_load_ss(a+1);__m128 dx=_mm_sub_ss(_mm_load_ss(b),ax),dy=_mm_sub_ss(_mm_load_ss(b+1),ay);
 const __m128 length=_mm_sqrt_ss(_mm_add_ss(_mm_mul_ss(dy,dy),_mm_mul_ss(dx,dx))),step=_mm_set_ss(300.0f),field=_mm_set_ss(100.0f);
 if(_mm_comigt_ss(step,length))return;
 if(_mm_ucomineq_ss(length,_mm_setzero_ps())){dx=_mm_div_ss(dx,length);dy=_mm_div_ss(dy,length);}
 const uint32_t count=static_cast<uint32_t>(_mm_cvttss_si32(_mm_div_ss(length,step)));
 const uintptr_t map=Field(sectors,0xfac);const int32_t width=Field<int32_t>(sectors,0x3c);
 for(uint32_t i=0;i<count;++i){
  const __m128 way=_mm_cvtsd_ss(_mm_setzero_ps(),_mm_cvtsi32_sd(_mm_setzero_pd(),static_cast<int32_t>(i*300)));
  const Point point{_mm_cvttss_si32(_mm_div_ss(_mm_add_ss(ax,_mm_mul_ss(dx,way)),field)),_mm_cvttss_si32(_mm_div_ss(_mm_add_ss(ay,_mm_mul_ss(dy,way)),field))};
  const uint8_t sector=*reinterpret_cast<const uint8_t*>(map+width*point.y+point.x);
  if(sector<0x40 && Owned(sectors,sector,player))lists.Add(sector,point);
 }
}
inline bool __fastcall Update(uintptr_t self,void*){
 const uintptr_t world=Field(at.world,0),grid=Field(world,0x20),sectors=Field(Field(world,0x190),4);
 const uint8_t number=Field<uint8_t>(self,4);
 const uintptr_t player=reinterpret_cast<uintptr_t(__thiscall*)(uintptr_t,uint32_t)>(at.player)(Field(at.players,0),number);
 const uint8_t own=Field<uint8_t>(player,5);int32_t count=0;
 for(unsigned i=0;i<0x40;++i)count+=Owned(sectors,i,own);
 if(Field<int32_t>(self,0xc)==count && Field(self,8)==Field(grid,0x30))return true;
 Field(self,8)=Field(grid,0x30);Field<int32_t>(self,0xc)=count;
 reinterpret_cast<void(__thiscall*)(uintptr_t)>(at.clear)(player+0x1b8);
 Lists lists(player);
 const uintptr_t entities=Field(world,0x130),streets=Field(Field(world,0x134),4);
 for(uintptr_t node=Field(streets,0);node!=streets;node=Field(node,0)){
  const uintptr_t street=Field(node,8);
  const auto id=[street](unsigned offset,unsigned method){return Field(street,0)==at.street?Field(street,offset)
   :*reinterpret_cast<const uint32_t*(__thiscall*)(uintptr_t)>(Field(Field(street,0),method))(street);};
  const float* a=End(entities,id(0x24,0x78));const float* b=End(entities,id(0x28,0x7c));
  AlongStreet(lists,sectors,number,a,b);
 }
 const int32_t width=Field<int32_t>(grid,0x10),height=Field<int32_t>(grid,0x14);
 const uintptr_t fields=Field(grid,0x1c);const uint8_t* map=reinterpret_cast<const uint8_t*>(Field(sectors,0xfac));const int32_t stride=Field<int32_t>(sectors,0x3c);
 bool mine[256];for(unsigned i=0;i<256;++i)mine[i]=i<0x40 && Owned(sectors,i,own);
 const bool inside=width+2<=stride+2 && height+2<=Field<int32_t>(sectors,0x40)+2 && width%4==0 && height%4==0;
 for(int32_t y=0;y<height;y+=4){
  const uint8_t* row=map+stride*(y+2)+2;const uintptr_t* squares=reinterpret_cast<const uintptr_t*>(fields)+width*y;
  for(int32_t x=0;x<width;x+=4){
   if(inside && !mine[row[x]])continue;
   const uintptr_t square=squares[x];
   if(!square || Field<int32_t>(square,0xc)<4)continue;
   const uint8_t sector=row[x];
   if(!Owned(sectors,sector,own))continue;
   lists.Add(sector,{x+2,y+2});
  }
 }
 return false;
}
}
