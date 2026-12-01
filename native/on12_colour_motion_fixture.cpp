#include "on12_colour_motion_policy.h"
#include <cstdio>
#include <fstream>
namespace {std::vector<DWORD> File(const char* path){std::ifstream stream(path,std::ios::binary);std::vector<char> raw((std::istreambuf_iterator<char>(stream)),{});if(raw.size()%4||raw.size()>65536)return{};std::vector<DWORD> code(raw.size()/4);std::memcpy(code.data(),raw.data(),raw.size());return code;}}
int main(int argc,char** argv){
    if(argc!=4)return 2;const auto source=File(argv[1]),reference=File(argv[2]),annotated=File(argv[3]);if(source.empty()||reference.empty()||annotated.empty())return 2;
    DWORD target=0;std::vector<DWORD> actual;On12Graphics::AlphaDependencies dependencies;
    if(!On12Graphics::BuildColourMotionProgram(source,1,target,actual)||target!=2||actual!=reference){std::fprintf(stderr,"colour program differs from independent preparer\n");return 20;}
    if(!On12Graphics::ColourAlphaHistoryPolicy(source,1,223,dependencies)||!dependencies.binary_alpha||dependencies.source_zero_rgb||dependencies.material.samplers!=5){std::fprintf(stderr,"colour alpha policy rejected\n");return 20;}
    auto invalid=source;invalid[invalid.size()-3]^=0x10000;On12Graphics::AlphaDependencies rejected;
    if(On12Graphics::ColourAlphaHistoryPolicy(invalid,1,223,rejected)){std::fprintf(stderr,"tampered guard accepted\n");return 20;}
    if(!On12Graphics::ColourMotionPolicy(annotated,1,222,223,target,dependencies)||target!=2){std::fprintf(stderr,"annotated colour policy rejected\n");return 20;}
    auto tampered=annotated;tampered[tampered.size()-2]^=1;
    if(On12Graphics::ColourMotionPolicy(tampered,1,222,223,target,rejected)||On12Graphics::ColourMotionPolicy(annotated,1,221,223,target,rejected)){
        std::fprintf(stderr,"altered output or parameter layout accepted\n");return 20;}
    std::printf("{\"passed\":true,\"cpu_only\":true,\"gpu_created\":false,\"composed_program_exact\":true,\"binary_alpha\":true,\"sampler_mask\":5,\"tampered_guard_rejected\":true}\n");return 0;
}
