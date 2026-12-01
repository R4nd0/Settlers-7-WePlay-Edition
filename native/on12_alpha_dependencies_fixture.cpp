#include "on12_alpha_dependencies.h"
#include <cstdio>
#include <fstream>
namespace {
std::vector<unsigned char> File(const char* path){std::ifstream stream(path,std::ios::binary);return std::vector<unsigned char>((std::istreambuf_iterator<char>(stream)),{});}
}
int main(int argc,char** argv){
    if(argc!=3)return 2;const auto code=File(argv[1]),reference=File(argv[2]);if(code.empty()||reference.size()!=60)return 2;
    On12Graphics::AlphaDependencies dependencies;const bool ready=On12Graphics::BuildAlphaDependencies(code.data(),code.size(),dependencies);
    std::array<DWORD,15> actual{};actual[0]=ready?1u:0u;
    if(ready){for(UINT n=0;n<256;++n)if(dependencies.material.floats[n])actual[1+n/32]|=1u<<(n%32);
        for(UINT n=0;n<16;++n){if(dependencies.material.integers[n])actual[9]|=1u<<n;if(dependencies.material.booleans[n])actual[10]|=1u<<n;}
        actual[11]=dependencies.material.samplers;actual[12]=dependencies.source_zero_rgb?1u:0u;actual[13]=dependencies.source_zero_samples;actual[14]=dependencies.binary_alpha?1u:0u;}
    if(std::memcmp(actual.data(),reference.data(),60)){
        std::fprintf(stderr,"alpha dependency oracle mismatch ready=%u samplers=%u source0_rgb=%u samples=%u\n",actual[0],actual[11],actual[12],actual[13]);return 20;}
    std::printf("{\"passed\":true,\"cpu_only\":true,\"coverage_ready\":%s,\"sampler_mask\":%u,\"source_zero_rgb\":%s,\"source_zero_samples\":%u}\n",ready?"true":"false",actual[11],actual[12]?"true":"false",actual[13]);return 0;
}
