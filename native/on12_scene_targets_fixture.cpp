// Lifetime of the scene target table on the real dxwrapper + D3D9On12 chain.
// Authored targets only: no game, no game data.
#include "on12_frame_context.h"
#include "on12_scene_targets.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace On12Graphics;
namespace {
constexpr UINT Native=256,Worlds=120;
unsigned checks=0;
bool Check(bool okay,unsigned line){++checks;if(!okay)std::fprintf(stderr,"check failed at %u\n",line);return okay;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return false;}while(false)
ULONG Count(IUnknown* object){object->AddRef();return object->Release();}
struct Item{ComPtr<IDirect3DTexture9> texture;ComPtr<IDirect3DSurface9> surface;bool depth=false;};
using World=std::vector<Item>;
// The mix the game creates for one world (17 targets, one of them depth).
bool Create(IDirect3DDevice9* device,World& world,UINT repeat=1){
    struct Kind{UINT shift;D3DFORMAT format;UINT count;};
    constexpr Kind kinds[]{{0,D3DFMT_A8R8G8B8,3},{0,D3DFMT_R32F,1},{1,D3DFMT_A8R8G8B8,3},{1,D3DFMT_R32F,1},{1,D3DFMT_R5G6B5,1},{2,D3DFMT_A8R8G8B8,3},{3,D3DFMT_A8R8G8B8,4}};
    for(UINT n=0;n<repeat;++n){
        for(const auto& kind:kinds)for(UINT i=0;i<kind.count;++i){Item item;
            REQUIRE(SUCCEEDED(device->CreateTexture(Native>>kind.shift,Native>>kind.shift,1,D3DUSAGE_RENDERTARGET,kind.format,D3DPOOL_DEFAULT,&item.texture,nullptr)));
            REQUIRE(SUCCEEDED(item.texture->GetSurfaceLevel(0,&item.surface)));world.push_back(std::move(item));}
        Item item;item.depth=true;REQUIRE(SUCCEEDED(device->CreateDepthStencilSurface(Native,Native,D3DFMT_D24S8,D3DMULTISAMPLE_NONE,0,TRUE,&item.surface,nullptr)));world.push_back(std::move(item));}
    return true;
}
bool Pixel(IDirect3DDevice9* device,IDirect3DSurface9* source,DWORD& value){
    D3DSURFACE_DESC desc{};ComPtr<IDirect3DSurface9> staging;D3DLOCKED_RECT lock{};
    if(FAILED(source->GetDesc(&desc))||FAILED(device->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,&staging,nullptr))
        ||FAILED(device->GetRenderTargetData(source,staging.Get()))||FAILED(staging->LockRect(&lock,nullptr,D3DLOCK_READONLY)))return false;
    value=static_cast<const DWORD*>(lock.pBits)[desc.Width/2]&0xffffff;return SUCCEEDED(staging->UnlockRect());
}
struct Bench{
    ComPtr<IDirect3DDevice9> device;FrameContext context;SceneTargets scene;ComPtr<IDirect3DSurface9> main,depth;
    UINT Entries()const{const auto s=scene.Stats();return s.resources+s.retained_native_resources;}
    bool Frame(){
        REQUIRE(SUCCEEDED(device->BeginScene()));SpatialSettings quality;quality.enabled=1;
        REQUIRE(SUCCEEDED(scene.SetTarget(0,main.Get()))&&scene.BeginUi(quality)==S_OK);
        REQUIRE(SUCCEEDED(device->EndScene())&&SUCCEEDED(device->Present(nullptr,nullptr,nullptr,nullptr))&&SUCCEEDED(scene.BeginFrame()));return true;}
    bool Frames(UINT n){while(n--)if(!Frame())return false;return true;}
    // Render to and sample from every target of the world as the game does.
    bool Use(const World& world,DWORD color){
        for(const auto& item:world){ComPtr<IDirect3DSurface9> logical;
            if(item.depth){REQUIRE(SUCCEEDED(scene.SetTarget(0,main.Get()))&&SUCCEEDED(scene.SetDepth(item.surface.Get()))&&SUCCEEDED(scene.GetDepth(&logical))&&logical==item.surface);
                REQUIRE(SUCCEEDED(scene.SetDepth(depth.Get())));continue;}
            REQUIRE(SUCCEEDED(scene.SetDepth(nullptr))&&SUCCEEDED(scene.SetTarget(0,item.surface.Get()))&&SUCCEEDED(scene.GetTarget(0,&logical))&&logical==item.surface);
            REQUIRE(SUCCEEDED(scene.Clear(0,nullptr,D3DCLEAR_TARGET,color,1,0))&&SUCCEEDED(scene.SetTarget(0,main.Get()))&&SUCCEEDED(scene.SetDepth(depth.Get())));
            ComPtr<IDirect3DBaseTexture9> texture;REQUIRE(SUCCEEDED(scene.SetTexture(0,item.texture.Get()))&&SUCCEEDED(scene.GetTexture(0,&texture))&&texture.Get()==item.texture.Get());}
        REQUIRE(SUCCEEDED(scene.SetTexture(0,nullptr))&&scene.Safe());return true;}
};
bool Run(Bench& b,D3DPRESENT_PARAMETERS& pp,UINT size,const ComPtr<ID3DBlob>& vs,const ComPtr<ID3DBlob>& ps,double& sweep_us,UINT& peak){
    REQUIRE(SUCCEEDED(b.context.Initialize(b.device.Get(),vs->GetBufferPointer(),vs->GetBufferSize(),ps->GetBufferPointer(),ps->GetBufferSize())));
    std::array<void*,119> functions{};std::memcpy(functions.data(),*reinterpret_cast<void***>(b.device.Get()),sizeof(functions));
    REQUIRE(SUCCEEDED(b.device->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&b.main))&&SUCCEEDED(b.device->GetDepthStencilSurface(&b.depth)));
    REQUIRE(SUCCEEDED(b.scene.Initialize(b.device.Get(),&b.context,functions,size,size,Native,Native))&&SUCCEEDED(b.scene.BeginFrame()));
    const bool scaled=size!=Native;REQUIRE(b.Frames(30));
    const UINT base=b.Entries();const ULONG device_base=Count(b.device.Get());UINT world_size=0;
    for(UINT n=0;n<Worlds;++n){World world;REQUIRE(Create(b.device.Get(),world));world_size=static_cast<UINT>(world.size());
        if(!Check(b.Use(world,0xff000000|n),__LINE__)){std::fprintf(stderr,"world %u: %u entries, failure %08lx\n",n+1,b.Entries(),static_cast<unsigned long>(b.scene.Stats().failure));return false;}
        for(const auto& item:world)REQUIRE(Count(item.surface.Get())==(item.texture?4u:2u)); // two holders: this world and the table
        // Entries of a living world survive any number of sweeps.
        REQUIRE(b.Frames(31)&&b.Entries()==base+world_size);if(b.Entries()>peak)peak=b.Entries();
        world.clear();REQUIRE(b.Frames(30)&&b.Entries()==base&&b.scene.Safe());
        // Every released resource really is gone: none holds the device any more.
        REQUIRE(Count(b.device.Get())==device_base);}
    REQUIRE(b.scene.Stats().released==static_cast<std::uint64_t>(Worlds)*world_size);
    // A target the game keeps by only one of its two interfaces is alive.
    {World world;REQUIRE(Create(b.device.Get(),world)&&b.Use(world,0xff102030));ComPtr<IDirect3DTexture9> texture=world[0].texture;ComPtr<IDirect3DSurface9> surface=world[1].surface;
        world.clear();REQUIRE(b.Frames(31)&&b.Entries()==base+2);texture.Reset();REQUIRE(b.Frames(30)&&b.Entries()==base+1);surface.Reset();REQUIRE(b.Frames(30)&&b.Entries()==base);}
    // Dropped while still bound: it stays complete until it is unbound.
    {World world;REQUIRE(Create(b.device.Get(),world)&&b.Use(world,0xff405060)&&SUCCEEDED(b.scene.SetTexture(3,world[0].texture.Get())));const void* identity=world[0].texture.Get();
        world.clear();REQUIRE(b.Frames(60)&&b.Entries()==base+1);ComPtr<IDirect3DBaseTexture9> texture;REQUIRE(SUCCEEDED(b.scene.GetTexture(3,&texture))&&texture.Get()==identity);texture.Reset();
        REQUIRE(SUCCEEDED(b.scene.SetTexture(3,nullptr))&&b.Frames(30)&&b.Entries()==base);}
    // The host still holds a physical target (last depth): released only after it.
    if(scaled){World world;REQUIRE(Create(b.device.Get(),world)&&b.Use(world,0xff405060)&&SUCCEEDED(b.scene.SetDepth(nullptr))&&SUCCEEDED(b.scene.SetTarget(0,world[0].surface.Get())));
        ComPtr<IDirect3DSurface9> raw;REQUIRE(SUCCEEDED(b.context.NativeDevice()->GetRenderTarget(0,&raw))&&SUCCEEDED(b.scene.SetTarget(0,b.main.Get()))&&SUCCEEDED(b.scene.SetDepth(b.depth.Get())));
        world.clear();REQUIRE(b.Frames(60)&&b.Entries()==base+1);raw.Reset();REQUIRE(b.Frames(30)&&b.Entries()==base);}
    // A state block outlives the game's own references: its picture survives.
    {World world;REQUIRE(Create(b.device.Get(),world)&&b.Use(world,0xff7030c0));ComPtr<IDirect3DStateBlock9> saved;
        REQUIRE(SUCCEEDED(b.scene.SetTexture(0,world[0].texture.Get()))&&SUCCEEDED(b.scene.BeforeCapture())&&SUCCEEDED(b.device->CreateStateBlock(D3DSBT_ALL,&saved))&&SUCCEEDED(b.scene.AfterCapture()));
        REQUIRE(SUCCEEDED(b.scene.SetTexture(0,nullptr)));world.clear();REQUIRE(b.Frames(60)&&b.Entries()==base);
        REQUIRE(SUCCEEDED(saved->Apply())&&SUCCEEDED(b.scene.AfterApply()));ComPtr<IDirect3DBaseTexture9> restored;ComPtr<IDirect3DTexture9> texture;ComPtr<IDirect3DSurface9> surface;DWORD color=0;
        REQUIRE(SUCCEEDED(b.device->GetTexture(0,&restored))&&restored&&SUCCEEDED(restored.As(&texture))&&SUCCEEDED(texture->GetSurfaceLevel(0,&surface))&&Pixel(b.device.Get(),surface.Get(),color));
        if(color!=0x7030c0)std::fprintf(stderr,"state block colour %06lx\n",color);REQUIRE(color==0x7030c0);
        REQUIRE(SUCCEEDED(b.scene.SetTexture(0,nullptr)));}
    REQUIRE(b.Frames(30)&&b.Entries()==base&&Count(b.device.Get())==device_base);
    // Two large worlds without a frame between them: the full table sweeps itself.
    {World first,second;REQUIRE(Create(b.device.Get(),first,3)&&b.Use(first,0xff010203));first.clear();REQUIRE(Create(b.device.Get(),second,3)&&b.Use(second,0xff030201)&&b.scene.Safe());
        REQUIRE(b.Entries()>=base+second.size()&&b.Entries()<=64);LARGE_INTEGER f,s,e;QueryPerformanceFrequency(&f);
        // Cost of the sweep with a table of living entries: 3000 frames' worth of BeginFrame, with and without it.
        double with=0,without=0;for(UINT n=0;n<3000;++n){const bool sweeps=(b.scene.Stats().frames+1)%30==0;QueryPerformanceCounter(&s);const auto hr=b.scene.BeginFrame();QueryPerformanceCounter(&e);REQUIRE(SUCCEEDED(hr));(sweeps?with:without)+=static_cast<double>(e.QuadPart-s.QuadPart);}
        sweep_us=(with/100-without/2900)*1e6/static_cast<double>(f.QuadPart);
        // Living targets beyond the capacity are still refused, not forgotten.
        World third;REQUIRE(Create(b.device.Get(),third));bool refused=false;
        for(const auto& item:third)if(!item.depth&&FAILED(b.scene.SetTarget(0,item.surface.Get()))){refused=true;break;}
        REQUIRE(refused&&!b.scene.Safe()&&b.scene.Stats().failure==E_OUTOFMEMORY);}
    REQUIRE(SUCCEEDED(b.context.Drain(5000))&&SUCCEEDED(b.scene.ReleaseForReset()));b.main.Reset();b.depth.Reset();
    // D3D9 refuses a reset while any default-pool resource is left.
    REQUIRE(SUCCEEDED(b.device->Reset(&pp)));b.scene.ResetSucceeded();
    REQUIRE(SUCCEEDED(b.scene.ResizeAfterReset(size,size,Native,Native))&&SUCCEEDED(b.scene.BeginFrame()));
    REQUIRE(SUCCEEDED(b.context.Drain(5000))&&SUCCEEDED(b.scene.Shutdown())&&SUCCEEDED(b.context.Shutdown(5000)));return true;
}
}
int wmain(){
    HWND window=CreateWindowW(L"STATIC",L"On12 scene target fixture",WS_OVERLAPPEDWINDOW,0,0,Native,Native,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    HMODULE module=LoadLibraryW(L"d3d9.dll");if(!window||!module)return 1;
    using Factory=IDirect3D9*(WINAPI*)(UINT);const auto create=reinterpret_cast<Factory>(GetProcAddress(module,"Direct3DCreate9"));if(!create)return 1;
    ComPtr<IDirect3D9> api;api.Attach(create(D3D_SDK_VERSION));if(!api)return 1;
    D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.BackBufferWidth=pp.BackBufferHeight=Native;pp.BackBufferFormat=D3DFMT_A8R8G8B8;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=window;
    pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;pp.EnableAutoDepthStencil=TRUE;pp.AutoDepthStencilFormat=D3DFMT_D24S8;
    ComPtr<ID3DBlob> vs,ps,errors;constexpr UINT flags=D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3;
    if(FAILED(D3DCompileFromFile(L"on12_spatial_pass.hlsl",nullptr,nullptr,"VS","vs_5_0",flags,0,&vs,&errors))||FAILED(D3DCompileFromFile(L"on12_spatial_pass.hlsl",nullptr,nullptr,"PS","ps_5_0",flags,0,&ps,&errors)))return 1;
    double cost[2]{};UINT peak[2]{};
    for(int n=0;n<2;++n){Bench b;
        if(FAILED(api->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_FPU_PRESERVE,&pp,&b.device))){std::fprintf(stderr,"no device\n");return 1;}
        if(!GetModuleHandleW(L"d3d9on12.dll")){std::fprintf(stderr,"D3D9On12 is not active\n");return 1;}
        if(!Run(b,pp,n?Native/2:Native,vs,ps,cost[n],peak[n])){std::fprintf(stderr,"%s extent failed\n",n?"scaled":"native");std::fflush(stderr);TerminateProcess(GetCurrentProcess(),20);}}
    std::printf("{\"passed\":true,\"checks\":%u,\"world_changes_per_extent\":%u,\"peak_entries_native\":%u,\"peak_entries_scaled\":%u,\"sweep_us_native\":%.1f,\"sweep_us_scaled\":%.1f,\"sweep_every_frames\":30,\"synthetic_only\":true}\n",checks,Worlds,peak[0],peak[1],cost[0],cost[1]);
    return 0;
}
