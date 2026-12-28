// Part of on12_spatial_hook.cpp: worker presentation, frame generation, limiter.
// Owns: the presentation policy, the frame limiter and the copies of finished frames.
#pragma once
#include "on12_loading_control.h"

namespace {
// Worker presentation / frame generation (see FramePresent, on12_worker_presentation.h).
On12Graphics::WorkerPresentation presentation;DWORD fg_sequence=0,fg_queue=2,fg_swap_latency=0;
// Own frame limiter (v5 command): replaces dxwrapper's fixed cap, see on12_frame_limiter.h.
On12Graphics::Pacing::FrameLimiter frame_limiter;
// Frames shown without generation inputs, and the restarts of generation after them.
std::uint64_t fg_off_frames=0,fg_resets=0,fg_applied_seen=0;bool fg_continuous=false;
ComPtr<IDirect3DSurface9> fg_surface,fg_hudless_surface;std::uint64_t fg_hudless_frame=0;LARGE_INTEGER fg_last_present{};
// Shows the frames D3D9 refuses to present (RTX notebooks with the display on the integrated GPU).
On12Graphics::OwnPresent own_present;bool runtime_refused=false;
// Runtime external-presentation control; size 0 when the runtime lacks it.
On12PresentationControl::Packet PresentationQuery(HWND window=nullptr,int external=-1);

// Frame generation (on12-frame-generation.private.command, v2: generation
// 0 off / 1 on / 2 automatic, hudless 0/1). While active, the SDK worker owns
// the only swap chain of the top-level game window and presents every finished
// frame plus generated frames; D3D9 keeps calling Present, which our runtime
// turns into a flush for that window (WePlayOn12PresentationControl).
On12PresentationControl::Packet PresentationQuery(HWND window,int external){
    using Control=DWORD(WINAPI*)(void*);static const auto control=reinterpret_cast<Control>(GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12PresentationControl"));
    On12PresentationControl::Packet p;if(external>=0){p.operation=On12PresentationControl::Set;p.window=static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(window));p.external=static_cast<std::uint32_t>(external);}
    if(!control){p.size=0;return p;}const auto status=control(&p);if(status!=On12PresentationControl::Accepted)p.size=0;return p;}
// Loading aids of the runtime (WePlayOn12Loading, on12_loading_control.h): all
// on unless switched off; the file of known pipelines lies in the On12 cache
// folder beside this session's folder. Size 0: the runtime has none.
On12Loading::Packet LoadingAids(int off=-1)noexcept{
    using Control=DWORD(WINAPI*)(void*);static const auto control=reinterpret_cast<Control>(GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12Loading"));
    On12Loading::Packet p{};if(!control)return p;p.size=sizeof(p);p.version=1;
    if(off>=0){p.set=1;p.flags=On12Loading::All&~static_cast<std::uint32_t>(off);
        const auto folder=directory.substr(0,directory.find_last_of(L'\\'))+L"\\On12",file=folder+L"\\known-pipelines.bin";const auto attributes=GetFileAttributesW(folder.c_str());
        if(attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_DIRECTORY)&&!(attributes&FILE_ATTRIBUTE_REPARSE_POINT)&&file.size()<std::size(p.path))file.copy(p.path,file.size());}
    if(control(&p))p=On12Loading::Packet{};return p;}
// Cheaper draws of the runtime (WePlayOn12Draws, on12_draw_switches.h): off
// names the aids to do without, -1 only asks. Returns those in force, -1: none.
int DrawAids(int off=-1)noexcept{
    using Control=DWORD(WINAPI*)(DWORD);static const auto control=reinterpret_cast<Control>(GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12Draws"));
    return control?static_cast<int>(control(off<0?~0u:3u&~static_cast<DWORD>(off))):-1;}
void FrameGenerationCommand()noexcept {
    static bool opened=false;if(!opened){opened=true;(void)LoadingAids(0);}
    // pacing: 0 SDK default, 1 hybrid sleep (recommended); debug: bit 0 present only generated
    // frames, bit 1 no motion of small movers from the picture, bits 2 to 5 the runtime
    // without one of its loading aids (On12Loading flags), bits 6 and 7 without one of
    // its cheaper draws (64 settled transitions, 128 equal constants); all for comparison.
    // v4 adds queue: frames the game may have in flight to the worker (1 or 2;
    // v3 keeps 2), and swap_latency: frames the worker's FFX swap chain may hold
    // (0 unbounded as in v3, 1 bounded by its frame latency waitable).
    // Pacing, debug, queue and swap_latency apply from the next binding.
    // v5 adds the host's frame limiter: limiter 0/1, preferred frames/s, and the
    // release point inside a refresh period in thousandths.
    struct Command{DWORD size=36,version=4,sequence=0,generation=0,hudless=1,pacing=1,debug=0,queue=2,swap_latency=0,limiter=0,preferred=60,phase=100;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-frame-generation.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||(size.QuadPart!=28&&size.QuadPart!=36&&size.QuadPart!=48)
        ||!ReadFile(file.value,&command,static_cast<DWORD>(size.QuadPart),&read,nullptr)||read!=size.QuadPart||command.size!=read||command.version!=(read==48?5u:read==36?4u:3u)
        ||command.generation>2||command.hudless>1||command.pacing>1||command.debug>255||command.queue<1||command.queue>On12Graphics::Reconstruction::PresentWire::Depth||command.swap_latency>1||command.limiter>1||command.preferred<20||command.preferred>240||command.phase>999||command.sequence<=fg_sequence)return;
    namespace P=On12Graphics::Reconstruction::PresentWire;
    fg_sequence=command.sequence;fg_queue=command.queue;fg_swap_latency=command.swap_latency;presentation.Configure(command.generation,command.hudless!=0,(command.pacing?P::HybridPacing:0u)|(command.debug&1?P::DebugGeneratedOnly:0u)|(command.debug&2?0u:P::MoverMotion)|(command.swap_latency?P::FrameLatency:0u)|P::ShownFeedback);
    (void)LoadingAids(static_cast<int>(command.debug>>2&15));(void)DrawAids(static_cast<int>(command.debug>>6));
    frame_limiter.Configure(command.limiter!=0,command.generation,command.preferred,command.phase/1000.0);
}
// The device window must be the game's own top-level window, used windowed,
// and owned by this (the presenting) thread.
HWND FrameGenerationWindow(std::uint32_t& reason){
    ComPtr<IDirect3DSwapChain9> chain;D3DPRESENT_PARAMETERS pp{};D3DDEVICE_CREATION_PARAMETERS cp{};auto* raw=context->NativeDevice();reason=0;
    HWND window=nullptr;if(SUCCEEDED(raw->GetSwapChain(0,&chain))&&SUCCEEDED(chain->GetPresentParameters(&pp))){if(!pp.Windowed){reason=On12Graphics::WorkerPresentation::Fullscreen;return nullptr;}window=pp.hDeviceWindow;}
    if(!window&&SUCCEEDED(raw->GetCreationParameters(&cp)))window=cp.hFocusWindow;
    if(!window||!IsWindow(window)){reason=On12Graphics::WorkerPresentation::NoWindow;return nullptr;}
    if(GetAncestor(window,GA_ROOT)!=window||GetWindowThreadProcessId(window,nullptr)!=GetCurrentThreadId()){reason=On12Graphics::WorkerPresentation::NotTopLevel;return nullptr;}return window;
}
// D3D9 copy of a back-buffer-sized surface into a reusable A8R8G8B8 target
// (the back buffer is X8R8G8B8; the shared slots are B8G8R8A8).
HRESULT CopyFrame(IDirect3DSurface9* source,ComPtr<IDirect3DSurface9>& target){
    auto* raw=context->NativeDevice();D3DSURFACE_DESC desc{};auto hr=source->GetDesc(&desc);if(FAILED(hr))return hr;
    if(target){D3DSURFACE_DESC current{};target->GetDesc(&current);if(current.Width!=desc.Width||current.Height!=desc.Height)target.Reset();}
    if(!target){hr=raw->CreateRenderTarget(desc.Width,desc.Height,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&target,nullptr);if(FAILED(hr))return hr;}
    return raw->StretchRect(source,nullptr,target.Get(),nullptr,D3DTEXF_NONE);
}
// The copy surfaces belong to this process: the worker only reads the
// session's shared slots, so they can go whenever presentation stops, also
// when the stop itself failed. Kept past Stop(), they would be released by a
// static destructor during ExitProcess, where D3D9 waits for threads that are
// already gone (exit hang after a worker crash), and would block device Reset.
void DropFrameCopies()noexcept{fg_surface.Reset();fg_hudless_surface.Reset();fg_hudless_frame=0;}
// The policy's view of this process: frame context plus the runtime export.
class HostPresentation final:public On12Graphics::WorkerPresentationTarget {
public:
    bool SessionReady()override{return context&&context->ReconstructionReady();}
    bool Bound()override{return context&&context->FramePresentReady();}
    bool MarkExternal(HWND window,bool external)override{return PresentationQuery(window,external?1:0).size!=0;}
    std::uint32_t RuntimeReleases()override{return PresentationQuery().releases;}
    std::uint32_t RuntimeSuppressed()override{return PresentationQuery().suppressed;}
    bool GiveUpOwnPresent()override{if(runtime_refused)own_present.Release();return runtime_refused;}
    HRESULT Bind(HWND window,std::uint32_t generation,std::uint32_t flags,std::array<char,64>* provider)override{fg_last_present={};return context->InitializeFramePresent(window,generation,flags,fg_queue,provider);}
    HRESULT Control(std::uint32_t generation)override{return context->ControlFramePresent(generation);}
    HRESULT Present(float frame_ms,bool hudless)override{
        ComPtr<IDirect3DSurface9> back;auto hr=context->NativeDevice()->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back);if(SUCCEEDED(hr))hr=CopyFrame(back.Get(),fg_surface);if(FAILED(hr))return hr;
        return context->PresentCopy(fg_surface.Get(),hudless?fg_hudless_surface.Get():nullptr,frame_ms,250);}
    HRESULT Stop()override{const auto hr=context?context->StopFramePresent():S_OK;DropFrameCopies();return hr;}
    bool WorkerExited()override{return !context||context->FrameWorkerExited();}
};
HostPresentation host_presentation;
void ReleasePresentation()noexcept{presentation.Release(host_presentation);DropFrameCopies();own_present.Release();}
// After D3D9 Present: the result the caller goes on with.
HRESULT PresentRefused(HRESULT presented)noexcept{
    runtime_refused=On12Graphics::OwnPresent::Refused(presented);
    if(!runtime_refused){if(own_present.Active())own_present.Release();return presented;}
    // The worker shows the frame, or still holds the window.
    if(presentation.Current()==On12Graphics::WorkerPresentation::State::Worker||presentation.Current()==On12Graphics::WorkerPresentation::State::Releasing)return S_OK;
    std::uint32_t reason=0;HWND window=FrameGenerationWindow(reason);if(!window)return presented;
    ComPtr<IDirect3DSwapChain9> chain;D3DPRESENT_PARAMETERS pp{};auto* raw=context->NativeDevice();
    if(FAILED(raw->GetSwapChain(0,&chain))||FAILED(chain->GetPresentParameters(&pp)))return presented;
    return SUCCEEDED(own_present.Present(raw,window,pp.PresentationInterval==D3DPRESENT_INTERVAL_IMMEDIATE))?S_OK:presented;
}
// After the scene is composed, before the first UI draw: the HUD-less frame.
void CaptureHudless()noexcept{
    if(!presentation.WantsHudless()||!context)return;ComPtr<IDirect3DSurface9> back;
    if(SUCCEEDED(context->NativeDevice()->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back))&&SUCCEEDED(CopyFrame(back.Get(),fg_hudless_surface)))fg_hudless_frame=presents+1;
}
// Called on the owner thread inside Present after the UI, before D3D9 Present.
void FramePresent()noexcept{
    if(frame_limiter.Enabled()){std::uint32_t ignored=0;HWND window=context?FrameGenerationWindow(ignored):nullptr;{const StartScope time(StartPart::Limiter);frame_limiter.Wait(window);}frame_limiter.Shown(presentation.Active()&&context->ReconstructionReady()?context->ReconstructionStats().shown:0);
        presentation.Resolve(frame_limiter.Current().refreshes!=0,frame_limiter.Current().generate);}
    else presentation.Resolve(false,false);
    const auto applied=Stats().reconstruction_applied;const bool inputs=applied!=fg_applied_seen;fg_applied_seen=applied;
    if(presentation.Active()){if(!inputs)++fg_off_frames;else if(!fg_continuous)++fg_resets;fg_continuous=inputs;}else fg_continuous=false;
    if(!presentation.Generation()&&presentation.Current()==On12Graphics::WorkerPresentation::State::Native)return;
    std::uint32_t reason=0;HWND window=context?FrameGenerationWindow(reason):nullptr;
    LARGE_INTEGER now{},frequency{};QueryPerformanceCounter(&now);QueryPerformanceFrequency(&frequency);
    const float frame_ms=fg_last_present.QuadPart&&frequency.QuadPart?static_cast<float>(1000.0*static_cast<double>(now.QuadPart-fg_last_present.QuadPart)/static_cast<double>(frequency.QuadPart)):16.7f;fg_last_present=now;
    presentation.Frame(host_presentation,window,reason,window&&IsIconic(window),frame_ms,fg_hudless_frame==presents);
}
}
