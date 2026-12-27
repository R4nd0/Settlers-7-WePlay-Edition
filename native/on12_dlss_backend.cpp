#include "on12_dlss_backend.h"
#include "on12_dlss_parameters.h"
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <array>
#include <cstdio>
#include <cstring>
#pragma warning(push,0)
#include <nvsdk_ngx_helpers.h>
#pragma warning(pop)

namespace On12Graphics::Reconstruction {
using Microsoft::WRL::ComPtr;
namespace {
// UUIDv5 for the public project's D3D9On12 integration, not an NVIDIA app ID.
constexpr char ProjectId[]="b068fa48-bde1-5999-a12f-783a881aeaea";
void NVSDK_CONV Message(const char* message,NVSDK_NGX_Logging_Level level,NVSDK_NGX_Feature feature)noexcept {
    if(!message)return;const auto length=static_cast<int>(strnlen_s(message,4096));
    // One CRT call serializes concurrent SDK log callbacks. stdout belongs
    // exclusively to the framed source/worker protocol.
    std::fprintf(stderr,"DLSS SDK(%u,%u): %.*s\n",static_cast<unsigned>(level),static_cast<unsigned>(feature),length,message);
}
bool AbsoluteDirectory(const std::wstring& p){const auto a=GetFileAttributesW(p.c_str());return p.size()>3&&p[1]==L':'&&(p[2]==L'\\'||p[2]==L'/')&&a!=INVALID_FILE_ATTRIBUTES&&(a&FILE_ATTRIBUTE_DIRECTORY);}
bool Resource(ID3D12Resource* r,ID3D12Device* device,UINT w,UINT h,DXGI_FORMAT format,bool output=false){
    if(!r)return false;ComPtr<ID3D12Device> owner;if(FAILED(r->GetDevice(IID_PPV_ARGS(&owner)))||owner.Get()!=device)return false;const auto d=r->GetDesc();
    return d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D&&d.Width==w&&d.Height==h&&d.Format==format&&d.DepthOrArraySize==1&&d.MipLevels==1&&d.SampleDesc.Count==1&&(!output||(d.Flags&D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS));
}
}
struct DlssBackend::Impl {
    ComPtr<ID3D12Device> device;DWORD owner=0;BackendConfig config;std::wstring runtime,cache;std::array<const wchar_t*,1> paths{};NVSDK_NGX_FeatureCommonInfo common{};
    NVSDK_NGX_Parameter* capabilities=nullptr;NVSDK_NGX_Parameter* parameters=nullptr;NVSDK_NGX_Handle* feature=nullptr;NVSDK_NGX_DLSS_Create_Params creation{};
    bool initialized=false,pending_valid=false;BackendFrame pending;ComPtr<ID3D12Fence> fence;std::uint64_t value=0,last_sequence=0,last_epoch=0;
};
DlssBackend::DlssBackend()=default;
DlssBackend::~DlssBackend(){if(impl_&&impl_->initialized)static_cast<void>(impl_.release());}
HRESULT DlssBackend::Initialize(ID3D12Device* device,const std::wstring& runtime,const std::wstring& cache,const BackendConfig& config){
    if(impl_||!device||!ValidBackendConfig(config)||!AbsoluteDirectory(runtime)||!AbsoluteDirectory(cache))return E_INVALIDARG;std::lock_guard<std::mutex> lock(NgxMutex());
    info_={};auto p=std::make_unique<Impl>();p->device=device;p->owner=GetCurrentThreadId();p->config=config;p->runtime=runtime;p->cache=cache;p->paths[0]=p->runtime.c_str();p->common.PathListInfo.Path=p->paths.data();p->common.PathListInfo.Length=1;
    p->common.LoggingInfo.LoggingCallback=Message;p->common.LoggingInfo.DisableOtherLoggingSinks=true;
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> adapter;auto hr=CreateDXGIFactory2(0,IID_PPV_ARGS(&factory));if(FAILED(hr))return hr;
    hr=factory->EnumAdapterByLuid(device->GetAdapterLuid(),IID_PPV_ARGS(&adapter));if(FAILED(hr))return hr;
    NVSDK_NGX_FeatureDiscoveryInfo discovery{};discovery.SDKVersion=NVSDK_NGX_Version_API;discovery.FeatureID=NVSDK_NGX_Feature_SuperSampling;
    discovery.Identifier.IdentifierType=NVSDK_NGX_Application_Identifier_Type_Project_Id;discovery.Identifier.v.ProjectDesc={ProjectId,NVSDK_NGX_ENGINE_TYPE_CUSTOM,"1.0"};discovery.ApplicationDataPath=p->cache.c_str();discovery.FeatureInfo=&p->common;
    NVSDK_NGX_FeatureRequirement requirements{};requirements.FeatureSupported=NVSDK_NGX_FeatureSupportResult_CheckNotPresent;
    const auto queried=NVSDK_NGX_D3D12_GetFeatureRequirements(adapter.Get(),&discovery,&requirements);info_.requirements_result=static_cast<std::uint32_t>(queried);
    if(NVSDK_NGX_SUCCEED(queried)){info_.support=static_cast<std::uint32_t>(requirements.FeatureSupported);if(info_.support)return DXGI_ERROR_UNSUPPORTED;}
    const auto initialized=NVSDK_NGX_D3D12_Init_with_ProjectID(ProjectId,NVSDK_NGX_ENGINE_TYPE_CUSTOM,"1.0",p->cache.c_str(),device,&p->common);
    info_.init_result=static_cast<std::uint32_t>(initialized);p->initialized=NVSDK_NGX_SUCCEED(initialized);impl_=std::move(p);auto& s=*impl_;
    if(!s.initialized)return initialized==NVSDK_NGX_Result_FAIL_FeatureNotSupported?DXGI_ERROR_UNSUPPORTED:E_FAIL;
    const auto capability=NVSDK_NGX_D3D12_GetCapabilityParameters(&s.capabilities);info_.capabilities_result=static_cast<std::uint32_t>(capability);
    if(NVSDK_NGX_FAILED(capability)||!s.capabilities)return E_FAIL;
    int available=0,needs_driver=0;s.capabilities->Get(NVSDK_NGX_Parameter_SuperSampling_Available,&available);s.capabilities->Get(NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver,&needs_driver);
    s.capabilities->Get(NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor,&info_.minimum_driver_major);s.capabilities->Get(NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor,&info_.minimum_driver_minor);
    if(!available||needs_driver)return DXGI_ERROR_UNSUPPORTED;
    const std::array<NVSDK_NGX_PerfQuality_Value,5> qualities{NVSDK_NGX_PerfQuality_Value_MaxQuality,NVSDK_NGX_PerfQuality_Value_Balanced,NVSDK_NGX_PerfQuality_Value_MaxPerf,NVSDK_NGX_PerfQuality_Value_UltraPerformance,NVSDK_NGX_PerfQuality_Value_DLAA};
    bool matched=false;
    for(const auto quality:qualities){unsigned ow=0,oh=0,maxw=0,maxh=0,minw=0,minh=0;float sharpness=0;
        if(!DlssQualityMatchesExtent(config,quality))continue;
        const auto result=NGX_DLSS_GET_OPTIMAL_SETTINGS(s.capabilities,config.output_width,config.output_height,quality,&ow,&oh,&maxw,&maxh,&minw,&minh,&sharpness);info_.last_result=static_cast<std::uint32_t>(result);
        if(NVSDK_NGX_FAILED(result)||!ow||!oh||!minw||!minh||minw>maxw||minh>maxh||config.render_width<minw||config.render_width>maxw||config.render_height<minh||config.render_height>maxh)continue;
        if(!DlssCreateParameters(config,quality,s.creation))return E_INVALIDARG;
        info_.quality=static_cast<std::uint32_t>(quality);info_.optimal_width=ow;info_.optimal_height=oh;info_.min_width=minw;info_.min_height=minh;info_.max_width=maxw;info_.max_height=maxh;matched=true;break;}
    if(!matched)return DXGI_ERROR_UNSUPPORTED;
    const auto allocated=NVSDK_NGX_D3D12_AllocateParameters(&s.parameters);info_.last_result=static_cast<std::uint32_t>(allocated);if(NVSDK_NGX_FAILED(allocated)||!s.parameters)return E_FAIL;
    // Default hints preserve NVIDIA's official driver/OTA model selection.
    for(const char* hint:{NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA,NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced,NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance,NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraQuality})s.parameters->Set(hint,static_cast<unsigned>(NVSDK_NGX_DLSS_Hint_Render_Preset_Default));
    info_.available=true;return S_OK;
}
HRESULT DlssBackend::Record(ID3D12GraphicsCommandList* list,const BackendFrame& frame){
    if(!impl_||!info_.available||info_.retire_required||!list||impl_->pending_valid||!ValidBackendFrame(impl_->config,frame))return E_INVALIDARG;auto& s=*impl_;
    if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    if(frame.sequence<=s.last_sequence||frame.epoch<s.last_epoch||((!s.last_sequence||frame.sequence!=s.last_sequence+1||frame.epoch!=s.last_epoch)&&!frame.reset))return E_INVALIDARG;
    if(s.fence){const auto value=s.fence->GetCompletedValue();if(value==UINT64_MAX){info_.retire_required=true;return DXGI_ERROR_DEVICE_REMOVED;}if(value<s.value)return DXGI_ERROR_WAS_STILL_DRAWING;}
    ComPtr<ID3D12Device> device;if(FAILED(list->GetDevice(IID_PPV_ARGS(&device)))||device.Get()!=s.device.Get()||list->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT)return E_INVALIDARG;
    const auto& c=s.config;
    if(!Resource(frame.color,s.device.Get(),c.render_width,c.render_height,DXGI_FORMAT_R16G16B16A16_FLOAT)||!Resource(frame.depth,s.device.Get(),c.render_width,c.render_height,DXGI_FORMAT_R32_FLOAT)
        ||!Resource(frame.motion,s.device.Get(),c.render_width,c.render_height,DXGI_FORMAT_R16G16_FLOAT)||!Resource(frame.reactive,s.device.Get(),c.render_width,c.render_height,DXGI_FORMAT_R8_UNORM)
        ||!Resource(frame.output,s.device.Get(),c.output_width,c.output_height,DXGI_FORMAT_R16G16B16A16_FLOAT,true)||frame.output==frame.color||frame.output==frame.depth||frame.output==frame.motion||frame.output==frame.reactive)return E_INVALIDARG;
    std::lock_guard<std::mutex> lock(NgxMutex());
    if(!s.feature){const auto result=NGX_D3D12_CREATE_DLSS_EXT(list,1,1,&s.feature,s.parameters,&s.creation);info_.last_result=static_cast<std::uint32_t>(result);
        if(NVSDK_NGX_FAILED(result)||!s.feature){info_.retire_required=true;return E_FAIL;}info_.created=true;}
    NVSDK_NGX_D3D12_DLSS_Eval_Params parameters{};if(!DlssEvaluationParameters(c,frame,parameters))return E_INVALIDARG;
    const auto result=NGX_D3D12_EVALUATE_DLSS_EXT(list,s.feature,s.parameters,&parameters);info_.last_result=static_cast<std::uint32_t>(result);
    if(NVSDK_NGX_FAILED(result)){info_.retire_required=true;return E_FAIL;}s.pending=frame;s.pending_valid=true;++info_.recorded;return S_OK;
}
HRESULT DlssBackend::Commit(ID3D12Fence* fence,std::uint64_t value){
    if(!impl_||!fence||!value||!impl_->pending_valid||info_.retire_required)return E_INVALIDARG;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    ComPtr<ID3D12Device> device;if(FAILED(fence->GetDevice(IID_PPV_ARGS(&device)))||device.Get()!=s.device.Get()||(s.fence&&s.fence.Get()!=fence)||value<=s.value)return E_INVALIDARG;
    s.fence=fence;s.value=value;s.last_sequence=s.pending.sequence;s.last_epoch=s.pending.epoch;s.pending_valid=false;++info_.committed;return S_OK;
}
void DlssBackend::Abort()noexcept{info_.retire_required=true;}
HRESULT DlssBackend::Shutdown(){
    if(!impl_)return S_OK;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    if(info_.retire_required||s.pending_valid)return E_UNEXPECTED;
    if(s.fence){const auto value=s.fence->GetCompletedValue();if(value==UINT64_MAX)return DXGI_ERROR_DEVICE_REMOVED;if(value<s.value)return DXGI_ERROR_WAS_STILL_DRAWING;}
    std::lock_guard<std::mutex> lock(NgxMutex());
    auto checked=[&](NVSDK_NGX_Result result){info_.last_result=static_cast<std::uint32_t>(result);if(NVSDK_NGX_FAILED(result)){info_.retire_required=true;return false;}return true;};
    if(s.feature){if(!checked(NVSDK_NGX_D3D12_ReleaseFeature(s.feature)))return E_FAIL;s.feature=nullptr;}
    if(s.parameters){if(!checked(NVSDK_NGX_D3D12_DestroyParameters(s.parameters)))return E_FAIL;s.parameters=nullptr;}
    if(s.capabilities){if(!checked(NVSDK_NGX_D3D12_DestroyParameters(s.capabilities)))return E_FAIL;s.capabilities=nullptr;}
    if(s.initialized){if(!checked(NVSDK_NGX_D3D12_Shutdown1(s.device.Get())))return E_FAIL;s.initialized=false;}
    impl_.reset();return S_OK;
}
}
