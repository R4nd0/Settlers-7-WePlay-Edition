#include "on12_frame_generation.h"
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
    UINT width=0,height=0,render_width=0,render_height=0;DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;std::uint64_t frame_id=0;DWORD owner=0;bool recorded=false;
    static ffxReturnCode_t Generate(ffxDispatchDescFrameGeneration* params,void* user){auto* self=static_cast<Impl*>(user);return self->dispatch(&self->fg_context,&params->header);}
};
FramePresenter::FramePresenter()=default;
FramePresenter::~FramePresenter(){
    // A failed worker is retired as a process; never unload live SDK code.
    if(impl_&&(impl_->swap_context||impl_->fg_context))static_cast<void>(impl_.release());
}
HRESULT FramePresenter::Initialize(ID3D12Device* device,ID3D12CommandQueue* queue,const std::wstring& loader,HWND window,UINT width,UINT height,DXGI_FORMAT format,UINT render_width,UINT render_height,std::uint32_t depth_flags,bool legacy){
    if(impl_||!device||!queue||!window||!width||!height||!render_width||!render_height||render_width>width||render_height>height||(format!=DXGI_FORMAT_B8G8R8A8_UNORM&&format!=DXGI_FORMAT_R8G8B8A8_UNORM)||depth_flags>3)return E_INVALIDARG;
    auto s=std::make_unique<Impl>();s->device=device;s->queue=queue;s->width=width;s->height=height;s->render_width=render_width;s->render_height=render_height;s->format=format;s->owner=GetCurrentThreadId();
    s->module=LoadLibraryExW(loader.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);if(!s->module)return HRESULT_FROM_WIN32(GetLastError());
    s->create=reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(s->module,"ffxCreateContext"));s->destroy=reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(s->module,"ffxDestroyContext"));
    s->configure=reinterpret_cast<PfnFfxConfigure>(GetProcAddress(s->module,"ffxConfigure"));s->query=reinterpret_cast<PfnFfxQuery>(GetProcAddress(s->module,"ffxQuery"));
    s->dispatch=reinterpret_cast<PfnFfxDispatch>(GetProcAddress(s->module,"ffxDispatch"));
    if(!s->create||!s->destroy||!s->configure||!s->query||!s->dispatch)return E_NOINTERFACE;
    ComPtr<IDXGIFactory4> factory;auto hr=CreateDXGIFactory2(0,IID_PPV_ARGS(&factory));if(FAILED(hr))return hr;
    DXGI_SWAP_CHAIN_DESC1 d{};d.Width=width;d.Height=height;d.Format=format;d.SampleDesc.Count=1;d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;d.BufferCount=3;
    d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;d.Flags=DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    IDXGISwapChain4* raw=nullptr;ffxCreateContextDescFrameGenerationSwapChainForHwndDX12 sc{};sc.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_FOR_HWND_DX12;
    sc.swapchain=&raw;sc.hwnd=window;sc.desc=&d;sc.fullscreenDesc=nullptr;sc.dxgiFactory=factory.Get();sc.gameQueue=queue;
    ffxCreateContextDescFrameGenerationSwapChainVersionDX12 scv{};scv.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_VERSION_DX12;scv.version=FFX_FRAMEGENERATION_SWAPCHAIN_DX12_VERSION;sc.header.pNext=&scv.header;
    ffxOverrideVersion swap_override{};if(legacy){swap_override.header.type=FFX_API_DESC_TYPE_OVERRIDE_VERSION;swap_override.versionId=Provider(s->query,device,FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_FOR_HWND_DX12,"3.1.");
        if(!swap_override.versionId)return DXGI_ERROR_UNSUPPORTED;scv.header.pNext=&swap_override.header;}
    info_.last_result=static_cast<std::int32_t>(s->create(&s->swap_context,&sc.header,nullptr));s->swap.Attach(raw);impl_=std::move(s);auto& t=*impl_;
    if(info_.last_result!=FFX_API_RETURN_OK||!t.swap)return E_FAIL;
    ffxQueryGetProviderVersion sv{};sv.header.type=FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;if(t.query(&t.swap_context,&sv.header)==FFX_API_RETURN_OK&&sv.versionName)info_.swapchain=sv.versionName;
    ffxCreateContextDescFrameGeneration c{};c.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;c.displaySize={width,height};c.maxRenderSize={render_width,render_height};
    c.backBufferFormat=ffxApiGetSurfaceFormatDX12(format);c.flags=((depth_flags&Reversed)?FFX_FRAMEGENERATION_ENABLE_DEPTH_INVERTED:0u)|((depth_flags&Infinite)?FFX_FRAMEGENERATION_ENABLE_DEPTH_INFINITE:0u);
    ffxCreateBackendDX12Desc b{};b.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;b.device=device;c.header.pNext=&b.header;
    ffxCreateContextDescFrameGenerationVersion cv{};cv.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION;cv.version=FFX_FRAMEGENERATION_VERSION;b.header.pNext=&cv.header;
    ffxOverrideVersion fg_override{};if(legacy){fg_override.header.type=FFX_API_DESC_TYPE_OVERRIDE_VERSION;fg_override.versionId=Provider(t.query,device,FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION,"3.1.");
        if(!fg_override.versionId)return DXGI_ERROR_UNSUPPORTED;cv.header.pNext=&fg_override.header;}
    info_.last_result=static_cast<std::int32_t>(t.create(&t.fg_context,&c.header,nullptr));if(info_.last_result!=FFX_API_RETURN_OK||!t.fg_context)return E_FAIL;
    ffxQueryGetProviderVersion fv{};fv.header.type=FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;if(t.query(&t.fg_context,&fv.header)==FFX_API_RETURN_OK&&fv.versionName)info_.provider=fv.versionName;
    return S_OK;
}
HRESULT FramePresenter::Record(ID3D12GraphicsCommandList* list,const GenerationInputs& in){
    if(!impl_||!impl_->fg_context||!list||!in.color||impl_->recorded)return E_UNEXPECTED;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    const auto cd=in.color->GetDesc();if(cd.Width!=s.width||cd.Height!=s.height||cd.Format!=s.format)return E_INVALIDARG;
    const bool inputs=in.depth&&in.motion;
    if(inputs){const auto dd=in.depth->GetDesc(),md=in.motion->GetDesc();if(dd.Width!=s.render_width||dd.Height!=s.render_height||md.Width!=s.render_width||md.Height!=s.render_height)return E_INVALIDARG;}
    ++s.frame_id;
    ffxConfigureDescFrameGeneration cfg{};cfg.header.type=FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;cfg.swapChain=s.swap.Get();cfg.frameGenerationCallback=&Impl::Generate;cfg.frameGenerationCallbackUserContext=&s;
    cfg.frameGenerationEnabled=inputs;cfg.allowAsyncWorkloads=false;cfg.generationRect={0,0,static_cast<int>(s.width),static_cast<int>(s.height)};cfg.frameID=s.frame_id;
    info_.last_result=static_cast<std::int32_t>(s.configure(&s.fg_context,&cfg.header));if(info_.last_result!=FFX_API_RETURN_OK)return E_FAIL;if(inputs)++info_.generated_enabled;
    ComPtr<ID3D12Resource> back;auto hr=s.swap->GetBuffer(s.swap->GetCurrentBackBufferIndex(),IID_PPV_ARGS(&back));if(FAILED(hr))return hr;
    Transition(list,in.color,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);Transition(list,back.Get(),D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(back.Get(),in.color);
    Transition(list,back.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PRESENT);Transition(list,in.color,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
    if(inputs){
        Transition(list,in.depth,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);Transition(list,in.motion,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        ffxDispatchDescFrameGenerationPrepareV2 p{};p.header.type=FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;p.frameID=s.frame_id;p.commandList=list;p.renderSize={s.render_width,s.render_height};
        p.jitterOffset={in.jitter_x,in.jitter_y};p.motionVectorScale={1,1};p.frameTimeDelta=in.frame_ms;p.reset=in.reset;p.cameraNear=in.near_plane;p.cameraFar=in.far_plane;
        p.cameraFovAngleVertical=in.fov_y;p.viewSpaceToMetersFactor=in.units_to_meters;
        p.depth=ffxApiGetResourceDX12(in.depth,FFX_API_RESOURCE_STATE_COMPUTE_READ);p.motionVectors=ffxApiGetResourceDX12(in.motion,FFX_API_RESOURCE_STATE_COMPUTE_READ);
        p.cameraUp[1]=1;p.cameraRight[0]=1;p.cameraForward[2]=1;
        info_.last_result=static_cast<std::int32_t>(s.dispatch(&s.fg_context,&p.header));
        Transition(list,in.depth,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COMMON);Transition(list,in.motion,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COMMON);
        if(info_.last_result!=FFX_API_RETURN_OK)return E_FAIL;}
    s.recorded=true;return S_OK;
}
HRESULT FramePresenter::Present(){
    if(!impl_||!impl_->recorded)return E_UNEXPECTED;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;s.recorded=false;
    const auto hr=s.swap->Present(0,DXGI_PRESENT_ALLOW_TEARING);if(SUCCEEDED(hr))++info_.presented;return hr;
}
void FramePresenter::Adopt(){if(impl_)impl_->owner=GetCurrentThreadId();}
HRESULT FramePresenter::Shutdown(){
    if(!impl_)return S_OK;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    if(s.fg_context){ffxConfigureDescFrameGeneration cfg{};cfg.header.type=FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;cfg.swapChain=s.swap.Get();cfg.frameGenerationEnabled=false;cfg.frameID=++s.frame_id;
        s.configure(&s.fg_context,&cfg.header);s.destroy(&s.fg_context,nullptr);s.fg_context=nullptr;}
    s.swap.Reset();if(s.swap_context){s.destroy(&s.swap_context,nullptr);s.swap_context=nullptr;}
    if(s.module){FreeLibrary(s.module);s.module=nullptr;}impl_.reset();return S_OK;
}
}
