#pragma once
// Calm and supersampled picture while the camera stands and the jitter runs on
// (on12_fsr_still.hlsl). The upscaler writes into Target(), Record writes the
// frame's output. The backend lets one frame run at a time, so two descriptor
// sets are enough. All textures live in the 64-bit worker's video memory.
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
#include "on12_fsr_still_change.shader.h"
#include "on12_fsr_still.shader.h"

namespace On12Graphics::Reconstruction {
class FsrStill {
public:
    // Above this camera movement (render pixels per frame) the upscaler's picture is shown as it is.
    static constexpr float Still=.25f;
    HRESULT Initialize(ID3D12Device* device,UINT width,UINT height,UINT output_width,UINT output_height,UINT phases){
        if(!phases||phases>128)return E_INVALIDARG;device_=device;size_[0]=width;size_[1]=height;size_[2]=output_width;size_[3]=output_height;phases_=phases;
        const UINT64 bytes=UINT64(width)*height*(phases*4+1)+UINT64(output_width)*output_height*48;if(!Room(bytes))return E_OUTOFMEMORY;
        D3D12_DESCRIPTOR_RANGE ranges[]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,Reads,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,Writes,0,0,Reads}};
        D3D12_ROOT_PARAMETER parameters[2]{};parameters[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;parameters[0].DescriptorTable={2,ranges};
        parameters[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;parameters[1].Constants={0,0,sizeof(Values)/4};
        D3D12_ROOT_SIGNATURE_DESC root{2,parameters,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};Ptr<ID3DBlob> blob,error;
        auto hr=D3D12SerializeRootSignature(&root,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error);if(FAILED(hr))return hr;
        hr=device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root_));if(FAILED(hr))return hr;
        D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};pipeline.pRootSignature=root_.Get();pipeline.CS={g_Change,sizeof(g_Change)};hr=device->CreateComputePipelineState(&pipeline,IID_PPV_ARGS(&change_));if(FAILED(hr))return hr;
        pipeline.CS={g_Still,sizeof(g_Still)};hr=device->CreateComputePipelineState(&pipeline,IID_PPV_ARGS(&still_));if(FAILED(hr))return hr;
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,2*(Reads+Writes),D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};hr=device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&views_));if(FAILED(hr))return hr;
        hr=Texture(DXGI_FORMAT_R16G16B16A16_FLOAT,true,fresh_);if(SUCCEEDED(hr))hr=Texture(DXGI_FORMAT_R8_UNORM,false,changed_);
        for(unsigned n=0;n<2&&SUCCEEDED(hr);++n){hr=Texture(DXGI_FORMAT_R16G16B16A16_FLOAT,true,mean_[n]);if(SUCCEEDED(hr))hr=Texture(DXGI_FORMAT_R10G10B10A2_UNORM,true,shown_[n]);if(SUCCEEDED(hr))hr=Texture(DXGI_FORMAT_R16G16B16A16_FLOAT,true,drift_seen_[n]);}
        ring_.resize(phases);for(auto& r:ring_)if(SUCCEEDED(hr))hr=Texture(DXGI_FORMAT_R32_UINT,false,r.picture);
        if(FAILED(hr)){ring_.clear();return hr;}ready_=true;return S_OK;
    }
    bool Ready()const{return ready_;}
    ID3D12Resource* Target()const{return fresh_.Get();}  // UAV state
    void Restart(){collected_=false;}
    // Inputs are compute shader resources, output is a UAV. game: the picture without the remaster passes.
    // drift: light that moves all the time; the passes multiplied the picture by 1 - colour's alpha * drift.
    void Record(ID3D12GraphicsCommandList* list,ID3D12Resource* game,ID3D12Resource* colour,ID3D12Resource* motion,ID3D12Resource* reactive,ID3D12Resource* output,float jitter_x,float jitter_y,std::uint64_t sequence,float camera_pixels,const std::array<float,3>& drift={}){
        // A gap: the camera moved in between, or the host repeated a phase.
        if(sequence!=sequence_+1){collected_=false;for(auto& r:ring_)r.sequence=0;}sequence_=sequence;drift_+=camera_pixels;
        Phase* phase=&ring_[0];for(auto& r:ring_){if(r.sequence&&r.jitter[0]==jitter_x&&r.jitter[1]==jitter_y){phase=&r;break;}if(r.sequence<phase->sequence)phase=&r;}
        const bool compared=phase->sequence&&phase->jitter[0]==jitter_x&&phase->jitter[1]==jitter_y&&phase->sequence+phases_==sequence&&drift_-phase->drift<.005;
        phase->sequence=sequence;phase->drift=drift_;phase->jitter[0]=jitter_x;phase->jitter[1]=jitter_y;
        const unsigned before=next_,now=1-next_;next_=now;auto *old_mean=mean_[before].Get(),*old_shown=shown_[before].Get(),*mean=mean_[now].Get(),*shown=shown_[now].Get(),*old_drift=drift_seen_[before].Get(),*new_drift=drift_seen_[now].Get();
        const auto step=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);auto cpu=views_->GetCPUDescriptorHandleForHeapStart();cpu.ptr+=static_cast<SIZE_T>(now)*(Reads+Writes)*step;auto gpu=views_->GetGPUDescriptorHandleForHeapStart();gpu.ptr+=static_cast<UINT64>(now)*(Reads+Writes)*step;
        for(auto* r:{game,fresh_.Get(),changed_.Get(),motion,old_mean,old_shown,reactive,colour,old_drift}){device_->CreateShaderResourceView(r,nullptr,cpu);cpu.ptr+=step;}
        for(auto* r:{phase->picture.Get(),changed_.Get(),output,mean,shown,new_drift}){device_->CreateUnorderedAccessView(r,nullptr,nullptr,cpu);cpu.ptr+=step;}
        const float moves=.02f+2*camera_pixels;const Values values{{float(size_[0])/size_[2],float(size_[1])/size_[3]},{float(size_[0]),float(size_[1])},{float(size_[2]),float(size_[3])},{jitter_x,jitter_y},
            phases_,collected_?0u:1u,compared?1u:0u,camera_pixels>0?(std::min)(Still/camera_pixels,1000.f):1000.f,moves*moves,{drift[0],drift[1],drift[2]}};
        ID3D12DescriptorHeap* heaps[]{views_.Get()};list->SetDescriptorHeaps(1,heaps);list->SetComputeRootSignature(root_.Get());list->SetComputeRootDescriptorTable(0,gpu);list->SetComputeRoot32BitConstants(1,sizeof(values)/4,&values,0);
        list->SetPipelineState(change_.Get());list->Dispatch((size_[0]+7)/8,(size_[1]+7)/8,1);
        Move(list,{changed_.Get(),fresh_.Get(),old_mean,old_shown,old_drift},Write,Read);
        list->SetPipelineState(still_.Get());list->Dispatch((size_[2]+7)/8,(size_[3]+7)/8,1);
        D3D12_RESOURCE_BARRIER written{};written.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;written.UAV.pResource=output;list->ResourceBarrier(1,&written);
        Move(list,{changed_.Get(),fresh_.Get(),old_mean,old_shown,old_drift},Read,Write);collected_=true;
    }
