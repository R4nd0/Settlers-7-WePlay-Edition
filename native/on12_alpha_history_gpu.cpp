// Authored textures only. Does not establish native snapshot lifetime/identity.
#include "water_on12_identity.h"
#include <d3d9.h>
#include <d3d9on12.h>
#include <wrl/client.h>
#include <vector>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstring>
using Microsoft::WRL::ComPtr;
namespace {
unsigned checks=0;bool Check(bool value,unsigned line){++checks;if(!value)std::fprintf(stderr,"alpha history GPU check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM a,LPARAM b){return DefWindowProcW(w,m,a,b);}
std::vector<DWORD> Program(const wchar_t* name){FILE* file=nullptr;if(_wfopen_s(&file,name,L"rb")||!file)return{};
    std::fseek(file,0,SEEK_END);const long size=std::ftell(file);std::rewind(file);std::vector<DWORD> result;
    if(size>=12&&size<=65536&&size%4==0){result.resize(size/4);if(std::fread(result.data(),1,size,file)!=static_cast<size_t>(size))result.clear();}std::fclose(file);return result;}
template<class T> bool Read(IDirect3DDevice9* d,IDirect3DSurface9* source,D3DFORMAT format,std::vector<T>& result){
    ComPtr<IDirect3DSurface9> copy;if(FAILED(d->CreateOffscreenPlainSurface(64,64,format,D3DPOOL_SYSTEMMEM,&copy,nullptr))||FAILED(d->GetRenderTargetData(source,copy.Get())))return false;
    D3DLOCKED_RECT lock{};if(FAILED(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY)))return false;result.resize(4096);
    for(UINT y=0;y<64;++y)std::memcpy(result.data()+y*64,static_cast<const BYTE*>(lock.pBits)+y*lock.Pitch,64*sizeof(T));return SUCCEEDED(copy->UnlockRect());}
bool Fill(IDirect3DTexture9* texture,bool current,bool changed){
    for(UINT level=0;level<texture->GetLevelCount();++level){D3DSURFACE_DESC desc{};D3DLOCKED_RECT lock{};
        if(FAILED(texture->GetLevelDesc(level,&desc))||FAILED(texture->LockRect(level,&lock,nullptr,0)))return false;
        for(UINT y=0;y<desc.Height;++y)for(UINT x=0;x<desc.Width;++x){const unsigned alpha[]{0,64,128,255};
            unsigned a=alpha[((x*8/desc.Width)+(y*8/desc.Height))%4];
            if(current&&changed&&x>=desc.Width/4&&x<desc.Width/2&&y>=desc.Height/4&&y<desc.Height/2)a=255;
            reinterpret_cast<DWORD*>(static_cast<BYTE*>(lock.pBits)+y*lock.Pitch)[x]=(a<<24)|(current?0x0015c0e0:0x00e03510);}
        if(FAILED(texture->UnlockRect(level)))return false;
    }return true;
}
using V4=std::array<float,4>;
}
int wmain(int argc,wchar_t** argv){
    if(argc!=2||wcslen(argv[1])!=64)return 1;std::string expected;
    for(UINT n=0;n<64;++n){const auto c=argv[1][n];if(!((c>=L'0'&&c<=L'9')||(c>=L'a'&&c<=L'f')))return 1;expected+=static_cast<char>(c);}
    WNDCLASSW wc{};wc.lpfnWndProc=Proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"WePlayAlphaHistory";REQUIRE(RegisterClassW(&wc));
    HWND window=CreateWindowW(wc.lpszClassName,L"Alpha history fixture",WS_OVERLAPPEDWINDOW,0,0,96,96,nullptr,nullptr,wc.hInstance,nullptr);REQUIRE(window);
    HMODULE module=LoadLibraryW(L"d3d9.dll");REQUIRE(module);using Create=IDirect3D9*(WINAPI*)(UINT);const auto create=reinterpret_cast<Create>(GetProcAddress(module,"Direct3DCreate9"));REQUIRE(create);
    ComPtr<IDirect3D9> api;api.Attach(create(D3D_SDK_VERSION));REQUIRE(api);D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.hDeviceWindow=window;
    pp.BackBufferWidth=pp.BackBufferHeight=64;pp.BackBufferFormat=D3DFMT_A8R8G8B8;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
    ComPtr<IDirect3DDevice9> wrapper,device;REQUIRE(SUCCEEDED(api->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_FPU_PRESERVE,&pp,&wrapper)));
    REQUIRE(WaterOn12Identity::Module(GetModuleHandleW(L"dxwrapper.dll"),WaterOn12Identity::Wrapper)&&WaterOn12Identity::Module(GetModuleHandleW(L"d3d9on12.dll"),expected.c_str()));
    ComPtr<IDirect3DDevice9On12> bridge;REQUIRE(SUCCEEDED(wrapper.As(&bridge))&&SUCCEEDED(bridge.As(&device)));
    const auto vs_code=Program(L"current.vs.bin");ComPtr<IDirect3DVertexShader9> vs;REQUIRE(!vs_code.empty()&&SUCCEEDED(device->CreateVertexShader(vs_code.data(),&vs)));
    const D3DVERTEXELEMENT9 elements[]{{0,0,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},{0,16,D3DDECLTYPE_FLOAT2,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> layout;REQUIRE(SUCCEEDED(device->CreateVertexDeclaration(elements,&layout))&&SUCCEEDED(device->SetVertexDeclaration(layout.Get()))&&SUCCEEDED(device->SetVertexShader(vs.Get())));
    struct Vertex{float x,y,z,w,u,v;};const Vertex quad[]{{-1,1,.5f,1,0,0},{1,1,.5f,1,1,0},{-1,-1,.5f,1,0,1},{1,1,.5f,1,1,0},{1,-1,.5f,1,1,1},{-1,-1,.5f,1,0,1}};
    ComPtr<IDirect3DTexture9> current,previous;REQUIRE(SUCCEEDED(device->CreateTexture(64,64,7,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&current,nullptr))
        &&SUCCEEDED(device->CreateTexture(64,64,7,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&previous,nullptr)));
    ComPtr<IDirect3DSurface9> color,motion,reference;REQUIRE(SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&color,nullptr))
        &&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A32B32G32R32F,D3DMULTISAMPLE_NONE,0,FALSE,&motion,nullptr))
        &&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A32B32G32R32F,D3DMULTISAMPLE_NONE,0,FALSE,&reference,nullptr)));
    REQUIRE(SUCCEEDED(device->SetDepthStencilSurface(nullptr))&&SUCCEEDED(device->SetRenderState(D3DRS_ZENABLE,FALSE))&&SUCCEEDED(device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE))
        &&SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE))&&SUCCEEDED(device->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE)));
    D3DVIEWPORT9 viewport{0,0,64,64,0,1};REQUIRE(SUCCEEDED(device->SetViewport(&viewport)));
    unsigned cases=0,valid_pixels=0,changed_pixels=0;float maximum_error=0;
    for(const wchar_t* precision:{L"float",L"half"}){
        const auto name=[&](const wchar_t* prefix,const wchar_t* suffix){return std::wstring(prefix)+L"-"+precision+suffix;};
        const auto original_code=Program(name(L"original",L".ps.bin").c_str()),guarded_code=Program(name(L"guarded",L".ps.bin").c_str()),reference_code=Program(name(L"reference",L".ps.bin").c_str());
        std::array<ComPtr<IDirect3DPixelShader9>,3> pixels;
        REQUIRE(!original_code.empty()&&!guarded_code.empty()&&!reference_code.empty());
        const std::array<const std::vector<DWORD>*,3> programs{{&original_code,&guarded_code,&reference_code}};
        for(UINT n=0;n<3;++n){const auto created=device->CreatePixelShader(programs[n]->data(),&pixels[n]);
            if(FAILED(created))std::fprintf(stderr,"alpha shader creation failed variant=%ls stage=%u hr=%08lx\n",precision,n,created);REQUIRE(SUCCEEDED(created));}
        const auto binding=Program(name(L"layout",L".bin").c_str());REQUIRE(binding.size()==3&&binding[0]==1&&binding[1]<224&&binding[2]<224);
        const auto draw=[&](IDirect3DSurface9* target,IDirect3DSurface9* extra,IDirect3DPixelShader9* shader){
            if(FAILED(device->SetRenderTarget(1,nullptr))||FAILED(device->SetRenderTarget(0,target))||FAILED(device->SetRenderTarget(1,extra))
                ||FAILED(device->SetPixelShader(shader))||FAILED(device->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0))||FAILED(device->BeginScene()))return false;
            const auto rendered=device->DrawPrimitiveUP(D3DPT_TRIANGLELIST,2,quad,sizeof(Vertex));const auto ended=device->EndScene();return SUCCEEDED(rendered)&&SUCCEEDED(ended);};
        for(bool linear:{false,true})for(bool mips:{false,true})for(DWORD address:{DWORD(D3DTADDRESS_CLAMP),DWORD(D3DTADDRESS_WRAP)})for(unsigned mode=0;mode<5;++mode){
            REQUIRE(Fill(current.Get(),true,mode==1)&&Fill(previous.Get(),false,false));
            for(UINT sampler:{0u,15u}){
                REQUIRE(SUCCEEDED(device->SetTexture(sampler,sampler==0?current.Get():((mode==2||mode==3)?nullptr:previous.Get()))));
                for(auto filter:{D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER})REQUIRE(SUCCEEDED(device->SetSamplerState(sampler,filter,linear?D3DTEXF_LINEAR:D3DTEXF_POINT)));
                const float bias=mips?2.25f:0;DWORD bias_bits=0;std::memcpy(&bias_bits,&bias,4);
                REQUIRE(SUCCEEDED(device->SetSamplerState(sampler,D3DSAMP_MIPFILTER,mips?D3DTEXF_LINEAR:D3DTEXF_NONE))
                    &&SUCCEEDED(device->SetSamplerState(sampler,D3DSAMP_MIPMAPLODBIAS,bias_bits))&&SUCCEEDED(device->SetSamplerState(sampler,D3DSAMP_ADDRESSU,address))
                    &&SUCCEEDED(device->SetSamplerState(sampler,D3DSAMP_ADDRESSV,address))&&SUCCEEDED(device->SetSamplerState(sampler,D3DSAMP_SRGBTEXTURE,TRUE)));
            }
            const float material[]{mode==3?0.f:mode==4?.5f:1.f,0,0,0},confidence[]{mode==2?0.f:1.f,material[0],0,0},raster[]{32,-32,0,0};
            REQUIRE(SUCCEEDED(device->SetPixelShaderConstantF(binding[1],raster,1))&&SUCCEEDED(device->SetPixelShaderConstantF(binding[2],confidence,1))
                &&SUCCEEDED(device->SetPixelShaderConstantF(37,confidence,1))&&SUCCEEDED(device->SetPixelShaderConstantF(38,material,1)));
            std::vector<DWORD> original_color,guarded_color;std::vector<V4> actual,expected_pixels;
            REQUIRE(draw(color.Get(),nullptr,pixels[0].Get())&&Read(device.Get(),color.Get(),D3DFMT_A8R8G8B8,original_color));
            REQUIRE(draw(color.Get(),motion.Get(),pixels[1].Get())&&Read(device.Get(),color.Get(),D3DFMT_A8R8G8B8,guarded_color)&&original_color==guarded_color);
            REQUIRE(Read(device.Get(),motion.Get(),D3DFMT_A32B32G32R32F,actual)&&draw(reference.Get(),nullptr,pixels[2].Get())&&Read(device.Get(),reference.Get(),D3DFMT_A32B32G32R32F,expected_pixels));
            unsigned valid=0,changed=0,visible=0;
            for(size_t n=0;n<4096;++n){for(UINT component=0;component<4;++component){const float error=std::fabs(actual[n][component]-expected_pixels[n][component]);maximum_error=(std::max)(maximum_error,error);
                    if(!std::isfinite(actual[n][component])||error>.0002f){std::fprintf(stderr,"alpha mismatch mode=%u linear=%u mips=%u pixel=%zu component=%u actual=%.9g expected=%.9g\n",mode,linear?1:0,mips?1:0,n,component,actual[n][component],expected_pixels[n][component]);return 21;}}
                if(original_color[n])++visible;if(expected_pixels[n][3]>0)++valid;else if(original_color[n]&&mode==1)++changed;}
            REQUIRE(mode>=2?valid==0:valid>500);if(mode==0)REQUIRE(valid==visible);if(mode==1)REQUIRE(changed>10&&valid+changed==visible);
            valid_pixels+=valid;changed_pixels+=changed;++cases;
        }
    }
    REQUIRE(cases==80&&valid_pixels>10000&&changed_pixels>100);
    std::printf("{\"passed\":true,\"synthetic_only\":true,\"shader_only\":true,\"native_history_integrated\":false,\"snapshot_lifecycle_verified\":false,\"original_color_exact\":true,\"independent_confidence_matched\":true,\"material_qualifier_verified\":true,\"cases\":%u,\"checks\":%u,\"valid_pixels\":%u,\"changed_pixels\":%u,\"maximum_error\":%.9g}\n",cases,checks,valid_pixels,changed_pixels,maximum_error);
    device->SetTexture(0,nullptr);device->SetTexture(15,nullptr);device->SetRenderTarget(1,nullptr);device->SetPixelShader(nullptr);device->SetVertexShader(nullptr);DestroyWindow(window);return 0;
}
