#include "on12_reconstruction_depth_pass.h"
#include "on12_reconstruction_depth_cases.h"
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <cstdio>
#include <limits>
#include <cstring>
using namespace On12Graphics::Reconstruction;
using Microsoft::WRL::ComPtr;
namespace {
unsigned checks=0;bool Check(bool okay,unsigned line){++checks;if(!okay)std::fprintf(stderr,"reconstruction depth CPU check failed at %u\n",line);return okay;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
bool Write(const wchar_t* path,ID3DBlob* bytes){FILE* file=nullptr;if(_wfopen_s(&file,path,L"wb")||!file)return false;
    const bool okay=std::fwrite(bytes->GetBufferPointer(),1,bytes->GetBufferSize(),file)==bytes->GetBufferSize();std::fclose(file);return okay;}
}
int wmain(){
    for(bool reversed:{false,true})for(bool infinite:{false,true})for(double near_z:{.1,100.})for(double yaw:{0.,.6}){
        const auto m=DepthFixture::Camera(near_z,near_z*10000,reversed,infinite,yaw,.003,near_z*30);DepthProjection projection;
        REQUIRE(BuildDepth(m,static_cast<float>(near_z*20000),1280,720,projection));const auto& p=projection.parameters;
        REQUIRE(p.flags==static_cast<unsigned>((reversed?Reversed:0)|(infinite?Infinite:0))&&ValidDepth(p));
        REQUIRE(std::fabs(projection.near_plane-near_z)<near_z*.001);
        if(!infinite)REQUIRE(std::fabs(projection.far_plane-near_z*10000)<near_z*30);
        for(unsigned n=0;n<100;++n){const double z=near_z*(1.01+n*70);std::array<float,4> world{};REQUIRE(DepthFixture::World(m,z*.13,z*-.21,z,world));
            const auto clip=DepthFixture::Clip(m,world);float converted=0;REQUIRE(DeviceDepth(static_cast<float>(clip[3]/p.scale),p,converted));
            REQUIRE(std::fabs(converted-clip[2]/clip[3])<2e-5);}
        for(float bad:{0.f,1.f,-.5f,2.f,(std::numeric_limits<float>::infinity)(),(std::numeric_limits<float>::quiet_NaN)()}){float depth=-1;REQUIRE(!DeviceDepth(bad,p,depth)&&depth==p.clear);}
        auto bad=p;bad.flags=4;REQUIRE(!ValidDepth(bad));bad=p;bad.clear=1-p.clear;REQUIRE(!ValidDepth(bad));bad=p;bad.reserved=1;REQUIRE(!ValidDepth(bad));
    }
    auto m=DepthFixture::Camera(.1,1000,false,false,0,0,0);DepthProjection p;
    auto bad=m;bad[2]=.01f;REQUIRE(!BuildDepth(bad,1000,64,64,p));bad=m;bad[11]=0;REQUIRE(!BuildDepth(bad,1000,64,64,p));
    bad=m;for(auto& value:bad)value*=2;REQUIRE(!BuildDepth(bad,1000,64,64,p));
    REQUIRE(!BuildDepth(m,0,64,64,p)&&!BuildDepth(m,1000,0,64,p));
    for(unsigned i=0;i<4;++i){const wchar_t* file=i<2?L"on12_reconstruction_depth.hlsl":L"on12_reconstruction_depth_reference.hlsl";
        const wchar_t* outputs[]{L"depth-vs.bin",L"depth-ps.bin",L"reference-vs.bin",L"reference-ps.bin"};ComPtr<ID3DBlob> code,error;
        const auto hr=D3DCompileFromFile(file,nullptr,nullptr,i%2?"PS":"VS",i%2?"ps_5_0":"vs_5_0",D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error);
        if(FAILED(hr)&&error)std::fprintf(stderr,"%s",static_cast<const char*>(error->GetBufferPointer()));REQUIRE(SUCCEEDED(hr)&&Write(outputs[i],code.Get()));
        if(i==2){ComPtr<ID3D11ShaderReflection> reflection;REQUIRE(SUCCEEDED(D3DReflect(code->GetBufferPointer(),code->GetBufferSize(),IID_PPV_ARGS(&reflection))));
            ComPtr<ID3DBlob> disassembly;REQUIRE(SUCCEEDED(D3DDisassemble(code->GetBufferPointer(),code->GetBufferSize(),0,nullptr,&disassembly))&&Write(L"reference-vs-disassembly.private.txt",disassembly.Get()));
            REQUIRE(!std::strstr(static_cast<const char*>(disassembly->GetBufferPointer()),"dynamicIndexed"));
            auto* buffer=reflection->GetConstantBufferByName("Reference");D3D11_SHADER_VARIABLE_DESC variable{};
            REQUIRE(SUCCEEDED(buffer->GetVariableByName("World")->GetDesc(&variable))&&variable.StartOffset==64&&variable.Size==48);
            REQUIRE(SUCCEEDED(buffer->GetVariableByName("DepthScale")->GetDesc(&variable))&&variable.StartOffset==112);}}
    DepthPass pass;REQUIRE(pass.Initialize(nullptr,nullptr,0,nullptr,0)==E_INVALIDARG);
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"gpu_device_created\":false,\"device_depth_mapping\":true,\"oblique_orthographic_scaled_rejected\":true}\n",checks);return 0;
}