private:
    static constexpr UINT Reads=9,Writes=6;template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;static constexpr auto Read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,Write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    struct Values{float source_per_output[2],source[2],output[2],jitter[2];UINT phases,first,compared;float window,moves;float drift[3];};static_assert(sizeof(Values)==64,"Still view constants ABI");
    struct Phase{Ptr<ID3D12Resource> picture;float jitter[2]{};std::uint64_t sequence=0;double drift=0;};
    static void Move(ID3D12GraphicsCommandList* list,std::array<ID3D12Resource*,5> all,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){D3D12_RESOURCE_BARRIER b[5]{};for(unsigned n=0;n<5;++n)b[n].Transition={all[n],D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};list->ResourceBarrier(5,b);}
    // Only with twice the need free in this process's budget; the host then keeps the old hold.
    bool Room(UINT64 bytes)const{Ptr<IDXGIFactory4> factory;Ptr<IDXGIAdapter3> adapter;DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        if(FAILED(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)))||FAILED(factory->EnumAdapterByLuid(device_->GetAdapterLuid(),IID_PPV_ARGS(&adapter)))||FAILED(adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info)))return true;
        return !info.Budget||(info.Budget>info.CurrentUsage&&info.Budget-info.CurrentUsage>=2*bytes);}
    HRESULT Texture(DXGI_FORMAT format,bool output,Ptr<ID3D12Resource>& result){
        D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=size_[output?2:0];d.Height=size_[output?3:1];d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Format=format;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,Write,nullptr,IID_PPV_ARGS(&result));
    }
    Ptr<ID3D12Device> device_;Ptr<ID3D12RootSignature> root_;Ptr<ID3D12PipelineState> change_,still_;Ptr<ID3D12DescriptorHeap> views_;Ptr<ID3D12Resource> fresh_,changed_;std::array<Ptr<ID3D12Resource>,2> mean_,shown_,drift_seen_;std::vector<Phase> ring_;
    UINT size_[4]{},phases_=0;unsigned next_=0;bool ready_=false,collected_=false;std::uint64_t sequence_=0;double drift_=0;
};
}
