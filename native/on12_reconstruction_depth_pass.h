#pragma once
#include "on12_reconstruction_depth.h"
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

namespace On12Graphics::Reconstruction {
// Host owns resource states/lifetimes/fences and the descriptor contents:
// one R32_FLOAT SRV, R32_FLOAT depth RTV, R8_UNORM validity RTV. No CPU readback.
class DepthPass {
public:
    HRESULT Initialize(ID3D12Device*,const void* vs,size_t vs_bytes,const void* ps,size_t ps_bytes);
    HRESULT Record(ID3D12GraphicsCommandList*,ID3D12DescriptorHeap*,const std::array<D3D12_CPU_DESCRIPTOR_HANDLE,2>&,const DepthParameters&);
private:
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> signature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    DWORD owner_=0;
};
}
