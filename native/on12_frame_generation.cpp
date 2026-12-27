#include "on12_frame_generation.h"
#include "on12_dlss_generation.h"
#include "on12_frame_pacing_policy.h"
#include "on12_reconstruction_depth.h"
#include <wrl/client.h>
#include <limits>
#include <vector>
#include <cstring>
#pragma warning(push,0)
#include <api/include/ffx_api.h>
#include <api/include/ffx_api_types.h>
#include <api/include/dx12/ffx_api_dx12.h>
#include <framegeneration/include/ffx_framegeneration.h>
#include <framegeneration/include/dx12/ffx_api_framegeneration_dx12.h>
#pragma warning(pop)

namespace On12Graphics::Reconstruction {
using Microsoft::WRL::ComPtr;
namespace {
// Version id of the first provider whose name starts with prefix, 0 if none.
std::uint64_t Provider(PfnFfxQuery query,ID3D12Device* device,std::uint64_t type,const char* prefix){
    ffxQueryDescGetVersions v{};v.header.type=FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;v.createDescType=type;v.device=device;std::uint64_t count=0;v.outputCount=&count;
    if(query(nullptr,&v.header)!=FFX_API_RETURN_OK||!count||count>64)return 0;std::vector<std::uint64_t> ids(static_cast<size_t>(count));std::vector<const char*> names(static_cast<size_t>(count));
    v.versionIds=ids.data();v.versionNames=names.data();if(query(nullptr,&v.header)!=FFX_API_RETURN_OK)return 0;
    for(size_t n=0;n<count&&n<ids.size();++n)if(names[n]&&!strncmp(names[n],prefix,strlen(prefix)))return ids[n];return 0;
}
void Transition(ID3D12GraphicsCommandList* list,ID3D12Resource* r,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
    D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after};list->ResourceBarrier(1,&b);}
}
struct FramePresenter::Impl {
    HMODULE module=nullptr;PfnFfxCreateContext create=nullptr;PfnFfxDestroyContext destroy=nullptr;PfnFfxConfigure configure=nullptr;PfnFfxQuery query=nullptr;PfnFfxDispatch dispatch=nullptr;
    ComPtr<ID3D12Device> device;ComPtr<ID3D12CommandQueue> queue;ComPtr<IDXGISwapChain4> swap;ffxContext swap_context=nullptr,fg_context=nullptr;
    PresenterConfig config;std::uint64_t frame_id=0;DWORD owner=0;bool recorded=false;HANDLE latency=nullptr;DlssGenerator generator;std::uint64_t delivered=0;
    static ffxReturnCode_t Generate(ffxDispatchDescFrameGeneration* params,void* user){auto* self=static_cast<Impl*>(user);return self->dispatch(&self->fg_context,&params->header);}
    // The DLSS frame was computed in Record's list; the swap chain only takes it over.
    static ffxReturnCode_t Deliver(ffxDispatchDescFrameGeneration* params,void* user){auto* self=static_cast<Impl*>(user);
        auto* list=static_cast<ID3D12GraphicsCommandList*>(params->commandList);auto* target=static_cast<ID3D12Resource*>(params->outputs[0].resource);auto* made=self->generator.Output();
        if(!list||!target||!made||params->numGeneratedFrames!=1)return FFX_API_RETURN_ERROR_PARAMETER;
        const auto state=params->outputs[0].state==FFX_API_RESOURCE_STATE_UNORDERED_ACCESS?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:params->outputs[0].state==FFX_API_RESOURCE_STATE_COPY_DEST?D3D12_RESOURCE_STATE_COPY_DEST:D3D12_RESOURCE_STATE_COMMON;
        Transition(list,made,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);if(state!=D3D12_RESOURCE_STATE_COPY_DEST)Transition(list,target,state,D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(target,made);
        if(state!=D3D12_RESOURCE_STATE_COPY_DEST)Transition(list,target,D3D12_RESOURCE_STATE_COPY_DEST,state);Transition(list,made,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);++self->delivered;return FFX_API_RETURN_OK;}
};
FramePresenter::FramePresenter()=default;
FramePresenter::~FramePresenter(){
    // A failed worker is retired as a process; never unload live SDK code.
    if(impl_&&(impl_->swap_context||impl_->fg_context))static_cast<void>(impl_.release());
}
HRESULT FramePresenter::Initialize(ID3D12Device* device,ID3D12CommandQueue* queue,const std::wstring& loader,const PresenterConfig& wanted){
    auto c=wanted;
    if(impl_||!device||!queue||!c.window||!c.width||!c.height||!c.render_width||!c.render_height||c.render_width>c.width||c.render_height>c.height
        ||(c.format!=DXGI_FORMAT_B8G8R8A8_UNORM&&c.format!=DXGI_FORMAT_R8G8B8A8_UNORM)||c.depth_flags>3||c.pacing>FramePacing::HybridSleep)return E_INVALIDARG;
    auto s=std::make_unique<Impl>();s->device=device;s->queue=queue;s->config=c;s->owner=GetCurrentThreadId();
    s->module=LoadLibraryExW(loader.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);if(!s->module)return HRESULT_FROM_WIN32(GetLastError());
    s->create=reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(s->module,"ffxCreateContext"));s->destroy=reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(s->module,"ffxDestroyContext"));
    s->configure=reinterpret_cast<PfnFfxConfigure>(GetProcAddress(s->module,"ffxConfigure"));s->query=reinterpret_cast<PfnFfxQuery>(GetProcAddress(s->module,"ffxQuery"));
    s->dispatch=reinterpret_cast<PfnFfxDispatch>(GetProcAddress(s->module,"ffxDispatch"));
    if(!s->create||!s->destroy||!s->configure||!s->query||!s->dispatch)return E_NOINTERFACE;
    // DLSS replaces only the generated picture. AMD's analytic version stays ready
    // underneath: it runs on every card and takes over if DLSS ever fails.
    if(c.dlss){info_.dlss_result=static_cast<std::int32_t>(s->generator.Initialize(device,queue,c));info_.dlss=info_.dlss_result==S_OK;if(info_.dlss)s->config.legacy=c.legacy=true;}
    const auto version=Provider(s->query,device,FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION,c.legacy?"3.1.":"4.");if(!version||(c.hide_ml&&!c.legacy))return DXGI_ERROR_UNSUPPORTED;
    ComPtr<IDXGIFactory4> factory;auto hr=CreateDXGIFactory2(0,IID_PPV_ARGS(&factory));if(FAILED(hr))return hr;
    DXGI_SWAP_CHAIN_DESC1 d{};d.Width=c.width;d.Height=c.height;d.Format=c.format;d.SampleDesc.Count=1;d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;d.BufferCount=3;
    d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;d.Flags=DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING|(c.max_frame_latency?DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT:0u);
    IDXGISwapChain4* raw=nullptr;ffxCreateContextDescFrameGenerationSwapChainForHwndDX12 sc{};sc.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_FOR_HWND_DX12;
    sc.swapchain=&raw;sc.hwnd=c.window;sc.desc=&d;sc.fullscreenDesc=nullptr;sc.dxgiFactory=factory.Get();sc.gameQueue=queue;
    ffxCreateContextDescFrameGenerationSwapChainVersionDX12 scv{};scv.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_VERSION_DX12;scv.version=FFX_FRAMEGENERATION_SWAPCHAIN_DX12_VERSION;sc.header.pNext=&scv.header;
    ffxOverrideVersion swap_override{};if(c.legacy){swap_override.header.type=FFX_API_DESC_TYPE_OVERRIDE_VERSION;swap_override.versionId=Provider(s->query,device,FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_FOR_HWND_DX12,"3.1.");
        if(!swap_override.versionId)return DXGI_ERROR_UNSUPPORTED;scv.header.pNext=&swap_override.header;}
    info_.last_result=static_cast<std::int32_t>(s->create(&s->swap_context,&sc.header,nullptr));s->swap.Attach(raw);impl_=std::move(s);auto& t=*impl_;
    if(info_.last_result!=FFX_API_RETURN_OK||!t.swap)return E_FAIL;
    // The window belongs to the game process: DXGI must not resize it, change
    // its style or react to Alt+Enter on its behalf.
    hr=factory->MakeWindowAssociation(c.window,DXGI_MWA_NO_WINDOW_CHANGES|DXGI_MWA_NO_ALT_ENTER);if(FAILED(hr))return hr;
    // Without a bound the FFX swap chain accepts frames until its internal ring
    // is full, and every queued frame is display latency.
    if(c.max_frame_latency){hr=t.swap->SetMaximumFrameLatency(c.max_frame_latency);if(FAILED(hr))return hr;t.latency=t.swap->GetFrameLatencyWaitableObject();if(!t.latency)return E_NOINTERFACE;info_.frame_latency=c.max_frame_latency;}
    ffxQueryGetProviderVersion sv{};sv.header.type=FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;if(t.query(&t.swap_context,&sv.header)==FFX_API_RETURN_OK&&sv.versionName)info_.swapchain=sv.versionName;
    if(c.pacing==FramePacing::HybridSleep){
        // Sleep between presents instead of spinning; AMD's tuning set B keeps
        // the rate from sticking low after complex scenes.
        FfxApiSwapchainFramePacingTuning tuning{};tuning.safetyMarginInMs=0.01f;tuning.varianceFactor=0.3f;tuning.allowHybridSpin=true;tuning.hybridSpinTime=2;tuning.allowWaitForSingleObjectOnFence=false;
        ffxConfigureDescFrameGenerationSwapChainKeyValueDX12 kv{};kv.header.type=FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_KEYVALUE_DX12;kv.key=FFX_API_CONFIGURE_FG_SWAPCHAIN_KEY_FRAMEPACINGTUNING;kv.ptr=&tuning;
        info_.last_result=static_cast<std::int32_t>(t.configure(&t.swap_context,&kv.header));if(info_.last_result!=FFX_API_RETURN_OK)return E_FAIL;info_.pacing="hybrid-sleep";}
    else info_.pacing="sdk";
    ffxCreateContextDescFrameGeneration fc{};fc.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;fc.displaySize={c.width,c.height};fc.maxRenderSize={c.render_width,c.render_height};
    fc.backBufferFormat=ffxApiGetSurfaceFormatDX12(c.format);fc.flags=((c.depth_flags&Reversed)?FFX_FRAMEGENERATION_ENABLE_DEPTH_INVERTED:0u)|((c.depth_flags&Infinite)?FFX_FRAMEGENERATION_ENABLE_DEPTH_INFINITE:0u);
    ffxCreateBackendDX12Desc b{};b.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;b.device=device;fc.header.pNext=&b.header;
    ffxCreateContextDescFrameGenerationVersion cv{};cv.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION;cv.version=FFX_FRAMEGENERATION_VERSION;b.header.pNext=&cv.header;
    ffxOverrideVersion fg_override{};fg_override.header.type=FFX_API_DESC_TYPE_OVERRIDE_VERSION;fg_override.versionId=version;cv.header.pNext=&fg_override.header;
    info_.last_result=static_cast<std::int32_t>(t.create(&t.fg_context,&fc.header,nullptr));if(info_.last_result!=FFX_API_RETURN_OK||!t.fg_context)return E_FAIL;
    ffxQueryGetProviderVersion fv{};fv.header.type=FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;if(t.query(&t.fg_context,&fv.header)==FFX_API_RETURN_OK&&fv.versionName)info_.provider=fv.versionName;
    if(info_.dlss)info_.provider="DLSS-FG 310.9.16";
    return S_OK;
}
HRESULT FramePresenter::Record(ID3D12GraphicsCommandList* list,const GenerationInputs& in){
    if(!impl_||!impl_->fg_context||!list||!in.color||impl_->recorded)return E_UNEXPECTED;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;const auto& c=s.config;
    const auto cd=in.color->GetDesc();if(cd.Width!=c.width||cd.Height!=c.height||cd.Format!=c.format)return E_INVALIDARG;
    if(in.hudless){const auto hd=in.hudless->GetDesc();if(!c.hudless||hd.Width!=c.width||hd.Height!=c.height||hd.Format!=c.format)return E_INVALIDARG;}
    const bool inputs=in.depth&&in.motion;
    if(inputs){const auto dd=in.depth->GetDesc(),md=in.motion->GetDesc();if(dd.Width!=c.render_width||dd.Height!=c.render_height||md.Width!=c.render_width||md.Height!=c.render_height)return E_INVALIDARG;}
    ++s.frame_id;const bool generate=inputs&&generation_;
    bool reset=in.reset;
    if(generate&&info_.dlss){const auto made=c.dlss_fail_at==s.frame_id?E_FAIL:s.generator.Record(list,in);
        if(FAILED(made)){info_.dlss=false;info_.dlss_result=static_cast<std::int32_t>(made);reset=true;}}  // AMD from this frame on
    const bool dlss=generate&&info_.dlss;
    ffxConfigureDescFrameGeneration cfg{};cfg.header.type=FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;cfg.swapChain=s.swap.Get();cfg.frameGenerationCallback=dlss?&Impl::Deliver:&Impl::Generate;cfg.frameGenerationCallbackUserContext=&s;
    cfg.frameGenerationEnabled=generate;cfg.allowAsyncWorkloads=false;cfg.onlyPresentGenerated=generate&&c.generated_only;cfg.generationRect={0,0,static_cast<int>(c.width),static_cast<int>(c.height)};cfg.frameID=s.frame_id;
    // The HUD-less colour lets FFX take the UI from the real frame instead of interpolating it.
    if(in.hudless&&!dlss)cfg.HUDLessColor=ffxApiGetResourceDX12(in.hudless,FFX_API_RESOURCE_STATE_COMMON);
    info_.last_result=static_cast<std::int32_t>(s.configure(&s.fg_context,&cfg.header));if(info_.last_result!=FFX_API_RETURN_OK)return E_FAIL;if(generate)++info_.generated_enabled;info_.generation=generate;
    ComPtr<ID3D12Resource> back;auto hr=s.swap->GetBuffer(s.swap->GetCurrentBackBufferIndex(),IID_PPV_ARGS(&back));if(FAILED(hr))return hr;
    Transition(list,in.color,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);Transition(list,back.Get(),D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(back.Get(),in.color);
    Transition(list,back.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PRESENT);Transition(list,in.color,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
    if(generate&&!dlss){
        Transition(list,in.depth,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);Transition(list,in.motion,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        ffxDispatchDescFrameGenerationPrepareV2 p{};p.header.type=FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;p.frameID=s.frame_id;p.commandList=list;p.renderSize={c.render_width,c.render_height};
        p.jitterOffset={in.jitter_x,in.jitter_y};p.motionVectorScale={1,1};p.frameTimeDelta=in.frame_ms;p.reset=reset;p.cameraNear=in.near_plane;p.cameraFar=in.far_plane;
        p.cameraFovAngleVertical=in.fov_y;p.viewSpaceToMetersFactor=in.units_to_meters;
        p.depth=ffxApiGetResourceDX12(in.depth,FFX_API_RESOURCE_STATE_COMPUTE_READ);p.motionVectors=ffxApiGetResourceDX12(in.motion,FFX_API_RESOURCE_STATE_COMPUTE_READ);
        if(in.camera_valid){for(int i=0;i<3;++i){p.cameraPosition[i]=in.camera.position[i];p.cameraUp[i]=in.camera.up[i];p.cameraRight[i]=in.camera.right[i];p.cameraForward[i]=in.camera.forward[i];}}
        else{p.cameraUp[1]=1;p.cameraRight[0]=1;p.cameraForward[2]=1;p.reset=true;}
        info_.last_result=static_cast<std::int32_t>(s.dispatch(&s.fg_context,&p.header));
        Transition(list,in.depth,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COMMON);Transition(list,in.motion,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COMMON);
        if(info_.last_result!=FFX_API_RETURN_OK)return E_FAIL;}
    ++info_.recorded;s.recorded=true;return S_OK;
}
HRESULT FramePresenter::Present(){
    if(!impl_||!impl_->recorded)return E_UNEXPECTED;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;s.recorded=false;
    const auto hr=s.swap->Present(0,DXGI_PRESENT_ALLOW_TEARING);info_.dlss_delivered=s.delivered;if(SUCCEEDED(hr))++info_.presented;return hr;
}
HRESULT FramePresenter::WaitFrameLatency(DWORD timeout_ms){
    if(!impl_)return E_UNEXPECTED;auto& s=*impl_;if(!s.latency)return S_OK;++info_.latency_waits;
    const auto r=WaitForSingleObjectEx(s.latency,timeout_ms,TRUE);if(r==WAIT_OBJECT_0)return S_OK;if(r==WAIT_TIMEOUT){++info_.latency_timeouts;return S_FALSE;}return HRESULT_FROM_WIN32(GetLastError());
}
std::uint32_t FramePresenter::Shown(){
    if(!impl_||!impl_->swap)return 0;DXGI_FRAME_STATISTICS x{};return SUCCEEDED(impl_->swap->GetFrameStatistics(&x))?On12Graphics::Pacing::PackShown(x.PresentCount,x.PresentRefreshCount):0;
}
void FramePresenter::Adopt(){if(impl_)impl_->owner=GetCurrentThreadId();}
HRESULT FramePresenter::Shutdown(){
    if(!impl_)return S_OK;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    if(s.fg_context){ffxConfigureDescFrameGeneration cfg{};cfg.header.type=FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;cfg.swapChain=s.swap.Get();cfg.frameGenerationEnabled=false;cfg.frameID=++s.frame_id;
        s.configure(&s.fg_context,&cfg.header);}
    // Let the swap chain finish every queued real and generated present before its contexts go away.
    if(s.swap_context){ffxDispatchDescFrameGenerationSwapChainWaitForPresentsDX12 wait{};wait.header.type=FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_WAIT_FOR_PRESENTS_DX12;s.dispatch(&s.swap_context,&wait.header);}
    if(s.fg_context){s.destroy(&s.fg_context,nullptr);s.fg_context=nullptr;}
    if(s.latency){CloseHandle(s.latency);s.latency=nullptr;}
    s.generator.Shutdown();
    s.swap.Reset();if(s.swap_context){s.destroy(&s.swap_context,nullptr);s.swap_context=nullptr;}
    if(s.module){FreeLibrary(s.module);s.module=nullptr;}impl_.reset();return S_OK;
}
}
