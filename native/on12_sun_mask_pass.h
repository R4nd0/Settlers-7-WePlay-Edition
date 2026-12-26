#pragma once
// Puts the game's own shadow result into the alpha of the worker's colour copy
// (tap 4.4 of docs/REMASTER-FRAME-CONTRACT.md): 1 = sunlit, 0 = in shadow, plus twice
// the cover of smoke, fog and falling water in 63 steps (LitOf, CoverOf in
// remaster_common.hlsli). Mask: red = shadow, green = cover. Host
// side, recorded behind the prepare pass into the same command list. The game's
// textures and Direct3D 9 state are not written. Nothing exists before first use.
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <climits>

namespace On12Graphics::Reconstruction {
class SunMaskPass {
public:
    // The colour target is in RENDER_TARGET, the mask in PIXEL_SHADER_RESOURCE.
    HRESULT Record(ID3D12Device* device,ID3D12GraphicsCommandList* list,UINT slot,ID3D12Resource* mask,D3D12_CPU_DESCRIPTOR_HANDLE colour,UINT width,UINT height){
        if(!device||!list||!mask||slot>=heaps_.size())return E_INVALIDARG;
        if(FAILED(result_))return result_;if(!pipeline_&&FAILED(result_=Create(device)))return result_;
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};v.Format=mask->GetDesc().Format;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.Texture2D.MipLevels=1;
        device->CreateShaderResourceView(mask,&v,heaps_[slot]->GetCPUDescriptorHandleForHeapStart());
        const D3D12_VIEWPORT viewport{0,0,static_cast<float>(width),static_cast<float>(height),0,1};const D3D12_RECT scissor{0,0,static_cast<LONG>(width),static_cast<LONG>(height)};
        ID3D12DescriptorHeap* heap=heaps_[slot].Get();list->SetPipelineState(pipeline_.Get());list->SetGraphicsRootSignature(signature_.Get());list->SetDescriptorHeaps(1,&heap);
        list->SetGraphicsRootDescriptorTable(0,heap->GetGPUDescriptorHandleForHeapStart());list->RSSetViewports(1,&viewport);list->RSSetScissorRects(1,&scissor);
        list->OMSetRenderTargets(1,&colour,FALSE,nullptr);list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);list->DrawInstanced(3,1,0,0);return S_OK;
    }
private:
    HRESULT Create(ID3D12Device* device){
        static const char source[]="Texture2D<float4> Mask:register(t0);"
            "float4 VS(uint id:SV_VertexID):SV_Position{float2 uv=float2((id<<1)&2,id&2);return float4(uv*float2(2,-2)+float2(-1,1),0,1);}"
            "float4 PS(float4 p:SV_Position):SV_Target{float2 m=Mask.Load(int3(p.xy,0)).SUN_CHANNEL;return float4(0,0,0,saturate(1-m.x)+2*round(saturate(m.y)*63));}";
        const D3D_SHADER_MACRO channel[]{{"SUN_CHANNEL","rg"},{nullptr,nullptr}};Microsoft::WRL::ComPtr<ID3DBlob> vs,ps,blob,message;
        HRESULT hr=D3DCompile(source,sizeof(source)-1,"on12-sun-mask",channel,nullptr,"VS","vs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&vs,&message);if(FAILED(hr))return hr;
        hr=D3DCompile(source,sizeof(source)-1,"on12-sun-mask",channel,nullptr,"PS","ps_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&ps,&message);if(FAILED(hr))return hr;
        D3D12_DESCRIPTOR_RANGE range{};range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;range.NumDescriptors=1;D3D12_ROOT_PARAMETER table{};table.ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;table.DescriptorTable={1,&range};table.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC root{};root.NumParameters=1;root.pParameters=&table;hr=D3D12SerializeRootSignature(&root,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&message);if(FAILED(hr))return hr;
        Microsoft::WRL::ComPtr<ID3D12RootSignature> signature;hr=device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&signature));if(FAILED(hr))return hr;
        for(auto& heap:heaps_){const D3D12_DESCRIPTOR_HEAP_DESC d{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,1,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};hr=device->CreateDescriptorHeap(&d,IID_PPV_ARGS(heap.ReleaseAndGetAddressOf()));if(FAILED(hr))return hr;}
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};p.pRootSignature=signature.Get();p.VS={vs->GetBufferPointer(),vs->GetBufferSize()};p.PS={ps->GetBufferPointer(),ps->GetBufferSize()};p.SampleMask=UINT_MAX;
        auto& blend=p.BlendState.RenderTarget[0];blend.SrcBlend=blend.SrcBlendAlpha=D3D12_BLEND_ONE;blend.DestBlend=blend.DestBlendAlpha=D3D12_BLEND_ZERO;blend.BlendOp=blend.BlendOpAlpha=D3D12_BLEND_OP_ADD;blend.LogicOp=D3D12_LOGIC_OP_NOOP;blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALPHA;
        p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;p.RasterizerState.DepthClipEnable=TRUE;p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.NumRenderTargets=1;p.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;p.SampleDesc.Count=1;Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline;
        hr=device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&pipeline));if(SUCCEEDED(hr)){signature_=signature;pipeline_=pipeline;}return hr;
    }
    Microsoft::WRL::ComPtr<ID3D12RootSignature> signature_;Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    std::array<Microsoft::WRL::ComPtr<ID3D12DescriptorHeap>,3> heaps_;HRESULT result_=S_OK;
};
}
