#include "camera_orbit_diagnostic.h"
#include <bcrypt.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <float.h>
#include <intrin.h>
#include <string>

namespace CameraOrbitDiagnostic {
namespace {
static_assert(sizeof(void*)==4,"Original x86 camera setter ABI only");
using Setter=void (__thiscall*)(void*,const Vector*);
constexpr DWORD ImageBytes=0x10e7000,RootRva=0xfa51e8;
constexpr char ExeHash[]="4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f";
struct Guard {
    alignas(16) unsigned char fp[512];DWORD error=GetLastError();DWORD padding[3]{};
    Guard(){_fxsave(fp);unsigned ignored=0;_controlfp_s(&ignored,_MCW_EM|_RC_NEAR,_MCW_EM|_MCW_RC);}
    ~Guard(){_fxrstor(fp);SetLastError(error);}
};
struct OriginalState {
    alignas(16) unsigned char input[512],output[512];DWORD before_error=GetLastError(),after_error=0;bool returned=false;
    static void diagnostic(){unsigned ignored=0;_controlfp_s(&ignored,_MCW_EM|_RC_NEAR,_MCW_EM|_MCW_RC);}
    OriginalState(){_fxsave(input);diagnostic();}
    void before(){_fxrstor(input);SetLastError(before_error);}
    void after(){_fxsave(output);after_error=GetLastError();returned=true;diagnostic();}
    ~OriginalState(){if(returned){_fxrstor(output);SetLastError(after_error);}else{_fxrstor(input);SetLastError(before_error);}}
};
SRWLOCK mutex=SRWLOCK_INIT;
struct Lock {Lock(){AcquireSRWLockExclusive(&mutex);}~Lock(){ReleaseSRWLockExclusive(&mutex);}};
struct TryLock {bool owned=TryAcquireSRWLockExclusive(&mutex)!=FALSE;~TryLock(){if(owned)ReleaseSRWLockExclusive(&mutex);}};
thread_local bool inside=false;
thread_local bool owns_state=false;
volatile LONG callbacks=0;
volatile LONG invalid_epoch=0;
volatile LONG stop_requested=0,stop_blocked=0;
struct Callback {Callback(){InterlockedIncrement(&callbacks);}~Callback(){InterlockedDecrement(&callbacks);}};
struct Scope {bool previous=inside;Scope(){inside=true;}~Scope(){inside=previous;}};
struct Ownership {bool previous=owns_state;explicit Ownership(bool value){owns_state=value;}~Ownership(){owns_state=previous;}};
struct Site {unsigned char* address=nullptr;Setter original=nullptr;std::array<unsigned char,5> before{},after{};};
struct State {
    Stats stats{};Config queued{};std::uintptr_t base=0;Site position{},look{};
    bool have_position=false,valid_order=true;Vector saved_position{};void* saved_camera=nullptr;std::uint64_t saved_frame=0;
    bool fixture=false,fixture_available=true;void* fixture_camera=nullptr;HANDLE image_file=INVALID_HANDLE_VALUE;
};
State current;
void EpochCheck(){if(InterlockedExchange(&invalid_epoch,0)){
    current.have_position=false;current.valid_order=false;current.stats.enabled=0;current.stats.last_failure=4;
}if(InterlockedCompareExchange(&stop_requested,0,0)){
    current.stats.enabled=current.stats.requested=current.stats.pending=0;current.queued.enabled=0;
}}
void __fastcall Position(void* camera,void*,const Vector* vector);
void __fastcall Look(void* camera,void*,const Vector* vector);
bool Readable(const void* pointer,size_t bytes){
    const auto start=reinterpret_cast<std::uintptr_t>(pointer);if(start<0x10000||start>0xffff0000u||bytes>0xffff0000u-start)return false;
    size_t done=0;while(done<bytes){MEMORY_BASIC_INFORMATION info{};
        if(VirtualQuery(reinterpret_cast<const void*>(start+done),&info,sizeof(info))!=sizeof(info)||info.State!=MEM_COMMIT
            ||(info.Protect&(PAGE_GUARD|PAGE_NOACCESS)))return false;
        const auto end=reinterpret_cast<std::uintptr_t>(info.BaseAddress)+info.RegionSize;if(end<=start+done)return false;
        done+=std::min(bytes-done,static_cast<size_t>(end-(start+done)));
    }return true;
}
bool Finite(const Vector& value){return std::isfinite(value.x)&&std::isfinite(value.y)&&std::isfinite(value.z)
    &&std::fabs(value.x)<1e8f&&std::fabs(value.y)<1e8f&&std::fabs(value.z)<1e8f;}
bool Bits(const Vector& a,const Vector& b){return !std::memcmp(&a,&b,sizeof(Vector));}
bool Copy(const Vector* input,Vector& output){if(!Readable(input,sizeof(Vector)))return false;std::memcpy(&output,input,sizeof(output));return Finite(output);}
bool Field(void* camera,size_t offset,Vector& value){return Copy(reinterpret_cast<const Vector*>(static_cast<unsigned char*>(camera)+offset),value);}
std::array<unsigned char,5> Call(unsigned char* address,const void* target){
    std::array<unsigned char,5> bytes{0xe8,0,0,0,0};const auto displacement=static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(target)-reinterpret_cast<std::uintptr_t>(address)-5);
    std::memcpy(bytes.data()+1,&displacement,4);return bytes;
}
std::uint64_t Fnv(const unsigned char* bytes,size_t count){std::uint64_t value=0xcbf29ce484222325;
    for(size_t i=0;i<count;++i)value=(value^bytes[i])*0x100000001b3;return value;}
bool Code(DWORD rva,size_t bytes,std::uint64_t expected,std::initializer_list<size_t> relocations){
    if(rva>ImageBytes||bytes>ImageBytes-rva||bytes>480)return false;
    auto* source=reinterpret_cast<const unsigned char*>(current.base+rva);if(!Readable(source,bytes))return false;
    std::array<unsigned char,480> copy{};std::memcpy(copy.data(),source,bytes);
    for(const auto* site:{&current.position,&current.look})if(reinterpret_cast<std::uintptr_t>(site->address)>=reinterpret_cast<std::uintptr_t>(source)
        &&reinterpret_cast<std::uintptr_t>(site->address)+5<=reinterpret_cast<std::uintptr_t>(source)+bytes){
        if(std::memcmp(site->address,site->before.data(),5)&&std::memcmp(site->address,site->after.data(),5))return false;
        const auto offset=reinterpret_cast<std::uintptr_t>(site->address)-reinterpret_cast<std::uintptr_t>(source);
        std::memcpy(copy.data()+offset,site->before.data(),5);
    }
    for(size_t offset:relocations){if(offset+4>bytes)return false;DWORD value=0;std::memcpy(&value,copy.data()+offset,4);
        value=value-static_cast<DWORD>(current.base)+0x400000;std::memcpy(copy.data()+offset,&value,4);}
    return Fnv(copy.data(),bytes)==expected;
}
bool Sources(bool registrations){
    if(current.stats.installed&&(!Readable(current.position.address,5)||!Readable(current.look.address,5)
        ||std::memcmp(current.position.address,current.position.after.data(),5)||std::memcmp(current.look.address,current.look.after.data(),5)))return false;
    if(current.fixture)return current.fixture_available;
    if(!Code(0x45e4e0,135,0x598f01d968faf174,{4,29})||!Code(0x45e800,135,0x763353ce5c6887e6,{4,29})
        ||!Code(0x1e0f20,92,0xf160398b16bc2fe4,{11})||!Code(0x1e1010,480,0xa6554d51aa93d4f8,{166,369})
        ||!Code(0x4a24a0,390,0xf12021ad1616e7de,{67,215})||!Code(0xc7030,54,0x786d7339bfb22efc,{}))return false;
    if(!registrations)return true;
    size_t index=0;constexpr const char* names[]={"SetCamPos","SetCamLookAt","GetCamTranslation","GetCamLookAt"};
    for(const auto& value:std::array<std::array<DWORD,3>,4>{{
        {{0xf8c29c,0xd50920,0x45e4d0}},{{0xf8c2fc,0xd5093c,0x45e7f0}},
        {{0xf8c2bc,0xd508f8,0x45e610}},{{0xf8c30c,0xd5092c,0x45e890}}}}){
        const auto* slot=reinterpret_cast<const DWORD*>(current.base+value[0]);
        if(!Readable(slot,8)||slot[0]!=current.base+value[1]||slot[1]!=current.base+value[2])return false;
        const size_t length=std::strlen(names[index])+1;const auto* name=reinterpret_cast<const char*>(current.base+value[1]);
        if(!Readable(name,length)||std::memcmp(name,names[index],length))return false;++index;
    }
    return Code(0x45e610,108,0xce89322e23903efd,{7})&&Code(0x45e890,108,0xae3dd7ab743366c7,{7});
}
void* Camera(){
    if(current.fixture)return current.fixture_camera;
    const auto* slot=reinterpret_cast<void* const*>(current.base+RootRva);if(!Readable(slot,4)||!Readable(*slot,0x20))return nullptr;
    const auto first=*reinterpret_cast<void**>(static_cast<unsigned char*>(*slot)+8);if(!Readable(first,0xdc))return nullptr;
    void* result=*reinterpret_cast<void**>(static_cast<unsigned char*>(first)+0xd8);return Readable(result,0x58)?result:nullptr;
}
bool Admitted(void* camera,const void* caller,const Site& site){
    return current.stats.installed&&caller==site.address+5&&current.stats.owner_thread==GetCurrentThreadId()
        &&current.stats.world_ready&&Sources(true)&&camera&&camera==Camera()&&Readable(camera,0x58);
}
bool Patch(Site& site,bool install){
    const auto& before=install?site.before:site.after;const auto& after=install?site.after:site.before;
    if(!site.address||!Readable(site.address,5))return false;
    if(!install&&!std::memcmp(site.address,site.before.data(),5))return true;
    if(std::memcmp(site.address,before.data(),5))return false;
    DWORD old=0,ignored=0;if(!VirtualProtect(site.address,5,PAGE_EXECUTE_READWRITE,&old))return false;
    std::memcpy(site.address,after.data(),5);const bool flush=FlushInstructionCache(GetCurrentProcess(),site.address,5)!=FALSE;
    const bool protected_again=VirtualProtect(site.address,5,old,&ignored)!=FALSE;
    if(flush&&protected_again&&!std::memcmp(site.address,after.data(),5))return true;
    // Roll back any partial transition. The module is already process-pinned,
    // so even a failed rollback leaves a valid passthrough target mapped.
    if(VirtualProtect(site.address,5,PAGE_EXECUTE_READWRITE,&ignored)){
        std::memcpy(site.address,before.data(),5);FlushInstructionCache(GetCurrentProcess(),site.address,5);
        VirtualProtect(site.address,5,old,&ignored);
    }
    return false;
}
bool Image(){
    wchar_t path[32768]{};const DWORD length=GetModuleFileNameW(nullptr,path,32768);if(!length||length>=32768)return false;
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    BCRYPT_ALG_HANDLE algorithm=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;bool valid=BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0;
    if(valid)valid=BCryptCreateHash(algorithm,&hash,nullptr,0,nullptr,0,0)>=0;
    std::array<unsigned char,65536> buffer{};DWORD count=0;
    while(valid){if(!ReadFile(file,buffer.data(),static_cast<DWORD>(buffer.size()),&count,nullptr)){valid=false;break;}if(!count)break;
        valid=BCryptHashData(hash,buffer.data(),count,0)>=0;}
    std::array<unsigned char,32> digest{};if(valid)valid=BCryptFinishHash(hash,digest.data(),32,0)>=0;
    if(hash)BCryptDestroyHash(hash);if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);
    for(size_t i=0;valid&&i<32;++i){auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
        valid=digest[i]==static_cast<unsigned char>((digit(ExeHash[2*i])<<4)|digit(ExeHash[2*i+1]));}
    if(valid)current.image_file=file;else CloseHandle(file);return valid;
}
void ConfigureSites(unsigned char* position,unsigned char* look,Setter pos_setter,Setter look_setter){
    current.position.address=position;current.position.original=pos_setter;current.position.before=Call(position,reinterpret_cast<void*>(pos_setter));current.position.after=Call(position,reinterpret_cast<void*>(Position));
    current.look.address=look;current.look.original=look_setter;current.look.before=Call(look,reinterpret_cast<void*>(look_setter));current.look.after=Call(look,reinterpret_cast<void*>(Look));
}
bool Install(){
    if(!Sources(false))return false;
    if(!Patch(current.position,true)||!Patch(current.look,true)){
        Patch(current.look,false);Patch(current.position,false);
        current.stats.installed=(!std::memcmp(current.position.address,current.position.after.data(),5)
            ||!std::memcmp(current.look.address,current.look.after.data(),5))?1u:0u;
        current.stats.last_failure=1;return false;
    }
    current.stats.initialized=current.stats.installed=current.stats.observe=1;return true;
}
void __fastcall Position(void* camera,void*,const Vector* vector){
    Callback callback;OriginalState original;
    if(inside){original.before();current.position.original(camera,vector);original.after();return;}
    Scope scope;TryLock lock;Ownership ownership(lock.owned);
    if(!lock.owned){original.before();current.position.original(camera,vector);original.after();return;}
    EpochCheck();
    current.stats.last_position_thread=GetCurrentThreadId();++current.stats.observed_position_calls;
    Vector position{};const bool admitted=Admitted(camera,_ReturnAddress(),current.position)&&Copy(vector,position);
    if(!admitted){current.have_position=false;
        if(current.stats.applied_pose)current.stats.pose_verified=0;
        if(current.stats.owner_thread&&current.stats.owner_thread!=GetCurrentThreadId())++current.stats.foreign_rejections;else ++current.stats.source_rejections;
        original.before();current.position.original(camera,vector);original.after();return;}
    ++current.stats.position_calls;
    current.valid_order=!current.have_position;current.have_position=false;
    if(current.stats.applied_pose)current.stats.pose_verified=0;
    original.before();current.position.original(camera,vector);original.after();
    Vector actual{};
    if(camera==Camera()&&Field(camera,0x28,actual)&&Bits(actual,position)){
        current.have_position=true;current.saved_position=position;current.saved_camera=camera;current.saved_frame=current.stats.completed_frame;
    }else{current.have_position=false;++current.stats.source_rejections;}
}
void __fastcall Look(void* camera,void*,const Vector* vector){
    Callback callback;OriginalState original;
    if(inside){original.before();current.look.original(camera,vector);original.after();return;}
    Scope scope;TryLock lock;Ownership ownership(lock.owned);
    if(!lock.owned){original.before();current.look.original(camera,vector);original.after();return;}
    EpochCheck();
    current.stats.last_look_thread=GetCurrentThreadId();++current.stats.observed_look_calls;
    Vector target{},position{};
    const bool admitted=Admitted(camera,_ReturnAddress(),current.look)&&Copy(vector,target);
    const bool paired=admitted&&current.have_position&&current.valid_order&&current.saved_camera==camera
        &&current.saved_frame==current.stats.completed_frame&&Field(camera,0x28,position)&&Bits(position,current.saved_position);
    const Vector source=current.saved_position;current.have_position=false;current.valid_order=true;
    bool transformed=false;Vector rotated{};
    if(paired){++current.stats.pairs;current.stats.original_position=source;current.stats.original_look=target;
        const double x=static_cast<double>(source.x)-target.x,y=static_cast<double>(source.y)-target.y;
        if(current.stats.enabled&&x*x+y*y>=1){constexpr double s=.7071067811865475244;
            rotated={static_cast<float>(target.x-s*x-s*y),static_cast<float>(target.y+s*x-s*y),source.z};
            if(Finite(rotated)){
                // Mark possible mutation BEFORE either original setter: a
                // C++ exception cannot turn a dirty pose into a clean claim.
                current.stats.applied_pose=1;current.stats.pose_verified=0;
                original.before();current.position.original(camera,&rotated);transformed=true;
            }
        }
    }else if(admitted)++current.stats.order_rejections;
    else if(current.stats.owner_thread&&current.stats.owner_thread!=GetCurrentThreadId())++current.stats.foreign_rejections;else ++current.stats.source_rejections;
    if(!paired&&current.stats.applied_pose)current.stats.pose_verified=0;
    original.before();current.look.original(camera,vector);original.after();
    Vector actual{},look{};
    if(paired&&camera==Camera()&&Field(camera,0x28,actual)&&Field(camera,0x34,look)&&Bits(look,target)&&Bits(actual,transformed?rotated:source)){
        ++current.stats.look_calls;current.stats.actual_position=actual;current.stats.actual_look=look;current.stats.pose_verified=1;
        if(transformed){current.stats.applied_pose=1;++current.stats.applications;current.stats.last_applied_frame=current.stats.completed_frame+1;}
        else{if(current.stats.applied_pose)++current.stats.restorations;current.stats.applied_pose=0;current.stats.last_restored_frame=current.stats.completed_frame+1;}
    }else if(transformed){current.stats.enabled=0;current.stats.last_failure=3;}
}
}

