// Authored D3D9On12 surfaces -> FrameContext -> sibling SDK -> native target.
#include "on12_frame_context.h"
#include "on12_scene_targets.h"
#include "on12_reconstruction_transport_gpu.h"
#include "water_on12_identity.h"
#include <d3d9on12.h>
using namespace ReconstructionTransportGpu;using namespace On12Graphics;
namespace {
LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM a,LPARAM b){return DefWindowProcW(w,m,a,b);}
std::vector<unsigned char> Pixels(IDirect3DDevice9* d,IDirect3DSurface9* source,UINT w,UINT h){ComPtr<IDirect3DSurface9> copy;HR(d->CreateOffscreenPlainSurface(w,h,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&copy,nullptr),"interop readback surface");HR(d->GetRenderTargetData(source,copy.Get()),"interop readback");D3DLOCKED_RECT lock{};HR(copy->LockRect(&lock,nullptr,D3DLOCK_READONLY),"interop readback lock");std::vector<unsigned char> bytes(static_cast<size_t>(w)*h*4);
    for(UINT y=0;y<h;++y)std::memcpy(bytes.data()+static_cast<size_t>(y)*w*4,static_cast<const unsigned char*>(lock.pBits)+static_cast<size_t>(y)*lock.Pitch,w*4);HR(copy->UnlockRect(),"interop readback unlock");return bytes;}
