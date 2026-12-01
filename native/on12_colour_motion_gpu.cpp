#include "on12_native_motion_client.h"
#include <d3d9on12.h>
#include <cstdio>
#include <cmath>
#include <fstream>
using Microsoft::WRL::ComPtr;
namespace {
unsigned checks=0;
bool Check(bool value,unsigned line){++checks;if(!value)std::fprintf(stderr,"colour GPU check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
using V4=std::array<float,4>;using Bank=std::array<V4,256>;
struct Vertex{float x,y,z,w,u,v;};
LRESULT CALLBACK Proc(HWND h,UINT m,WPARAM w,LPARAM l){return DefWindowProcW(h,m,w,l);}
std::vector<DWORD> File(const wchar_t* path){FILE* file=nullptr;if(_wfopen_s(&file,path,L"rb")||!file)return{};std::fseek(file,0,SEEK_END);const long bytes=std::ftell(file);std::rewind(file);std::vector<DWORD> out;
    if(bytes>0&&bytes<=16*1024*1024&&bytes%4==0){out.resize(bytes/4);if(std::fread(out.data(),1,bytes,file)!=static_cast<size_t>(bytes))out.clear();}std::fclose(file);return out;}
template<class T> bool Read(IDirect3DDevice9* d,IDirect3DSurface9* image,D3DFORMAT format,std::vector<T>& output){ComPtr<IDirect3DSurface9> copy;
    if(FAILED(d->CreateOffscreenPlainSurface(64,64,format,D3DPOOL_SYSTEMMEM,&copy,nullptr))||FAILED(d->GetRenderTargetData(image,copy.Get())))return false;D3DLOCKED_RECT lock{};
    if(FAILED(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY)))return false;output.resize(4096);
    for(UINT y=0;y<64;++y)std::memcpy(output.data()+y*64,static_cast<const unsigned char*>(lock.pBits)+y*lock.Pitch,64*sizeof(T));return SUCCEEDED(copy->UnlockRect());}
void Identity(Bank& b,UINT base){for(UINT n=0;n<4;++n){b[base+n]={};b[base+n][n]=1;}}
}
int wmain(int argc,wchar_t** argv){
    if(argc==2&&!wcscmp(argv[1],L"--cpu")){const auto data=File(L"colour-assets.bin");On12Graphics::MotionShaderAssets assets;
        REQUIRE(!data.empty()&&assets.Load(data.data(),data.size()*4)&&assets.Size()==1&&assets.ColourSize()==1);
        std::printf("{\"passed\":true,\"cpu_only\":true,\"gpu_created\":false,\"colour_assets_verified\":true}\n");return 0;}
    if(argc!=2||wcslen(argv[1])!=64)return 2;std::string pin;for(UINT n=0;n<64;++n){if(!((argv[1][n]>=L'0'&&argv[1][n]<=L'9')||(argv[1][n]>=L'a'&&argv[1][n]<=L'f')))return 2;pin+=static_cast<char>(argv[1][n]);}
    WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=Proc;wc.lpszClassName=L"WePlayColourMotionFixture";REQUIRE(RegisterClassW(&wc));
    HWND window=CreateWindowW(wc.lpszClassName,L"On12 colour motion fixture",WS_OVERLAPPEDWINDOW,0,0,96,96,nullptr,nullptr,wc.hInstance,nullptr);REQUIRE(window);
    const auto module=LoadLibraryW(L"d3d9.dll");REQUIRE(module);using Create=IDirect3D9*(WINAPI*)(UINT);const auto create=reinterpret_cast<Create>(GetProcAddress(module,"Direct3DCreate9"));REQUIRE(create);
    ComPtr<IDirect3D9> api;api.Attach(create(D3D_SDK_VERSION));REQUIRE(api);D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.hDeviceWindow=window;pp.BackBufferWidth=pp.BackBufferHeight=64;pp.BackBufferFormat=D3DFMT_A8R8G8B8;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
    ComPtr<IDirect3DDevice9> wrapped,device;REQUIRE(SUCCEEDED(api->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_FPU_PRESERVE,&pp,&wrapped)));
    REQUIRE(WaterOn12Identity::Module(GetModuleHandleW(L"dxwrapper.dll"),WaterOn12Identity::Wrapper)&&WaterOn12Identity::Module(GetModuleHandleW(L"d3d9on12.dll"),pin.c_str()));
    ComPtr<IDirect3DDevice9On12> bridge;REQUIRE(SUCCEEDED(wrapped.As(&bridge))&&SUCCEEDED(bridge.As(&device)));
    const auto vs_code=File(L"colour.vs.bin"),ps_code=File(L"colour.ps.bin"),probe_vs_code=File(L"probe.vs.bin"),probe_ps_code=File(L"probe.ps.bin"),depth_code=File(L"depth.ps.bin"),asset_code=File(L"colour-assets.bin");
    REQUIRE(!vs_code.empty()&&!ps_code.empty()&&!probe_vs_code.empty()&&!probe_ps_code.empty()&&!depth_code.empty()&&!asset_code.empty());
    ComPtr<IDirect3DVertexShader9> vs,probe_vs;ComPtr<IDirect3DPixelShader9> ps,probe_ps,depth_ps;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(vs_code.data(),&vs))&&SUCCEEDED(device->CreateVertexShader(probe_vs_code.data(),&probe_vs))&&SUCCEEDED(device->CreatePixelShader(ps_code.data(),&ps))
        &&SUCCEEDED(device->CreatePixelShader(probe_ps_code.data(),&probe_ps))&&SUCCEEDED(device->CreatePixelShader(depth_code.data(),&depth_ps)));
    std::string vk,pk;REQUIRE(On12Graphics::ExecutableShaderKey(vs_code.data(),vs_code.size()*4,vk)&&On12Graphics::ExecutableShaderKey(ps_code.data(),ps_code.size()*4,pk));
    const auto key=[](const std::string& value){std::array<unsigned char,32> out{};const auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};for(UINT n=0;n<32;++n)out[n]=static_cast<unsigned char>(digit(value[n*2])*16+digit(value[n*2+1]));return out;};
    On12Graphics::MotionShaderAssets assets;REQUIRE(assets.Load(asset_code.data(),asset_code.size()*4)&&assets.ColourSize()==1&&assets.Find(vk,pk,true));
    ComPtr<IDirect3DSurface9> colour,reference,motion,reactive,sentinel_one,sentinel_two,depth;
    REQUIRE(SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&colour,nullptr))&&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&reference,nullptr))
        &&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A32B32G32R32F,D3DMULTISAMPLE_NONE,0,FALSE,&motion,nullptr))&&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_R32F,D3DMULTISAMPLE_NONE,0,FALSE,&reactive,nullptr))
        &&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_A32B32G32R32F,D3DMULTISAMPLE_NONE,0,FALSE,&sentinel_one,nullptr))&&SUCCEEDED(device->CreateRenderTarget(64,64,D3DFMT_R32F,D3DMULTISAMPLE_NONE,0,FALSE,&sentinel_two,nullptr))
        &&SUCCEEDED(device->CreateDepthStencilSurface(64,64,D3DFMT_D24S8,D3DMULTISAMPLE_NONE,0,TRUE,&depth,nullptr)));
    ComPtr<IDirect3DTexture9> diffuse,noise,original_fifteen;ComPtr<IDirect3DSurface9> diffuse_surface,noise_surface;
    REQUIRE(SUCCEEDED(device->CreateTexture(8,8,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&diffuse,nullptr))&&SUCCEEDED(diffuse->GetSurfaceLevel(0,&diffuse_surface))
        &&SUCCEEDED(device->CreateTexture(8,8,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&noise,nullptr))&&SUCCEEDED(noise->GetSurfaceLevel(0,&noise_surface))
        &&SUCCEEDED(device->CreateTexture(8,8,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&original_fifteen,nullptr)));
    D3DLOCKED_RECT lock{};REQUIRE(SUCCEEDED(original_fifteen->LockRect(0,&lock,nullptr,0)));for(UINT y=0;y<8;++y)for(UINT x=0;x<8;++x){const DWORD value=D3DCOLOR_ARGB(255,24+x*25,32+y*23,40+(x+y)*11);std::memcpy(static_cast<unsigned char*>(lock.pBits)+y*lock.Pitch+x*4,&value,4);}REQUIRE(SUCCEEDED(original_fifteen->UnlockRect(0)));
    REQUIRE(SUCCEEDED(device->ColorFill(noise_surface.Get(),nullptr,0xffffffff))&&SUCCEEDED(device->SetTexture(0,diffuse.Get()))&&SUCCEEDED(device->SetTexture(2,noise.Get()))&&SUCCEEDED(device->SetTexture(15,original_fifteen.Get())));
    for(UINT stage:{0u,2u,15u}){for(auto state:{D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER})REQUIRE(SUCCEEDED(device->SetSamplerState(stage,state,stage==15?D3DTEXF_LINEAR:D3DTEXF_POINT)));
        REQUIRE(SUCCEEDED(device->SetSamplerState(stage,D3DSAMP_MIPFILTER,D3DTEXF_NONE)));for(auto state:{D3DSAMP_ADDRESSU,D3DSAMP_ADDRESSV})REQUIRE(SUCCEEDED(device->SetSamplerState(stage,state,D3DTADDRESS_CLAMP)));}
    REQUIRE(SUCCEEDED(device->SetSamplerState(15,D3DSAMP_SRGBTEXTURE,TRUE))&&SUCCEEDED(device->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE))&&SUCCEEDED(device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE))
        &&SUCCEEDED(device->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE))&&SUCCEEDED(device->SetRenderState(D3DRS_STENCILENABLE,FALSE)));
    const D3DVERTEXELEMENT9 elements[]{{0,0,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},{0,16,D3DDECLTYPE_FLOAT2,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> layout;ComPtr<IDirect3DVertexBuffer9> vertices;
    const Vertex quad[]{{-.8f,-.8f,.3f,1,0,1},{-.8f,.8f,.3f,1,0,0},{.8f,.8f,.3f,1,1,0},{-.8f,-.8f,.3f,1,0,1},{.8f,.8f,.3f,1,1,0},{.8f,-.8f,.3f,1,1,1}};
    void* data=nullptr;REQUIRE(SUCCEEDED(device->CreateVertexDeclaration(elements,&layout))&&SUCCEEDED(device->SetVertexDeclaration(layout.Get()))
        &&SUCCEEDED(device->CreateVertexBuffer(sizeof(quad),D3DUSAGE_WRITEONLY,0,D3DPOOL_DEFAULT,&vertices,nullptr))&&SUCCEEDED(vertices->Lock(0,sizeof(quad),&data,0)));
    std::memcpy(data,quad,sizeof(quad));REQUIRE(SUCCEEDED(vertices->Unlock())&&SUCCEEDED(device->SetStreamSource(0,vertices.Get(),0,sizeof(Vertex))));
    D3DVIEWPORT9 viewport{0,0,64,64,0,1};REQUIRE(SUCCEEDED(device->SetViewport(&viewport))&&SUCCEEDED(device->SetDepthStencilSurface(depth.Get())));
    On12Graphics::NativeMotionClient client;REQUIRE(SUCCEEDED(client.Initialize(device.Get(),GetModuleHandleW(L"d3d9on12.dll"),asset_code.data(),asset_code.size()*4,motion.Get()))&&client.SupportsColour()&&SUCCEEDED(client.InitializeReactive(reactive.Get(),colour.Get())));
    const V4 pixel_a{.125f,.25f,.25f,.5f},pixel_b{.125f,.5f,.75f,.875f},vertex_a{.2f,.3f,.4f,.5f},vertex_b{.4f,.5f,.6f,.7f};
    const auto render=[&](){return SUCCEEDED(device->BeginScene())&&SUCCEEDED(device->DrawPrimitive(D3DPT_TRIANGLELIST,0,2))&&SUCCEEDED(device->EndScene());};
    const auto bank=[&](UINT frame,float camera,float world){Bank b{};Identity(b,12);Identity(b,68);b[15][0]=camera;b[71][0]=world;b[40]={.5f+.02f*frame,.7f,.8f,1};b[248]=vertex_a;b[252]=vertex_b;return b;};
    const auto upload=[&](const Bank& logical,float jx,float jy,UINT frame){auto physical=logical;for(UINT c=0;c<4;++c){physical[12+c][0]+=2*jx/64*physical[12+c][3];physical[12+c][1]-=2*jy/64*physical[12+c][3];}
        std::array<int,64> integers{};std::array<BOOL,16> booleans{};const V4 sky{.8f,.65f+.01f*frame,.7f,1};
        return SUCCEEDED(device->SetVertexShaderConstantF(0,physical[0].data(),256))&&SUCCEEDED(device->SetVertexShaderConstantI(0,integers.data(),16))&&SUCCEEDED(device->SetVertexShaderConstantB(0,booleans.data(),16))
            &&SUCCEEDED(device->SetPixelShaderConstantF(8,sky.data(),1))&&SUCCEEDED(device->SetPixelShaderConstantF(222,pixel_a.data(),1))&&SUCCEEDED(device->SetPixelShaderConstantF(223,pixel_b.data(),1));};
    std::vector<DWORD> previous_reference;unsigned opaque_pixels=0,holes=0,recovered=0,invalidated=0;
    float previous_camera=0;
    for(UINT frame=1;frame<=16;++frame){
        if(frame==15){REQUIRE(SUCCEEDED(vertices->Lock(0,sizeof(quad),&data,0)));std::memcpy(data,quad,sizeof(quad));REQUIRE(SUCCEEDED(vertices->Unlock()));}
        const DWORD rgb=D3DCOLOR_ARGB(255,80+frame*4,160-frame*3,40+frame*2);const RECT half{0,0,4,8},patch{2,2,4,4};
        REQUIRE(SUCCEEDED(device->ColorFill(diffuse_surface.Get(),nullptr,rgb))&&SUCCEEDED(device->ColorFill(diffuse_surface.Get(),&half,rgb&0x00ffffff)));
        if(frame>=3)REQUIRE(SUCCEEDED(device->ColorFill(diffuse_surface.Get(),&patch,rgb)));
        if(frame==7)REQUIRE(SUCCEEDED(device->ColorFill(noise_surface.Get(),nullptr,0xffcccccc)));
        if(frame==9)for(auto state:{D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER})REQUIRE(SUCCEEDED(device->SetSamplerState(0,state,D3DTEXF_LINEAR)));
        const float camera=frame>=5?.05f:0,world=frame>=11?.1f:0,jx=frame==5?.25f:frame==6?-.125f:frame==12?.375f:0,jy=frame==5?-.375f:frame==6?.125f:0;
        const auto logical=bank(frame,camera,world);const UINT epoch=frame>=13?2:1;
        REQUIRE(upload(logical,jx,jy,frame));
        // Independent ordinary draw verifies original sampler15, constants,
        // both restored application MRTs and their original blending policy.
        REQUIRE(SUCCEEDED(device->SetRenderState(D3DRS_ZENABLE,FALSE))&&SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE))
            &&SUCCEEDED(device->SetRenderTarget(0,reference.Get()))&&SUCCEEDED(device->SetRenderTarget(1,sentinel_one.Get()))&&SUCCEEDED(device->SetRenderTarget(2,sentinel_two.Get()))
            &&SUCCEEDED(device->SetVertexShader(probe_vs.Get()))&&SUCCEEDED(device->SetPixelShader(probe_ps.Get()))&&SUCCEEDED(device->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0))&&render());
        std::vector<DWORD> expected_probe;std::vector<V4> expected_one;std::vector<float> expected_two;
        REQUIRE(Read(device.Get(),reference.Get(),D3DFMT_A8R8G8B8,expected_probe)&&Read(device.Get(),sentinel_one.Get(),D3DFMT_A32B32G32R32F,expected_one)&&Read(device.Get(),sentinel_two.Get(),D3DFMT_R32F,expected_two));
        // Write the current hardware depth before EQUAL colour shading.
        REQUIRE(SUCCEEDED(device->SetRenderTarget(1,nullptr))&&SUCCEEDED(device->SetRenderTarget(2,nullptr))&&SUCCEEDED(device->SetVertexShader(vs.Get()))&&SUCCEEDED(device->SetPixelShader(depth_ps.Get()))
            &&SUCCEEDED(device->SetRenderState(D3DRS_ZENABLE,TRUE))&&SUCCEEDED(device->SetRenderState(D3DRS_ZWRITEENABLE,TRUE))&&SUCCEEDED(device->SetRenderState(D3DRS_ZFUNC,D3DCMP_ALWAYS))
            &&SUCCEEDED(device->SetRenderState(D3DRS_COLORWRITEENABLE,0))&&SUCCEEDED(device->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0x40304080,1,0))&&upload(logical,jx,jy,frame)&&render());
        REQUIRE(SUCCEEDED(device->SetRenderState(D3DRS_COLORWRITEENABLE,15))&&SUCCEEDED(device->SetRenderState(D3DRS_ZWRITEENABLE,FALSE))&&SUCCEEDED(device->SetRenderState(D3DRS_ZFUNC,D3DCMP_EQUAL))
            &&SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE))&&SUCCEEDED(device->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA))&&SUCCEEDED(device->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA))
            &&SUCCEEDED(device->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD))&&SUCCEEDED(device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,TRUE))&&SUCCEEDED(device->SetRenderState(D3DRS_SRCBLENDALPHA,D3DBLEND_ONE))
            &&SUCCEEDED(device->SetRenderState(D3DRS_DESTBLENDALPHA,D3DBLEND_INVSRCALPHA))&&SUCCEEDED(device->SetRenderState(D3DRS_BLENDOPALPHA,D3DBLENDOP_ADD))&&SUCCEEDED(device->SetPixelShader(ps.Get()))&&upload(logical,jx,jy,frame)&&render());
        std::vector<DWORD> expected_colour;REQUIRE(Read(device.Get(),reference.Get(),D3DFMT_A8R8G8B8,expected_colour));
        REQUIRE(SUCCEEDED(device->ColorFill(colour.Get(),nullptr,0x40304080))&&SUCCEEDED(device->ColorFill(sentinel_one.Get(),nullptr,0))&&SUCCEEDED(device->ColorFill(sentinel_two.Get(),nullptr,0))
            &&SUCCEEDED(device->SetRenderTarget(0,colour.Get()))&&SUCCEEDED(device->SetRenderTarget(1,sentinel_one.Get()))&&SUCCEEDED(device->SetRenderTarget(2,sentinel_two.Get()))&&upload(logical,jx,jy,frame));
        On12Graphics::ShaderPose pose;std::memcpy(pose.floats.data(),logical.data(),sizeof(logical));
        REQUIRE(SUCCEEDED(device->BeginScene())&&SUCCEEDED(client.ColourDraw(frame,epoch,pose,jx,jy,key(vk),key(pk)))
            &&SUCCEEDED(device->ColorFill(motion.Get(),nullptr,0xffffffff))&&SUCCEEDED(device->ColorFill(reactive.Get(),nullptr,0xffffffff))
            &&SUCCEEDED(device->DrawPrimitive(D3DPT_TRIANGLELIST,0,2))&&SUCCEEDED(device->EndScene())&&SUCCEEDED(client.Finish(frame,epoch)));
        On12NativeMotion::HistoryStatistics history;const auto completed=client.WaitHistory(history);
        if(FAILED(completed)||!history.frame_valid){std::fprintf(stderr,"colour history frame=%u result=%08lx valid=%u first=%llu prior=%llu unsupported=%llu\n",frame,completed,history.frame_valid,history.first,history.previous,history.unsupported);return 20;}
        std::vector<DWORD> measured_colour;std::vector<V4> measured_motion;std::vector<float> measured_reactive;
        REQUIRE(Read(device.Get(),colour.Get(),D3DFMT_A8R8G8B8,measured_colour)&&measured_colour==expected_colour&&Read(device.Get(),motion.Get(),D3DFMT_A32B32G32R32F,measured_motion)&&Read(device.Get(),reactive.Get(),D3DFMT_R32F,measured_reactive));
        for(UINT n=0;n<4096;++n){const bool opaque=(expected_colour[n]>>24)==255;
            bool valid=frame!=1&&frame!=7&&frame!=9&&frame!=11&&frame!=13&&frame!=15;
            if(frame==3&&opaque)valid=(previous_reference[n]>>24)==255;
            const V4 expected=opaque?(valid?V4{(previous_camera-camera)*32,0,1,1}:V4{0,0,0,1}):V4{1,1,1,1};
            for(UINT c=0;c<4;++c){if(std::fabs(measured_motion[n][c]-expected[c])>=.0003f){std::fprintf(stderr,"colour vector frame=%u xy=%u,%u c=%u actual=%.9g expected=%.9g opaque=%u valid=%u\n",frame,n%64,n/64,c,measured_motion[n][c],expected[c],opaque?1u:0u,valid?1u:0u);return 20;}REQUIRE(std::fabs(measured_motion[n][c]-expected[c])<.0003f);}
            REQUIRE(measured_reactive[n]==(opaque&&valid?0.f:1.f));if(opaque){++opaque_pixels;if(valid)++recovered;else ++invalidated;}else ++holes;
        }
        // Render the same ordinary probe without resending the private slots.
        REQUIRE(SUCCEEDED(device->SetRenderState(D3DRS_ZENABLE,FALSE))&&SUCCEEDED(device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE))&&SUCCEEDED(device->SetVertexShader(probe_vs.Get()))&&SUCCEEDED(device->SetPixelShader(probe_ps.Get()))&&render());
        std::vector<DWORD> actual_probe;std::vector<V4> actual_one;std::vector<float> actual_two;std::vector<V4> motion_after;std::vector<float> reactive_after;
        REQUIRE(Read(device.Get(),colour.Get(),D3DFMT_A8R8G8B8,actual_probe));
        // Outside geometry the original background is intentionally different;
        // ordinary probe coverage is identified by its alpha255 result.
        for(UINT n=0;n<4096;++n)if(expected_probe[n]>>24)REQUIRE(actual_probe[n]==expected_probe[n]);
        REQUIRE(Read(device.Get(),sentinel_one.Get(),D3DFMT_A32B32G32R32F,actual_one)&&actual_one==expected_one&&Read(device.Get(),sentinel_two.Get(),D3DFMT_R32F,actual_two)&&actual_two==expected_two
            &&Read(device.Get(),motion.Get(),D3DFMT_A32B32G32R32F,motion_after)&&motion_after==measured_motion&&Read(device.Get(),reactive.Get(),D3DFMT_R32F,reactive_after)&&reactive_after==measured_reactive);
        previous_reference=expected_colour;previous_camera=camera;
    }
    REQUIRE(opaque_pixels>1000&&holes>1000&&recovered>1000&&invalidated>1000&&SUCCEEDED(client.Shutdown()));
    std::printf("{\"passed\":true,\"checks\":%u,\"synthetic_only\":true,\"game_executed\":false,\"frames\":16,\"original_rgba_exact\":true,\"holes_preserve_background\":true,\"new_opaque_invalidates_background\":true,\"motion_and_reactive_matched\":true,\"lighting_only_changes_reuse\":true,\"local_alpha_changes_reject\":true,\"noise_sampler_epoch_geometry_guards\":true,\"original_mrts_constants_sampler_restored\":true,\"opaque_pixels\":%u,\"holes\":%u,\"recovered\":%u,\"invalidated\":%u}\n",checks,opaque_pixels,holes,recovered,invalidated);return 0;
}
