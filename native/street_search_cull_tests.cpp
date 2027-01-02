#include "street_search_cull.h"
#include <cstdio>
#include <cmath>
#include <random>
// The two hooks against made-up streets: a street may only be skipped when it is farther away than the best one so far.
namespace {
using namespace StreetSearchCull;
uint32_t way=0;
__declspec(naked) void HistoryEnd(){__asm{
 mov way,1
 mov esp,ebp
 pop ebp
 add esp,12
 pop ebx
 pop edi
 pop esi
 ret
}}
__declspec(naked) void HistorySkip(){__asm{
 mov way,2
 mov esp,ebp
 pop ebp
 add esp,12
 pop ebx
 pop edi
 pop esi
 ret
}}
// Stack as in the search: [ebp+8] the point, [esp+14h] the best squared distance, esi the list, edi the index.
__declspec(naked) void __cdecl RunHistory(const float*,const uintptr_t*,uint32_t,float){__asm{
 push esi
 push edi
 push ebx
 mov eax,[esp+16]
 mov esi,[esp+20]
 mov edi,[esp+24]
 movss xmm0,dword ptr [esp+28]
 sub esp,12
 push ebp
 mov ebp,esp
 sub esp,100h
 mov ebx,0
 mov dword ptr [ebp+8],eax
 movss dword ptr [esp+14h],xmm0
 jmp HistoryBridge
}}
__declspec(naked) void GoldEnd(){__asm{
 mov way,1
 fstp st(0)
 mov esp,ebp
 pop ebp
 add esp,12
 pop ebx
 pop edi
 pop esi
 ret
}}
__declspec(naked) void GoldSkip(){__asm{
 mov way,2
 fstp st(0)
 mov esp,ebp
 pop ebp
 add esp,12
 pop ebx
 pop edi
 pop esi
 ret
}}
__declspec(naked) void __cdecl RunGold(const float*,const uintptr_t*,uint32_t,float){__asm{
 push esi
 push edi
 push ebx
 mov eax,[esp+16]
 mov edi,[esp+20]
 sub edi,4
 mov ebx,[esp+24]
 movss xmm0,dword ptr [esp+28]
 sub esp,12
 push ebp
 mov ebp,esp
 sub esp,100h
 mov dword ptr [ebp+8],eax
 movss dword ptr [ebp-8],xmm0
 fldz
 jmp GoldBridge
}}
}
int main(){
 unsigned checks=0,failures=0,skipped=0,measured=0;
 auto check=[&](bool good,int line){++checks;if(!good){++failures;std::printf("FAIL line %d\n",line);}};
 for(uint32_t edition=0;edition<5;++edition)check(!Install(edition,0x12340000),__LINE__);  // another image: nothing is touched
 check(!installed && !active.site,__LINE__);
 struct Node{uint32_t head[2];float x,y;};static Node node[2]{};struct Entry{uint32_t id;Node* at;};static Entry table[4]{};
 static uint32_t registry[32]{},object[32]{};static uintptr_t list[1]{};uintptr_t holder=reinterpret_cast<uintptr_t>(list);
 const uint32_t a=0x50001,b=0x70002;table[1]={a,&node[0]};table[2]={b,&node[1]};
 street=reinterpret_cast<uintptr_t>(&registry);object[0]=static_cast<uint32_t>(street);object[9]=a;object[10]=b;object[22]=reinterpret_cast<uint32_t>(registry);
 list[0]=reinterpret_cast<uintptr_t>(object);
 std::mt19937 random(7);std::uniform_real_distribution<float> place(0,60000),near_(-3000,3000);
 for(uint32_t gold=0;gold<2;++gold){
  registry[gold?0x4c/4:0x44/4]=reinterpret_cast<uint32_t>(table);registry[gold?0x50/4:0x48/4]=reinterpret_cast<uint32_t>(table+4);
  resume=reinterpret_cast<uintptr_t>(gold?&GoldEnd:&HistoryEnd);skip=reinterpret_cast<uintptr_t>(gold?&GoldSkip:&HistorySkip);
  auto run=[&](const float* point,float best){way=0;if(gold)RunGold(point,&holder,0,best);else RunHistory(point,&holder,0,best);return way;};
  for(int i=0;i<200000;++i){
   float point[2]={place(random),place(random)};node[0].x=point[0]+near_(random);node[0].y=point[1]+near_(random);node[1].x=node[0].x+near_(random)/4;node[1].y=node[0].y+near_(random)/4;
   const double dx=double(node[1].x)-node[0].x,dy=double(node[1].y)-node[0].y,px=double(point[0])-node[0].x,py=double(point[1])-node[0].y;
   double t=(px*dx+py*dy)/(dx*dx+dy*dy);t=t<0?0:t>1?1:t;const double real=(px-t*dx)*(px-t*dx)+(py-t*dy)*(py-t*dy);
   const float best=static_cast<float>(real*(i%3==0?1.0:0.2+1.6*(i%97)/97));const auto w=run(point,best);
   if(w==2){++skipped;if(!(real>best)){++failures;std::printf("FAIL skipped %g best %g\n",real,double(best));}}else if(w==1)++measured;else ++failures;
   ++checks;
  }
  float point[2]={0,0};node[0].x=node[0].y=5000;node[1].x=node[1].y=6000;
  check(run(point,100)==2,__LINE__);check(run(point,3.4e38f)==1,__LINE__);check(run(point,NAN)==1,__LINE__);
  enabled=0;check(run(point,100)==1,__LINE__);enabled=1;
  node[0].x=NAN;node[1].x=NAN;check(run(point,100)==2 || way==1,__LINE__);node[0].x=5000;node[1].x=6000;
  object[9]=0x60001;check(run(point,100)==1,__LINE__);object[9]=0x50009;check(run(point,100)==1,__LINE__);object[9]=a;  // a node that is gone
  object[0]=1;check(run(point,100)==1,__LINE__);object[0]=static_cast<uint32_t>(street);                                  // another kind of street
 }
 check(skipped>50000 && measured>50000,__LINE__);
 std::printf("%s %u street search checks (%u failures), skipped %u, measured %u\n",failures?"FAIL":"PASS",checks,failures,skipped,measured);return failures?1:0;
}
