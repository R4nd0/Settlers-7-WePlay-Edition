#include "camera_orbit_diagnostic.h"
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <float.h>
#include <intrin.h>
#include <limits>
#include <stdexcept>

namespace {
using namespace CameraOrbitDiagnostic;
unsigned checks=0,pos_calls=0,look_calls=0;
bool inspect_reentrant=false;
bool inspect_busy=false;
bool throw_position=false,throw_look=false;
void Check(bool value,const char* label){++checks;if(!value)throw std::runtime_error(label);}
struct Camera {unsigned char padding[0x28]{};Vector position{},look{},desired_position{},desired_look{};Vector view{};};
static_assert(offsetof(Camera,position)==0x28&&offsetof(Camera,look)==0x34&&offsetof(Camera,desired_position)==0x40,"authored original-field stand-in layout");
Vector last_position{},last_look{};
DWORD WINAPI BusyReader(void*){Stats value{};Config off{};return (ReadStats(&value)?1u:0u)|(Request(&off)?2u:0u)|(Shutdown()?4u:0u);}
void Probe(){if(inspect_reentrant){Stats stats{};Check(ReadStats(&stats),"original engine callback may reenter scalar report without deadlock");
    Config off{};Check(!Request(&off),"reentrant control refused without blocking original callback");}
    if(inspect_busy){HANDLE thread=CreateThread(nullptr,0,BusyReader,nullptr,0,nullptr);Check(thread!=nullptr,"busy host reader worker");Check(WaitForSingleObject(thread,5000)==WAIT_OBJECT_0,"busy host operations never wait on original-engine callback");
        DWORD result=7;Check(GetExitCodeThread(thread,&result)!=FALSE&&!result,"busy report/control/shutdown return unavailable, never invert host locks");CloseHandle(thread);}}
void __fastcall SetPosition(void* pointer,void*,const Vector* input){
    auto& camera=*static_cast<Camera*>(pointer);++pos_calls;last_position=*input;camera.position=*input;camera.desired_position=*input;
    if(throw_position){throw_position=false;throw std::runtime_error("authored original position exception after mutation");}
    Probe();
    SetLastError(0x37570101);unsigned ignored=0;_controlfp_s(&ignored,_RC_UP,_MCW_RC);_mm_setcsr((_mm_getcsr()&~_MM_ROUND_MASK)|_MM_ROUND_UP);
}
void __fastcall SetLook(void* pointer,void*,const Vector* input){
    auto& camera=*static_cast<Camera*>(pointer);++look_calls;last_look=*input;camera.look=*input;camera.desired_look=*input;
    const double x=static_cast<double>(input->x)-camera.position.x,y=static_cast<double>(input->y)-camera.position.y,z=static_cast<double>(input->z)-camera.position.z;
    const double length=std::sqrt(x*x+y*y+z*z);
    if(length>0&&std::isfinite(length))camera.view={static_cast<float>(x/length),static_cast<float>(y/length),static_cast<float>(z/length)};
    if(throw_look){throw_look=false;throw std::runtime_error("authored original look exception after mutation");}
    Probe();
    SetLastError(0x37570202);unsigned ignored=0;_controlfp_s(&ignored,_RC_DOWN,_MCW_RC);_mm_setcsr((_mm_getcsr()&~_MM_ROUND_MASK)|_MM_ROUND_DOWN);
}
using Caller=void (__fastcall*)(void*,void*,const Vector*);
using Setter=CameraOrbitDiagnostic::Setter;
void Make(unsigned char* memory,const void* target){
    const unsigned char code[]={0x55,0x8b,0xec,0xff,0x75,0x08,0xe8,0,0,0,0,0x8b,0xe5,0x5d,0xc2,0x04,0};
    std::memcpy(memory,code,sizeof(code));const DWORD relative=static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(target)-reinterpret_cast<std::uintptr_t>(memory+11));
    std::memcpy(memory+7,&relative,4);
}
Stats Snapshot(){Stats value{};Check(ReadStats(&value),"owned scalar snapshot");return value;}
void Change(unsigned char* address,const unsigned char* bytes,size_t count){DWORD old=0,ignored=0;Check(VirtualProtect(address,count,PAGE_EXECUTE_READWRITE,&old)!=FALSE,"owned code mutation scope");
    std::memcpy(address,bytes,count);Check(FlushInstructionCache(GetCurrentProcess(),address,count)!=FALSE,"owned code mutation flush");Check(VirtualProtect(address,count,old,&ignored)!=FALSE,"owned code protection restored");}
