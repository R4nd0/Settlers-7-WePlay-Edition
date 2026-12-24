#pragma once
// Keeps the fine picture of FSR 3.1 and 2.3 in a still view (on12_fsr_rest.hlsl).
// Recorded behind the upscaler while the jitter phase repeats. The backend lets
// one frame run at a time, so two descriptor sets are enough.
#include <d3d12.h>
#include <wrl/client.h>
#include <array>
#include "on12_fsr_rest.shader.h"

namespace On12Graphics::Reconstruction {
class FsrRest {
public:
    HRESULT Initialize(ID3D12Device* device,UINT width,UINT height,UINT output_width,UINT output_height){
        device_=device;size_[0]=width;size_[1]=height;size_[2]=output_width;size_[3]=output_height;
        D3D12_DESCRIPTOR_RANGE ranges[]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,6,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,3,0,0,6}};
        D3D12_ROOT_PARAMETER parameters[2]{};parameters[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;parameters[0].DescriptorTable={2,ranges};
        parameters[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;parameters[1].Constants={0,0,10};
        D3D12_STATIC_SAMPLER_DESC sampler{};sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;sampler.MaxLOD=D3D12_FLOAT32_MAX;sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_NEVER;
        D3D12_ROOT_SIGNATURE_DESC root{2,parameters,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_NONE};Ptr<ID3DBlob> blob,error;
        auto hr=D3D12SerializeRootSignature(&root,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error);if(FAILED(hr))return hr;
        hr=device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root_));if(FAILED(hr))return hr;
        D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};pipeline.pRootSignature=root_.Get();pipeline.CS={g_Rest,sizeof(g_Rest)};hr=device->CreateComputePipelineState(&pipeline,IID_PPV_ARGS(&pipeline_));if(FAILED(hr))return hr;
        D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,18,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};hr=device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&views_));if(FAILED(hr))return hr;
        for(unsigned n=0;n<5;++n){hr=Texture(n?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:Read,n!=0,own_[n]);if(FAILED(hr))return hr;}
        ready_=true;return S_OK;
    }
    bool Ready()const{return ready_;}
    // Inputs are compute shader resources; output is a UAV holding FSR's picture.
    void Record(ID3D12GraphicsCommandList* list,ID3D12Resource* color,ID3D12Resource* motion,ID3D12Resource* reactive,ID3D12Resource* output,float jitter_x,float jitter_y,bool first,bool camera_moves){
        const unsigned before=next_,now=1-next_;next_=now;ID3D12Resource *fresh=own_[0].Get(),*old_offset=own_[1+before].Get(),*old_reference=own_[3+before].Get(),*offset=own_[1+now].Get(),*reference=own_[3+now].Get();
        Move(list,output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);Move(list,fresh,Read,D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(fresh,output);
        Move(list,fresh,D3D12_RESOURCE_STATE_COPY_DEST,Read);Move(list,output,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        Move(list,old_offset,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,Read);Move(list,old_reference,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,Read);
        const auto step=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);auto cpu=views_->GetCPUDescriptorHandleForHeapStart();cpu.ptr+=static_cast<SIZE_T>(now)*9*step;auto gpu=views_->GetGPUDescriptorHandleForHeapStart();gpu.ptr+=static_cast<UINT64>(now)*9*step;const auto table=gpu;
        for(auto* r:{fresh,color,motion,reactive,old_offset,old_reference}){device_->CreateShaderResourceView(r,nullptr,cpu);cpu.ptr+=step;}
        for(auto* r:{output,offset,reference}){device_->CreateUnorderedAccessView(r,nullptr,nullptr,cpu);cpu.ptr+=step;}
        ID3D12DescriptorHeap* heaps[]{views_.Get()};list->SetDescriptorHeaps(1,heaps);list->SetComputeRootSignature(root_.Get());list->SetPipelineState(pipeline_.Get());list->SetComputeRootDescriptorTable(0,table);
        const float values[]{1.f/size_[0],1.f/size_[1],static_cast<float>(size_[0])/size_[2],static_cast<float>(size_[1])/size_[3],static_cast<float>(size_[2]),static_cast<float>(size_[3]),jitter_x,jitter_y};
        list->SetComputeRoot32BitConstants(1,8,values,0);list->SetComputeRoot32BitConstant(1,first?1u:0u,8);list->SetComputeRoot32BitConstant(1,camera_moves?1u:0u,9);list->Dispatch((size_[2]+7)/8,(size_[3]+7)/8,1);
        D3D12_RESOURCE_BARRIER written{};written.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;written.UAV.pResource=output;list->ResourceBarrier(1,&written);
        Move(list,old_offset,Read,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);Move(list,old_reference,Read,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }
private:
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;static constexpr auto Read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    static void Move(ID3D12GraphicsCommandList* list,ID3D12Resource* r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};list->ResourceBarrier(1,&b);}
    HRESULT Texture(D3D12_RESOURCE_STATES state,bool written,Ptr<ID3D12Resource>& result){
        D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=size_[2];d.Height=size_[3];d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;d.Flags=written?D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS:D3D12_RESOURCE_FLAG_NONE;
        return device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&result));
    }
    Ptr<ID3D12Device> device_;Ptr<ID3D12RootSignature> root_;Ptr<ID3D12PipelineState> pipeline_;Ptr<ID3D12DescriptorHeap> views_;std::array<Ptr<ID3D12Resource>,5> own_;UINT size_[4]{};unsigned next_=0;bool ready_=false;
};
}
