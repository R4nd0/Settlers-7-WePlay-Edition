#include "pch.h"
#include "on12_water_compat.h"
#include "water_on12_identity.h"
#include <atomic>
#include <mutex>
#include <unordered_set>
#include <cstring>
namespace On12WaterCompat {
std::atomic<std::uint32_t> status{0},pairs{0},zeros{0},conversions{0},cameraLow{0},cameraHigh{0},cameraChanges{0},sequence{0};
std::atomic<std::uint32_t> gateSteps{0},zeroPrograms{0},plainPrograms{0};
std::atomic<std::uint32_t> psoCached{0},psoCreated{0},psoTrimmed{0},psoLimitSize{0},psoLimitAge{0},commandList{0};
std::atomic_flag cameraLock=ATOMIC_FLAG_INIT;
std::uint64_t lastCamera=0;
bool Eligible(){
    static const bool eligible=[](){
        const DWORD error=GetLastError();PROCESS_MITIGATION_CHILD_PROCESS_POLICY policy{};
        const bool image=WaterOn12Identity::Module(GetModuleHandleW(nullptr),WaterOn12Identity::Game);
        const bool queried=GetProcessMitigationPolicy(GetCurrentProcess(),ProcessChildProcessPolicy,&policy,sizeof(policy))!=FALSE;
        gateSteps.store((image?1u:0u)|(queried?2u:0u)|(policy.NoChildProcessCreation?4u:0u),std::memory_order_relaxed);
        const bool value=image&&queried&&policy.NoChildProcessCreation;
        SetLastError(error);if(value)status.fetch_or(1,std::memory_order_relaxed);return value;
    }();return eligible;
}
bool Matches(const void* data,std::size_t bytes,std::size_t expected,const char* pin){
    if(bytes!=expected||!Eligible())return false;std::string hash;
    return WaterOn12Identity::Hash(data,bytes,hash)&&hash==pin;
}
bool Vertex(const void* data,std::size_t bytes){
    const bool value=Matches(data,bytes,2592,"f190d66ee1ae43637341a76e5b644cc63bf3c2a5b5c94ea9286764e13f1c16c0")
        ||Matches(data,bytes,2044,"f4f7f42cc6d18d57c58d1d86dfecedf93a9e4204c7b90b11f7030127f1ffc391");
    if(value)status.fetch_or(4,std::memory_order_relaxed);return value;
}
// Vertex programs that contain POW get D3D9's zero-product rule (0 * inf = 0).
// Native D3D9 drivers render S7's zero-scattering water with it; the pinned
// River pair was only one of several water programs whose pow(0,negative)*0
// becomes NaN under D3D9On12's POW conversion (black lakes and rivers).
// Applying the rule to every vertex program cost noticeable FPS, so programs
// without POW keep the plain translation. Unparsable token streams (vs_1_x
// without instruction lengths, truncated code) conservatively get the rule.
// This is separate from the water identity above, which also excludes draws
// from motion vectors.
bool ContainsPow(const void* data,std::size_t bytes){
    const auto* token=static_cast<const std::uint32_t*>(data);const std::size_t count=bytes/4;
    if(!token||count<2)return true;
    const std::uint32_t version=token[0];if((version>>16)!=0xfffeu||((version>>8)&0xffu)<2)return true;
    for(std::size_t i=1;i<count;){
        const std::uint32_t value=token[i];const std::uint32_t opcode=value&0xffffu;
        if(value==0x0000ffffu)return false;
        if(opcode==0xfffeu){i+=1+((value>>16)&0x7fffu);continue;}
        if(opcode==0x20u)return true;
        i+=1+((value>>24)&0x0fu);
    }
    return true;
}
bool ZeroProducts(const void* data,std::size_t bytes){
    if(!Eligible())return false;const bool value=ContainsPow(data,bytes);
    if(value)zeroPrograms.fetch_add(1,std::memory_order_relaxed);else plainPrograms.fetch_add(1,std::memory_order_relaxed);
    return value;
}
bool Pixel(const void* data,std::size_t bytes){
    const bool value=Matches(data,bytes,3740,"dd65ba0b9d79c7c4d9ad9904404388230556b194eedb8cbdfbd4fa99f44eee5b")
        ||Matches(data,bytes,3068,"b3a2fd86f7a05faa87acfb21687e9e45db664371d5b94e4d6e8230b02079f06b");
    if(value)status.fetch_or(8,std::memory_order_relaxed);return value;
}
void PipelineStates(std::size_t cached,bool created,std::size_t trimmed){psoCached.store(static_cast<std::uint32_t>(cached),std::memory_order_relaxed);
    if(created)psoCreated.fetch_add(1,std::memory_order_relaxed);if(trimmed)psoTrimmed.fetch_add(static_cast<std::uint32_t>(trimmed),std::memory_order_relaxed);}
void PipelineLimits(std::uint32_t size,std::uint32_t age,std::uint64_t list){psoLimitSize.store(size,std::memory_order_relaxed);psoLimitAge.store(age,std::memory_order_relaxed);commandList.store(static_cast<std::uint32_t>(list),std::memory_order_relaxed);}
namespace {std::mutex keyLock;std::unordered_set<std::uintptr_t> keyVs,keyPs;std::unordered_set<std::uint64_t> keyBias,keyState;
std::uint64_t Fnv(const void* data,std::size_t bytes){std::uint64_t h=14695981039346656037ull;const auto* p=static_cast<const unsigned char*>(data);for(std::size_t i=0;i<bytes;++i){h^=p[i];h*=1099511628211ull;}return h;}}
void PipelineKey(const void* vs,const void* ps,int bias,float slope,const void* state,std::size_t bytes){
    std::uint32_t slopeBits=0;std::memcpy(&slopeBits,&slope,4);std::lock_guard<std::mutex> lock(keyLock);
    if(keyVs.size()<65536)keyVs.insert(reinterpret_cast<std::uintptr_t>(vs));if(keyPs.size()<65536)keyPs.insert(reinterpret_cast<std::uintptr_t>(ps));
    if(keyBias.size()<65536)keyBias.insert((static_cast<std::uint64_t>(static_cast<std::uint32_t>(bias))<<32)|slopeBits);if(keyState.size()<65536)keyState.insert(Fnv(state,bytes));}
std::uint32_t KeyCount(int which){std::lock_guard<std::mutex> lock(keyLock);return static_cast<std::uint32_t>(which==0?keyVs.size():which==1?keyPs.size():which==2?keyBias.size():keyState.size());}
void DeviceReady(){Eligible();status.fetch_or(2,std::memory_order_relaxed);}
void Converted(){conversions.fetch_add(1,std::memory_order_relaxed);}
void Observe(bool enabled,const std::uint32_t* scattering,const std::uint32_t* camera){
    if(!enabled)return;const auto count=pairs.fetch_add(1,std::memory_order_relaxed)+1;
    bool zero=true;for(unsigned i=0;i<32;++i)if(scattering[i]&0x7fffffffu)zero=false;
    if(zero)zeros.fetch_add(1,std::memory_order_relaxed);
    if(count%120||cameraLock.test_and_set(std::memory_order_acquire))return;
    std::uint64_t hash=14695981039346656037ull;const auto* bytes=reinterpret_cast<const unsigned char*>(camera);
    for(unsigned i=0;i<96;++i){hash^=bytes[i];hash*=1099511628211ull;}
    sequence.fetch_add(1,std::memory_order_acq_rel);
    if(lastCamera&&lastCamera!=hash)cameraChanges.fetch_add(1,std::memory_order_relaxed);lastCamera=hash;
    cameraLow.store(static_cast<std::uint32_t>(hash),std::memory_order_relaxed);cameraHigh.store(static_cast<std::uint32_t>(hash>>32),std::memory_order_relaxed);
    sequence.fetch_add(1,std::memory_order_release);cameraLock.clear(std::memory_order_release);
}
}
extern "C" DWORD WINAPI WePlayOn12WaterQuery(void* opaque){
    using namespace On12WaterCompat;switch(reinterpret_cast<std::uintptr_t>(opaque)){
    case 0:return status.load(std::memory_order_acquire);case 1:return pairs.load(std::memory_order_relaxed);
    case 2:return zeros.load(std::memory_order_relaxed);case 3:return cameraLow.load(std::memory_order_relaxed);
    case 4:return cameraHigh.load(std::memory_order_relaxed);case 5:return cameraChanges.load(std::memory_order_relaxed);
    case 6:return sequence.load(std::memory_order_acquire);case 7:return conversions.load(std::memory_order_relaxed);
    case 8:return gateSteps.load(std::memory_order_relaxed);
    case 9:return zeroPrograms.load(std::memory_order_relaxed);case 10:return plainPrograms.load(std::memory_order_relaxed);
    case 11:return psoCached.load(std::memory_order_relaxed);case 12:return psoCreated.load(std::memory_order_relaxed);case 13:return psoTrimmed.load(std::memory_order_relaxed);
    case 14:return psoLimitSize.load(std::memory_order_relaxed);case 15:return psoLimitAge.load(std::memory_order_relaxed);case 16:return commandList.load(std::memory_order_relaxed);
    case 17:return KeyCount(0);case 18:return KeyCount(1);case 19:return KeyCount(2);case 20:return KeyCount(3);
    default:return 0xffffffffu;}
}