bool Initialize(bool observe) noexcept{
    Guard guard;try{Lock lock;if(!observe||current.stats.initialized||current.stats.installed)return false;
        current.base=reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        if(!Image())return false;
        ConfigureSites(reinterpret_cast<unsigned char*>(current.base+0x45e55a),reinterpret_cast<unsigned char*>(current.base+0x45e87a),
            reinterpret_cast<Setter>(current.base+0x1e0f20),reinterpret_cast<Setter>(current.base+0x1e1010));
        HMODULE pinned=nullptr;
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(Initialize),&pinned)||!pinned){
            CloseHandle(current.image_file);current.image_file=INVALID_HANDLE_VALUE;return false;}
        InterlockedExchange(&stop_requested,0);InterlockedExchange(&stop_blocked,0);InterlockedExchange(&invalid_epoch,0);
        if(!Install()){CloseHandle(current.image_file);current.image_file=INVALID_HANDLE_VALUE;return false;}
        return true;
    }catch(...){return false;}
}
bool Request(const Config* config) noexcept{
    Guard guard;if(inside)return false;try{TryLock lock;if(!lock.owned||!current.stats.initialized||!current.stats.installed||!current.stats.observe||!config||config->size!=sizeof(Config)||config->version!=1
        ||config->enabled>1||config->max_frames<1||config->max_frames>600)return false;
        if(config->enabled&&InterlockedCompareExchange(&stop_requested,0,0)){
            if(current.stats.applied_pose)return false;
            InterlockedExchange(&stop_requested,0);InterlockedExchange(&stop_blocked,0);
        }
        current.queued=*config;current.stats.requested=config->enabled;current.stats.pending=1;return true;
    }catch(...){return false;}
}
void FrameBoundary(DWORD owner,std::uint64_t frame,bool ready) noexcept{
    Guard guard;if(inside)return;try{TryLock lock;if(!lock.owned){InterlockedIncrement(&invalid_epoch);return;}if(!current.stats.installed)return;
        if(owner!=GetCurrentThreadId()||!owner||(current.stats.owner_thread&&owner!=current.stats.owner_thread)
            ||frame<current.stats.completed_frame){++current.stats.foreign_rejections;return;}
        current.stats.owner_thread=owner;current.stats.completed_frame=frame;current.stats.world_ready=ready?1u:0u;
        EpochCheck();
        current.have_position=false;current.valid_order=true;
        if(current.stats.pending){current.stats.pending=0;current.stats.enabled=current.queued.enabled;
            current.stats.expiry_frame=frame+current.queued.max_frames;}
        if(!ready||frame>=current.stats.expiry_frame)current.stats.enabled=0;
    }catch(...){current.stats.enabled=0;}
}
bool ReadStats(Stats* output) noexcept{Guard guard;try{
    if(!output||output->size!=sizeof(Stats)||output->version!=1)return false;
    const auto copy=[&]{*output=current.stats;output->shutdown_requested=static_cast<DWORD>(InterlockedCompareExchange(&stop_requested,0,0));
        output->shutdown_blocked=static_cast<DWORD>(InterlockedCompareExchange(&stop_blocked,0,0));
        if(output->shutdown_requested)output->enabled=output->requested=output->pending=0;};
    if(owns_state){copy();return true;}
    TryLock lock;if(!lock.owned)return false;copy();return true;
}catch(...){return false;}}
bool Shutdown() noexcept{
    Guard guard;InterlockedExchange(&stop_requested,1);InterlockedExchange(&stop_blocked,1);
    if(inside)return false;try{TryLock lock;if(!lock.owned)return false;EpochCheck();
        if(!current.stats.installed){
            if(!current.position.address&&!current.look.address){InterlockedExchange(&stop_blocked,0);return true;}
            const bool clean=Readable(current.position.address,5)&&Readable(current.look.address,5)
                &&!std::memcmp(current.position.address,current.position.before.data(),5)&&!std::memcmp(current.look.address,current.look.before.data(),5);
            if(clean)InterlockedExchange(&stop_blocked,0);return clean;
        }
        if(callbacks||current.stats.applied_pose||(current.stats.owner_thread&&current.stats.owner_thread!=GetCurrentThreadId()))return false;
        if(!Patch(current.look,false))return false;if(!Patch(current.position,false)){Patch(current.look,true);return false;}
        if(current.image_file!=INVALID_HANDLE_VALUE){CloseHandle(current.image_file);current.image_file=INVALID_HANDLE_VALUE;}
        current.stats.installed=current.stats.initialized=current.stats.enabled=current.stats.requested=0;InterlockedExchange(&stop_blocked,0);return true;
    }catch(...){return false;}
}
#ifdef S7_CAMERA_ORBIT_FIXTURE
bool FixtureInitialize(const FixtureBindings& bindings) noexcept{
    Guard guard;try{Lock lock;if(current.stats.installed||!bindings.camera||!bindings.position||!bindings.look||!bindings.position_call||!bindings.look_call)return false;
        current=State{};InterlockedExchange(&stop_requested,0);InterlockedExchange(&stop_blocked,0);InterlockedExchange(&invalid_epoch,0);
        current.fixture=true;current.fixture_camera=bindings.camera;
        ConfigureSites(bindings.position_call,bindings.look_call,bindings.position,bindings.look);return Install();
    }catch(...){return false;}
}
bool FixtureSourceAvailable(bool available) noexcept{Guard guard;Lock lock;if(!current.fixture)return false;current.fixture_available=available;return true;}
#endif
}
