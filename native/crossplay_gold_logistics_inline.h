#pragma once
#include "crossplay_gold_logistics_sort.h"
namespace GoldLogisticsInline {
using namespace CrossplayNativeCodec;
inline constexpr uintptr_t Site=0x91b747,Resume=0x91b750;
inline constexpr unsigned char OriginalSite[9]={0x8b,0x5b,0x14,0x3b,0x58,0x14,0x0f,0x9c,0xc0};
inline uintptr_t resume=Resume;
inline DWORD owner=0;inline bool (*ready)()=nullptr;
inline uint32_t (*policy)(const GoldLogisticsBinding::World&,const GoldLogisticsBinding::Request&,const GoldLogisticsBinding::Request&)=nullptr;
inline bool installed=false;
inline unsigned observed=0,excluded=0;
inline bool Guard();
#ifdef S7_CROSSPLAY_LOGISTICS_TESTING
// Fixtures model the site at its pinned address without the original code around it.
inline bool (*test_guard)()=nullptr;
#endif
inline bool Fingerprint() {
#ifdef S7_CROSSPLAY_LOGISTICS_TESTING
 if(test_guard)return test_guard();
#endif
 return Guard();
}
// At the site EDI holds the right booking and [esp+0x20] the left one; EAX and EBX are the tasks the original code
// found through them. History's comparator starts from the same two bookings.
inline bool TaskRequest(const GoldLogisticsBinding::World& world,uint32_t record,uint32_t task,GoldLogisticsBinding::Request& out) {
 return record && task && GoldLogisticsBinding::CaptureRecord(world,record,out) && out.task==task;
}
inline uint32_t __stdcall Prepare(const uint32_t* frame) {
 GoldLogisticsBinding::ErrorScope error;
 if(!frame || owner!=GetCurrentThreadId() || !ready || !ready())return 2;
 ULONG_PTR low=0,high=0;GetCurrentThreadStackLimits(&low,&high);
 const auto at=reinterpret_cast<uintptr_t>(frame);
 if(at<low || at>high-36-0x24 || frame[3]!=at+32)return 2;
 GoldLogisticsBinding::World world{};GoldLogisticsBinding::Request left{},right{};
 // frame: pushad below one pushfd; the native ESP is at+36.
 if(!GoldLogisticsBinding::CaptureWorld(world) || !TaskRequest(world,frame[(36+0x20)/4],frame[4],left) || !TaskRequest(world,frame[0],frame[7],right)) {++excluded;return 2;}
 ++observed;if(!policy)return 2;
 const uint32_t value=policy(world,left,right);return value<=1?value:2;
}
__declspec(naked) inline void Bridge() {
 __asm {
  pushfd
  pushad
  cld
  mov ebp,esp
  sub esp,528
  and esp,0xfffffff0
  fxsave [esp]
  push ebp
  call Prepare
  mov [ebp+12],eax
  fxrstor [esp]
  mov esp,ebp
  popad
  popfd
  // Exact original nine bytes. EBX and native CMP flags retain their result.
  mov ebx,[ebx+14h]
  cmp ebx,[eax+14h]
  setl al
  pushfd
  cmp dword ptr [esp-20],2
  jae Keep
  mov al,byte ptr [esp-20]
 Keep:
  popfd
  jmp dword ptr [resume]
 }
}
inline bool Install(DWORD thread,bool (*predicate)()) {
 GoldLogisticsBinding::ErrorScope error;LoadProgressDetail::FpScope fp;
 if(installed || thread!=GetCurrentThreadId() || !predicate || resume!=Resume
  || GoldLogisticsBinding::logic_global!=0x10f8354 || !Fingerprint())return false;
 const auto& expected=OriginalSite;
 if(!Detail::Readable(reinterpret_cast<void*>(Site),sizeof(expected)) || memcmp(reinterpret_cast<void*>(Site),expected,sizeof(expected)))return false;
 unsigned char patch[sizeof(expected)]{};memset(patch,0x90,sizeof(patch));patch[0]=0xe9;
 const int32_t delta=static_cast<int32_t>(reinterpret_cast<uintptr_t>(&Bridge)-(Site+5));memcpy(patch+1,&delta,4);
 DWORD protection=0;if(!VirtualProtect(reinterpret_cast<void*>(Site),sizeof(patch),PAGE_EXECUTE_READWRITE,&protection))return false;
 memcpy(reinterpret_cast<void*>(Site),patch,sizeof(patch));const bool flushed=FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(Site),sizeof(patch))!=FALSE;
 DWORD ignored=0;const bool restored=VirtualProtect(reinterpret_cast<void*>(Site),sizeof(patch),protection,&ignored)!=FALSE;
 if(!flushed || !restored) {
  DWORD temporary=0;if(!VirtualProtect(reinterpret_cast<void*>(Site),sizeof(patch),PAGE_EXECUTE_READWRITE,&temporary))__fastfail(7);
  memcpy(reinterpret_cast<void*>(Site),expected,sizeof(expected));
  const bool back=FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(Site),sizeof(expected))!=FALSE;
  const bool protected_again=VirtualProtect(reinterpret_cast<void*>(Site),sizeof(expected),protection,&ignored)!=FALSE;
  if(!back || !protected_again)__fastfail(7);return false;
 }
 owner=thread;ready=predicate;installed=true;return true;
}
// The site still holds exactly this module's jump and padding.
inline bool Releasable() {
 if(!installed || owner!=GetCurrentThreadId() || !Detail::Readable(reinterpret_cast<const void*>(Site),9))return false;
 const auto* code=reinterpret_cast<const unsigned char*>(Site);int32_t delta=0;memcpy(&delta,code+1,4);
 if(code[0]!=0xe9 || Site+5+delta!=reinterpret_cast<uintptr_t>(&Bridge))return false;
 for(unsigned i=5;i<9;++i)if(code[i]!=0x90)return false;
 return true;
}
// Same contract as GoldLogisticsSort::Rollback: restore the original comparison only over this module's own jump,
// and stop the process rather than leave a half-restored site.
inline void Rollback() {
 const auto& original=OriginalSite;
 if(!Releasable())__fastfail(7);
 DWORD old=0,ignored=0;if(!VirtualProtect(reinterpret_cast<void*>(Site),sizeof(original),PAGE_EXECUTE_READWRITE,&old))__fastfail(7);
 memcpy(reinterpret_cast<void*>(Site),original,sizeof(original));
 const bool flushed=FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(Site),sizeof(original))!=FALSE;
 const bool protected_again=VirtualProtect(reinterpret_cast<void*>(Site),sizeof(original),old,&ignored)!=FALSE;
 if(!flushed || !protected_again || !Fingerprint())__fastfail(7);
 installed=false;owner=0;ready=nullptr;policy=nullptr;observed=excluded=0;
}
}
#include "crossplay_gold_logistics_inline_guards.h"
