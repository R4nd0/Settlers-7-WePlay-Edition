#include "on12_reconstruction_resolve.h"
#include <d3dcompiler.h>
#include <cstdio>
using Microsoft::WRL::ComPtr;using namespace On12Graphics::Reconstruction;
namespace{unsigned checks=0;bool Check(bool okay,unsigned line){++checks;if(!okay)std::fprintf(stderr,"resolve CPU check failed at %u\n",line);return okay;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
bool Write(const wchar_t* path,ID3DBlob* bytes){FILE* file=nullptr;if(_wfopen_s(&file,path,L"wb")||!file)return false;const bool okay=std::fwrite(bytes->GetBufferPointer(),1,bytes->GetBufferSize(),file)==bytes->GetBufferSize();std::fclose(file);return okay;}
}
int main(){
    REQUIRE(ValidResolveExtent({1280,720,1920,1080})&&ValidResolveExtent({17,11,34,22})&&ValidResolveExtent({16,16,16,16}));
    REQUIRE(!ValidResolveExtent({0,16,16,16})&&!ValidResolveExtent({16,16,32,31})&&!ValidResolveExtent({16,16,8,8})&&!ValidResolveExtent({16384,16384,32768,32768}));
    for(unsigned n=0;n<5;++n){const wchar_t* source=n<3?L"on12_reconstruction_resolve.hlsl":L"on12_spatial_pass.hlsl";
        const char* entries[]{"VS","PreparePS","ComposePS","VS","PS"};const wchar_t* outputs[]{L"resolve-vs.bin",L"prepare-ps.bin",L"compose-ps.bin",L"spatial-vs.bin",L"spatial-ps.bin"};
        const D3D_SHADER_MACRO macros[]{{"PREPARE","1"},{nullptr,nullptr}};ComPtr<ID3DBlob> code,error;
        const bool vertex=n==0||n==3;const auto hr=D3DCompileFromFile(source,n==1?macros:nullptr,nullptr,entries[n],vertex?"vs_5_0":"ps_5_0",
            D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error);
        if(FAILED(hr)&&error)std::fprintf(stderr,"%s",static_cast<const char*>(error->GetBufferPointer()));REQUIRE(SUCCEEDED(hr)&&Write(outputs[n],code.Get()));}
    ResolvePasses passes;REQUIRE(passes.Initialize(nullptr,DXGI_FORMAT_R8G8B8A8_UNORM,nullptr,0,nullptr,0,nullptr,0)==E_INVALIDARG);
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"gpu_created\":false,\"shaders_prepared\":5}\n",checks);return 0;
}
