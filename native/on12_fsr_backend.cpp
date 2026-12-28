#include "on12_fsr_backend.h"
#include "on12_fsr_parameters.h"
#include "on12_fsr_rest.h"
#include "on12_fsr_still.h"
#include <wrl/client.h>
#include <limits>
#include <cstring>
#include <cstdio>
#pragma warning(push,0)
#include <api/include/ffx_api.h>
#include <api/include/ffx_api_types.h>
#include <api/include/dx12/ffx_api_dx12.h>
#include <upscalers/include/ffx_upscale.h>
#pragma warning(pop)

namespace On12Graphics::Reconstruction {
using Microsoft::WRL::ComPtr;
namespace {
bool Resource(ID3D12Resource* r,ID3D12Device* device,UINT width,UINT height,DXGI_FORMAT format,bool output=false){
    if(!r)return false;ComPtr<ID3D12Device> rd;if(FAILED(r->GetDevice(IID_PPV_ARGS(&rd)))||rd.Get()!=device)return false;const auto d=r->GetDesc();
    return d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D&&d.Width==width&&d.Height==height&&d.DepthOrArraySize==1&&d.MipLevels==1&&d.SampleDesc.Count==1
        &&d.Format==format&&(!output||(d.Flags&D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS));
}
bool Absolute(const std::wstring& path){return path.size()>3&&((path[1]==L':'&&(path[2]==L'\\'||path[2]==L'/'))||(path[0]==L'\\'&&path[1]==L'\\'));}
void Message(std::uint32_t type,const wchar_t* message){if(!message)return;char text[4096]{};const auto length=static_cast<int>(wcsnlen_s(message,1024));
    const int bytes=WideCharToMultiByte(CP_UTF8,0,message,length,text,sizeof(text),nullptr,nullptr);if(bytes>0)std::fprintf(stderr,"FSR SDK(%u): %.*s\n",type,bytes,text);}
// The SDK names an exposure input as required without automatic exposure and
// refuses its absence in checked mode. One texel of 1.0 says what is meant.
struct Exposure {
    ComPtr<ID3D12Resource> texture,upload;bool ready=false;
    HRESULT Create(ID3D12Device* device){
        D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=1;d.Height=1;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Format=DXGI_FORMAT_R32_FLOAT;
        auto hr=device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&texture));if(FAILED(hr))return hr;
        heap.Type=D3D12_HEAP_TYPE_UPLOAD;d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;d.Format=DXGI_FORMAT_UNKNOWN;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        hr=device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload));if(FAILED(hr))return hr;
        const D3D12_RANGE none{};float* value=nullptr;hr=upload->Map(0,&none,reinterpret_cast<void**>(&value));if(FAILED(hr))return hr;*value=1;upload->Unmap(0,nullptr);return S_OK;
    }
    void Prepare(ID3D12GraphicsCommandList* list){
        if(ready)return;ready=true;D3D12_TEXTURE_COPY_LOCATION from{},to{};from.pResource=upload.Get();from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;from.PlacedFootprint.Footprint={DXGI_FORMAT_R32_FLOAT,1,1,1,D3D12_TEXTURE_DATA_PITCH_ALIGNMENT};
        to.pResource=texture.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={texture.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};list->ResourceBarrier(1,&b);
    }
};
}
struct FsrBackend::Impl {
    HMODULE module=nullptr;ComPtr<ID3D12Device> device;DWORD owner=0;BackendConfig config;
    PfnFfxCreateContext create=nullptr;PfnFfxDestroyContext destroy=nullptr;PfnFfxQuery query=nullptr;PfnFfxDispatch dispatch=nullptr;PfnFfxConfigure configure=nullptr;
    ffxContext context=nullptr;ffxCreateContextDescUpscale create_desc{};ffxCreateBackendDX12Desc backend_desc{};ffxCreateContextDescUpscaleVersion api_desc{};ffxOverrideVersion override_desc{};
    ComPtr<ID3D12Fence> fence;std::uint64_t fence_value=0,last_sequence=0,last_epoch=0;BackendFrame pending;bool pending_valid=false;FsrTuning tuning;float sharpness=-1;Exposure exposure;FsrRest rest;bool resting=false;FsrStill still;
    ~Impl(){if(module)FreeLibrary(module);}
};
FsrBackend::FsrBackend()=default;
FsrBackend::~FsrBackend(){
    // A failed/unfinished worker is retired as a process. Retain context,
    // descriptor storage, device and DLL rather than unloading live SDK code.
    if(impl_&&impl_->context)static_cast<void>(impl_.release());
}
HRESULT FsrBackend::Initialize(ID3D12Device* device,const std::wstring& loader,const BackendConfig& config,FsrSelection selection,FsrFixture fixture){
    if(impl_||!device||!ValidBackendConfig(config)||!Absolute(loader)||selection<FsrSelection::Automatic||selection>FsrSelection::Fsr23)return E_INVALIDARG;
    info_={};auto state=std::make_unique<Impl>();state->device=device;state->owner=GetCurrentThreadId();state->config=config;
    state->module=LoadLibraryExW(loader.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!state->module)return HRESULT_FROM_WIN32(GetLastError());
    state->create=reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(state->module,"ffxCreateContext"));
    state->destroy=reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(state->module,"ffxDestroyContext"));
    state->query=reinterpret_cast<PfnFfxQuery>(GetProcAddress(state->module,"ffxQuery"));
    state->dispatch=reinterpret_cast<PfnFfxDispatch>(GetProcAddress(state->module,"ffxDispatch"));
    state->configure=reinterpret_cast<PfnFfxConfigure>(GetProcAddress(state->module,"ffxConfigure"));
    if(!state->create||!state->destroy||!state->query||!state->dispatch||!state->configure)return E_NOINTERFACE;
    const auto exposure=state->exposure.Create(device);if(FAILED(exposure))return exposure;
    ffxQueryDescGetVersions versions{};versions.header.type=FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;versions.createDescType=FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;versions.device=device;
    std::uint64_t count=0;versions.outputCount=&count;info_.sdk_result=state->query(nullptr,&versions.header);
    if(info_.sdk_result!=FFX_API_RETURN_OK)return E_FAIL;if(!count||count>64)return DXGI_ERROR_UNSUPPORTED;
    std::vector<std::uint64_t> ids(static_cast<size_t>(count));std::vector<const char*> names(static_cast<size_t>(count));const auto capacity=count;
    versions.versionIds=ids.data();versions.versionNames=names.data();info_.sdk_result=state->query(nullptr,&versions.header);
    if(info_.sdk_result!=FFX_API_RETURN_OK)return E_FAIL;if(!count||count>capacity)return E_UNEXPECTED;
    for(size_t n=0;n<count;++n){if(!names[n]||strnlen_s(names[n],512)>=512)return E_UNEXPECTED;info_.available.emplace_back(((fixture.hide>>FsrFamily(names[n]))&1)?"":names[n]);}
    auto& c=state->create_desc;c.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;c.maxRenderSize={config.render_width,config.render_height};c.maxUpscaleSize={config.output_width,config.output_height};
    c.flags=FsrCreateFlags(config);if(config.debug)c.fpMessage=Message;
    auto& b=state->backend_desc;b.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;b.device=device;c.header.pNext=&b.header;
    auto& a=state->api_desc;a.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;a.version=FFX_UPSCALER_VERSION;b.header.pNext=&a.header;
    state->override_desc.header.type=FFX_API_DESC_TYPE_OVERRIDE_VERSION;a.header.pNext=&state->override_desc.header;impl_=std::move(state);auto& t=*impl_;
    for(const auto& step:PlanFsr(info_.available,selection)){
        if(!step.offered){info_.skipped.push_back({step.family,0});continue;}
        t.override_desc.versionId=ids[step.index];info_.sdk_result=t.create(&t.context,&c.header,nullptr);
        ffxQueryGetProviderVersion provider{};provider.header.type=FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
        if(info_.sdk_result==FFX_API_RETURN_OK&&!t.context)info_.sdk_result=FFX_API_RETURN_ERROR;
        if(info_.sdk_result==FFX_API_RETURN_OK)info_.sdk_result=t.query(&t.context,&provider.header);
        if(info_.sdk_result==FFX_API_RETURN_OK&&(!provider.versionName||strnlen_s(provider.versionName,512)>=512||((fixture.refuse>>step.family)&1)))info_.sdk_result=FFX_API_RETURN_ERROR;
        if(info_.sdk_result==FFX_API_RETURN_OK){info_.selected=provider.versionName;info_.version_id=provider.versionId;info_.family=FsrFamily(info_.selected);break;}
        // The next version may only start on a clean slate: this context is gone
        // and the device survived the attempt.
        info_.skipped.push_back({step.family,info_.sdk_result});
        if(t.context&&t.destroy(&t.context,nullptr)!=FFX_API_RETURN_OK){info_.retire_required=true;return E_FAIL;}
        t.context=nullptr;const auto removed=device->GetDeviceRemovedReason();if(FAILED(removed))return removed;
    }
    if(!t.context)return DXGI_ERROR_UNSUPPORTED;
    t.tuning=fixture.tuning?*fixture.tuning:FsrTuningFor(info_.family);
    const auto set=[&](std::uint64_t key,float value){ffxConfigureDescUpscaleKeyValue kv{};kv.header.type=FFX_API_CONFIGURE_DESC_TYPE_UPSCALE_KEYVALUE;kv.key=key;kv.ptr=&value;
        const auto result=t.configure(&t.context,&kv.header);if(result!=FFX_API_RETURN_OK)info_.tuning_result=result;};
    if(t.tuning.velocity>=0)set(FFX_API_CONFIGURE_UPSCALE_KEY_FVELOCITYFACTOR,t.tuning.velocity);
    if(t.tuning.reactiveness>=0)set(FFX_API_CONFIGURE_UPSCALE_KEY_FREACTIVENESSSCALE,t.tuning.reactiveness);
    if(t.tuning.shading>=0)set(FFX_API_CONFIGURE_UPSCALE_KEY_FSHADINGCHANGESCALE,t.tuning.shading);
    if(t.tuning.accumulation>=0)set(FFX_API_CONFIGURE_UPSCALE_KEY_FACCUMULATIONADDEDPERFRAME,t.tuning.accumulation);
    if(t.tuning.disocclusion>=-1)set(FFX_API_CONFIGURE_UPSCALE_KEY_FMINDISOCCLUSIONACCUMULATION,t.tuning.disocclusion);
    // Without this pass a still view is only coarser; it never stops the version.
    if(info_.family&&info_.family<4&&!fixture.no_rest)static_cast<void>(t.rest.Initialize(device,config.render_width,config.render_height,config.output_width,config.output_height));
    if(config.jitter_phases)info_.still_view=SUCCEEDED(t.still.Initialize(device,config.render_width,config.render_height,config.output_width,config.output_height,config.jitter_phases));
    ffxQueryDescUpscaleGetResourceRequirements requirements{};requirements.header.type=FFX_API_QUERY_DESC_TYPE_UPSCALE_GET_RESOURCE_REQUIREMENTS;
    info_.requirements_result=impl_->query(&impl_->context,&requirements.header);info_.required_resources=requirements.required_resources;info_.optional_resources=requirements.optional_resources;return S_OK;
}
HRESULT FsrBackend::Record(ID3D12GraphicsCommandList* list,const BackendFrame& f){
    if(!impl_||!impl_->context||!list||info_.retire_required||impl_->pending_valid||!ValidBackendFrame(impl_->config,f))return E_INVALIDARG;
    auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    if(f.sequence<=s.last_sequence||f.epoch<s.last_epoch||((!s.last_sequence||f.sequence!=s.last_sequence+1||f.epoch!=s.last_epoch)&&!f.reset))return E_INVALIDARG;
    if(s.fence){const auto completed=s.fence->GetCompletedValue();if(completed==UINT64_MAX){info_.retire_required=true;return DXGI_ERROR_DEVICE_REMOVED;}if(completed<s.fence_value)return DXGI_ERROR_WAS_STILL_DRAWING;}
    ComPtr<ID3D12Device> ld;if(FAILED(list->GetDevice(IID_PPV_ARGS(&ld)))||ld.Get()!=s.device.Get()||list->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT)return E_INVALIDARG;
    const auto& c=s.config;if(!Resource(f.color,s.device.Get(),c.render_width,c.render_height,DXGI_FORMAT_R16G16B16A16_FLOAT)
        ||!Resource(f.depth,s.device.Get(),c.render_width,c.render_height,DXGI_FORMAT_R32_FLOAT)||!Resource(f.motion,s.device.Get(),c.render_width,c.render_height,DXGI_FORMAT_R16G16_FLOAT)
        ||!Resource(f.reactive,s.device.Get(),c.render_width,c.render_height,DXGI_FORMAT_R8_UNORM)||!Resource(f.output,s.device.Get(),c.output_width,c.output_height,DXGI_FORMAT_R16G16B16A16_FLOAT,true)
        ||f.output==f.color||f.output==f.depth||f.output==f.motion||f.output==f.reactive)return E_INVALIDARG;
    s.exposure.Prepare(list);
    const bool repeated=!f.reset&&s.last_sequence&&f.jitter_x==s.pending.jitter_x&&f.jitter_y==s.pending.jitter_y,calm=s.still.Ready()&&!f.reset&&s.last_sequence&&!repeated&&f.camera_pixels<FsrStill::Still;
    auto* const target=calm?s.still.Target():f.output;
    ffxDispatchDescUpscale d{};d.header.type=FFX_API_DISPATCH_DESC_TYPE_UPSCALE;d.commandList=list;
    d.color=ffxApiGetResourceDX12(f.color,FFX_API_RESOURCE_STATE_COMPUTE_READ);d.depth=ffxApiGetResourceDX12(f.depth,FFX_API_RESOURCE_STATE_COMPUTE_READ);
    d.motionVectors=ffxApiGetResourceDX12(f.motion,FFX_API_RESOURCE_STATE_COMPUTE_READ);d.reactive=ffxApiGetResourceDX12(f.reactive,FFX_API_RESOURCE_STATE_COMPUTE_READ);
    d.exposure=ffxApiGetResourceDX12(s.exposure.texture.Get(),FFX_API_RESOURCE_STATE_COMPUTE_READ);d.output=ffxApiGetResourceDX12(target,FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);d.jitterOffset={f.jitter_x,f.jitter_y};d.motionVectorScale={1,1};
    d.renderSize={c.render_width,c.render_height};d.upscaleSize={c.output_width,c.output_height};d.frameTimeDelta=f.frame_ms;d.preExposure=f.pre_exposure;d.reset=f.reset;
    d.cameraNear=static_cast<float>(f.projection.near_plane);d.cameraFar=(c.depth_flags&Infinite)?(std::numeric_limits<float>::max)():static_cast<float>(f.projection.far_plane);
    d.cameraFovAngleVertical=f.fov_y;d.viewSpaceToMetersFactor=f.view_units_to_meters;s.sharpness=FsrSharpness(s.sharpness,s.tuning,f.camera_pixels,f.frame_ms,f.reset);d.enableSharpening=s.sharpness>0;d.sharpness=s.sharpness;d.flags=FsrDispatchFlags(c);
    info_.sdk_result=s.dispatch(&s.context,&d.header);
    if(info_.sdk_result!=FFX_API_RETURN_OK){info_.retire_required=true;return E_FAIL;}
    const bool rest=s.rest.Ready()&&repeated;
    if(f.look_changed)s.still.Restart();if(calm){s.still.Record(list,f.game?f.game:f.color,f.color,f.motion,f.reactive,f.output,f.jitter_x,f.jitter_y,f.sequence,f.camera_pixels,f.drift);++info_.calmed;}
    if(rest){s.rest.Record(list,f.color,f.motion,f.reactive,f.output,f.jitter_x,f.jitter_y,!s.resting,f.camera_moves);++info_.rested;}s.resting=rest;s.pending=f;s.pending_valid=true;++info_.recorded;return S_OK;
}
HRESULT FsrBackend::Commit(ID3D12Fence* fence,std::uint64_t value){
    if(!impl_||!fence||!value||!impl_->pending_valid||info_.retire_required)return E_INVALIDARG;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    ComPtr<ID3D12Device> fd;if(FAILED(fence->GetDevice(IID_PPV_ARGS(&fd)))||fd.Get()!=s.device.Get()||(s.fence&&s.fence.Get()!=fence)||value<=s.fence_value)return E_INVALIDARG;
    s.fence=fence;s.fence_value=value;s.last_sequence=s.pending.sequence;s.last_epoch=s.pending.epoch;s.pending_valid=false;++info_.committed;return S_OK;
}
void FsrBackend::Abort()noexcept{info_.retire_required=true;}
HRESULT FsrBackend::Shutdown(){
    if(!impl_)return S_OK;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;if(s.pending_valid||info_.retire_required)return E_UNEXPECTED;
    if(s.fence){const auto completed=s.fence->GetCompletedValue();if(completed==UINT64_MAX)return DXGI_ERROR_DEVICE_REMOVED;if(completed<s.fence_value)return DXGI_ERROR_WAS_STILL_DRAWING;}
    if(s.context){info_.sdk_result=s.destroy(&s.context,nullptr);if(info_.sdk_result!=FFX_API_RETURN_OK){info_.retire_required=true;return E_FAIL;}s.context=nullptr;}
    impl_.reset();return S_OK;
}
}