int Run(DWORD worker_pid,std::uint64_t started,const On12Graphics::Reconstruction::WorkerWire::Nonce& nonce,UINT backend,const wchar_t* expected){
    Need(sizeof(void*)==4&&wcslen(expected)==64,"interop client arguments");PROCESS_MITIGATION_CHILD_PROCESS_POLICY policy{};policy.NoChildProcessCreation=1;Need(!!SetProcessMitigationPolicy(ProcessChildProcessPolicy,&policy,sizeof(policy)),"interop no-child policy");
    WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=Proc;wc.lpszClassName=L"WePlaySdkInteropFixture";Need(RegisterClassW(&wc)!=0,"interop window class");HWND window=CreateWindowW(wc.lpszClassName,L"SDK interop fixture",WS_OVERLAPPEDWINDOW,0,0,96,96,nullptr,nullptr,wc.hInstance,nullptr);Need(!!window,"interop window");
    HMODULE module=LoadLibraryW(L"d3d9.dll");Need(!!module,"interop D3D9");using Create=IDirect3D9*(WINAPI*)(UINT);const auto create=reinterpret_cast<Create>(GetProcAddress(module,"Direct3DCreate9"));Need(!!create,"interop D3D9 factory");ComPtr<IDirect3D9> api;api.Attach(create(D3D_SDK_VERSION));Need(!!api,"interop D3D9 API");
    D3DPRESENT_PARAMETERS pp{};pp.Windowed=TRUE;pp.hDeviceWindow=window;pp.BackBufferWidth=960;pp.BackBufferHeight=540;pp.BackBufferFormat=D3DFMT_A8R8G8B8;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
    ComPtr<IDirect3DDevice9> wrapped,native;HR(api->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_FPU_PRESERVE,&pp,&wrapped),"interop device");ComPtr<IDirect3DDevice9On12> bridge;HR(wrapped.As(&bridge),"interop On12 identity");HR(bridge.As(&native),"interop native D3D9 identity");
    std::string expected_hash;for(unsigned n=0;n<64;++n){Need((expected[n]>=L'0'&&expected[n]<=L'9')||(expected[n]>=L'a'&&expected[n]<=L'f'),"interop runtime hash");expected_hash+=static_cast<char>(expected[n]);}
    Need(WaterOn12Identity::Module(GetModuleHandleW(L"dxwrapper.dll"),WaterOn12Identity::Wrapper)&&WaterOn12Identity::Module(GetModuleHandleW(L"d3d9on12.dll"),expected_hash.c_str()),"interop renderer identity");
    const auto sv=Read(L"spatial-vs.bin"),sp=Read(L"spatial-ps.bin"),rv=Read(L"resolve-vs.bin"),rp=Read(L"prepare-ps.bin"),rc=Read(L"compose-ps.bin");FrameContext context;HR(context.Initialize(wrapped.Get(),sv.data(),sv.size(),sp.data(),sp.size()),"interop FrameContext");
    On12Graphics::Reconstruction::Connection c;c.source_pid=GetCurrentProcessId();c.source_started=Started(GetCurrentProcess());c.worker_pid=worker_pid;c.worker_started=started;c.read_pipe=reinterpret_cast<std::uintptr_t>(GetStdHandle(STD_INPUT_HANDLE));c.write_pipe=reinterpret_cast<std::uintptr_t>(GetStdHandle(STD_OUTPUT_HANDLE));c.nonce=nonce;c.width=640;c.height=360;c.output_width=960;c.output_height=540;c.backend=backend;c.color_encoding=1;c.units_to_meters=1;
    HR(context.PrepareReconstruction(c,rv.data(),rv.size(),rp.data(),rp.size(),rc.data(),rc.size()),"interop SDK connection");
    SceneTargets scene;std::array<void*,119> functions{};std::memcpy(functions.data(),*reinterpret_cast<void***>(wrapped.Get()),sizeof(functions));
    HR(scene.Initialize(wrapped.Get(),&context,functions,640,360,960,540),"SDK scene separation");ComPtr<IDirect3DSurface9> main;HR(wrapped->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&main),"SDK virtual backbuffer");
    ComPtr<IDirect3DSurface9> source,target,reference,upload;HR(native->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&target),"interop native output");
    HR(native->CreateRenderTarget(960,540,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&reference,nullptr),"interop alpha reference");HR(native->CreateOffscreenPlainSurface(640,360,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&upload,nullptr),"interop upload");
    std::array<ComPtr<IDirect3DTexture9>,3> textures;std::array<ComPtr<IDirect3DSurface9>,3> surfaces;for(unsigned n=0;n<3;++n){HR(native->CreateTexture(640,360,1,D3DUSAGE_RENDERTARGET,n==2?D3DFMT_A32B32G32R32F:D3DFMT_R32F,D3DPOOL_DEFAULT,&textures[n],nullptr),"interop input texture");HR(textures[n]->GetSurfaceLevel(0,&surfaces[n]),"interop input surface");
        HR(native->ColorFill(surfaces[n].Get(),nullptr,n==0?0xff190000:n==2?0xff000019:0xff000000),"interop input initialization");}
    SpatialSettings quality;quality.enabled=1;quality.antialiasing=0;std::vector<unsigned char> previous;std::uint64_t changed=0,alpha=0,rejected=0,ui_pixels=0;
    for(unsigned frame=1;frame<=4;++frame){HR(scene.BeginFrame(),"SDK scene begin");HR(scene.SetTarget(0,main.Get()),"SDK mapped scene target");source.Reset();HR(native->GetRenderTarget(0,&source),"SDK physical scene source");D3DSURFACE_DESC physical{};HR(source->GetDesc(&physical),"SDK physical scene size");Need(physical.Width==640&&physical.Height==360,"SDK source was not scaled");
        D3DLOCKED_RECT lock{};HR(upload->LockRect(&lock,nullptr,0),"interop upload lock");const float jitter[4][2]{{0,-1.f/6},{-.25f,1.f/6},{.25f,-7.f/18},{-.375f,-1.f/18}};
        for(UINT y=0;y<360;++y)for(UINT x=0;x<640;++x){const bool white=std::fmod(x+.5f-jitter[frame-1][0],7.f)<.45f||std::fmod(y+.5f-jitter[frame-1][1],11.f)<.45f;const DWORD value=(static_cast<DWORD>((x+13*y+frame)&255)<<24)|(white?0x00ffffff:0x00404040);
            std::memcpy(static_cast<unsigned char*>(lock.pBits)+static_cast<size_t>(y)*lock.Pitch+x*4,&value,4);}HR(upload->UnlockRect(),"interop upload unlock");HR(native->UpdateSurface(upload.Get(),nullptr,source.Get(),nullptr),"interop source update");
        ReconstructionSceneSettings input;input.normalized_depth=surfaces[0].Get();input.reactive=surfaces[1].Get();input.geometry_motion=surfaces[2].Get();input.geometry_motion_frame=frame;
        input.frame.sequence=frame;input.frame.projection_epoch=frame==4?2:1;input.frame.width=640;input.frame.height=360;input.frame.proofs=Temporal::AllProofs;input.frame.enabled=true;input.frame.jitter_phases=18;input.frame.camera_cut=frame==1||frame==4;input.frame.jitter_x=jitter[frame-1][0];input.frame.jitter_y=jitter[frame-1][1];input.camera=DepthFixture::Camera(.001,1000,false,false,0,0,0);input.depth_scale=1;input.frame_ms=16.667f;
        if(frame==1){
            HR(native->ColorFill(target.Get(),nullptr,0x7f231145),"interop rejection sentinel");const auto sentinel=Pixels(native.Get(),target.Get(),960,540);
            auto reject=[&](const ReconstructionSceneSettings& bad,HRESULT expected){const auto before=context.Stats();const auto submitted=context.ReconstructionStats().submitted;
                Need(context.RenderReconstruction(source.Get(),target.Get(),quality,bad)==expected,"unsafe SDK input accepted");
                const auto after=context.Stats();Need(context.SafeForD3D9()&&before.checkouts==after.checkouts&&after.checkouts==after.returns&&context.ReconstructionStats().submitted==submitted,"rejected SDK input submitted or checked out");
                Need(Pixels(native.Get(),target.Get(),960,540)==sentinel,"rejected SDK input changed output");++rejected;};
            for(UINT proof=1;proof<=Temporal::DynamicMotionAndReactive;proof<<=1){auto bad=input;bad.frame.proofs&=~proof;reject(bad,S_FALSE);}
            auto bad=input;bad.frame.proofs|=64;reject(bad,S_FALSE);bad=input;bad.frame.jitter_x=bad.frame.jitter_y=0;reject(bad,S_FALSE);
            bad=input;bad.frame.jitter_x=std::numeric_limits<float>::quiet_NaN();reject(bad,S_FALSE);bad=input;bad.geometry_motion_frame=0;reject(bad,E_INVALIDARG);
            bad=input;bad.frame.width=639;reject(bad,E_INVALIDARG);bad=input;bad.reactive=source.Get();reject(bad,E_INVALIDARG);
            bad=input;bad.pre_exposure=0;reject(bad,E_INVALIDARG);bad=input;bad.pre_exposure=std::numeric_limits<float>::infinity();reject(bad,E_INVALIDARG);
            bad=input;bad.frame.jitter_phases=8;reject(bad,S_FALSE);
        }
        const auto rendered=scene.BeginUi(quality,nullptr,&input);const auto observed=context.Stats();std::fprintf(stderr,"interop frame=%u result=%08lx applied=%llu fallback=%llu checkouts=%llu returns=%llu\n",frame,rendered,observed.reconstruction_applied,observed.reconstruction_fallbacks,observed.checkouts,observed.returns);
        Need(scene.Stats().reconstruction_result==S_OK&&scene.Stats().temporal_result==S_FALSE,"SDK scene routing did not select exactly one temporal pass");
        Need(rendered==S_OK,"D3D9 scene reconstruction did not apply");Need(context.SafeForD3D9(),"SDK left D3D9 resource checked out");const auto output=Pixels(native.Get(),target.Get(),960,540);
        HR(context.Render(source.Get(),reference.Get(),quality),"interop spatial reference");const auto baseline=Pixels(native.Get(),reference.Get(),960,540);for(size_t i=0;i<output.size();i+=4){if(output[i+3]!=baseline[i+3])std::fprintf(stderr,"interop alpha pixel=%zu actual=%u reference=%u\n",i/4,output[i+3],baseline[i+3]);Need(output[i+3]==baseline[i+3],"D3D9 SDK alpha mismatch");++alpha;
            if(!previous.empty()&&std::memcmp(output.data()+i,previous.data()+i,3))++changed;}previous=output;
        const D3DRECT stroke{21,3,22,528};HR(scene.Clear(1,&stroke,D3DCLEAR_TARGET,0x7fffffff,1,0),"native SDK UI stroke");const auto ui=Pixels(native.Get(),target.Get(),960,540);
        for(UINT y=0;y<540;++y)for(UINT x=0;x<960;++x){const auto at=(static_cast<size_t>(y)*960+x)*4;const unsigned char expected_ui[4]{255,255,255,127};
            Need(!std::memcmp(ui.data()+at,x==21&&y>=3&&y<528?expected_ui:output.data()+at,4),"SDK UI was filtered or scene pixels changed");++ui_pixels;}
        HR(context.WaitForIdle(10000),"SDK idle wait");Need(context.ReconstructionReady(),"ordinary idle wait destroyed SDK history");}
    const auto stats=context.Stats();const auto sdk=context.ReconstructionStats();Need(stats.reconstruction_applied==4&&stats.checkouts==stats.returns&&!stats.failed_returns&&sdk.applied==4&&changed>100,"interop frame/publication counters");
    HR(context.Drain(10000),"interop SDK drain");Need(!context.ReconstructionReady(),"SDK session remained ready after drain");
    ReconstructionSceneSettings absent;absent.frame.enabled=true;absent.frame.proofs=Temporal::AllProofs;absent.frame.sequence=5;absent.frame.projection_epoch=2;absent.frame.jitter_y=.1f;
    HR(scene.BeginFrame(),"SDK absent scene begin");Need(scene.BeginUi(quality,nullptr,&absent)==S_OK&&scene.Stats().reconstruction_result==S_FALSE&&scene.Stats().reconstruction_fallbacks==1,"missing SDK scene did not use spatial fallback");++rejected;
    Need(Pixels(native.Get(),target.Get(),960,540)==Pixels(native.Get(),reference.Get(),960,540),"spatial fallback after SDK shutdown changed output");
    Need(scene.Stats().reconstruction_frames==4&&scene.Stats().temporal_frames==0&&scene.Stats().ui_width==960&&scene.Stats().ui_height==540,"SDK/native UI scene counters");
    HR(scene.Shutdown(),"SDK scene shutdown");HR(context.Shutdown(10000),"interop SDK/context shutdown");std::ostringstream result;result<<"{\"passed\":true,\"producer_x86\":true,\"sdk_executed\":true,\"game_executed\":false,\"frames\":4,\"scene_sdk_routing\":true,\"native_ui_pixels\":"<<ui_pixels<<",\"rejected_inputs\":"<<rejected<<",\"spatial_fallback_exact\":true,\"alpha_pixels\":"<<alpha<<",\"changed_rgb_pixels\":"<<changed
        <<",\"checkouts\":"<<stats.checkouts<<",\"returns\":"<<stats.returns<<",\"native_alpha_exact\":true,\"selected\":\""<<sdk.provider.data()<<"\",\"checks\":"<<checks<<"}\n";Report(L"producer-result.private.json",result.str());DestroyWindow(window);return 0;
}
}
int wmain(int argc,wchar_t** argv){try{if(argc!=7||wcscmp(argv[1],L"--producer"))return 2;const auto pid=Number(argv[2]),backend=Number(argv[5]);Need(pid<=UINT32_MAX&&backend>=1&&backend<=5,"interop PID/backend");return Run(static_cast<DWORD>(pid),Number(argv[3]),Nonce(argv[4]),static_cast<UINT>(backend),argv[6]);}catch(const std::exception& error){std::fprintf(stderr,"SDK D3D9 interop: %s (win32=%lu)\n",error.what(),GetLastError());return 20;}}
