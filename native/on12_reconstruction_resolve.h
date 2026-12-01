#pragma once
#include "on12_reconstruction_depth_pass.h"

namespace On12Graphics::Reconstruction {
struct ResolveExtent {std::uint32_t source_width=0,source_height=0,output_width=0,output_height=0;};
// Camera-only motion for pixels without per-draw geometry motion (static
// scene). Row-major map from current (NDC.xy*clipW, clipW, 1) to previous clip.
struct CameraMotionParameters {std::array<float,16> previous_clip_from_xyw{};float jitter_x=0,jitter_y=0,raster_origin_x=0,raster_origin_y=0;std::uint32_t enabled=0,reserved[3]{};};
static_assert(sizeof(CameraMotionParameters)==96,"Camera motion constants ABI");
inline bool ValidResolveExtent(const ResolveExtent& e)noexcept{return e.source_width&&e.source_height&&e.output_width>=e.source_width&&e.output_height>=e.source_height
    &&e.output_width<=16384&&e.output_height<=16384&&static_cast<std::uint64_t>(e.source_width)*e.output_height==static_cast<std::uint64_t>(e.source_height)*e.output_width;}
// Private command-list passes. Caller owns resource states, descriptors, fences
// and frame provenance. No CPU readback or game D3D9 state is involved.
class ResolvePasses {
public:
    HRESULT Initialize(ID3D12Device*,DXGI_FORMAT output_format,const void* vs,size_t vb,const void* prepare_ps,size_t pb,const void* compose_ps,size_t cb);
    // SRVs: normalized clipW, float4 geometry motion, reactive, finite scene RGBA.
    // RTVs: R32 device depth, RG16 motion, R8 reactive, R8 current-only, RGBA16 scene.
    HRESULT Prepare(ID3D12GraphicsCommandList*,ID3D12DescriptorHeap*,const std::array<D3D12_CPU_DESCRIPTOR_HANDLE,5>&,const DepthParameters&,const CameraMotionParameters* camera=nullptr);
    // SRVs: SDK output at output extent, original scene RGBA, current-only mask.
    // The SDK is already unjittered. Remove the current geometry displacement
    // only from the source color/mask sampling, including source alpha.
    HRESULT Compose(ID3D12GraphicsCommandList*,ID3D12DescriptorHeap*,D3D12_CPU_DESCRIPTOR_HANDLE,const ResolveExtent&,float fallback_antialiasing=0,float jitter_x=0,float jitter_y=0);
private:
    HRESULT Record(ID3D12GraphicsCommandList*,ID3D12DescriptorHeap*,const D3D12_CPU_DESCRIPTOR_HANDLE*,UINT count,const ResolveExtent&,const DepthParameters*,float fallback_antialiasing=0,float jitter_x=0,float jitter_y=0,const CameraMotionParameters* camera=nullptr);
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> prepare_signature_,compose_signature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> prepare_pipeline_,compose_pipeline_;DWORD owner_=0;
};
}
