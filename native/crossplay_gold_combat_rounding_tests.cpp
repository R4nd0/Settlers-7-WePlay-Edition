#include "crossplay_gold_combat_rounding.h"

#include <cstdio>
#include <emmintrin.h>

// The bridges run on frames laid regs like the original callers. Expected values:
// SSE float steps (History) while active, one unrounded double chain (Gold) otherwise.
namespace {
using namespace GoldCombatRounding;
bool world_ready=false;
bool Ready() {
    __asm {
        fldpi
        pxor xmm1,xmm1
        xor ecx,ecx
        xor edx,edx
    }
    SetLastError(4321);
    return world_ready;
}
__declspec(naked) void Truncate() {
    __asm {
        push ebp
        mov ebp,esp
        sub esp,8
        and esp,0xfffffff8
        fstp qword ptr [esp]
        cvttsd2si eax,qword ptr [esp]
        leave
        ret
    }
}
// Registers and frame handed to a bridge: ebp points into the middle of the frame.
alignas(16) unsigned char frame[0x900]{};
uint32_t in_eax=0,in_edx=0,in_esi=0,regs[8]{},stack_before=0,stack_after=0;
unsigned short control=0,status=0;
void (*target)()=nullptr;
double loaded=0,second=0,result=0;
unsigned depth=0,left=0;
void* base() {return frame+0x80;}
template<class T> void Put(int offset,T value) {memcpy(frame+0x80+offset,&value,sizeof(value));}

__declspec(naked) void Run() {
    __asm {
        push ebp
        push ebx
        push esi
        push edi
        fninit
        fldcw control
        cmp depth,1
        jb Loaded
        fld loaded
        cmp depth,2
        jb Loaded
        fld second
    Loaded:
        mov stack_before,esp
        mov eax,in_eax
        mov edx,in_edx
        mov esi,in_esi
        mov ecx,0x11111111
        mov ebx,0x22222222
        mov edi,0x33333333
        lea ebp,frame+0x80
        call dword ptr [target]
        mov stack_after,esp
        mov regs,eax
        mov regs+4,ecx
        mov regs+8,edx
        mov regs+12,ebx
        mov regs+16,esi
        mov regs+20,edi
        mov regs+24,ebp
        fnstsw status
        cmp left,1
        jb Empty
        fstp result
        cmp left,2
        jb Empty
        fstp second
    Empty:
        fninit
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret
    }
}
float F(double v) {return _mm_cvtss_f32(_mm_cvtsd_ss(_mm_setzero_ps(),_mm_set_sd(v)));}
float Mul(float a,float b) {return _mm_cvtss_f32(_mm_mul_ss(_mm_set_ss(a),_mm_set_ss(b)));}
float Add(float a,float b) {return _mm_cvtss_f32(_mm_add_ss(_mm_set_ss(a),_mm_set_ss(b)));}
float Div(float a,float b) {return _mm_cvtss_f32(_mm_div_ss(_mm_set_ss(a),_mm_set_ss(b)));}
uint32_t seed=1;
uint32_t Next() {seed=seed*1664525u+1013904223u;return seed>>8;}
float Factor() {return Div(static_cast<float>(1+Next()%400),static_cast<float>(1+Next()%200));}
unsigned differ[8]{};
bool Call(void (*bridge)(),unsigned inputs,unsigned results) {
    target=bridge;depth=inputs;left=results;
    SetLastError(1234);
    Run();
    // Same stack, registers, last error and x87 depth as the replaced instructions.
    return stack_before==stack_after && GetLastError()==1234 && ((status>>11)&7u)==((8u-results)&7u)
        && regs[1]==0x11111111 && regs[2]==in_edx && regs[3]==0x22222222 && regs[5]==0x33333333
        && regs[6]==reinterpret_cast<uint32_t>(base());
}
int Check(bool active) {
    const int a=static_cast<int>(Next()%500),b=a+static_cast<int>(Next()%200);
    const float v=Factor(),w=Factor();
    in_eax=0x0000027f;in_edx=0x44444444;in_esi=0x55555555;

    loaded=static_cast<double>(a)*v;
    if(!Call(&Single,1,0) || regs[4]!=in_esi)return 1;
    const int plain=static_cast<int>(loaded),rounded=static_cast<int>(Mul(static_cast<float>(a),v));
    if(static_cast<int>(regs[0])!=(active?rounded:plain))return 2;
    differ[0]+=plain!=rounded;

    loaded=a;Put(-0x28,v);Put(-0x1c,w);
    if(!Call(&Technology,1,0) || regs[4]!=in_esi)return 3;
    const int technology=static_cast<int>(static_cast<double>(a)*v*w);
    const int technology_history=static_cast<int>(Mul(Mul(static_cast<float>(a),v),w));
    if(static_cast<int>(regs[0])!=(active?technology_history:technology))return 4;
    differ[1]+=technology!=technology_history;

    for(unsigned other=0;other<2;++other) {
        const int word=other?0x0a:-0x1a;
        loaded=a;Put(-0x14,other?0.0f:v);Put(-0x18,other?v:0.0f);Put(word,static_cast<unsigned short>(0));
        if(!Call(other?&HealingOtherWare:&HealingWare,1,1) || regs[4]!=in_esi || regs[0]!=in_eax)return 5;
        unsigned short stored=0;memcpy(&stored,frame+0x80+word,2);
        if(stored!=control || result!=(active?static_cast<double>(Mul(static_cast<float>(a),v)):static_cast<double>(a)*v))return 6;
    }

    loaded=v;
    if(!Call(&HealthStep,1,0) || regs[4]!=in_esi)return 7;
    const int step=static_cast<int>(static_cast<double>(v)*5.0+1.0),step_history=static_cast<int>(Add(Mul(v,5.0f),1.0f));
    if(static_cast<int>(regs[0])!=(active?step_history:step))return 8;
    differ[2]+=step!=step_history;

    loaded=1.0-static_cast<double>(v);
    in_edx=reinterpret_cast<uint32_t>(frame+0x100);memcpy(frame+0x100+0xc4,&a,4);
    if(!Call(&Remainder,1,2) || regs[4]!=in_esi || regs[0]!=in_eax)return 9;
    if(result!=a || second!=(active?static_cast<double>(F(loaded)):loaded))return 10;
    in_edx=0x44444444;

    loaded=v;second=a;
    if(!Call(&Product,2,1) || regs[4]!=in_esi || regs[0]!=(in_eax|0xc00))return 11;
    if(result!=(active?static_cast<double>(Mul(v,static_cast<float>(a))):static_cast<double>(v)*a))return 12;

    loaded=v;Put(-4,w);in_esi=reinterpret_cast<uint32_t>(frame+0x200);memcpy(frame+0x200+0x408,&v,4);
    if(!Call(&Regeneration,1,1) || regs[4]!=in_esi || regs[0]!=in_eax)return 13;
    if(F(result)!=(active?Add(Mul(v,w),v):F(static_cast<double>(v)*w+v)))return 14;
    differ[3]+=Add(Mul(v,w),v)!=F(static_cast<double>(v)*w+v);
    in_esi=0x55555555;

    const float share=1.0f+v;
    loaded=share;
    if(!Call(&DamageShare,1,1) || regs[4]!=in_esi || regs[0]!=in_eax)return 15;
    const float share_history=Add(Mul(Div(1.0f,share),0.8f),0.2f);
    const double share_native=1.0/static_cast<double>(share)*static_cast<double>(0.8f)+static_cast<double>(0.2f);
    if(result!=(active?static_cast<double>(share_history):share_native))return 16;
    differ[4]+=F(share_native)!=share_history;

    int range[2]={-1,-1},without[2]={-1,-1};
    Put(-0x18,a);Put(-0x14,b);Put(-4,v);Put(8,w);Put(0x10,&range[0]);Put(0x14,&without[0]);
    if(!Call(&DamageRange,0,0))return 17;
    const int ends[2]={a,b};
    for(unsigned i=0;i<2;++i) {
        const double raw=static_cast<double>(ends[i])*v;
        const float first=Mul(static_cast<float>(ends[i]),v);
        const int native_range=static_cast<int>(raw*w),native_without=static_cast<int>(raw);
        const int history_range=static_cast<int>(Mul(first,w)),history_without=static_cast<int>(first);
        if(range[i]!=(active?history_range:native_range) || without[i]!=(active?history_without:native_without))return 18;
        differ[5]+=native_range!=history_range;differ[6]+=native_without!=history_without;
    }
    return 0;
}
void Dummy() {}
}

