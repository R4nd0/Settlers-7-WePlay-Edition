#pragma once
#include <windows.h>
#include <xmmintrin.h>
#include <cstdint>
#include <cstring>
// The game's way search over the free squares of a grid (History 0x99eb00): A* from a list of goals to one start field.
// Settlers and the computer players use it. The original fetches every neighbour, its time stamp and its square one after
// the other from distant memory and calls three small functions for each of them.
//
// This module is the same search with the same order of steps, the same heap and the same marks in the squares. It asks
// for the memory of all neighbours ahead and contains the known small functions. Same way, same cost
// (docs/CORE-PERFORMANCE.md).
namespace GridSearch {
struct Link;
struct Square{uint32_t unknown;int32_t x,y,size;uint32_t sector,kind;Link* links;uint32_t cost,state,parent;};
struct Link{Square* square;Link* next;};
struct Grid{uint32_t unknown[4];int32_t width,height;uint32_t more;Square** fields;};
struct Entry{uint32_t key,field;};
struct Search{Entry heap[100001];int32_t count,pad;int32_t start_x,start_y;uint32_t start_field,start_kind;Grid* grid;uint16_t* stamps;uint16_t stamp;};
static_assert(sizeof(Square)==0x28 && offsetof(Square,links)==0x18 && offsetof(Square,state)==0x20);
static_assert(offsetof(Grid,width)==0x10 && offsetof(Grid,fields)==0x1c);
static_assert(offsetof(Search,count)==0xc3508 && offsetof(Search,start_x)==0xc3510 && offsetof(Search,start_field)==0xc3518
 && offsetof(Search,grid)==0xc3520 && offsetof(Search,stamp)==0xc3528);
struct Position{float x,y;};
struct Positions{Position* begin;Position* end;Position* limit;};
struct Fields{uint32_t* begin;uint32_t* end;uint32_t* limit;};
using Blocked=bool(__cdecl*)(uint32_t sector,uint32_t from,uint32_t to);
using Measure=uint32_t(__cdecl*)(int32_t x0,int32_t y0,int32_t x1,int32_t y1,uint32_t kind0,uint32_t kind1);
struct Layout{uintptr_t blocked_ai=0,cost_ai=0,estimate=0,append=0;const uint8_t* closed_sectors=nullptr;bool exact=false;};  // exact: Gold divides with more digits
inline Layout at{};
inline constexpr uint32_t Last=99999;  // the heap of the original holds no more

inline void Push(Search& s,uint32_t key,uint32_t field){
 if(s.count==static_cast<int32_t>(Last))return;
 int32_t i=++s.count;
 while(i>1){const int32_t up=i/2;if(key>=s.heap[up].key)break;s.heap[i]=s.heap[up];i=up;}
 s.heap[i]={key,field};
}
// The last entry takes the place of the top and sinks. It nearly always belongs far down: go down along the smaller children
// first, then up again to the place where the original stops, the first one whose child is not smaller than the entry.
inline void Sink(Search& s){
 const Entry moved=s.heap[1];const int32_t count=s.count;int32_t i=1,k=2;
 for(;k<count;k=i+i){k+=s.heap[k+1].key<s.heap[k].key;s.heap[i]=s.heap[k];i=k;}
 if(k==count){s.heap[i]=s.heap[k];i=k;}
 while(i>1){const int32_t up=i/2;if(s.heap[up].key<moved.key)break;s.heap[i]=s.heap[up];i=up;}
 s.heap[i]=moved;
}
inline uint32_t Distance(uint32_t a,uint32_t b){return a>b?a-b:b-a;}
struct Ai {
 static bool Closed(Blocked,uint32_t sector,uint32_t,uint32_t to){
  if(at.closed_sectors[sector] || to&0x400001)return true;
  return !(to&0x1080) && to&0xa0002c;
 }
 static uint32_t Cost(Measure,int32_t x0,int32_t y0,int32_t x1,int32_t y1,uint32_t k0,uint32_t k1){
  const uint32_t dx=Distance(x0,x1),dy=Distance(y0,y1),low=dx<=dy?dx:dy,straight=dx<=dy?dy-dx:dx-dy;
  const auto ground=[](uint32_t k){return k&0x80?10u:k&0x1000000?200u:50u;};
  return (ground(k0)+ground(k1))*(straight*10+low*14);
 }
 static uint32_t Rest(Measure,int32_t x0,int32_t y0,int32_t x1,int32_t y1,uint32_t,uint32_t){
  const uint32_t dx=Distance(x0,x1),dy=Distance(y0,y1);return dx<=dy?dx*280+(dy-dx)*200:dy*280+(dx-dy)*200;
 }
};
struct Any {
 static bool Closed(Blocked f,uint32_t sector,uint32_t from,uint32_t to){return f(sector,from,to);}
 static uint32_t Cost(Measure f,int32_t x0,int32_t y0,int32_t x1,int32_t y1,uint32_t k0,uint32_t k1){return f(x0,y0,x1,y1,k0,k1);}
 static uint32_t Rest(Measure f,int32_t x0,int32_t y0,int32_t x1,int32_t y1,uint32_t k0,uint32_t k1){return f(x0,y0,x1,y1,k0,k1);}
};
// A neighbour of the square `from`: entered into the heap if this way to it is the best one so far.
template<class T> inline void Visit(Search& s,const Square& from,int32_t fx,int32_t fy,uint32_t base,uint32_t from_field,uint32_t state,uint32_t closed,
  Square* q,Blocked blocked,Measure rest,Measure cost){
 const uint32_t field=s.grid->width*q->y+q->x;const bool seen=s.stamps[field]==s.stamp;
 if(seen && (closed==1?(q->state&3)==1:(q->state&3)!=0))return;
 if(T::Closed(blocked,q->sector,from.kind,q->kind))return;
 int32_t x=s.start_x,y=s.start_y;
 if(field!=s.start_field){x=q->x+(q->size>>1);y=q->y+(q->size>>1);}
 const uint32_t way=T::Cost(cost,fx,fy,x,y,from.kind,q->kind)+base;
 if(seen && way>=q->cost)return;
 q->cost=way;q->state=state;q->parent=from_field;
 // Its own neighbours are asked for when it comes to the top of the heap; the list lies mostly in two lines.
 _mm_prefetch(reinterpret_cast<const char*>(q->links),_MM_HINT_T0);_mm_prefetch(reinterpret_cast<const char*>(q->links)+64,_MM_HINT_T0);
 Push(s,T::Rest(rest,x,y,s.start_x,s.start_y,q->kind,s.start_kind)+way,field);
 s.stamps[field]=s.stamp;
}
template<class T> inline void Neighbours(Search& s,const Square& from,int32_t fx,int32_t fy,uint32_t base,uint32_t state,uint32_t closed,
  Blocked blocked,Measure rest,Measure cost){
 const uint32_t from_field=s.grid->width*from.y+from.x;Square* ahead[64];const Link* link=from.links;
 while(link){
  unsigned n=0;
  for(;link && n<64;link=link->next){ahead[n]=link->square;_mm_prefetch(reinterpret_cast<const char*>(ahead[n])+4,_MM_HINT_T0);_mm_prefetch(reinterpret_cast<const char*>(ahead[n])+0x27,_MM_HINT_T0);++n;}
  for(unsigned i=0;i<n;++i)_mm_prefetch(reinterpret_cast<const char*>(s.stamps+s.grid->width*ahead[i]->y+ahead[i]->x),_MM_HINT_T0);
  for(unsigned i=0;i<n;++i)Visit<T>(s,from,fx,fy,base,from_field,state,closed,ahead[i],blocked,rest,cost);
 }
}
inline int32_t ExactField(const float* value){
 static const double unit=100.0;int32_t field;const double* const by=&unit;
 __asm{
  mov eax,value
  fld dword ptr [eax]
  mov eax,by
  fdiv qword ptr [eax]
  fisttp field
 }
 return field;
}
inline bool Field(const Search& s,const Position& p,int32_t& x,int32_t& y){
 if(at.exact){x=ExactField(&p.x);y=ExactField(&p.y);return x>=0 && x<s.grid->width && y>=0 && y<s.grid->height;}
 const __m128 unit=_mm_set_ss(100.0f);
 y=_mm_cvttss_si32(_mm_div_ss(_mm_load_ss(&p.y),unit));x=_mm_cvttss_si32(_mm_div_ss(_mm_load_ss(&p.x),unit));
 return x>=0 && x<s.grid->width && y>=0 && y<s.grid->height;
}
template<class T> inline int32_t Run(Search& s,const Positions& goals,const Position& start,Fields* out,uint32_t* total,uint32_t limit,
  Blocked blocked,Measure rest,Measure cost){
 if(goals.begin==goals.end)return -1;
 int32_t x,y;const bool inside=Field(s,start,x,y);s.start_x=x;s.start_y=y;
 if(!inside)return -1;
 Square** const fields=s.grid->fields;const int32_t width=s.grid->width;
 const Square* const first=fields[width*y+x];s.start_field=width*first->y+first->x;
 if(T::Closed(blocked,first->sector,0,first->kind))return -1;
 ++s.stamp;s.count=0;
 if(!s.stamp){memset(s.stamps,0,static_cast<size_t>(s.grid->width*s.grid->height)*2);s.stamp=1;}
 for(uint32_t i=0;i<static_cast<uint32_t>(goals.end-goals.begin);++i){
  if(!Field(s,goals.begin[i],x,y))continue;
  Square* const q=fields[width*y+x];const uint32_t field=width*q->y+q->x;
  if(T::Closed(blocked,q->sector,q->kind,q->kind))continue;
  if(field==s.start_field){
   const uint32_t way=T::Cost(cost,x,y,s.start_x,s.start_y,s.start_kind,s.start_kind);
   if(s.stamps[field]==s.stamp && way>=q->cost)continue;
   q->cost=way;q->state=i<<2;q->parent=0;Push(s,way,field);s.stamps[field]=s.stamp;
   continue;
  }
  q->cost=0;q->state=0xfffffffd;q->parent=0;s.stamps[field]=s.stamp;
  Neighbours<T>(s,*q,x,y,0,i<<2,0,blocked,rest,cost);
 }
 bool found=false;
 while(s.count){
  const uint32_t field=s.heap[1].field;s.heap[1]=s.heap[s.count--];Sink(s);
  if(s.count)_mm_prefetch(reinterpret_cast<const char*>(fields+s.heap[1].field),_MM_HINT_T0);
  Square* const q=fields[field];
  if((q->state&3)==1)continue;
  if(q->cost>limit)return -1;
  if(field==s.start_field){found=true;break;}
  Neighbours<T>(s,*q,q->x+(q->size>>1),q->y+(q->size>>1),q->cost,0xfffffffc,1,blocked,rest,cost);
  q->state=q->state&0xfffffffd|1;
 }
 if(!found)return -1;
 *total=fields[s.start_field]->cost;
 const auto append=reinterpret_cast<void(__thiscall*)(Fields*,const uint32_t*)>(at.append);
 uint32_t field=s.start_field;int32_t goal;
 do{append(out,&field);const Square* q=fields[field];goal=static_cast<int32_t>(q->state)>>2;field=q->parent;}while(goal==-1);
 if(field)append(out,&field);
 return goal;
}
inline int32_t __fastcall Find(Search* s,void*,const Positions* goals,const Position* start,Fields* out,uint32_t* total,uint32_t limit,
  Blocked blocked,Measure rest,Measure cost){
 if(reinterpret_cast<uintptr_t>(blocked)==at.blocked_ai && reinterpret_cast<uintptr_t>(rest)==at.estimate && reinterpret_cast<uintptr_t>(cost)==at.cost_ai)
  return Run<Ai>(*s,*goals,*start,out,total,limit,blocked,rest,cost);
 return Run<Any>(*s,*goals,*start,out,total,limit,blocked,rest,cost);
}
}
