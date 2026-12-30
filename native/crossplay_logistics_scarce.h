#pragma once
#include "crossplay_logistics_active.h"
#include "neo_scarce_goods.h"
// Who gets a scarce good (neo_scarce_goods.h) in rooms of different editions.
// The same rule with the marks and the clock of the shared ledger, at the two
// places where each edition has found a finished good: after the own storehouse
// and after all other finished goods, before a workyard is asked to make it.
// Gold's second place is its local choice (gold_startup.cpp), which asks `chooser`.
// Installed with the shared comparator only, never with History's own NEO.
namespace CrossplayLogisticsScarce {
using CrossplayNativeCodec::Detail::Readable;
struct Site{uintptr_t call=0,stock=0,after=0,found=0;};
inline Site site{};inline neo_scarce_goods::Layout layout{};
inline Crossplay::Edition edition{};inline DWORD owner=0;inline bool installed=false;
inline uint64_t asked=0,stepped=0,faults=0;
inline uintptr_t order=0; // History: the way on to the workyards
#ifdef S7_CROSSPLAY_LOGISTICS_TESTING
inline Site (*test_pin)(Crossplay::Edition)=nullptr;
#endif
inline Site Pin(Crossplay::Edition value){
#ifdef S7_CROSSPLAY_LOGISTICS_TESTING
 if(test_pin)return test_pin(value);
#endif
 if(value==Crossplay::Edition::Gold)return {0x94942e,0x948940,0,0};
 if(value==Crossplay::Edition::UbisoftHistory)return {0x7a7d57,0x7a6f10,0x7a7dcd,0x7a7fca};
 if(value==Crossplay::Edition::SteamHistory)return {0x7a7b27,0x7a6ce0,0x7a7b9d,0x7a7d9a};return {};
}
inline neo_scarce_goods::Layout World(Crossplay::Edition value){
 if(value==Crossplay::Edition::Gold)return neo_scarce_goods::Gold(0x400000);
 if(value==Crossplay::Edition::UbisoftHistory)return neo_scarce_goods::Ubisoft(0x400000);
 return neo_scarce_goods::Steam(0x400000);
}
inline int Intent(const CrossplayLogisticsBinding::World& world,uintptr_t request){ // nearest mark set by hand, as the transport order reads it
 using namespace CrossplayLogisticsBinding;uint32_t node=static_cast<uint32_t>(request);
 for(unsigned depth=0;node && depth<32;++depth){
  uint32_t id=0,bound=0,birth=0,parent=0,next=0;
  if(!Word(node+8,id) || !Task(world,id,bound) || bound!=node || !Word(node+0x2c,birth) || !Word(node+0x24,parent))return 0;
  const auto& mark=CrossplayLogisticsActive::ledger.marks[id&65535u];
  if(mark.Matches(id,birth,node) && mark.intent!=neo_fifo::Intent::Ordinary)return static_cast<int>(mark.intent);
  if(!parent || !Task(world,parent,next))return 0;
  node=next;
 }
 return 0;
}
inline bool Rule(const CrossplayLogisticsBinding::World& world,uintptr_t request){
 __try{
  return neo_scarce_goods::StepsBack(layout,request,[&world](uintptr_t other){return Intent(world,other);},neo_scarce_goods::Among::Workyards);
 }__except(EXCEPTION_EXECUTE_HANDLER){++faults;return false;}
}
inline bool __cdecl StepsBack(uintptr_t request){
 CrossplayLogisticsBinding::ErrorScope error;
 if(!installed || owner!=GetCurrentThreadId() || (!CrossplayLogisticsActive::begun && !CrossplayLogisticsActive::resume_armed)
  || !CrossplayLogisticsActive::Advance() || !CrossplayLogisticsActive::ledger.enabled)return false;
 ++asked;if(!Rule(CrossplayLogisticsActive::ledger.world,request))return false;
 ++stepped;return true;
}
inline void __stdcall Choose(uintptr_t request,uint32_t* result){
 if(result[2] && StepsBack(request))neo_scarce_goods::NoSource(result);
}
__declspec(naked) inline void HistoryStockBridge(){__asm{ // ecx: request, stack: result
 push esi
 mov esi,ecx
 push dword ptr [esp+8]
 call dword ptr [site.stock]
 push dword ptr [esp+8]
 push esi
 call Choose
 pop esi
 ret 4
}}
__declspec(naked) inline void HistoryFoundBridge(){__asm{ // esi: request, edi: result
 push edi
 push esi
 call Choose
 cmp dword ptr [edi+8],0
 jne Taken
 jmp dword ptr [order]
Taken:
 jmp dword ptr [site.found]
}}
__declspec(naked) inline void GoldStockBridge(){__asm{ // esi: result, stack: request
 push dword ptr [esp+4]
 call dword ptr [site.stock]
 mov eax,[esp+4]
 push esi
 push eax
 call Choose
 ret 4
}}
inline bool Guards(Crossplay::Edition value){
 const auto p=Pin(value);
 if(!p.call || !Readable(reinterpret_cast<const void*>(p.call-3),12) || !Readable(reinterpret_cast<const void*>(p.stock),6))return false;
 const auto* call=reinterpret_cast<const unsigned char*>(p.call);const auto* stock=reinterpret_cast<const unsigned char*>(p.stock);
 int32_t delta=0;memcpy(&delta,call+1,4);if(call[0]!=0xe8 || p.call+5+delta!=p.stock)return false;
 if(value==Crossplay::Edition::Gold){const unsigned char entry[]={0x55,0x8b,0xec,0x83,0xec,0x0c};return !memcmp(stock,entry,6);}
 const unsigned char entry[]={0x55,0x8b,0xec,0x51,0xa1},before[]={0x57,0x8b,0xce},behind[]={0x83,0x7f,0x08,0x00};
 const unsigned char after[]={0x83,0x7f,0x08,0x00,0x0f,0x85,0xf3,0x01,0x00,0x00,0x57};
 return !memcmp(stock,entry,5) && !memcmp(call-3,before,3) && !memcmp(call+5,behind,4)
  && Readable(reinterpret_cast<const void*>(p.after),11) && !memcmp(reinterpret_cast<const void*>(p.after),after,11) && p.found==p.after+10+0x1f3;
}
inline uintptr_t CallTarget(){return edition==Crossplay::Edition::Gold?reinterpret_cast<uintptr_t>(&GoldStockBridge):reinterpret_cast<uintptr_t>(&HistoryStockBridge);}
inline void Branch(unsigned char* patch,unsigned char code,uintptr_t at,uintptr_t target){patch[0]=code;const auto delta=static_cast<uint32_t>(target-(at+5));memcpy(patch+1,&delta,4);}
inline bool Holds(uintptr_t at,unsigned char code,uintptr_t target){
 unsigned char wanted[5];Branch(wanted,code,at,target);return Readable(reinterpret_cast<const void*>(at),5) && !memcmp(reinterpret_cast<const void*>(at),wanted,5);
}
inline bool Installed(Crossplay::Edition value,DWORD thread){
 const auto p=Pin(value);
 return installed && edition==value && owner==thread && site.call==p.call && site.stock==p.stock && site.after==p.after && site.found==p.found
  && Holds(p.call,0xe8,CallTarget()) && (value==Crossplay::Edition::Gold?neo_scarce_goods::chooser==&StepsBack
   :order==p.after+10 && Holds(p.after,0xe9,reinterpret_cast<uintptr_t>(&HistoryFoundBridge)));
}
inline bool Write(uintptr_t at,const unsigned char* bytes){
 DWORD protection=0,ignored=0;if(!VirtualProtect(reinterpret_cast<void*>(at),5,PAGE_EXECUTE_READWRITE,&protection))return false;
 memcpy(reinterpret_cast<void*>(at),bytes,5);const bool flushed=FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(at),5)!=FALSE;
 return VirtualProtect(reinterpret_cast<void*>(at),5,protection,&ignored)!=FALSE && flushed;
}
inline bool Install(Crossplay::Edition value,DWORD thread){
 CrossplayLogisticsBinding::ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
 if(installed || thread!=GetCurrentThreadId() || !CrossplayLogisticsActive::installed || CrossplayLogisticsActive::edition!=value
  || CrossplayLogisticsActive::owner!=thread || !Guards(value))return false;
 edition=value;owner=thread;site=Pin(value);layout=World(value);order=site.after+10;
 unsigned char old_call[5],old_after[5],patch[5];memcpy(old_call,reinterpret_cast<const void*>(site.call),5);
 Branch(patch,0xe8,site.call,CallTarget());
 bool good=Write(site.call,patch);
 if(good && value!=Crossplay::Edition::Gold){
  memcpy(old_after,reinterpret_cast<const void*>(site.after),5);
  Branch(patch,0xe9,site.after,reinterpret_cast<uintptr_t>(&HistoryFoundBridge));
  good=Write(site.after,patch);
  if(!good && !Write(site.after,old_after))__fastfail(7);
 }
 if(!good){if(!Write(site.call,old_call))__fastfail(7);return false;}
 if(value==Crossplay::Edition::Gold)neo_scarce_goods::chooser=&StepsBack;
 installed=true;return true;
}
// The bytes both places had, as Guards found them: a call of the own storehouse, and History's test of its answer.
inline void Original(unsigned char* call,unsigned char* after){
 Branch(call,0xe8,site.call,site.stock);const unsigned char test[5]={0x83,0x7f,0x08,0x00,0x0f};memcpy(after,test,5);
}
// Both places still hold exactly this module's hooks: the only state Release restores over.
inline bool Releasable(){return installed && owner==GetCurrentThreadId() && Installed(edition,owner);}
// Leaving a room: original bytes back, everything forgotten, so that the next Install starts like the first one.
// Release before CrossplayLogisticsActive::Release, on the owner thread, outside the simulation.
inline bool Release(){
 CrossplayLogisticsBinding::ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
 if(!Releasable())return false;
 const auto value=edition;unsigned char call[5],after[5];Original(call,after);
 if(value==Crossplay::Edition::Gold)neo_scarce_goods::chooser=nullptr;
 if(!Write(site.call,call) || (site.after && !Write(site.after,after)) || !Guards(value))__fastfail(7);
 installed=false;owner=0;edition={};site={};layout={};order=0;asked=stepped=faults=0;return true;
}
}
