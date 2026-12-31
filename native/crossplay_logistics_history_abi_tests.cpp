#define S7_GOLD_LOGISTICS_BINDING_TESTING
#define S7_CROSSPLAY_LOGISTICS_TESTING
#include "crossplay_logistics_active.h"
#include <cstdio>
#include <xmmintrin.h>
namespace {
uint32_t logic[0x200/4]{},main_object[8]{},priority[0x1660/4]{},transfers[0x1b0/4]{},tasks[2][0x100/4]{},records[2][8]{},task_registry[4]{},record_registry[4]{};
uintptr_t logic_pointer=0,comparator_pointer=0,left_pointer=0,right_pointer=0,invoke_pointer=0;
uint32_t captured_eax=0,captured_edx=0,captured_right=0,captured_flags=0,captured_error=0,original_calls=0,policy_calls=0,decision=2;
uint32_t out_eax=0,out_edx=0,out_ecx=0,out_ebx=0,out_esi=0,out_edi=0,out_ebp=0,out_flags=0,before_sp=0,after_sp=0,wanted_ebp=0;
bool authenticated=true;uint32_t from_sort=0;
__declspec(align(16)) unsigned char out_fp[512]{};
__declspec(align(16)) unsigned char original_fp[512]{};
__declspec(align(16)) float vector[4]={1.25f,2.5f,3.75f,5.f};
double fp_seed=3.14159;
void Set(uint32_t* object,unsigned offset,uintptr_t value){object[offset/4]=static_cast<uint32_t>(value);}
bool Ready(){return authenticated;}
uint32_t Policy(const CrossplayLogisticsBinding::World&,const CrossplayLogisticsBinding::Request& left,const CrossplayLogisticsBinding::Request& right){
 ++policy_calls;if(left.id!=65536 || right.id!=65537)abort();SetLastError(0xdeadbeef);return decision;
}
void __cdecl Capture(){++original_calls;captured_error=GetLastError();SetLastError(0x12345678);}
__declspec(naked) void Original(){__asm {
 mov captured_eax,ecx
 mov captured_edx,edx
 mov captured_right,edx
 pushfd
 pop captured_flags
 pushad
 call Capture
 popad
 fxsave original_fp
 mov eax,0x87654301
 mov ecx,0xabcdef12
 mov edx,0x1234abcd
 stc
 ret
}}
__declspec(naked) void Invoke(){__asm {
 push ebp
 push ebx
 push esi
 push edi
 mov before_sp,esp
 mov wanted_ebp,ebp
 movups xmm0,vector
 fld qword ptr [fp_seed]
 mov eax,offset Returned
 cmp from_sort,0
 je Elsewhere
 mov CrossplayLogisticsActive::orphan_caller,eax
 jmp Asked
 Elsewhere:
 mov CrossplayLogisticsActive::orphan_caller,0
 Asked:
 mov eax,0x11223344
 mov edx,right_pointer
 mov ecx,left_pointer
 mov ebx,0x22334455
 mov esi,0x33445566
 mov edi,0x44556677
 clc
 call dword ptr [invoke_pointer]
 Returned:
 mov out_eax,eax
 mov out_edx,edx
 mov out_ecx,ecx
 mov out_ebx,ebx
 mov out_esi,esi
 mov out_edi,edi
 mov out_ebp,ebp
 mov after_sp,esp
 pushfd
 pop out_flags
 fxsave out_fp
 fstp st(0)
 pop edi
 pop esi
 pop ebx
 pop ebp
 ret
}}
bool Run(uint32_t expected_al,bool accepted){
 const auto calls=original_calls,policies=policy_calls;
 SetLastError(0x76543210);_mm_setcsr(0x1f80);
 unsigned short cw=0;__asm {fnstcw cw}
 Invoke();
 unsigned short after_cw=0;__asm {fnstcw after_cw}
 bool ok=out_eax==(0x87654300u|expected_al) && out_ecx==0xabcdef12 && out_edx==0x1234abcd
  && out_ebx==0x22334455 && out_esi==0x33445566 && out_edi==0x44556677 && out_ebp==wanted_ebp && before_sp==after_sp
  && captured_eax==left_pointer && captured_edx==right_pointer && captured_right==right_pointer
  && (captured_flags&1)==0 && (out_flags&1)==1 && original_calls==calls+1
  && captured_error==0x76543210 && GetLastError()==0x12345678 && cw==after_cw && _mm_getcsr()==0x1f80
  && policy_calls==policies+static_cast<unsigned>(accepted)
  && memcmp(out_fp+32,original_fp+32,256)==0;
 if(!ok)printf("FAIL AL%x SP%u/%u error%x/%x observations%u policies%u original%u flags%x/%x\n",out_eax,before_sp,after_sp,captured_error,GetLastError(),GoldLogisticsSort::observed,policy_calls,original_calls,captured_flags,out_flags);
 return ok;
}
}
extern "C" __declspec(dllexport) uint32_t __cdecl SharedNeoGuardOracle(uint32_t edition){return CrossplayLogisticsBinding::OriginalGuards(static_cast<Crossplay::Edition>(edition))?1u:0u;}
int main(){
 using namespace CrossplayLogisticsBinding;
 pin=Pin(Crossplay::Edition::UbisoftHistory);
 logic_pointer=reinterpret_cast<uintptr_t>(logic);pin.global=reinterpret_cast<uintptr_t>(&logic_pointer);
 logic[0]=pin.logic;Set(logic,0x14c,reinterpret_cast<uintptr_t>(main_object));main_object[0]=pin.main;Set(main_object,4,reinterpret_cast<uintptr_t>(priority));Set(main_object,8,reinterpret_cast<uintptr_t>(transfers));priority[0]=pin.priority;
 Set(priority,pin.task_registry,reinterpret_cast<uintptr_t>(task_registry));Set(priority,pin.task_registry+4,reinterpret_cast<uintptr_t>(task_registry+4));
 Set(transfers,pin.record_registry,reinterpret_cast<uintptr_t>(record_registry));Set(transfers,pin.record_registry+4,reinterpret_cast<uintptr_t>(record_registry+4));Set(transfers,0x1a8,reinterpret_cast<uintptr_t>(transfers)+0x194);
 for(unsigned i=0;i<2;++i){
  tasks[i][0]=pin.request;Set(tasks[i],8,65536+i);Set(tasks[i],0x70,196608+i);Set(tasks[i],0x4c,23+i);records[i][1]=23+i;Set(tasks[i],0x14,100+i);Set(tasks[i],0x2c,200+i);Set(tasks[i],0x34,1);Set(tasks[i],0x1c,9);Set(tasks[i],0x20,4);
  records[i][0]=196608+i;records[i][2]=65536+i;task_registry[i*2]=65536+i;task_registry[i*2+1]=reinterpret_cast<uintptr_t>(tasks[i]);record_registry[i*2]=196608+i;record_registry[i*2+1]=reinterpret_cast<uintptr_t>(records[i]);
 }
 left_pointer=reinterpret_cast<uintptr_t>(records[0]);right_pointer=reinterpret_cast<uintptr_t>(records[1]);
 CrossplayLogisticsActive::owner=GetCurrentThreadId();CrossplayLogisticsActive::ready=Ready;CrossplayLogisticsActive::begun=true;CrossplayLogisticsActive::test_decision=Policy;
 CrossplayLogisticsActive::history_original=reinterpret_cast<uintptr_t>(&Original);invoke_pointer=reinterpret_cast<uintptr_t>(&CrossplayLogisticsActive::HistoryBridge);
 for(uint32_t value:{0u,1u,2u,3u,UINT32_MAX}){decision=value;if(!Run(value<=1?value:1,true))return 1;}
 authenticated=false;if(!Run(1,false))return 2;authenticated=true;
 CrossplayLogisticsActive::owner=0;if(!Run(1,false))return 3;CrossplayLogisticsActive::owner=GetCurrentThreadId();
 task_registry[0]^=65536;if(!Run(1,false))return 5;task_registry[0]^=65536;
 record_registry[0]^=65536;if(!Run(1,false))return 6;record_registry[0]^=65536;
 tasks[0][0]=0xf4c5ec;if(!Run(1,false))return 7;tasks[0][0]=pin.request;
 // A booking whose order is gone: last in the sort, also without NEO; the other caller keeps the original answer (1 here).
 for(bool begun:{true,false}){
  CrossplayLogisticsActive::begun=begun;from_sort=1;const auto before=CrossplayLogisticsActive::orphaned;
  task_registry[0]^=65536;if(!Run(0,false))return 8;task_registry[0]^=65536;
  task_registry[2]^=65536;if(!Run(1,false))return 9;
  task_registry[0]^=65536;if(!Run(0,false))return 10;task_registry[0]^=65536;task_registry[2]^=65536;
  if(CrossplayLogisticsActive::orphaned!=before+3 || !Run(1,begun))return 11;
  from_sort=0;task_registry[0]^=65536;if(!Run(1,false) || CrossplayLogisticsActive::orphaned!=before+3)return 12;task_registry[0]^=65536;
  authenticated=false;from_sort=1;task_registry[0]^=65536;if(!Run(1,false))return 13;task_registry[0]^=65536;authenticated=true;
 }
 puts("PASS compiled History NEO comparator bridge; original called exactly once, AL-only policy override/fallback, authentication/class/generation/binding exclusions; original arguments, stack, all outputs, flags, FP controls and LastError retained. Synthetic only; no game hooks or NEO activation.");return 0;
}
