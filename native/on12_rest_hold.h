#pragma once
// Per-pixel hold of the upscaled picture while the camera stands still
// (on12_rest_hold.hlsl, docs/ON12-STATIC-VIEW-STABILITY.md). Recorded only at
// rest, between the upscaler and the final composition. The caller owns fences.
#include <d3d12.h>
#include <wrl/client.h>
#include <array>
#include <cstdint>

namespace On12Graphics::Reconstruction {
class RestHold {
public:
    HRESULT Initialize(ID3D12Device*,UINT source_width,UINT source_height,UINT output_width,UINT output_height,const void* vs,size_t vb,const void* ps,size_t pb);
    bool Ready()const{return pipeline_!=nullptr;}
    void Invalidate(){valid_=false;}
    // Inputs are pixel shader resources; so is the returned picture (Output).
    HRESULT Record(ID3D12GraphicsCommandList*,UINT slot,ID3D12Resource* reconstructed,ID3D12Resource* current,ID3D12Resource* current_only,ID3D12Resource* motion,float jitter_x,float jitter_y);
    ID3D12Resource* Output()const{return held_.Get();}
    std::uint64_t Frames()const{return frames_;}
private:
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;struct Slot{Ptr<ID3D12DescriptorHeap> views,targets;};
    Ptr<ID3D12Device> device_;Ptr<ID3D12RootSignature> root_;Ptr<ID3D12PipelineState> pipeline_;Ptr<ID3D12Resource> held_;std::array<Ptr<ID3D12Resource>,2> offset_,reference_;
    std::array<Slot,3> slots_;UINT source_[2]{},output_[2]{},next_=0;bool valid_=false;std::uint64_t frames_=0;
};
}
