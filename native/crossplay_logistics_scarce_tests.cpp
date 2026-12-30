#define S7_GOLD_LOGISTICS_BINDING_TESTING
#define S7_CROSSPLAY_LOGISTICS_TESTING
#include "crossplay_logistics_scarce.h"
#include <cstdio>
namespace {
namespace S=CrossplayLogisticsScarce;namespace A=CrossplayLogisticsActive;using Crossplay::Edition;using neo_fifo::Intent;
uint32_t logic[0x200/4]{},main_object[8]{},priority[0x1660/4]{},transfers[0x1b0/4]{},task_registry[16]{};
uint32_t job[2][0x80/4]{},request[4][0x100/4]{},list[2][2]{};
uint32_t replay[16]{},logic_pointer=0,replay_pointer=0,now=0,stock_good=0,seen_request=0;bool authenticated=true;
uint32_t outcome=0,kept_request=0,kept_result=0;unsigned checks=0;unsigned char* image=nullptr;
uint32_t At(const void* value){return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(value));}
bool Ready(){return authenticated;}
bool Clock(CrossplayNativeClock::Snapshot& value){value.turn=now;return true;}
void Fill(uint32_t* result){for(int i=0;i<11;++i)result[i]=7;result[2]=stock_good;}
void __fastcall HistoryStock(uint32_t* asked,void*,uint32_t* result){seen_request=At(asked);Fill(result);}
void __cdecl GoldStockBody(uint32_t* result,uint32_t* asked){seen_request=At(asked);Fill(result);}
__declspec(naked) void GoldStock(){__asm{ // esi: result, stack: request
 push dword ptr [esp+4]
 push esi
 call GoldStockBody
 add esp,8
 ret 4
}}
__declspec(naked) void OrderFixture(){__asm{
 mov outcome,1
 mov kept_request,esi
 mov kept_result,edi
 ret
}}
__declspec(naked) void FoundFixture(){__asm{
 mov outcome,2
 mov kept_request,esi
 mov kept_result,edi
 ret
}}
void CallFound(uint32_t* asked,uint32_t* result){__asm{
 push esi
 push edi
 mov esi,asked
 mov edi,result
 call S::HistoryFoundBridge
 pop edi
 pop esi
}}
void CallHistory(uint32_t* asked,uint32_t* result){__asm{
 push result
 mov ecx,asked
 call S::HistoryStockBridge
}}
void CallGold(uint32_t* asked,uint32_t* result){__asm{
 push esi
 mov esi,result
 push asked
 call S::GoldStockBridge
 pop esi
}}
S::Site Synthetic(Edition value){
 const auto base=reinterpret_cast<uintptr_t>(image);
 return value==Edition::Gold?S::Site{base+0x100,base+0x800,0,0}:S::Site{base+0x100,base+0x800,base+0x200,base+0x200+10+0x1f3};
}
void Code(Edition value){
 memset(image,0xcc,0x1000);const auto p=Synthetic(value);auto* call=reinterpret_cast<unsigned char*>(p.call);S::Branch(call,0xe8,p.call,p.stock);
 const unsigned char before[]={0x57,0x8b,0xce},behind[]={0x83,0x7f,0x08,0x00},after[]={0x83,0x7f,0x08,0x00,0x0f,0x85,0xf3,0x01,0x00,0x00,0x57};
 const unsigned char gold[]={0x55,0x8b,0xec,0x83,0xec,0x0c},history[]={0x55,0x8b,0xec,0x51,0xa1,0};
 memcpy(call-3,before,3);memcpy(call+5,behind,4);if(p.after)memcpy(reinterpret_cast<void*>(p.after),after,11);
 memcpy(reinterpret_cast<void*>(p.stock),value==Edition::Gold?gold:history,6);
}
}
#define REQUIRE(value) do {++checks;if(!(value)){printf("FAIL line %u check %u edition %u\n",__LINE__,checks,static_cast<unsigned>(value_edition));return 1;}}while(0)
int Scenario(Edition value_edition){
 const bool gold=value_edition==Edition::Gold;using namespace CrossplayLogisticsBinding;
 // The addresses of the three editions stay what the binding of the rooms names.
 S::test_pin=nullptr;const auto place=S::Pin(value_edition);const auto world=S::World(value_edition);const auto bound=Pin(value_edition);
 REQUIRE(place.call && place.stock && world.logic==bound.global && world.request==bound.request && world.table==bound.task_registry);
 REQUIRE(gold?!place.after:place.found==place.after+10+0x1f3);
 REQUIRE(world.replay==(gold?0x10f83f0u:value_edition==Edition::UbisoftHistory?0x13a5200u:0x13a22e8u));
 // Installation: every guarded byte refuses, a good place carries exactly the two hooks.
 S::test_pin=&Synthetic;S::installed=false;neo_scarce_goods::chooser=nullptr;A::installed=true;A::edition=value_edition;A::owner=GetCurrentThreadId();
 Code(value_edition);unsigned char pristine[0x1000];memcpy(pristine,image,sizeof(pristine));const auto at=Synthetic(value_edition);
 auto refuses=[&](uintptr_t byte){*reinterpret_cast<unsigned char*>(byte)^=1;const bool no=!S::Install(value_edition,GetCurrentThreadId()) && !S::installed && !neo_scarce_goods::chooser;*reinterpret_cast<unsigned char*>(byte)^=1;return no && !memcmp(pristine,image,sizeof(pristine));};
 for(unsigned i=0;i<5;++i)REQUIRE(refuses(at.call+i));
 for(unsigned i=0;i<(gold?6u:5u);++i)REQUIRE(refuses(at.stock+i));
 if(!gold){for(unsigned i=0;i<11;++i)REQUIRE(refuses(at.after+i));for(unsigned i=0;i<3;++i)REQUIRE(refuses(at.call-3+i));for(unsigned i=0;i<4;++i)REQUIRE(refuses(at.call+5+i));}
 A::installed=false;REQUIRE(!S::Install(value_edition,GetCurrentThreadId()));A::installed=true;
 REQUIRE(!S::Install(value_edition,GetCurrentThreadId()+4));REQUIRE(!S::Installed(value_edition,GetCurrentThreadId()));
 REQUIRE(S::Install(value_edition,GetCurrentThreadId()) && S::Installed(value_edition,GetCurrentThreadId()) && !S::Install(value_edition,GetCurrentThreadId()));
 REQUIRE((neo_scarce_goods::chooser==&S::StepsBack)==gold);
 unsigned changed=0;for(unsigned i=0;i<sizeof(pristine);++i)changed+=pristine[i]!=image[i] && !(i>=0x100 && i<0x105) && !(!gold && i>=0x200 && i<0x205);REQUIRE(!changed);
 REQUIRE(S::order==at.after+10);
 image[0x101]^=1;REQUIRE(!S::Installed(value_edition,GetCurrentThreadId()));image[0x101]^=1;
 // Leaving a room: both places get their bytes back, never over a foreign change, and a second room starts like the first.
 for(const uintptr_t byte:{at.call+2,gold?at.call+3:at.after+2}){
  *reinterpret_cast<unsigned char*>(byte)^=1;REQUIRE(!S::Releasable() && !S::Release() && S::installed);*reinterpret_cast<unsigned char*>(byte)^=1;
 }
 S::owner=GetCurrentThreadId()+4;REQUIRE(!S::Release());S::owner=GetCurrentThreadId();
 SetLastError(778);REQUIRE(S::Releasable() && S::Release() && GetLastError()==778 && !memcmp(pristine,image,sizeof(pristine)));
 REQUIRE(!S::installed && !S::owner && !S::site.call && !S::order && !neo_scarce_goods::chooser && !S::Release());
 REQUIRE(S::Install(value_edition,GetCurrentThreadId()) && S::Installed(value_edition,GetCurrentThreadId()));
 // The rule in a small world: two workyards, A lacks coal and iron, B only coal.
 pin=bound;pin.global=reinterpret_cast<uintptr_t>(&logic_pointer);logic_pointer=At(logic);replay_pointer=At(replay);
 S::layout=world;S::layout.logic=reinterpret_cast<uintptr_t>(&logic_pointer);S::layout.replay=reinterpret_cast<uintptr_t>(&replay_pointer);
 memset(job,0,sizeof(job));memset(request,0,sizeof(request));
 logic[0]=static_cast<uint32_t>(pin.logic);logic[0x14c/4]=At(main_object);main_object[0]=pin.main;main_object[1]=At(priority);main_object[2]=At(transfers);
 priority[0]=pin.priority;priority[pin.task_registry/4]=At(task_registry);priority[pin.task_registry/4+1]=At(task_registry+16);transfers[0x1a8/4]=At(transfers)+0x194;
 auto place_task=[&](unsigned slot,uint32_t* task){task[2]=65536+slot;task_registry[slot*2]=65536+slot;task_registry[slot*2+1]=At(task);};
 for(unsigned i=0;i<2;++i){place_task(i+1,job[i]);job[i][0]=pin.production;job[i][0x34/4]=1;job[i][world.kind/4]=13;job[i][world.goods/4]=At(list[i]);job[i][world.goods/4+1]=At(list[i]+2);}
 for(unsigned i=0;i<4;++i){auto* r=request[i];place_task(i+3,r);r[0]=pin.request;r[0x2c/4]=50;r[0x34/4]=1;r[world.good/4]=i%2?5:4;r[0x24/4]=65537+i/2;r[0x38/4]=At(job[i/2]);list[i/2][i%2]=At(r);}
 request[3][1]=6;S::site.stock=gold?reinterpret_cast<uintptr_t>(&GoldStock):reinterpret_cast<uintptr_t>(&HistoryStock);
 S::order=reinterpret_cast<uintptr_t>(&OrderFixture);S::site.found=reinterpret_cast<uintptr_t>(&FoundFixture);
 A::ledger.Clear();A::begun=false;A::selected=true;A::ready=&Ready;A::test_clock=&Clock;authenticated=true;now=0;replay[0x2c/4]=0;REQUIRE(A::Advance() && A::begun && A::ledger.enabled);
 auto turn=[&](uint32_t value){now=value;replay[0x2c/4]=value;};turn(100);uint32_t result[11];bool sound=true;
 auto gets=[&](unsigned i){
  stock_good=4;SetLastError(777);if(gold)CallGold(request[i],result);else CallHistory(request[i],result);
  sound=sound && GetLastError()==777 && seen_request==At(request[i]);const bool own=result[2]!=0;
  for(int k=0;k<11;++k)sound=sound && result[k]==(own?(k==2?4u:7u):k==3 || k==4?0x7f7fffffu:0u);
  if(gold)sound=sound && neo_scarce_goods::chooser(reinterpret_cast<uintptr_t>(request[i]))==!own;
  else{for(auto& word:result)word=7;CallFound(request[i],result);sound=sound && outcome==(own?2u:1u) && kept_request==At(request[i]) && kept_result==At(result);}
  return own;
 };
 REQUIRE(!gets(0) && gets(2));                                                       // the job that lacks less gets the coal
 request[3][1]=0;REQUIRE(gets(0) && gets(2));request[3][1]=6;                        // equal: first come, first served
 request[2][1]=3;REQUIRE(gets(0));request[2][1]=4;REQUIRE(!gets(0));request[2][1]=0; // served, asked a workyard
 request[2][0x34/4]=2;REQUIRE(gets(0));request[2][0x34/4]=1;                         // another player
 request[2][world.good/4]=9;REQUIRE(gets(0));request[2][world.good/4]=4;             // another good
 job[1][world.kind/4]=15;REQUIRE(gets(0));job[1][world.kind/4]=13;                   // a building site
 turn(3049);REQUIRE(!gets(0));turn(3050);REQUIRE(gets(0));request[0][0x2c/4]=request[2][0x2c/4]=3000;REQUIRE(!gets(0)); // patience
 // A mark set by hand decides first, also when it was set for the whole job; a request without a job obeys marks only.
 REQUIRE(A::ledger.Mark(request[0][2],Intent::Prefer) && gets(0) && !gets(2));
 A::ledger.marks[request[0][2]&65535u]={};REQUIRE(A::ledger.Mark(job[0][2],Intent::Prefer) && gets(0) && !gets(2));
 A::ledger.marks[job[0][2]&65535u]={};REQUIRE(A::ledger.Mark(request[2][2],Intent::Defer) && gets(0));
 request[2][0x24/4]=request[2][0x38/4]=0;REQUIRE(!gets(2));A::ledger.marks[request[2][2]&65535u]={};REQUIRE(gets(2) && gets(0));
 request[2][0x24/4]=65538;request[2][0x38/4]=At(job[1]);REQUIRE(!gets(0));
 // Without NEO, before the match, on another thread or in another world the original answer stands.
 A::ledger.enabled=false;REQUIRE(gets(0));A::ledger.enabled=true;authenticated=false;REQUIRE(gets(0));authenticated=true;
 A::begun=false;REQUIRE(gets(0));A::begun=true;S::owner=GetCurrentThreadId()+4;REQUIRE(gets(0));S::owner=GetCurrentThreadId();
 priority[0]=1;REQUIRE(gets(0));priority[0]=pin.priority;REQUIRE(!gets(0));
 uint32_t before[4][0x100/4];memcpy(before,request,sizeof(request));stock_good=0;if(gold)CallGold(request[0],result);else CallHistory(request[0],result);
 REQUIRE(!result[2] && result[0]==7 && !memcmp(before,request,sizeof(request)));
 REQUIRE(!S::faults);request[0][0x38/4]=16;REQUIRE(!S::StepsBack(reinterpret_cast<uintptr_t>(request[0])) && S::faults==1);S::faults=0;
 REQUIRE(sound);S::installed=false;return 0;
}
int main(){
 image=static_cast<unsigned char*>(VirtualAlloc(nullptr,0x1000,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));if(!image)return 2;
 for(unsigned i=1;i<=3;++i)if(Scenario(static_cast<Edition>(i)))return 1;
 printf("PASS %u scarce-goods checks for rooms of all three editions; no game code was executed.\n",checks);return 0;
}
