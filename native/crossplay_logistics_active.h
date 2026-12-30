#pragma once
#include "crossplay_gold_logistics_inline.h"
#include "crossplay_native_clock.h"
#include "crossplay_logistics_policy.h"
#include "crossplay_logistics_guards.h"
#include "crossplay_neo_agreement.h"
// Explicitly installed native comparator component, not a session controller.
// The owner must first bind the exact executable and authenticate the shared
// feature-115 choice/content/setup (or selected saved source) for its real world.
// Its predicate must remain false outside that owned world. Never stack these
// hooks with History's separate NEO5 implementation. This header does not start
// a world, acknowledge Ready or provide the production UI/lifecycle integration.
namespace CrossplayLogisticsActive {
inline CrossplayLogistics::Ledger ledger{};
inline Crossplay::Edition edition{};inline DWORD owner=0;
inline bool (*ready)()=nullptr;inline bool installed=false,begun=false;
inline bool selected=false;
inline bool resume_armed=false,resume_restored=false;
inline uint64_t resume_unrestored_comparisons=0;
inline std::string resume_payload;
inline uint32_t resume_replay_turn=0;
inline bool ArmResume(const std::string& payload,uint32_t logic_turn,uint32_t replay_turn,bool enabled){
 if(!installed || begun || resume_armed || owner!=GetCurrentThreadId())return false;
 neo_logistics::SavedState saved;
 if(!neo_logistics::Decode(payload,saved) || saved.enabled!=enabled
  || !neo_logistics::MatchesReplay(saved,logic_turn,replay_turn))return false;
 resume_payload=payload;resume_replay_turn=replay_turn;resume_armed=true;selected=enabled;return true;
}

inline uint64_t comparisons=0,changes=0,excluded=0,orphaned=0;
inline unsigned pending_reason=0;inline uint32_t pending_turn=UINT32_MAX;
inline uintptr_t history_entry=0,history_resume=0,history_global=0;
inline uintptr_t history_original=0,orphan_caller=0; // return address of the comparator inside the History sort
#ifdef S7_CROSSPLAY_LOGISTICS_TESTING
inline uint32_t (*test_decision)(const CrossplayLogisticsBinding::World&,const CrossplayLogisticsBinding::Request&,const CrossplayLogisticsBinding::Request&)=nullptr;
inline bool (*test_clock)(CrossplayNativeClock::Snapshot&)=nullptr;
#endif
inline bool Advance(){
 CrossplayLogisticsBinding::ErrorScope error;
 pending_reason=0;pending_turn=UINT32_MAX;
 if(owner!=GetCurrentThreadId()){pending_reason=1;return false;}
 if(!ready || !ready()){pending_reason=2;return false;}
 CrossplayLogisticsBinding::World world{};CrossplayNativeClock::Snapshot clock{};
 if(!CrossplayLogisticsBinding::CaptureWorld(world)){pending_reason=3;return false;}
 bool read_clock=false;
#ifdef S7_CROSSPLAY_LOGISTICS_TESTING
 if(test_clock)read_clock=test_clock(clock);else
#endif
 read_clock=CrossplayNativeClock::Read(CrossplayNativeClock::Pin(edition),clock);
 if(!read_clock){pending_reason=4;return false;}
 pending_turn=clock.turn;
 if(!begun){
  if(resume_armed){
   if(resume_replay_turn!=clock.turn){pending_reason=7;return false;}
   if(!ledger.Restore(world,clock.turn,resume_payload)){pending_reason=8;return false;}
   resume_restored=true;
  }else if(!ledger.Begin(world,clock.turn,selected)){pending_reason=5;return false;}
  begun=true;
 }
 if(!ledger.Advance(world,clock.turn)){pending_reason=6;return false;}return true;
}
inline uint32_t Decide(const CrossplayLogisticsBinding::World& world,const CrossplayLogisticsBinding::Request& left,const CrossplayLogisticsBinding::Request& right,bool consumer_sort=false){
#ifdef S7_CROSSPLAY_LOGISTICS_TESTING
 if(test_decision)return test_decision(world,left,right);
#endif
 if(!begun && !resume_armed)return 2;
 if(!Advance()){if(resume_armed && !resume_restored)++resume_unrestored_comparisons;return 2;}
 if(!ledger.enabled)return 2;
 const auto result=ledger.Compare(world,left,right,consumer_sort);if(result>1){++excluded;return 2;}
 ++comparisons;if((result!=0)!=(static_cast<int32_t>(left.priority)<static_cast<int32_t>(right.priority)))++changes;return result;
}
inline uint32_t CompareGold(const GoldLogisticsBinding::World&,const GoldLogisticsBinding::Request& left,const GoldLogisticsBinding::Request& right,bool consumer_sort){
 CrossplayLogisticsBinding::ErrorScope error;CrossplayLogisticsBinding::World world{};CrossplayLogisticsBinding::Request a{},b{};
 if(!CrossplayLogisticsBinding::CaptureWorld(world) || !CrossplayLogisticsBinding::CaptureRequest(world,left.reservation,a) || !CrossplayLogisticsBinding::CaptureRequest(world,right.reservation,b)){++excluded;return 2;}
 return Decide(world,a,b,consumer_sort);
}
// With and without NEO: the order of a list must not depend on how an edition sorts.
inline uint32_t GoldOrphans(uint32_t left,uint32_t right){
 CrossplayLogisticsBinding::ErrorScope error;CrossplayLogisticsBinding::World world{};
 if(!CrossplayLogisticsBinding::CaptureWorld(world))return 2;
 const auto order=CrossplayLogisticsBinding::OrphanOrder(world,left,right);if(order<2)++orphaned;return order;
}
inline uint32_t Gold(const GoldLogisticsBinding::World& world,const GoldLogisticsBinding::Request& left,const GoldLogisticsBinding::Request& right){
 return CompareGold(world,left,right,false);
}
inline void __stdcall PrepareHistory(const uint32_t* frame,uint32_t* output){
 CrossplayLogisticsBinding::ErrorScope error;*output=2;
 if(owner!=GetCurrentThreadId() || !ready || !ready())return;
 ULONG_PTR low=0,high=0;GetCurrentThreadStackLimits(&low,&high);
 const auto at=reinterpret_cast<uintptr_t>(frame);if(at<low || at>high-64 || frame[3]!=at+32 || frame[2]!=at+52)return;
 CrossplayLogisticsBinding::World world{};CrossplayLogisticsBinding::Request a{},b{};
 const bool known=CrossplayLogisticsBinding::CaptureWorld(world);
 const auto* bridge=reinterpret_cast<const uintptr_t*>(frame[2]);
 // Only the sort: the other caller compares a found good with the next one, where both originals pass over orphans.
 uint32_t left=0,right=0;
 if(known && bridge[2]==orphan_caller && CrossplayLogisticsBinding::Word(frame[6],left) && CrossplayLogisticsBinding::Word(frame[5],right)){
  const auto order=CrossplayLogisticsBinding::OrphanOrder(world,left,right);if(order<2){++orphaned;*output=order;return;}
 }
 if(!begun && !resume_armed)return;
 if(!known || !CrossplayLogisticsBinding::CaptureRecord(world,frame[6],a) || !CrossplayLogisticsBinding::CaptureRecord(world,frame[5],b)){++excluded;return;}
 const bool consumer_sort=neo_consumer_sort::History(edition==Crossplay::Edition::SteamHistory,0x400000,bridge[2],bridge[0],frame[4]);
 *output=Decide(world,a,b,consumer_sort);
}
__declspec(naked) inline void HistoryReplay(){__asm{
 mov eax,dword ptr [history_global]
 mov eax,dword ptr [eax]
 jmp dword ptr [history_resume]
}}
__declspec(naked) inline void HistoryBridge(){__asm{
 pushfd
 push ebp
 mov ebp,esp
 sub esp,16
 mov [ebp-4],eax
 mov [ebp-8],edx
 mov [ebp-12],ecx
 pushfd
 pushad
 cld
 mov edx,esp
 sub esp,528
 and esp,0xfffffff0
 fxsave [esp]
 lea eax,[ebp-16]
 push eax
 push edx
 call PrepareHistory
 fxrstor [esp]
 lea esp,[ebp-52]
 popad
 popfd
 mov eax,[ebp-4]
 mov edx,[ebp-8]
 mov ecx,[ebp-12]
 push dword ptr [ebp+4]
 popfd
 call dword ptr [history_original]
 pushfd
 cmp dword ptr [ebp-16],2
 jae Keep
 mov al,byte ptr [ebp-16]
 Keep:
 popfd
 mov esp,ebp
 pop ebp
 lea esp,[esp+4]
 ret
}}
#ifdef S7_CROSSPLAY_LOGISTICS_TESTING
// Fixtures model the comparator entry at its pinned address without the original code around it.
inline bool (*test_guards)(Crossplay::Edition)=nullptr;
#endif
inline bool Fingerprint(Crossplay::Edition value){
#ifdef S7_CROSSPLAY_LOGISTICS_TESTING
 if(test_guards)return test_guards(value);
#endif
 return CrossplayLogisticsBinding::OriginalGuards(value) && CrossplayNativeClock::Guard(CrossplayNativeClock::Pin(value));
}
// The comparator entries still hold exactly this module's jumps: the only state Release restores over.
inline bool Releasable(){
 if(!installed || owner!=GetCurrentThreadId())return false;
 if(edition==Crossplay::Edition::Gold)return GoldLogisticsSort::Releasable() && GoldLogisticsInline::Releasable();
 if(!history_entry || !CrossplayNativeCodec::Detail::Readable(reinterpret_cast<const void*>(history_entry),5))return false;
 const auto* code=reinterpret_cast<const unsigned char*>(history_entry);int32_t delta=0;memcpy(&delta,code+1,4);
 return code[0]==0xe9 && history_entry+5+delta==reinterpret_cast<uintptr_t>(&HistoryBridge);
}
// Leaving a room (docs/CROSSPLAY-USABILITY-PLAN.md, stage 3): the comparator gets its original bytes back, never
// over a foreign change, and ledger, resume and counters are forgotten, so a later Install and world start like the
// first. Release CrossplayLogisticsIntent first; owner thread only, outside the simulation.
inline bool Release(){
 CrossplayLogisticsBinding::ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
 if(!Releasable())return false;
 const auto value=edition;
 if(value==Crossplay::Edition::Gold){
  // Both Gold entries were checked above; each stops the process rather than leave one of them installed.
  GoldLogisticsInline::Rollback();GoldLogisticsSort::Rollback();
 }else{
  unsigned char original[5]={0xa1};memcpy(original+1,&history_global,4);
  DWORD protection=0,ignored=0;
  if(!VirtualProtect(reinterpret_cast<void*>(history_entry),5,PAGE_EXECUTE_READWRITE,&protection))return false;
  memcpy(reinterpret_cast<void*>(history_entry),original,5);
  const bool flushed=FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(history_entry),5)!=FALSE;
  const bool restored=VirtualProtect(reinterpret_cast<void*>(history_entry),5,protection,&ignored)!=FALSE;
  if(!flushed || !restored)__fastfail(7);
 }
 if(!Fingerprint(value))__fastfail(7);
 ledger.Clear();edition={};owner=0;ready=nullptr;installed=begun=selected=false;
 resume_armed=resume_restored=false;resume_unrestored_comparisons=0;resume_payload.clear();resume_replay_turn=0;
 comparisons=changes=excluded=orphaned=0;pending_reason=0;pending_turn=UINT32_MAX;
 history_entry=history_resume=history_global=history_original=orphan_caller=0;CrossplayLogisticsBinding::pin={};
 return true;
}
inline bool Install(Crossplay::Edition value,DWORD thread,bool (*predicate)()){
 CrossplayLogisticsBinding::ErrorScope error;CrossplayNativeCodec::LoadProgressDetail::FpScope fp;
 if(installed || thread!=GetCurrentThreadId() || !predicate || !Fingerprint(value))return false;
 edition=value;owner=thread;ready=predicate;CrossplayLogisticsBinding::pin=CrossplayLogisticsBinding::Pin(value);
 if(value==Crossplay::Edition::Gold){
  if(!GoldLogisticsSort::Install(thread,predicate))return false;
  if(!GoldLogisticsInline::Install(thread,predicate)){GoldLogisticsSort::Rollback();return false;}
  GoldLogisticsSort::policy=&CompareGold;GoldLogisticsSort::orphans=&GoldOrphans;GoldLogisticsInline::policy=&Gold;
 }else{
  history_entry=CrossplayLogisticsBinding::pin.compare;history_resume=history_entry+5;history_global=CrossplayLogisticsBinding::pin.global;history_original=reinterpret_cast<uintptr_t>(&HistoryReplay);orphan_caller=(value==Crossplay::Edition::SteamHistory?neo_consumer_sort::Steam:neo_consumer_sort::Ubisoft).compare_return;
  unsigned char expected[5]={0xa1};memcpy(expected+1,&history_global,4);
  if(!history_entry || memcmp(reinterpret_cast<const void*>(history_entry),expected,5))return false;
  unsigned char patch[5]={0xe9};const int32_t delta=static_cast<int32_t>(reinterpret_cast<uintptr_t>(&HistoryBridge)-(history_entry+5));memcpy(patch+1,&delta,4);
  DWORD protection=0;if(!VirtualProtect(reinterpret_cast<void*>(history_entry),5,PAGE_EXECUTE_READWRITE,&protection))return false;
  memcpy(reinterpret_cast<void*>(history_entry),patch,5);const bool flushed=FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(history_entry),5)!=FALSE;DWORD ignored=0;
  const bool restored=VirtualProtect(reinterpret_cast<void*>(history_entry),5,protection,&ignored)!=FALSE;
  if(!flushed || !restored){DWORD tmp=0;if(!VirtualProtect(reinterpret_cast<void*>(history_entry),5,PAGE_EXECUTE_READWRITE,&tmp))__fastfail(7);memcpy(reinterpret_cast<void*>(history_entry),expected,5);const bool back=FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(history_entry),5)!=FALSE;const bool guarded=VirtualProtect(reinterpret_cast<void*>(history_entry),5,protection,&ignored)!=FALSE;if(!back || !guarded)__fastfail(7);return false;}
 }
 installed=true;return true;
}
}
