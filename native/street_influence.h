#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
// Every computer player keeps a map of the neighbourhood of streets (History 0xa06910) and makes it again after every
// change of the street net. The map does not depend on the player: seven players calculate the same numbers seven times.
//
// This module remembers the last map together with the ends of all streets it was made from. If these and the size of the
// map are the same, the numbers are copied; otherwise the original calculates (docs/CORE-PERFORMANCE.md).
namespace StreetInfluence {
struct Layout{uintptr_t world=0,players=0,street=0,player=0,map=0,clear=0,original=0;};
inline Layout at{};
template<class T=uint32_t> inline T& Field(uintptr_t base,unsigned offset){return *reinterpret_cast<T*>(base+offset);}
struct Kept{std::vector<uint64_t> ends;std::vector<uint32_t> values;uint32_t size[6]{},range[4]{};bool valid=false;};
inline Kept kept;inline std::vector<uint64_t> ends;
inline uint64_t End(uintptr_t entities,uint32_t number){
 const uintptr_t rows=Field(entities,0x44);const uint32_t count=static_cast<int32_t>(Field(entities,0x48)-rows)>>3,i=number&0xffff;
 const uintptr_t entity=i<count && Field(rows,i*8)==number?Field(rows,i*8+4):0;
 return entity?Field<uint64_t>(entity,8):~0ull;
}
inline bool Streets(uintptr_t world){
 const uintptr_t entities=Field(world,0x130),list=Field(Field(world,0x134),4);ends.clear();
 for(uintptr_t node=Field(list,0);node!=list;node=Field(node,0)){
  const uintptr_t street=Field(node,8);if(Field(street,0)!=at.street)return false;
  ends.push_back(End(entities,Field(street,0x24)));ends.push_back(End(entities,Field(street,0x28)));
 }
 return true;
}
inline uintptr_t Map(uintptr_t self){
 const uintptr_t player=reinterpret_cast<uintptr_t(__thiscall*)(uintptr_t,uint32_t)>(at.player)(Field(at.players,0),Field<uint8_t>(self,4));
 uint32_t key=0x10001;return reinterpret_cast<uintptr_t(__thiscall*)(uintptr_t,uint32_t,const uint32_t*)>(at.map)(player+0xbc,2,&key);
}
inline void Size(uintptr_t map,uintptr_t world,uint32_t (&size)[6]){
 const uintptr_t sectors=Field(Field(world,0x190),4);
 size[0]=Field(map,4);size[1]=Field(map,0x34);size[2]=Field(map,0x38);size[3]=Field(sectors,0x34);size[4]=Field(sectors,0x38);size[5]=0;
}
inline bool __fastcall Update(uintptr_t self,void*){
 const auto original=reinterpret_cast<bool(__thiscall*)(uintptr_t)>(at.original);
 const uintptr_t world=Field(at.world,0),entities=Field(world,0x130);
 if(Field(entities,4)==Field(self,8))return true;
 if(!Streets(world))return original(self);
 uint32_t size[6];
 if(kept.valid && kept.ends==ends){
  const uintptr_t map=Map(self);Size(map,world,size);
  if(!memcmp(size,kept.size,sizeof(size))){
   Field(self,8)=Field(entities,4);
   reinterpret_cast<void(__thiscall*)(uintptr_t)>(at.clear)(map);
   memcpy(reinterpret_cast<void*>(Field(map,0x18)),kept.values.data(),kept.values.size()*4);memcpy(&Field(map,0x1c),kept.range,sizeof(kept.range));
   return false;
  }
 }
 const bool result=original(self);const uintptr_t map=Map(self);Size(map,world,size);
 const uint32_t* const values=reinterpret_cast<const uint32_t*>(Field(map,0x18));
 kept.ends=ends;kept.values.assign(values,values+size[1]*size[2]);memcpy(kept.size,size,sizeof(size));memcpy(kept.range,&Field(map,0x1c),sizeof(kept.range));kept.valid=true;
 return result;
}
}
