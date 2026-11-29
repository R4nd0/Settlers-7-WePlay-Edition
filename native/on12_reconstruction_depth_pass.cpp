#include "on12_reconstruction_depth_pass.h"
#include <climits>

namespace On12Graphics::Reconstruction {
using Microsoft::WRL::ComPtr;
HRESULT DepthPass::Initialize(ID3D12Device* device,const void* vs,size_t vb,const void* ps,size_t pb){
    if(!device||device_||!vs||!ps||!vb||!pb||vb>1024*1024||pb>1024*1024)return E_INVALIDARG;
    for(const auto format:{DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R8_UNORM}){D3D12_FEATURE_DATA_FORMAT_SUPPORT support{format,D3D12_FORMAT_SUPPORT1_NONE,D3D12_FORMAT_SUPPORT2_NONE};
        const auto hr=device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,&support,sizeof(support));if(FAILED(hr))return hr;
        if(!(support.Support1&D3D12_FORMAT_SUPPORT1_RENDER_TARGET)||(format==DXGI_FORMAT_R32_FLOAT&&!(support.Support1&D3D12_FORMAT_SUPPORT1_SHADER_LOAD)))return DXGI_ERROR_UNSUPPORTED;}
    D3D12_DESCRIPTOR_RANGE range{};range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;range.NumDescriptors=1;
    D3D12_ROOT_PARAMETER roots[2]{};roots[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;roots[0].DescriptorTable={1,&range};roots[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    roots[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;roots[1].Constants={0,0,8};roots[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC desc{};desc.NumParameters=2;desc.pParameters=roots;
    desc.Flags=D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS|D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS|D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
    ComPtr<ID3DBlob> blob,error;HRESULT hr=D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error);if(FAILED(hr))return hr;
    ComPtr<ID3D12RootSignature> signature;hr=device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&signature));if(FAILED(hr))return hr;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};pipeline.pRootSignature=signature.Get();pipeline.VS={vs,vb};pipeline.PS={ps,pb};pipeline.SampleMask=UINT_MAX;
    for(auto& blend:pipeline.BlendState.RenderTarget){blend.SrcBlend=blend.SrcBlendAlpha=D3D12_BLEND_ONE;blend.DestBlend=blend.DestBlendAlpha=D3D12_BLEND_ZERO;
        blend.BlendOp=blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;blend.LogicOp=D3D12_LOGIC_OP_NOOP;blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;}
    pipeline.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;pipeline.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;pipeline.RasterizerState.DepthClipEnable=TRUE;
    pipeline.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;pipeline.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_ALWAYS;
    pipeline.DepthStencilState.StencilReadMask=pipeline.DepthStencilState.StencilWriteMask=255;
    pipeline.DepthStencilState.FrontFace={D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_COMPARISON_FUNC_ALWAYS};pipeline.DepthStencilState.BackFace=pipeline.DepthStencilState.FrontFace;
    pipeline.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;pipeline.NumRenderTargets=2;pipeline.RTVFormats[0]=DXGI_FORMAT_R32_FLOAT;pipeline.RTVFormats[1]=DXGI_FORMAT_R8_UNORM;pipeline.SampleDesc.Count=1;
    ComPtr<ID3D12PipelineState> state;hr=device->CreateGraphicsPipelineState(&pipeline,IID_PPV_ARGS(&state));if(FAILED(hr))return hr;
    device_=device;signature_=signature;pipeline_=state;owner_=GetCurrentThreadId();return S_OK;
}
HRESULT DepthPass::Record(ID3D12GraphicsCommandList* list,ID3D12DescriptorHeap* heap,const std::array<D3D12_CPU_DESCRIPTOR_HANDLE,2>& targets,const DepthParameters& p){
    if(!device_||!list||!heap||!ValidDepth(p)||!targets[0].ptr||!targets[1].ptr)return E_INVALIDARG;if(GetCurrentThreadId()!=owner_)return RPC_E_WRONG_THREAD;
    const auto desc=heap->GetDesc();if(desc.Type!=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV||!desc.NumDescriptors||!(desc.Flags&D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))return E_INVALIDARG;
    ComPtr<ID3D12Device> ld,hd;HRESULT hr=list->GetDevice(IID_PPV_ARGS(&ld));if(FAILED(hr))return hr;hr=heap->GetDevice(IID_PPV_ARGS(&hd));if(FAILED(hr))return hr;
    if(ld.Get()!=device_.Get()||hd.Get()!=device_.Get())return E_INVALIDARG;
    D3D12_VIEWPORT viewport{0,0,static_cast<float>(p.width),static_cast<float>(p.height),0,1};D3D12_RECT scissor{0,0,static_cast<LONG>(p.width),static_cast<LONG>(p.height)};
    list->SetPipelineState(pipeline_.Get());list->SetGraphicsRootSignature(signature_.Get());list->SetDescriptorHeaps(1,&heap);list->SetGraphicsRootDescriptorTable(0,heap->GetGPUDescriptorHandleForHeapStart());
    list->SetGraphicsRoot32BitConstants(1,8,&p,0);list->RSSetViewports(1,&viewport);list->RSSetScissorRects(1,&scissor);list->OMSetRenderTargets(2,targets.data(),FALSE,nullptr);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);list->DrawInstanced(3,1,0,0);return S_OK;
}
}
