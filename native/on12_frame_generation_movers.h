#pragma once
// Adds the motion of small movers to a private copy of the motion texture
// (on12_frame_generation_movers.hlsl, docs/ON12-FRAME-GENERATION.md). Record runs in a
// list whose predecessor has completed; destroy after the queue is drained.
#include <d3d12.h>
#include <wrl/client.h>
#include <array>
#include <cstdint>

namespace On12Graphics::Reconstruction {
struct MoverShaders {D3D12_SHADER_BYTECODE shrink,search,choose;};
class MoverMotion {
public:
    HRESULT Initialize(ID3D12Device* device,UINT width,UINT height,const MoverShaders& shaders){
        if(device_||!device||!width||!height)return E_INVALIDARG;
        D3D12_DESCRIPTOR_RANGE ranges[2]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,5,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,3,0,0,5}};D3D12_ROOT_PARAMETER roots[2]{};
        roots[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;roots[0].DescriptorTable={2,ranges};roots[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;roots[1].Constants={0,0,4};
        D3D12_STATIC_SAMPLER_DESC sampler{};sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;sampler.MaxAnisotropy=1;sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;sampler.MaxLOD=D3D12_FLOAT32_MAX;
        const D3D12_ROOT_SIGNATURE_DESC desc{2,roots,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_NONE};Ptr<ID3DBlob> blob,error;
        auto hr=D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error);if(SUCCEEDED(hr))hr=device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root_));
        const D3D12_SHADER_BYTECODE code[]{shaders.shrink,shaders.search,shaders.choose};
        for(unsigned n=0;n<3&&SUCCEEDED(hr);++n){D3D12_COMPUTE_PIPELINE_STATE_DESC p{};p.pRootSignature=root_.Get();p.CS=code[n];hr=device->CreateComputePipelineState(&p,IID_PPV_ARGS(&pipelines_[n]));}
        const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,8,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};if(SUCCEEDED(hr))hr=device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&heap_));
        const auto texture=[&](UINT w,UINT h,DXGI_FORMAT format,Ptr<ID3D12Resource>& out){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Format=format;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            D3D12_HEAP_PROPERTIES p{};p.Type=D3D12_HEAP_TYPE_DEFAULT;return device->CreateCommittedResource(&p,D3D12_HEAP_FLAG_NONE,&d,Read,nullptr,IID_PPV_ARGS(&out));};
        for(auto& s:small_)if(SUCCEEDED(hr))hr=texture(width,height,DXGI_FORMAT_R8G8B8A8_UNORM,s);
        if(SUCCEEDED(hr))hr=texture((width+7)/8,(height+7)/8,DXGI_FORMAT_R16G16B16A16_FLOAT,tiles_);if(FAILED(hr))return hr;
        device_=device;width_=width;height_=height;return S_OK;
    }
    bool Ready()const noexcept{return device_!=nullptr;}
    // `picture` and `known` are compute readable; `motion` is an unordered access
    // copy of `known`. Without the frame before, only the history is written.
    void Record(ID3D12GraphicsCommandList* list,ID3D12Resource* picture,ID3D12Resource* known,ID3D12Resource* motion,std::uint64_t sequence,bool reset){
        const bool follows=!reset&&last_&&last_+1==sequence;last_=sequence;auto* now=small_[next_].Get();auto* before=small_[next_^1].Get();next_^=1;
        auto at=heap_->GetCPUDescriptorHandleForHeapStart();const auto step=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        for(auto* r:{picture,now,before,known,tiles_.Get()}){D3D12_SHADER_RESOURCE_VIEW_DESC v{};v.Format=r->GetDesc().Format;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.Texture2D.MipLevels=1;device_->CreateShaderResourceView(r,&v,at);at.ptr+=step;}
        for(auto* r:{now,tiles_.Get(),motion}){D3D12_UNORDERED_ACCESS_VIEW_DESC v{};v.Format=r->GetDesc().Format;v.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;device_->CreateUnorderedAccessView(r,nullptr,&v,at);at.ptr+=step;}
        ID3D12DescriptorHeap* heaps[]{heap_.Get()};list->SetDescriptorHeaps(1,heaps);list->SetComputeRootSignature(root_.Get());list->SetComputeRootDescriptorTable(0,heap_->GetGPUDescriptorHandleForHeapStart());
        const struct{float inverse[2];INT size[2];} p{{1.f/width_,1.f/height_},{static_cast<INT>(width_),static_cast<INT>(height_)}};list->SetComputeRoot32BitConstants(1,4,&p,0);
        const auto run=[&](unsigned n,UINT w,UINT h){list->SetPipelineState(pipelines_[n].Get());list->Dispatch((w+7)/8,(h+7)/8,1);};
        Turn(list,now,Read,Write);run(0,width_,height_);Turn(list,now,Write,Read);if(!follows)return;
        Turn(list,tiles_.Get(),Read,Write);run(1,(width_+7)/8,(height_+7)/8);Turn(list,tiles_.Get(),Write,Read);run(2,width_,height_);
    }
private:
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;static constexpr auto Read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,Write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    static void Turn(ID3D12GraphicsCommandList* list,ID3D12Resource* r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){D3D12_RESOURCE_BARRIER b{};b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};list->ResourceBarrier(1,&b);}
    Ptr<ID3D12Device> device_;Ptr<ID3D12RootSignature> root_;std::array<Ptr<ID3D12PipelineState>,3> pipelines_;Ptr<ID3D12DescriptorHeap> heap_;std::array<Ptr<ID3D12Resource>,2> small_;Ptr<ID3D12Resource> tiles_;UINT width_=0,height_=0,next_=0;std::uint64_t last_=0;
};
}
