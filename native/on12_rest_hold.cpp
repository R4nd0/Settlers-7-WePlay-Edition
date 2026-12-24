#include "on12_rest_hold.h"
#include <climits>
#include <iterator>

namespace On12Graphics::Reconstruction {
namespace {
constexpr DXGI_FORMAT Formats[]{DXGI_FORMAT_R10G10B10A2_UNORM,DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R8G8B8A8_UNORM};
constexpr auto Readable=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
struct Parameters {float source_inverse[2],source_per_output[2],jitter[2];std::uint32_t fresh,reserved;};static_assert(sizeof(Parameters)==32,"Rest hold constants ABI");
}
HRESULT RestHold::Initialize(ID3D12Device* device,UINT sw,UINT sh,UINT ow,UINT oh,const void* vs,size_t vb,const void* ps,size_t pb){
    if(device_||!device||!sw||!sh||!ow||!oh||!vs||!ps||!vb||!pb)return E_INVALIDARG;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,6,0,0,0};D3D12_ROOT_PARAMETER roots[2]{};
    roots[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;roots[0].DescriptorTable={1,&range};roots[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    roots[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;roots[1].Constants={0,0,sizeof(Parameters)/4};roots[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxAnisotropy=1;sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;sampler.MaxLOD=D3D12_FLOAT32_MAX;sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    const D3D12_ROOT_SIGNATURE_DESC desc{2,roots,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_NONE};Ptr<ID3DBlob> blob,error;
    auto hr=D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error);if(FAILED(hr))return hr;
    hr=device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root_));if(FAILED(hr))return hr;
    const auto texture=[&](DXGI_FORMAT format,Ptr<ID3D12Resource>& out){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=ow;d.Height=oh;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Format=format;
        d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;heap.CreationNodeMask=heap.VisibleNodeMask=1;
        return device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,Readable,nullptr,IID_PPV_ARGS(&out));};
    hr=texture(Formats[0],held_);for(unsigned n=0;n<2&&SUCCEEDED(hr);++n){hr=texture(Formats[1],offset_[n]);if(SUCCEEDED(hr))hr=texture(Formats[2],reference_[n]);}if(FAILED(hr))return hr;
    for(auto& s:slots_){D3D12_DESCRIPTOR_HEAP_DESC d{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,6,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};hr=device->CreateDescriptorHeap(&d,IID_PPV_ARGS(&s.views));if(FAILED(hr))return hr;
        d={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,3,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};hr=device->CreateDescriptorHeap(&d,IID_PPV_ARGS(&s.targets));if(FAILED(hr))return hr;}
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};p.pRootSignature=root_.Get();p.VS={vs,vb};p.PS={ps,pb};p.SampleMask=UINT_MAX;for(auto& blend:p.BlendState.RenderTarget)blend.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
    p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;p.RasterizerState.DepthClipEnable=TRUE;p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.NumRenderTargets=static_cast<UINT>(std::size(Formats));for(size_t n=0;n<std::size(Formats);++n)p.RTVFormats[n]=Formats[n];p.SampleDesc.Count=1;
    hr=device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&pipeline_));if(FAILED(hr))return hr;
    device_=device;source_[0]=sw;source_[1]=sh;output_[0]=ow;output_[1]=oh;return S_OK;
}
HRESULT RestHold::Record(ID3D12GraphicsCommandList* list,UINT slot,ID3D12Resource* reconstructed,ID3D12Resource* current,ID3D12Resource* current_only,ID3D12Resource* motion,float jitter_x,float jitter_y){
    if(!Ready()||!list||slot>=slots_.size()||!reconstructed||!current||!current_only||!motion)return E_INVALIDARG;
    auto& s=slots_[slot];const UINT to=next_,from=next_^1;ID3D12Resource* inputs[]{reconstructed,current,current_only,motion,offset_[from].Get(),reference_[from].Get()};ID3D12Resource* targets[]{held_.Get(),offset_[to].Get(),reference_[to].Get()};
    auto view=s.views->GetCPUDescriptorHandleForHeapStart();for(auto* input:inputs){D3D12_SHADER_RESOURCE_VIEW_DESC v{};v.Format=input->GetDesc().Format;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.Texture2D.MipLevels=1;device_->CreateShaderResourceView(input,&v,view);view.ptr+=device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);}
    D3D12_CPU_DESCRIPTOR_HANDLE handles[3];D3D12_RESOURCE_BARRIER barriers[3]{};
    for(unsigned n=0;n<3;++n){handles[n]=s.targets->GetCPUDescriptorHandleForHeapStart();handles[n].ptr+=static_cast<SIZE_T>(n)*device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);device_->CreateRenderTargetView(targets[n],nullptr,handles[n]);
        barriers[n].Transition={targets[n],D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,Readable,D3D12_RESOURCE_STATE_RENDER_TARGET};}
    list->ResourceBarrier(3,barriers);
    const Parameters p{{1.f/source_[0],1.f/source_[1]},{static_cast<float>(source_[0])/output_[0],static_cast<float>(source_[1])/output_[1]},{jitter_x,jitter_y},valid_?0u:1u,0};
    const D3D12_VIEWPORT viewport{0,0,static_cast<float>(output_[0]),static_cast<float>(output_[1]),0,1};const D3D12_RECT scissor{0,0,static_cast<LONG>(output_[0]),static_cast<LONG>(output_[1])};
    ID3D12DescriptorHeap* heaps[]{s.views.Get()};list->SetPipelineState(pipeline_.Get());list->SetGraphicsRootSignature(root_.Get());list->SetDescriptorHeaps(1,heaps);list->SetGraphicsRootDescriptorTable(0,s.views->GetGPUDescriptorHandleForHeapStart());
    list->SetGraphicsRoot32BitConstants(1,sizeof(p)/4,&p,0);list->RSSetViewports(1,&viewport);list->RSSetScissorRects(1,&scissor);list->OMSetRenderTargets(3,handles,FALSE,nullptr);list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);list->DrawInstanced(3,1,0,0);
    for(auto& b:barriers)std::swap(b.Transition.StateBefore,b.Transition.StateAfter);list->ResourceBarrier(3,barriers);next_=from;valid_=true;++frames_;return S_OK;
}
}
