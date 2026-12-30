#include "crossplay_gold_walk_rounding.h"
#include <cstdio>
#include <cmath>
#include <random>
// Model frames, not Gold's code: every bridge against SSE steps and against the unrounded chain; registers, stack,
// x87 depth, the x87 value below and LastError; wrong thread and no world. ZF is the answer of Probe and not kept.
// With two file arguments the program is the oracle of tools/gold/verify_walk_rounding.py.
namespace {
bool enabled=false;bool Ready(){SetLastError(77);return enabled;}
struct Regs {uint32_t before[8],after[8],sp0,sp1;};Regs regs{};
void (*bridge)()=nullptr;
float drawn=0,doubled=0,negative=0,result=0,below=1234.5f,left_below=0,angle=0;double wide_double=0;
float One(__m128 v){return _mm_cvtss_f32(v);}
float Round(float r2,float q,float r){return One(_mm_add_ss(_mm_mul_ss(_mm_set_ss(q),_mm_set_ss(r2)),_mm_set_ss(r)));}
float Turn(float a){return One(_mm_add_ss(_mm_div_ss(_mm_mul_ss(_mm_set_ss(a),_mm_set_ss(180.f)),_mm_set_ss(GoldWalkRounding::turn)),_mm_set_ss(90.f)));}
#define ENTER __asm push ebp __asm mov ebp,esp __asm sub esp,0x40 __asm push ebx __asm push esi __asm push edi \
 __asm mov eax,0x11111111 __asm mov ebx,0x22222222 __asm mov ecx,0x33333333 __asm mov edx,0x44444444 __asm mov esi,0x55555555 __asm mov edi,0x66666666
#define LEAVE __asm mov regs.after[0],eax __asm mov regs.after[4],ebx __asm mov regs.after[8],ecx __asm mov regs.after[12],edx __asm mov regs.after[16],esi __asm mov regs.after[20],edi \
 __asm mov regs.sp1,esp __asm pop edi __asm pop esi __asm pop ebx __asm mov esp,ebp __asm pop ebp __asm ret
__declspec(naked) void X(){ENTER
 __asm fld below
 __asm mov eax,drawn
 __asm mov [ebp-0x10],eax
 __asm mov eax,0x11111111
 __asm fld negative
 __asm fld doubled
 __asm mov regs.sp0,esp
 __asm call dword ptr [bridge]
 __asm fstp left_below
 __asm fld dword ptr [ebp-0x14]
 __asm fstp result
 LEAVE}
__declspec(naked) void Y(){ENTER
 __asm fld below
 __asm mov eax,drawn
 __asm mov [ebp-0x14],eax
 __asm mov eax,negative
 __asm mov [ebp-8],eax
 __asm mov eax,0x11111111
 __asm fld wide_double
 __asm fstp qword ptr [ebp-0x28]
 __asm mov regs.sp0,esp
 __asm call dword ptr [bridge]
 __asm fstp left_below
 __asm fld dword ptr [ebp-0x14]
 __asm fstp result
 LEAVE}
void (*second)()=nullptr;const double ninety=90.0;
__declspec(naked) void Heading(){ENTER
 __asm fld below
 __asm fld angle
 __asm mov regs.sp0,esp
 __asm call dword ptr [bridge]
 __asm call dword ptr [second]
 __asm fadd ninety
 __asm fstp result
 __asm fstp left_below
 LEAVE}
bool Kept(){
 static const uint32_t wanted[6]={0x11111111,0x22222222,0x33333333,0x44444444,0x55555555,0x66666666};
 unsigned short status=0;__asm fnstsw status
 return !memcmp(regs.after,wanted,sizeof(wanted)) && regs.sp0==regs.sp1 && left_below==below && ((status>>11)&7)==0 && GetLastError()==0x1234;
}
bool Bits(float a,float b){return !memcmp(&a,&b,4);}
float Call(int kind,float a,float b){
 SetLastError(0x1234);
 if(kind==2){angle=a;bridge=&GoldWalkRounding::HeadingProduct;second=&GoldWalkRounding::HeadingQuotient;Heading();}
 else{drawn=a;doubled=2*b;wide_double=2.0*b;negative=-b;bridge=kind?&GoldWalkRounding::TargetY:&GoldWalkRounding::TargetX;if(kind)Y();else X();}
 return result;
}
}
extern "C" __declspec(dllexport) uint32_t __cdecl WePlayGoldWalkRoundingGuardOracle(uint32_t edition){return edition==1 && GoldWalkRounding::Guard()?1u:0u;}
int main(int argc,char** argv){
 _controlfp_s(nullptr,_PC_53,_MCW_PC);
 GoldCombatRounding::owner=GetCurrentThreadId();GoldCombatRounding::ready=&Ready;enabled=true;
 if(argc==3){
  FILE *in=nullptr,*out=nullptr;if(fopen_s(&in,argv[1],"rb") || fopen_s(&out,argv[2],"wb"))return 2;
  struct {int kind;float a,b;} row{};
  while(fread(&row,12,1,in)==1){const float value=Call(row.kind,row.a,row.b);if(!Kept() || fwrite(&value,4,1,out)!=1)return 3;}
  fclose(in);fclose(out);return 0;
 }
 std::mt19937 random(90210);unsigned differ[3]{};
 for(unsigned i=0;i<30000;++i){
  const float q=static_cast<float>((random()&65535)/65535.0),r=static_cast<float>(50+(random()%4000)*0.5),a=static_cast<float>((static_cast<int>(random()%6283185)-3141592)*1e-6);
  const float stepped[3]={Round(2*r,q,-r),Round(2*r,q,-r),Turn(a)};
  const float plain[3]={static_cast<float>(static_cast<double>(2*r)*q-r),static_cast<float>(static_cast<double>(2*r)*q-r),static_cast<float>(static_cast<double>(a)*180.0/GoldWalkRounding::turn+90.0)};
  for(int kind=0;kind<3;++kind){
   const float first=kind==2?a:q;
   enabled=true;if(!Bits(Call(kind,first,r),stepped[kind]) || !Kept()){printf("FAIL kind %d case %u corrected\n",kind,i);return 1;}
   enabled=false;if(!Bits(Call(kind,first,r),plain[kind]) || !Kept()){printf("FAIL kind %d case %u native\n",kind,i);return 2;}
   GoldCombatRounding::owner^=1;enabled=true;if(!Bits(Call(kind,first,r),plain[kind]) || !Kept())return 3;GoldCombatRounding::owner^=1;
   differ[kind]+=!Bits(stepped[kind],plain[kind]);
  }
 }
 if(!differ[0] || !differ[2])return 4;
 if(GoldWalkRounding::Install(GetCurrentThreadId(),&Ready))return 5;   // needs the installed combat module
 printf("PASS walk rounding bridges: 30000 cases each against SSE steps and the unrounded chain (they differ in %u, %u, %u); registers, stack, x87 depth, LastError; no world and foreign thread stay native. Model frames only.\n",differ[0],differ[1],differ[2]);
 return 0;
}
