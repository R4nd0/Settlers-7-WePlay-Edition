#include "pch.h"
#include "on12_native_motion.h"
#include "water_on12_identity.h"

namespace On12NativeMotion {
using namespace D3D9on12;
namespace {
template<class Stage> bool ReadPose(Stage& values,On12Graphics::ShaderPose& pose){
    return values.GetConstantBufferData(ShaderConv::CB_FLOAT).Read(0,pose.floats.data(),256)
        &&values.GetConstantBufferData(ShaderConv::CB_INT).Read(0,pose.integers.data(),16)
        &&values.GetConstantBufferData(ShaderConv::CB_BOOL).Read(0,pose.booleans.data(),16);
}
template<class Stage> void WritePose(Stage& values,const On12Graphics::ShaderPose& pose){
    values.GetConstantBufferData(ShaderConv::CB_FLOAT).SetData(pose.floats.data(),0,256);
    values.GetConstantBufferData(ShaderConv::CB_INT).SetData(pose.integers.data(),0,16);
    values.GetConstantBufferData(ShaderConv::CB_BOOL).SetData(pose.booleans.data(),0,16);
}
bool ShaderKey(Shader* shader,std::string& key,bool executable){if(!shader)return false;const auto& code=shader->GetLegacyByteCode();
    return code.m_ptr&&code.m_size>=16&&code.m_size<=65536&&(executable?On12Graphics::ExecutableShaderKey(code.m_ptr,code.m_size,key):WaterOn12Identity::Hash(code.m_ptr,static_cast<ULONG>(code.m_size),key));}
}
struct Renderer::Impl {
    struct Pair {std::string vertex_key,pixel_key,assets_key;std::unique_ptr<VertexShader> vertex;std::unique_ptr<PixelShader> pixel;DWORD target=0,raster=0,confidence=0,sampler=0;};
    DWORD owner=0;bool active=false,poisoned=false,applied=false;
    std::vector<Pair> pairs;std::unique_ptr<Resource> previous;
    std::shared_ptr<Work> work;VertexShader* old_vertex=nullptr;PixelShader* old_pixel=nullptr;
    BoundRenderTarget old_target;Resource* old_texture=nullptr;SamplerStateID old_sampler;BlendStateID old_blend;bool old_srgb=false;
    On12Graphics::ShaderPose old_vs,old_ps;UINT sampler=0,target=0;
    OffsetArg vertex_offset=OffsetArg::AsOffsetInVertices(0),index_offset=OffsetArg::AsOffsetInIndices(0);
    HRESULT Upload(Device& device,const On12Graphics::PackedShaderPose& pose){
        if(!previous){auto resource=std::make_unique<Resource>(nullptr,&device);D3DDDI_RESOURCEFLAGS flags{};flags.Texture=1;flags.Dynamic=1;
            const auto hr=resource->Init(288,1,D3DFMT_A32B32G32R32F,flags);if(FAILED(hr))return hr;previous=std::move(resource);}
        D3DDDI_LOCKFLAGS flags{};flags.Discard=1;flags.WriteOnly=1;D3DDDIARG_LOCK argument{};LockRange range(argument);
        void* data=nullptr;UINT pitch=0,slice=0;const auto hr=previous->Lock(device,0,flags,range,false,data,pitch,slice);if(FAILED(hr))return hr;
        const bool valid=data&&pitch>=sizeof(pose);if(valid)std::memcpy(data,pose.data(),sizeof(pose));
        previous->Unlock(device,0,D3DDDI_UNLOCKFLAGS{},false);return valid?S_OK:E_FAIL;
    }
    Pair* Resolve(Device& device,const On12Graphics::MotionShaderAsset& asset,const std::string& assets_key){
        for(auto& pair:pairs)if(pair.assets_key==assets_key&&pair.vertex_key==asset.vertex_key&&pair.pixel_key==asset.pixel_key)return &pair;
        if(pairs.size()>=256)return nullptr;Pair pair;pair.vertex_key=asset.vertex_key;pair.pixel_key=asset.pixel_key;pair.assets_key=assets_key;
        const auto vb=asset.vertex.size()*sizeof(DWORD),pb=asset.pixel.size()*sizeof(DWORD);
        pair.vertex=std::make_unique<VertexShader>(device,*reinterpret_cast<const byte*>(asset.vertex.data()),vb,HashData(asset.vertex.data(),vb));
        pair.pixel=std::make_unique<PixelShader>(device,*reinterpret_cast<const byte*>(asset.pixel.data()),pb,HashData(asset.pixel.data(),pb));
        pair.target=asset.target;pair.raster=asset.raster;pair.confidence=asset.confidence;pair.sampler=VERTEX_SAMPLER0+asset.previous_sampler;
        pairs.push_back(std::move(pair));return &pairs.back();
    }
};
Renderer::Renderer():impl_(std::make_unique<Impl>()){}
Renderer::~Renderer()=default;
bool Renderer::Safe()const noexcept{return !impl_->poisoned;}
HRESULT Renderer::Begin(Device& device,const On12NativeMailbox::Geometry& geometry,std::shared_ptr<Work> work,OffsetArg vertex,OffsetArg index)noexcept {
    auto& state=*impl_;if(!work)return E_INVALIDARG;
    const auto reject=[&](HRESULT hr,WORD reason=0){Report(work->packet.marker,SUCCEEDED(hr)&&reason?MAKE_HRESULT(SEVERITY_SUCCESS,FACILITY_ITF,reason):hr,false,false);return hr;};
    if(state.poisoned||state.active)return reject(E_UNEXPECTED);
    if(!state.owner)state.owner=GetCurrentThreadId();if(state.owner!=GetCurrentThreadId())return reject(RPC_E_WRONG_THREAD);
    try {
        const auto& packet=work->packet;auto* output=static_cast<Resource*>(work->output);
        if(!Valid(packet))return reject(S_FALSE,1);if(!SameGeometry(packet.expected,geometry))return reject(S_FALSE,2);
        if(!work->assets)return reject(S_FALSE,3);if(!output)return reject(S_FALSE,4);if(output->GetParent()!=&device)return reject(S_FALSE,5);
        const auto& desc=output->GetLogicalDesc();auto& pipeline=device.GetPipelineState();auto& ps=pipeline.GetPixelStage();auto& vs=pipeline.GetVertexStage();
        const auto& viewport=vs.MotionViewport();auto* color=ps.GetRenderTarget(0).m_pResource;
        if(desc.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D||desc.Width!=packet.width||desc.Height!=packet.height
            ||desc.SampleDesc.Count!=1||output->GetD3DFormat()!=D3DFMT_A32B32G32R32F||!color||color==output
            ||color->GetLogicalDesc().Width!=packet.width||color->GetLogicalDesc().Height!=packet.height||color->GetLogicalDesc().SampleDesc.Count!=1)return reject(S_FALSE,6);
        if(viewport.TopLeftX!=0||viewport.TopLeftY!=0||viewport.Width!=static_cast<float>(packet.width)||viewport.Height!=static_cast<float>(packet.height))return reject(S_FALSE,7);
        if(ps.MotionBlend().AlphaBlendEnable)return reject(S_FALSE,8);
        if(!vs.GetCurrentD3D9VertexShader()||!ps.GetCurrentD3D9PixelShader())return reject(S_FALSE,9);
        if(vs.GetCurrentD3D9VertexShader()->IsWaterCompat()||ps.GetCurrentD3D9PixelShader()->IsWaterCompat())return reject(S_FALSE,10);
        std::string vertex_key,pixel_key;
        const bool executable=work->assets->HasExecutableKeys();
        if(!ShaderKey(vs.GetCurrentD3D9VertexShader(),vertex_key,executable)||!ShaderKey(ps.GetCurrentD3D9PixelShader(),pixel_key,executable))return reject(S_FALSE,11);
        const auto* asset=work->assets->Find(vertex_key,pixel_key,executable);if(!asset)return reject(S_FALSE,12);
        auto* pair=state.Resolve(device,*asset,work->assets->Fingerprint());if(!pair)return reject(E_OUTOFMEMORY);
        const auto uploaded=state.Upload(device,packet.previous);if(FAILED(uploaded))return reject(uploaded);
        if(!ReadPose(device.GetConstantsManager().GetVertexShaderConstants(),state.old_vs)||!ReadPose(device.GetConstantsManager().GetPixelShaderConstants(),state.old_ps))return reject(E_FAIL);
        state.work=work;state.old_vertex=vs.GetCurrentD3D9VertexShader();state.old_pixel=ps.GetCurrentD3D9PixelShader();
        state.target=pair->target;state.sampler=pair->sampler;state.old_target=ps.GetRenderTarget(pair->target);
        state.old_texture=ps.GetSRV(pair->sampler);state.old_sampler=ps.GetSamplerID(pair->sampler);state.old_srgb=ps.MotionSRGB(pair->sampler);state.old_blend=ps.MotionBlend();
        state.vertex_offset=vertex;state.index_offset=index;state.active=true;state.applied=false;
        vs.SetVertexShader(pair->vertex.get());ps.SetPixelShader(pair->pixel.get());ps.SetRenderTarget(pair->target,BoundRenderTarget(output,0));
        auto blend=state.old_blend;blend.ColorWriteMasks[pair->target]=0xf;ps.MotionBlend(blend);
        auto hr=ps.SetSRV(device,state.previous.get(),pair->sampler);if(FAILED(hr)){End(device);return reject(hr);}
        SamplerStateID sampler;sampler.MinFilter=sampler.MagFilter=D3DTEXF_POINT;sampler.AddressU=sampler.AddressV=sampler.AddressW=D3DTADDRESS_CLAMP;sampler.MaxAnisotropy=1;
        ps.MotionSampler(pair->sampler,sampler);ps.SetSRGBTexture(pair->sampler,false);
        const float raster[]{packet.width*.5f,-static_cast<float>(packet.height)*.5f,packet.jitter_x,packet.jitter_y},confidence[]{packet.confidence,0,0,0};
        auto& constants=device.GetConstantsManager().GetPixelShaderConstants().GetConstantBufferData(ShaderConv::CB_FLOAT);
        constants.SetData(raster,pair->raster,1);constants.SetData(confidence,pair->confidence,1);
        hr=device.ResolveDeferredState(vertex,index);if(FAILED(hr)){End(device);return reject(hr);}
        state.applied=true;Report(packet.marker,S_OK,true,false);return S_OK;
    }catch(const _com_error& error){if(state.active)End(device);return reject(error.Error());}
    catch(...){if(state.active)End(device);return reject(E_OUTOFMEMORY);}
}
HRESULT Renderer::End(Device& device)noexcept {
    auto& state=*impl_;if(!state.active)return state.poisoned?E_FAIL:S_OK;
    if(state.owner!=GetCurrentThreadId()){state.poisoned=true;return RPC_E_WRONG_THREAD;}
    HRESULT hr=E_FAIL;
    try {
        auto& pipeline=device.GetPipelineState();auto& ps=pipeline.GetPixelStage();
        pipeline.GetVertexStage().SetVertexShader(state.old_vertex);ps.SetPixelShader(state.old_pixel);ps.SetRenderTarget(state.target,state.old_target);
        hr=ps.SetSRV(device,state.old_texture,state.sampler);ps.MotionSampler(state.sampler,state.old_sampler);ps.SetSRGBTexture(state.sampler,state.old_srgb);ps.MotionBlend(state.old_blend);
        WritePose(device.GetConstantsManager().GetVertexShaderConstants(),state.old_vs);WritePose(device.GetConstantsManager().GetPixelShaderConstants(),state.old_ps);
        if(SUCCEEDED(hr))hr=device.ResolveDeferredState(state.vertex_offset,state.index_offset);
    }catch(const _com_error& error){hr=error.Error();}catch(...){hr=E_OUTOFMEMORY;}
    if(SUCCEEDED(hr)){state.active=false;Report(state.work->packet.marker,S_OK,false,state.applied);state.work.reset();}
    else {state.poisoned=true;Report(state.work->packet.marker,hr,false,false);}
    return hr;
}
RestoreGuard::~RestoreGuard(){if(auto* renderer=device_.PeekMotionRenderer())renderer->End(device_);}
}
