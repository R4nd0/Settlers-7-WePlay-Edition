#include "on12_pose_bindings.h"
#include <cstdio>
#include <limits>
#include <fstream>
using namespace On12Graphics;
namespace {
unsigned checks=0;
bool Check(bool value,unsigned line){++checks;if(!value)std::fprintf(stderr,"compiled pose binding check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
bool Same(const ShaderPose& a,const ShaderPose& b){return !std::memcmp(a.floats.data(),b.floats.data(),sizeof(a.floats))&&!std::memcmp(a.integers.data(),b.integers.data(),sizeof(a.integers))&&a.booleans==b.booleans;}
}
int main(int argc,char** argv){
    if(argc==2){std::ifstream file(argv[1],std::ios::binary);std::vector<char> bytes((std::istreambuf_iterator<char>(file)),{});
        REQUIRE(!bytes.empty()&&bytes.size()%4==0);std::vector<DWORD> code(bytes.size()/4),converted;std::memcpy(code.data(),bytes.data(),bytes.size());
        PreviousPoseConstants compiler;REQUIRE(!compiler.Build(code,converted)&&converted.empty());
        code.insert(code.begin()+1,{0x0003fffeu,0x43503753u,1,1});const bool ready=compiler.Build(code,converted);
        if(ready){REQUIRE(!converted.empty()&&!compiler.Bindings().empty());std::array<bool,256> used{};
            for(const auto& binding:compiler.Bindings()){REQUIRE(binding.texel<288&&binding.constant<256&&!used[binding.constant]);used[binding.constant]=true;}
            // A malformed opt-in can never activate an optimized shader.
            auto invalid=code;invalid[3]=2;std::vector<DWORD> rejected;PreviousPoseConstants bad;REQUIRE(!bad.Build(invalid,rejected)&&rejected.empty());}
        std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"direct_constants\":%s,\"bindings\":%zu}\n",checks,ready?"true":"false",ready?compiler.Bindings().size():0);return 0;}
    REQUIRE(argc==1);
    std::uint32_t seed=192837465;const auto next=[&](){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;};
    for(unsigned iteration=0;iteration<16384;++iteration){
        PoseBindings bindings;for(auto& b:bindings.floats)b=(next()%3)!=0;for(auto& b:bindings.integers)b=(next()&1)!=0;for(auto& b:bindings.booleans)b=(next()&1)!=0;
        // Include full, sparse and empty declarations; every projection row is
        // independently missing in part of the corpus.
        if(iteration%4==0)bindings.floats.fill(true);if(iteration%4==1)bindings.floats.fill(false);
        ShaderPose logical,physical;for(auto& f:logical.floats){const auto bits=next();std::memcpy(&f,&bits,4);}for(auto& i:logical.integers)i=static_cast<int>(next());for(auto& b:logical.booleans)b=static_cast<int>(next()%3)-1;
        physical=logical;CompiledPoseBindings compiled(bindings);
        REQUIRE(Same(bindings.Canonical(logical),compiled.Canonical(logical)));
        for(UINT projection:{0u,12u,64u,63u})for(float jitter:{0.f,-.375f,.3125f}){
            physical=logical;
            if(projection&&projection<253)for(UINT r=projection;r<projection+4;++r){if(jitter)physical.floats[r*4]+=2*jitter/1920.f*physical.floats[r*4+3];if(jitter)physical.floats[r*4+1]-=2*jitter/1080.f*physical.floats[r*4+3];}
            REQUIRE(bindings.Matches(logical,physical,projection,jitter,jitter,1920,1080)==compiled.Matches(logical,physical,projection,jitter,jitter,1920,1080));
            const auto component=next()%1024,bits=next();std::memcpy(&physical.floats[component],&bits,4);physical.integers[next()%64]^=1;physical.booleans[next()%16]^=1;
            REQUIRE(bindings.Matches(logical,physical,projection,jitter,jitter,1920,1080)==compiled.Matches(logical,physical,projection,jitter,jitter,1920,1080));
        }
        REQUIRE(bindings.Matches(logical,physical,12,0,0,0,1080)==compiled.Matches(logical,physical,12,0,0,0,1080));
    }
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"gpu_created\":false,\"legacy_canonical_and_match_oracle\":true,\"random_ieee_poses\":16384}\n",checks);return 0;
}