int main() {
    if(sizeof(void*)!=4 || SiteCount!=16)return 99;
    to_integer=reinterpret_cast<uintptr_t>(&Truncate);
    ready=&Ready;
    // 53-bit precision, rounding to nearest: the mode Gold calculates in.
    control=0x027f;
    for(unsigned scenario=0;scenario<4;++scenario) {
        owner=GetCurrentThreadId()+(scenario==2);
        ready=scenario==3?nullptr:&Ready;
        world_ready=scenario!=1;
        seed=1;
        for(unsigned i=0;i<200000;++i)
            if(const int failed=Check(scenario==0)){std::printf("FAIL scenario %u case %u at %u\n",scenario,failed,i);return failed;}
    }
    // The known example of the first differing damage range.
    owner=GetCurrentThreadId();ready=&Ready;world_ready=true;loaded=50*static_cast<double>(0.9f);
    if(!Call(&Single,1,0) || regs[0]!=45)return 30;
    world_ready=false;
    if(!Call(&Single,1,0) || regs[0]!=44)return 31;
    for(unsigned i=0;i<7;++i)if(!differ[i])return 40+i;

    // Patch writer: exact call and padding, nothing outside the given ranges.
    auto* code=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READ));
    if(!code)return 50;
    DWORD old=0;VirtualProtect(code,4096,PAGE_READWRITE,&old);memset(code,0xc3,4096);VirtualProtect(code,4096,PAGE_EXECUTE_READ,&old);
    const uintptr_t at=reinterpret_cast<uintptr_t>(code);
    const Site model[2]={{at+16,5,&Dummy},{at+64,11,&Dummy}};
    if(!Apply(model,2))return 51;
    for(unsigned i=0;i<4096;++i) {
        const bool call=i==16 || i==64,offset=(i>16 && i<21) || (i>64 && i<69),padding=i>=69 && i<75;
        if(!offset && code[i]!=(call?0xe8:padding?0x90:0xc3))return 52;
    }
    for(const auto& site:model) {
        int32_t delta=0;memcpy(&delta,reinterpret_cast<void*>(site.at+1),4);
        if(site.at+5+delta!=reinterpret_cast<uintptr_t>(&Dummy))return 53;
    }
    MEMORY_BASIC_INFORMATION info{};
    if(!VirtualQuery(code,&info,sizeof(info)) || info.Protect!=PAGE_EXECUTE_READ)return 54;
    // Sites are disjoint; a foreign process image is refused.
    for(unsigned i=0;i<SiteCount;++i)for(unsigned j=0;j<i;++j)
        if(Sites()[i].at<Sites()[j].at+Sites()[j].size && Sites()[j].at<Sites()[i].at+Sites()[i].size)return 55;
    to_integer=0xbaf0e0;
    if(Install(GetCurrentThreadId()+1,&Ready) || Install(GetCurrentThreadId(),nullptr) || installed)return 56;
    std::printf("PASS Gold combat rounding: 10 bridges equal History float steps while active and Gold otherwise; differing samples");
    for(unsigned i=0;i<7;++i)std::printf(" %u",differ[i]);
    std::puts(".");
}