bool Bits(const Vector& a,const Vector& b){return !std::memcmp(&a,&b,sizeof(a));}
double Distance(const Vector& a,const Vector& b){const double x=static_cast<double>(a.x)-b.x,y=static_cast<double>(a.y)-b.y,z=static_cast<double>(a.z)-b.z;return std::sqrt(x*x+y*y+z*z);}
struct Worker {Caller pos=nullptr,look=nullptr;Camera* camera=nullptr;Vector position{},target{};std::uint64_t frame=0;};
DWORD WINAPI Foreign(void* pointer){auto& data=*static_cast<Worker*>(pointer);FrameBoundary(GetCurrentThreadId(),data.frame,true);
    data.pos(data.camera,nullptr,&data.position);data.look(data.camera,nullptr,&data.target);return 0;}
void Call(Caller fn,Camera& camera,const Vector& vector){
    DWORD before=0,after=0;__asm mov before,esp
    fn(&camera,nullptr,&vector);
    __asm mov after,esp
    Check(before==after,"actual x86 thiscall-compatible single-pointer ret4 stack balance");
}
}

int main(){using namespace CameraOrbitDiagnostic;try{
    Check(!Initialize(false),"OBSERVE mandatory, no source mutation");Check(!Initialize(true),"authored exe is not original Ubi profile");
    auto* memory=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));Check(memory!=nullptr,"authored mapped callsite region");
    Make(memory,reinterpret_cast<void*>(SetPosition));Make(memory+0x100,reinterpret_cast<void*>(SetLook));DWORD old=0;Check(VirtualProtect(memory,4096,PAGE_EXECUTE_READ,&old)!=FALSE,"original code starts RX");
    Camera camera{};FixtureBindings bindings{&camera,reinterpret_cast<Setter>(SetPosition),reinterpret_cast<Setter>(SetLook),memory+6,memory+0x106};
    std::array<unsigned char,5> pos_before{},look_before{};std::memcpy(pos_before.data(),memory+6,5);std::memcpy(look_before.data(),memory+0x106,5);
    const unsigned char altered=0x90;Change(memory+0x106,&altered,1);Check(!FixtureInitialize(bindings),"mismatched second original callsite refuses installation");
    Check(!std::memcmp(memory+6,pos_before.data(),5)&&memory[0x106]==0x90,"partial install rolls back first call and preserves unknown second bytes");
    Check(!Shutdown(),"unknown callsite never yields false clean-uninstall claim");Change(memory+0x106,look_before.data(),5);Check(Shutdown(),"caller repair permits exact original-uninstalled verification");
    Check(FixtureInitialize(bindings),"authored original-callsite install");Check(!FixtureInitialize(bindings),"no double install");
    const auto pos=reinterpret_cast<Caller>(memory),look=reinterpret_cast<Caller>(memory+0x100);const DWORD owner=GetCurrentThreadId();std::uint64_t frame=1;
    FrameBoundary(owner,frame,true);const Vector original{100,-300,80},target{100,0,0};inspect_busy=true;
    Call(pos,camera,original);Check(GetLastError()==0x37570101,"original position post LastError");
    Call(look,camera,target);Check(GetLastError()==0x37570202,"original look post LastError");
    inspect_busy=false;Check(Bits(camera.position,original)&&Bits(camera.look,target)&&!Snapshot().applied_pose,"disabled source callbacks unchanged");
    Config config{};config.enabled=1;config.max_frames=5;Config bad=config;bad.size=12;Check(!Request(&bad),"fixed16 command");bad=config;bad.version=2;Check(!Request(&bad),"version guard");
    bad=config;bad.enabled=2;Check(!Request(&bad),"explicit Boolean");bad=config;bad.max_frames=601;Check(!Request(&bad),"max600 frame bound");bad=config;bad.max_frames=0;Check(!Request(&bad),"nonzero frame bound");
    Check(Request(&config)&&!Snapshot().enabled&&Snapshot().pending,"request copied and deferred");FrameBoundary(owner,++frame,true);Check(Snapshot().enabled&&!Snapshot().pending,"owner boundary applies next-update request");
    struct Canary {DWORD before=0x11223344;Vector vector{};DWORD after=0x55667788;};Canary args{};args.vector=original;const auto args_before=args;
    inspect_reentrant=true;Call(pos,camera,args.vector);Check(Bits(camera.position,original),"position callback always receives unmodified original input");
    const auto before_pos=pos_calls,before_look=look_calls;Call(look,camera,target);inspect_reentrant=false;
    Check(pos_calls==before_pos+1&&look_calls==before_look+1,"look boundary invokes original rotated Pos then original Look");
    Check(!std::memcmp(&args,&args_before,sizeof(args)),"input vector and canaries preserved bitwise");
    Check(Bits(last_look,target)&&Bits(camera.look,target)&&camera.position.z==original.z,"original target and height preserved");
    Check(std::fabs(Distance(camera.position,target)-Distance(original,target))<.001,"normal pitch and full view distance preserved");
    Check(camera.view.x<0&&camera.view.y<0,"positive135-degree horizontal orbit reaches negativeXY forward");
    Check(Snapshot().applied_pose&&Snapshot().last_applied_frame==frame+1,"actual getter-field readback acknowledges changed next-frame pose");
    unsigned control=0;_controlfp_s(&control,0,0);Check((control&_MCW_RC)==_RC_DOWN&&(_mm_getcsr()&_MM_ROUND_MASK)==_MM_ROUND_DOWN,"original post-call x87 and SSE controls preserved");
    const auto no_forced_pos=pos_calls,no_forced_look=look_calls;Check(!Shutdown()&&pos_calls==no_forced_pos&&look_calls==no_forced_look,"active shutdown never forces callbacks or claims restored pose");
    Check(Snapshot().shutdown_requested&&Snapshot().shutdown_blocked&&!Snapshot().enabled&&Snapshot().applied_pose&&Snapshot().installed,
        "blocked shutdown leaves process-pinned passthrough callbacks and truthful un-restored pose");
    Config off{};off.enabled=0;Check(Request(&off),"explicit queued off");Check(Snapshot().applied_pose,"off request does not pretend already restored");FrameBoundary(owner,++frame,true);
    Call(pos,camera,original);Call(look,camera,target);Check(Bits(camera.position,original)&&!Snapshot().applied_pose&&Snapshot().last_restored_frame==frame+1,"next original pair restores and acknowledges source pose");
    Check(Request(&config),"owned-copy scenario enable");FrameBoundary(owner,++frame,true);Vector temporary=original;Call(pos,camera,temporary);temporary={999,888,777};Call(look,camera,target);
    Check(Bits(Snapshot().original_position,original)&&!Bits(camera.position,temporary),"later Look uses owned position copy, never borrowed caller storage");
    Check(Request(&off),"owned-copy scenario off");FrameBoundary(owner,++frame,true);Call(pos,camera,original);Call(look,camera,target);
    Check(Request(&config),"large world-coordinate scenario");FrameBoundary(owner,++frame,true);const Vector large{50000,80000,8500},large_target{51000,83000,4500};
    Call(pos,camera,large);Call(look,camera,large_target);Check(camera.position.z==large.z&&Bits(camera.look,large_target)
        &&std::fabs(Distance(camera.position,large_target)-Distance(large,large_target))<.01,"large normal world coordinates preserve pitch and range within float precision");
    Check(Request(&off),"large world scenario off");FrameBoundary(owner,++frame,true);Call(pos,camera,original);Call(look,camera,target);
    Check(Request(&config),"position exception scenario");FrameBoundary(owner,++frame,true);Call(pos,camera,original);throw_position=true;
    bool threw=false;try{Call(look,camera,target);}catch(const std::runtime_error&){threw=true;}
    Check(threw&&Snapshot().applied_pose&&!Snapshot().pose_verified,"extra original-position exception propagates and keeps unverified dirty pose");
    const auto exception_calls=pos_calls+look_calls;Check(!Shutdown()&&pos_calls+look_calls==exception_calls,"exception teardown never fabricates restore through stale caller");
    Check(Request(&off),"position exception off");FrameBoundary(owner,++frame,true);Call(pos,camera,original);Call(look,camera,target);Check(!Snapshot().applied_pose&&Snapshot().pose_verified,"next original pair restores after exception");
    Check(Request(&config),"look exception scenario");FrameBoundary(owner,++frame,true);Call(pos,camera,original);throw_look=true;threw=false;
    try{Call(look,camera,target);}catch(const std::runtime_error&){threw=true;}
    Check(threw&&Snapshot().applied_pose&&!Snapshot().pose_verified,"original-look exception cannot produce confirmed pose");
    Check(Request(&off),"look exception off");FrameBoundary(owner,++frame,true);Call(pos,camera,original);Call(look,camera,target);
    Check(Request(&config),"first original-position exception scenario");FrameBoundary(owner,++frame,true);throw_position=true;threw=false;
    try{Call(pos,camera,original);}catch(const std::runtime_error&){threw=true;}
    const unsigned no_pair_extra=pos_calls;Call(look,camera,target);Check(threw&&pos_calls==no_pair_extra&&!Snapshot().applied_pose,"failed first position never leaves an eligible stale pair");
    Check(Request(&off),"first position exception off");FrameBoundary(owner,++frame,true);Call(pos,camera,original);Call(look,camera,target);
    Check(Request(&config),"re-enable bounded diagnostic");FrameBoundary(owner,++frame,true);
    const auto applications=Snapshot().applications;Call(look,camera,target);Check(Snapshot().applications==applications,"look without same-update Pos never applies");
    Call(pos,camera,original);FrameBoundary(owner,++frame,true);Call(look,camera,target);Check(Snapshot().applications==applications,"Pos across frame transition cannot pair");
    Call(pos,camera,original);Call(pos,camera,original);Call(look,camera,target);Check(Snapshot().applications==applications,"duplicate/order-changed Pos invalidates pair");
    Camera other{};Call(pos,camera,original);Call(look,other,target);Check(Snapshot().applications==applications&&Bits(other.look,target),"different object forwards original and cannot splice pair");
    Call(pos,camera,original);Call(look,camera,target);Check(Snapshot().applied_pose,"valid ordered pair still applies");
    Worker work{pos,look,&camera,original,target,frame+1};HANDLE thread=CreateThread(nullptr,0,Foreign,&work,0,nullptr);Check(thread!=nullptr,"foreign original-callback worker");Check(WaitForSingleObject(thread,5000)==WAIT_OBJECT_0,"foreign worker bounded");CloseHandle(thread);
    Check(Snapshot().owner_thread==owner&&Snapshot().foreign_rejections>=2&&Bits(camera.position,original),"foreign callback cannot steal frame owner or transform original input");
    Check(Snapshot().last_position_thread!=owner&&Snapshot().last_look_thread!=owner,"passive callback thread evidence is distinct from trusted render owner");
    Check(Request(&off),"off after foreign callback");FrameBoundary(owner,++frame,true);Call(pos,camera,original);Call(look,camera,target);Check(!Snapshot().applied_pose,"only verified owner pair acknowledges restoration");
    Check(Request(&config),"nonfinite input test enable");FrameBoundary(owner,++frame,true);Vector invalid=original;invalid.x=std::numeric_limits<float>::quiet_NaN();const unsigned unchanged=pos_calls;
    Call(pos,camera,invalid);Call(look,camera,target);Check(pos_calls==unchanged+1&&!Snapshot().applied_pose&&std::isnan(camera.position.x),"nonfinite input only follows original flow, no extra setter");
    Check(Request(&off),"off after invalid input");FrameBoundary(owner,++frame,true);Call(pos,camera,original);Call(look,camera,target);
    Check(Request(&config),"source-guard scenario enable");FrameBoundary(owner,++frame,true);Call(pos,camera,original);Call(look,camera,target);Check(Snapshot().applied_pose,"source scenario begins active");
    Check(FixtureSourceAvailable(false),"authored source guard unavailable");const auto failed_applications=Snapshot().applications;Call(pos,camera,original);Call(look,camera,target);
    Check(Bits(camera.position,original)&&Snapshot().applications==failed_applications&&Snapshot().applied_pose,"unavailable source forwards original, makes no unproven restore claim");
    const auto stale_calls=pos_calls+look_calls;Check(!Shutdown()&&pos_calls+look_calls==stale_calls,"unavailable/stale world cleanup does not invoke engine setters");
    Check(FixtureSourceAvailable(true)&&Request(&off),"restore availability and queue off");FrameBoundary(owner,++frame,true);Call(pos,camera,original);Call(look,camera,target);Check(!Snapshot().applied_pose,"verified pair clears unproven state");
    config.max_frames=1;Check(Request(&config),"one-frame bound");FrameBoundary(owner,++frame,true);Call(pos,camera,original);Call(look,camera,target);Check(Snapshot().applied_pose,"first eligible frame applies");
    FrameBoundary(owner,++frame,true);Check(!Snapshot().enabled,"frame bound automatically disables further transforms");Call(pos,camera,original);Call(look,camera,target);Check(!Snapshot().applied_pose&&Bits(camera.position,original),"bound expiry restores through next original pair");
    Check(Request(&config),"world transition request");FrameBoundary(owner,++frame,false);Call(pos,camera,original);Call(look,camera,target);Check(!Snapshot().enabled&&Bits(camera.position,original),"unavailable world remains original flow");
    FrameBoundary(owner,++frame,true);std::array<unsigned char,5> installed_look{};std::memcpy(installed_look.data(),memory+0x106,5);Change(memory+0x106,&altered,1);
    Check(!Shutdown(),"uninstall refuses changed foreign bytes");Change(memory+0x106,installed_look.data(),5);
    Check(Shutdown(),"off restored callbacks uninstall");Check(!std::memcmp(memory+6,pos_before.data(),5)&&!std::memcmp(memory+0x106,look_before.data(),5),"both exact original E8 bytes restored");
    const auto history=Snapshot().applications;Call(pos,camera,original);Call(look,camera,target);Check(Snapshot().applications==history&&Bits(camera.position,original),"uninstalled original callsites bypass module");
    Check(VirtualFree(memory,0,MEM_RELEASE)!=FALSE,"authored code region released after uninstall");
    std::printf("{\"format\":\"s7-authored-camera-orbit-cpu-v1\",\"passed\":true,\"checks\":%u,\"gpu\":false,\"game\":false,\"original_s7_abi_called\":false}\n",checks);return 0;
}catch(const std::exception& error){std::fprintf(stderr,"Camera fixture failed: %s (%u checks)\n",error.what(),checks);return 1;}}
