#include "on12_dlss_generation.h"
#include "on12_dlss_backend.h"
#include "on12_reconstruction_depth.h"
#include <wrl/client.h>
#include <cstring>
#include <limits>
#pragma warning(push,0)
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_dlssg_d3d.h>
#pragma warning(pop)

namespace On12Graphics::Reconstruction {
using Microsoft::WRL::ComPtr;
struct DlssGenerator::Impl {
    ComPtr<ID3D12Device> device;ComPtr<ID3D12CommandQueue> queue;ComPtr<ID3D12Fence> fence;std::uint64_t value=0;PresenterConfig config;
    ComPtr<ID3D12Resource> output;NVSDK_NGX_Parameter* parameters=nullptr;NVSDK_NGX_Handle* feature=nullptr;std::array<float,16> previous{};bool previous_valid=false;
    bool Idle(){if(!fence||FAILED(queue->Signal(fence.Get(),++value)))return false;HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);if(!event)return false;
        const bool done=SUCCEEDED(fence->SetEventOnCompletion(value,event))&&WaitForSingleObject(event,10000)==WAIT_OBJECT_0&&fence->GetCompletedValue()!=UINT64_MAX;CloseHandle(event);return done;}
};
DlssGenerator::DlssGenerator()=default;
DlssGenerator::~DlssGenerator(){Shutdown();}
ID3D12Resource* DlssGenerator::Output()const{return impl_?impl_->output.Get():nullptr;}
HRESULT DlssGenerator::Initialize(ID3D12Device* device,ID3D12CommandQueue* queue,const PresenterConfig& c){
    if(impl_||!device||!queue)return E_INVALIDARG;std::lock_guard<std::mutex> lock(NgxMutex());
    // Fails unless the DLSS upscaler has initialised NGX on this device.
    NVSDK_NGX_Parameter* capabilities=nullptr;auto result=NVSDK_NGX_D3D12_GetCapabilityParameters(&capabilities);last_=static_cast<std::uint32_t>(result);
    if(NVSDK_NGX_FAILED(result)||!capabilities)return E_FAIL;
    int available=0;capabilities->Get(NVSDK_NGX_Parameter_FrameGeneration_Available,&available);
    if(!available){int why=0;capabilities->Get(NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult,&why);last_=static_cast<std::uint32_t>(why);}
    NVSDK_NGX_D3D12_DestroyParameters(capabilities);if(!available)return DXGI_ERROR_UNSUPPORTED;
    auto s=std::make_unique<Impl>();s->device=device;s->queue=queue;s->config=c;auto hr=device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&s->fence));if(FAILED(hr))return hr;
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=c.width;d.Height=c.height;d.DepthOrArraySize=1;d.MipLevels=1;d.Format=c.format;d.SampleDesc.Count=1;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    hr=device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&s->output));if(FAILED(hr))return hr;
    ComPtr<ID3D12CommandAllocator> allocator;ComPtr<ID3D12GraphicsCommandList> list;hr=device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator));if(FAILED(hr))return hr;
    hr=device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list));if(FAILED(hr))return hr;
    result=NVSDK_NGX_D3D12_AllocateParameters(&s->parameters);last_=static_cast<std::uint32_t>(result);if(NVSDK_NGX_FAILED(result)||!s->parameters)return E_FAIL;
    NVSDK_NGX_DLSSG_Create_Params create{};create.Width=c.width;create.Height=c.height;create.NativeBackbufferFormat=c.format;create.RenderWidth=c.render_width;create.RenderHeight=c.render_height;
    result=NGX_D3D12_CREATE_DLSSG(list.Get(),1,1,&s->feature,s->parameters,&create);last_=static_cast<std::uint32_t>(result);
    if(NVSDK_NGX_FAILED(result)||!s->feature){NVSDK_NGX_D3D12_DestroyParameters(s->parameters);return result==NVSDK_NGX_Result_FAIL_FeatureNotSupported?DXGI_ERROR_UNSUPPORTED:E_FAIL;}
    hr=list->Close();if(SUCCEEDED(hr)){ID3D12CommandList* lists[]{list.Get()};queue->ExecuteCommandLists(1,lists);
        // Work that never finishes still uses these objects: leak them, the worker process ends anyway.
        if(!s->Idle()){static_cast<void>(allocator.Detach());static_cast<void>(list.Detach());static_cast<void>(s.release());return DXGI_ERROR_DEVICE_HUNG;}}
    else{NVSDK_NGX_D3D12_ReleaseFeature(s->feature);NVSDK_NGX_D3D12_DestroyParameters(s->parameters);return hr;}
    impl_=std::move(s);return S_OK;
}
HRESULT DlssGenerator::Record(ID3D12GraphicsCommandList* list,const GenerationInputs& in){
    if(!impl_||!list||!in.color||!in.depth||!in.motion)return E_INVALIDARG;auto& s=*impl_;const auto& c=s.config;
    GenerationMatrices m;const bool known=in.camera_valid&&BuildGenerationMatrices(in.view_projection,s.previous_valid&&!in.reset?s.previous:in.view_projection,in.camera,m);
    if(!known)m=GenerationMatrices{};
    NVSDK_NGX_D3D12_DLSSG_Eval_Params e{};e.pBackbuffer=in.color;e.pDepth=in.depth;e.pMVecs=in.motion;e.pHudless=in.hudless;e.pOutputInterpFrame=s.output.Get();
    NVSDK_NGX_DLSSG_Opt_Eval_Params o{};
    memcpy(o.cameraViewToClip,m.view_to_clip,sizeof(m.view_to_clip));memcpy(o.clipToCameraView,m.clip_to_view,sizeof(m.clip_to_view));memcpy(o.clipToLensClip,GenerationMatrices{}.view_to_clip,sizeof(o.clipToLensClip));
    memcpy(o.clipToPrevClip,m.clip_to_previous,sizeof(m.clip_to_previous));memcpy(o.prevClipToClip,m.previous_to_clip,sizeof(m.previous_to_clip));
    o.jitterOffset[0]=in.jitter_x;o.jitterOffset[1]=in.jitter_y;
    // Motion is current to previous in render pixels, the unit NGX expects (measured with on12_dlss_generation_gpu.cpp).
    o.mvecScale[0]=o.mvecScale[1]=1;
    for(int i=0;i<3;++i){o.cameraPos[i]=in.camera.position[i];o.cameraUp[i]=known?in.camera.up[i]:i==1;o.cameraRight[i]=known?in.camera.right[i]:i==0;o.cameraFwd[i]=known?in.camera.forward[i]:i==2;}
    o.cameraNear=in.near_plane;o.cameraFar=in.far_plane;o.cameraFOV=in.fov_y;o.cameraAspectRatio=static_cast<float>(c.width)/static_cast<float>(c.height);
    o.depthInverted=(c.depth_flags&Reversed)!=0;o.cameraMotionIncluded=true;o.reset=in.reset||!known||!s.previous_valid;
    o.motionVectorsInvalidValue=(std::numeric_limits<float>::max)();
    ID3D12Resource* read[]{in.color,in.depth,in.motion,in.hudless};D3D12_RESOURCE_BARRIER b[5]{};unsigned count=0;
    auto add=[&](ID3D12Resource* r,D3D12_RESOURCE_STATES state){b[count].Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b[count++].Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_COMMON,state};};
    for(auto* r:read)if(r)add(r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    add(s.output.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);list->ResourceBarrier(count,b);
    NVSDK_NGX_Result result;{std::lock_guard<std::mutex> lock(NgxMutex());result=NGX_D3D12_EVALUATE_DLSSG(list,s.feature,s.parameters,&e,&o);}
    last_=static_cast<std::uint32_t>(result);
    for(unsigned n=0;n<count;++n)std::swap(b[n].Transition.StateBefore,b[n].Transition.StateAfter);list->ResourceBarrier(count,b);
    s.previous=in.view_projection;s.previous_valid=known;return NVSDK_NGX_SUCCEED(result)?S_OK:E_FAIL;
}
void DlssGenerator::Shutdown()noexcept{
    if(!impl_)return;auto& s=*impl_;
    if(!s.Idle()){static_cast<void>(impl_.release());return;}  // never free what the card may still use
    std::lock_guard<std::mutex> lock(NgxMutex());NVSDK_NGX_D3D12_ReleaseFeature(s.feature);NVSDK_NGX_D3D12_DestroyParameters(s.parameters);impl_.reset();
}
}
