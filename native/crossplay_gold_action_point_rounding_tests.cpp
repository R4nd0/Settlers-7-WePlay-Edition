#include "crossplay_gold_action_point_rounding.h"
#include <cstdio>
#include <cmath>
#include <random>
// Model frames, not Gold's code: both bridges against SSE steps and against the unrounded chain; registers, stack,
// x87 depth, the x87 value below and LastError; wrong thread and no world. ZF is the answer of Probe and not kept.
// The original code of both editions is compared by tools/gold/verify_action_points.py.
namespace {
bool enabled=false;bool Ready(){SetLastError(77);return enabled;}
struct Regs {uint32_t after[6],sp0,sp1;};Regs regs{};
void (*bridge)()=nullptr;
float result=0,below=1234.5f,left_below=0,angle=0;uint32_t original_calls=0;
const float pi=GoldActionPointRounding::turn;const double half=180.0;
float One(__m128 v){return _mm_cvtss_f32(v);}
float Stepped(float a){return One(_mm_div_ss(_mm_mul_ss(_mm_set_ss(GoldActionPointRounding::turn),_mm_set_ss(a)),_mm_set_ss(180.f)));}
float Plain(float a){return static_cast<float>(static_cast<double>(GoldActionPointRounding::turn)*a/180.0);}
#define ENTER __asm push ebp __asm mov ebp,esp __asm sub esp,0x40 __asm push ebx __asm push esi __asm push edi \
 __asm mov eax,0x11111111 __asm mov ebx,0x22222222 __asm mov ecx,0x33333333 __asm mov edx,0x44444444 __asm mov esi,0x55555555 __asm mov edi,0x66666666
#define LEAVE __asm mov regs.after[0],eax __asm mov regs.after[4],ebx __asm mov regs.after[8],ecx __asm mov regs.after[12],edx __asm mov regs.after[16],esi __asm mov regs.after[20],edi \
 __asm mov regs.sp1,esp __asm pop edi __asm pop esi __asm pop ebx __asm mov esp,ebp __asm pop ebp __asm ret
// The frame of the original routine: entry (the unrounded chain) and the place behind the division.
__declspec(naked) void ModelRotation(){
 __asm inc original_calls
 __asm push ebp
 __asm mov ebp,esp
 __asm push ecx
 __asm fld pi
 __asm push ecx
 __asm fmul dword ptr [ebp+8]
 __asm fdiv half
 __asm fstp result
 __asm mov esp,ebp
 __asm pop ebp
 __asm ret 4
}
__declspec(naked) void ModelStore(){
 __asm fstp result
 __asm add esp,8
 __asm cmp esp,ebp
 __asm jne Broken
 __asm pop ebp
 __asm ret 4
 __asm Broken:
 __asm int 3
}
__declspec(naked) void Rotate(){ENTER
 __asm fld below
 __asm mov regs.sp0,esp
 __asm push angle
 __asm call dword ptr [bridge]
 __asm fstp left_below
 LEAVE}
__declspec(naked) void Animal(){ENTER
 __asm fld below
 __asm mov regs.sp0,esp
 __asm sub esp,0x20
 __asm push angle
 __asm pop dword ptr [esp+0x10]
 __asm fld pi
 __asm call dword ptr [bridge]
 __asm fstp result
 __asm add esp,0x20
 __asm fstp left_below
 LEAVE}
bool Kept(){
 static const uint32_t wanted[6]={0x11111111,0x22222222,0x33333333,0x44444444,0x55555555,0x66666666};
 unsigned short status=0;__asm fnstsw status
 return !memcmp(regs.after,wanted,sizeof(wanted)) && regs.sp0==regs.sp1 && left_below==below && ((status>>11)&7)==0 && GetLastError()==0x1234;
}
bool Bits(float a,float b){return !memcmp(&a,&b,4);}
float Call(int kind,float a){
 SetLastError(0x1234);angle=a;
 if(kind){bridge=&GoldActionPointRounding::AnimalRadians;Animal();}else{bridge=&GoldActionPointRounding::Rotation;Rotate();}
 return result;
}
}
extern "C" __declspec(dllexport) uint32_t __cdecl WePlayGoldActionPointGuardOracle(uint32_t edition){return edition==1 && GoldActionPointRounding::Guard()?1u:0u;}
// The compiled bridges for the CPU model: Rotation, AnimalRadians, Probe.
extern "C" __declspec(dllexport) const void* WePlayGoldActionPointBridges[]={&GoldActionPointRounding::Rotation,&GoldActionPointRounding::AnimalRadians,&GoldCombatRounding::Probe};
int main(){
 _controlfp_s(nullptr,_PC_53,_MCW_PC);
 GoldCombatRounding::owner=GetCurrentThreadId();GoldCombatRounding::ready=&Ready;
 GoldActionPointRounding::rotation=reinterpret_cast<uintptr_t>(&ModelRotation);GoldActionPointRounding::rotation_store=reinterpret_cast<uintptr_t>(&ModelStore);
 std::mt19937 random(90210);unsigned differ=0;
 for(unsigned i=0;i<30000;++i){
  const float a=static_cast<float>((static_cast<int>(random()%3600000)-900000)*1e-4);
  for(int kind=0;kind<2;++kind){
   original_calls=0;enabled=true;if(!Bits(Call(kind,a),Stepped(a)) || !Kept() || original_calls){printf("FAIL kind %d case %u corrected\n",kind,i);return 1;}
   enabled=false;if(!Bits(Call(kind,a),Plain(a)) || !Kept() || original_calls!=(kind?0u:1u)){printf("FAIL kind %d case %u native\n",kind,i);return 2;}
   GoldCombatRounding::owner^=1;enabled=true;if(!Bits(Call(kind,a),Plain(a)) || !Kept())return 3;GoldCombatRounding::owner^=1;
  }
  differ+=!Bits(Stepped(a),Plain(a));
 }
 if(!differ)return 4;
 if(GoldActionPointRounding::Install(GetCurrentThreadId(),&Ready))return 5;   // needs the installed combat module
 printf("PASS action point bridges: 30000 angles each against SSE steps and the unrounded chain (they differ in %u); registers, stack, x87 depth, LastError; no world and foreign thread stay native. Model frames only.\n",differ);
 return 0;
}
