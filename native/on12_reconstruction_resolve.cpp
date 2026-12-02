#include "on12_reconstruction_resolve.h"
#include <climits>
#include <cmath>

namespace On12Graphics::Reconstruction {
using Microsoft::WRL::ComPtr;
namespace {
struct Parameters {ResolveExtent extent;float a=0,b=0,scale=0,clear=0,jitter_x=0,jitter_y=0,source_per_output_x=0,source_per_output_y=0;};static_assert(sizeof(Parameters)==48,"Resolve constants ABI");
// Prepare appends the camera motion block (register c3 onward) to the 12 base constants.
struct PrepareParameters {Parameters base;CameraMotionParameters camera;};static_assert(sizeof(PrepareParameters)==144,"Prepare constants ABI");
constexpr UINT PrepareConstants=sizeof(PrepareParameters)/4;
bool ValidCameraMotion(const CameraMotionParameters& c){
    if(c.enabled>3||c.enabled==2||c.reserved[0]||c.reserved[1]||c.reserved[2])return false;
    for(const float v:c.previous_clip_from_xyw)if(!std::isfinite(v))return false;
    return std::isfinite(c.jitter_x)&&std::isfinite(c.jitter_y)&&std::fabs(c.jitter_x)<=.5f&&std::fabs(c.jitter_y)<=.5f
        &&(c.raster_origin_x==0||c.raster_origin_x==.5f)&&c.raster_origin_y==c.raster_origin_x;
}
HRESULT Signature(ID3D12Device* device,UINT count,UINT constants,ID3D12RootSignature** result){
    D3D12_DESCRIPTOR_RANGE range{};range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;range.NumDescriptors=count;
    D3D12_ROOT_PARAMETER roots[2]{};roots[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;roots[0].DescriptorTable={1,&range};roots[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    roots[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;roots[1].Constants={0,0,constants};roots[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC desc{};desc.NumParameters=2;desc.pParameters=roots;
    D3D12_STATIC_SAMPLER_DESC sampler{};sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxAnisotropy=1;sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;sampler.MaxLOD=D3D12_FLOAT32_MAX;sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    desc.NumStaticSamplers=1;desc.pStaticSamplers=&sampler;
    desc.Flags=D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS|D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS|D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
    ComPtr<ID3DBlob> blob,error;const auto hr=D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error);if(FAILED(hr))return hr;
    return device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(result));
}
HRESULT Pipeline(ID3D12Device* device,ID3D12RootSignature* signature,const void* vs,size_t vb,const void* ps,size_t pb,const DXGI_FORMAT* formats,UINT count,ID3D12PipelineState** result){
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};p.pRootSignature=signature;p.VS={vs,vb};p.PS={ps,pb};p.SampleMask=UINT_MAX;
    p.BlendState.IndependentBlendEnable=TRUE;for(auto& blend:p.BlendState.RenderTarget){blend.SrcBlend=blend.SrcBlendAlpha=D3D12_BLEND_ONE;blend.DestBlend=blend.DestBlendAlpha=D3D12_BLEND_ZERO;
        blend.BlendOp=blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;blend.LogicOp=D3D12_LOGIC_OP_NOOP;blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;}
    p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;p.RasterizerState.DepthClipEnable=TRUE;
    p.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;p.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_ALWAYS;p.DepthStencilState.StencilReadMask=p.DepthStencilState.StencilWriteMask=255;
    p.DepthStencilState.FrontFace={D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_COMPARISON_FUNC_ALWAYS};p.DepthStencilState.BackFace=p.DepthStencilState.FrontFace;
    p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;p.NumRenderTargets=count;p.SampleDesc.Count=1;for(UINT n=0;n<count;++n)p.RTVFormats[n]=formats[n];
    return device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(result));
}
}
HRESULT ResolvePasses::Initialize(ID3D12Device* device,DXGI_FORMAT format,const void* vs,size_t vb,const void* prepare,size_t pb,const void* compose,size_t cb){
    if(device_||!device||!vs||!prepare||!compose||!vb||!pb||!cb||vb>1024*1024||pb>1024*1024||cb>1024*1024)return E_INVALIDARG;
    if(format!=DXGI_FORMAT_R16G16B16A16_FLOAT&&format!=DXGI_FORMAT_R8G8B8A8_UNORM&&format!=DXGI_FORMAT_B8G8R8A8_UNORM&&format!=DXGI_FORMAT_B8G8R8X8_UNORM)return E_INVALIDARG;
    const DXGI_FORMAT prepared[]{DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R16G16_FLOAT,DXGI_FORMAT_R8_UNORM,DXGI_FORMAT_R8_UNORM,DXGI_FORMAT_R16G16B16A16_FLOAT};
    for(auto f:{format,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R16G16_FLOAT,DXGI_FORMAT_R8_UNORM,DXGI_FORMAT_R16G16B16A16_FLOAT}){D3D12_FEATURE_DATA_FORMAT_SUPPORT support{f,D3D12_FORMAT_SUPPORT1_NONE,D3D12_FORMAT_SUPPORT2_NONE};
        const auto hr=device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,&support,sizeof(support));if(FAILED(hr))return hr;
        if(!(support.Support1&D3D12_FORMAT_SUPPORT1_RENDER_TARGET)||!(support.Support1&D3D12_FORMAT_SUPPORT1_SHADER_LOAD))return DXGI_ERROR_UNSUPPORTED;}
    ComPtr<ID3D12RootSignature> a,b;auto hr=Signature(device,4,PrepareConstants,&a);if(FAILED(hr))return hr;hr=Signature(device,3,12,&b);if(FAILED(hr))return hr;
    ComPtr<ID3D12PipelineState> p,c;hr=Pipeline(device,a.Get(),vs,vb,prepare,pb,prepared,5,&p);if(FAILED(hr))return hr;hr=Pipeline(device,b.Get(),vs,vb,compose,cb,&format,1,&c);if(FAILED(hr))return hr;
    device_=device;prepare_signature_=a;compose_signature_=b;prepare_pipeline_=p;compose_pipeline_=c;owner_=GetCurrentThreadId();return S_OK;
}
HRESULT ResolvePasses::Record(ID3D12GraphicsCommandList* list,ID3D12DescriptorHeap* heap,const D3D12_CPU_DESCRIPTOR_HANDLE* targets,UINT count,const ResolveExtent& extent,const DepthParameters* depth,float fallback_antialiasing,float jitter_x,float jitter_y,const CameraMotionParameters* camera){
    if(camera&&(!depth||!ValidCameraMotion(*camera)))return E_BOUNDS;  // distinct: rejected camera motion constants
    if(!device_||!list||!heap||!targets||!ValidResolveExtent(extent)||!std::isfinite(fallback_antialiasing)||fallback_antialiasing<0||fallback_antialiasing>1
        ||!std::isfinite(jitter_x)||!std::isfinite(jitter_y)||std::fabs(jitter_x)>.5f||std::fabs(jitter_y)>.5f)return E_INVALIDARG;if(GetCurrentThreadId()!=owner_)return RPC_E_WRONG_THREAD;
    for(UINT n=0;n<count;++n)if(!targets[n].ptr)return E_INVALIDARG;const auto hd=heap->GetDesc();
    if(hd.Type!=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV||!(hd.Flags&D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE)||hd.NumDescriptors<(depth?4u:3u)||list->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT)return E_INVALIDARG;
    ComPtr<ID3D12Device> ld,dd;auto hr=list->GetDevice(IID_PPV_ARGS(&ld));if(FAILED(hr))return hr;hr=heap->GetDevice(IID_PPV_ARGS(&dd));if(FAILED(hr))return hr;if(ld.Get()!=device_.Get()||dd.Get()!=device_.Get())return E_INVALIDARG;
    Parameters p;p.extent=extent;if(depth){p.a=depth->a;p.b=depth->b;p.scale=depth->scale;p.clear=depth->clear;}
    else{p.a=1.f/extent.source_width;p.b=1.f/extent.source_height;p.scale=fallback_antialiasing;p.jitter_x=jitter_x;p.jitter_y=jitter_y;p.source_per_output_x=static_cast<float>(extent.source_width)/extent.output_width;p.source_per_output_y=static_cast<float>(extent.source_height)/extent.output_height;}
    const UINT width=depth?extent.source_width:extent.output_width,height=depth?extent.source_height:extent.output_height;
    D3D12_VIEWPORT viewport{0,0,static_cast<float>(width),static_cast<float>(height),0,1};D3D12_RECT scissor{0,0,static_cast<LONG>(width),static_cast<LONG>(height)};
    list->SetPipelineState(depth?prepare_pipeline_.Get():compose_pipeline_.Get());list->SetGraphicsRootSignature(depth?prepare_signature_.Get():compose_signature_.Get());list->SetDescriptorHeaps(1,&heap);
    list->SetGraphicsRootDescriptorTable(0,heap->GetGPUDescriptorHandleForHeapStart());if(depth){PrepareParameters prepared;prepared.base=p;if(camera)prepared.camera=*camera;list->SetGraphicsRoot32BitConstants(1,PrepareConstants,&prepared,0);}
    else list->SetGraphicsRoot32BitConstants(1,12,&p,0);list->RSSetViewports(1,&viewport);list->RSSetScissorRects(1,&scissor);
    list->OMSetRenderTargets(count,targets,FALSE,nullptr);list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);list->DrawInstanced(3,1,0,0);return S_OK;
}
HRESULT ResolvePasses::Prepare(ID3D12GraphicsCommandList* list,ID3D12DescriptorHeap* heap,const std::array<D3D12_CPU_DESCRIPTOR_HANDLE,5>& targets,const DepthParameters& depth,const CameraMotionParameters* camera){
    if(!ValidDepth(depth))return E_INVALIDARG;return Record(list,heap,targets.data(),5,{depth.width,depth.height,depth.width,depth.height},&depth,0,0,0,camera);
}
HRESULT ResolvePasses::Compose(ID3D12GraphicsCommandList* list,ID3D12DescriptorHeap* heap,D3D12_CPU_DESCRIPTOR_HANDLE target,const ResolveExtent& extent,float fallback_antialiasing,float jitter_x,float jitter_y){return Record(list,heap,&target,1,extent,nullptr,fallback_antialiasing,jitter_x,jitter_y);}
}
