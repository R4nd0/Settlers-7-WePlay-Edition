#include "pch.h"
#include "on12_native_motion.h"
#include "on12_native_colour_packet.h"
#include "water_on12_identity.h"
#include "on12_pose_bindings.h"
#include "on12_reactive_program.h"
#include "on12_placement_bindings.h"
#include "on12_alpha_history_state.h"
#include <map>
#include <mutex>

namespace D3D9on12 {
// The constructor owns an immutable bytecode copy. Keep cryptographic keys in
// that same shader lifetime, never in a pointer-keyed global cache. All callers
// hold this device's motion-renderer lock through the original draw.
bool Shader::MotionKey(bool executable,std::string& output){
    auto& cached=m_motionKeys[executable?1:0];
    if(cached.empty()){
        const auto& code=GetLegacyByteCode();if(!code.m_ptr||code.m_size<16||code.m_size>65536)return false;std::string prepared;
        if(!(executable?On12Graphics::ExecutableShaderKey(code.m_ptr,code.m_size,prepared):WaterOn12Identity::Hash(code.m_ptr,static_cast<ULONG>(code.m_size),prepared)))return false;
        cached=std::move(prepared);
    }
    output=cached;return true;
}
}
namespace On12NativeMotion {
using namespace D3D9on12;
namespace {
struct Elapsed {
    std::uint64_t& ticks;LARGE_INTEGER start{};
    explicit Elapsed(std::uint64_t& value):ticks(value){QueryPerformanceCounter(&start);}
    ~Elapsed(){LARGE_INTEGER end{};if(start.QuadPart&&QueryPerformanceCounter(&end)&&end.QuadPart>=start.QuadPart)ticks+=static_cast<std::uint64_t>(end.QuadPart-start.QuadPart);}
};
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
bool ShaderKey(Shader* shader,std::string& key,bool executable){return shader&&shader->MotionKey(executable,key);}
}
template<class Map,class Key> std::uint64_t Identity(Map& map,const Key& key,std::uint64_t frame,std::uint64_t& sequence){
    const auto found=map.find(key);if(found!=map.end()){found->second.second=frame;return found->second.first;}
    if(map.size()>=8192||sequence==UINT64_MAX)return 0;const auto value=++sequence;map.emplace(key,std::make_pair(value,frame));return value;
}
template<class Map> void Prune(Map& map,std::uint64_t frame){for(auto at=map.begin();at!=map.end();)if(at->second.second<frame&&frame-at->second.second>2)at=map.erase(at);else ++at;}
std::vector<std::uint64_t> GeometryIdentity(const On12NativeMailbox::Geometry& geometry){
    std::vector<std::uint64_t> key{geometry.layout,geometry.used_mask,geometry.instance_mask};
    std::array<DWORD,8> draw{};std::memcpy(draw.data(),&geometry.draw,sizeof(geometry.draw));for(const auto value:draw)key.push_back(value);
    for(UINT n=0;n<16;++n)if(geometry.used_mask&(1u<<n)){const auto& b=geometry.vertices[n];const auto content=(geometry.instance_mask&(1u<<n))?geometry.instance_contents[n]:0;
        key.insert(key.end(),{b.lifetime,content?1ull:0ull,content?content:b.version,b.bytes,content?0ull:b.offset,b.stride,geometry.instance_step_rates[n],geometry.stream_element_bytes[n]});}
    if(geometry.draw.indices){const auto& b=geometry.index;key.insert(key.end(),{b.lifetime,b.version,b.bytes,b.offset,b.stride});}return key;
}
template<class T> void Bytes(std::vector<unsigned char>& output,const T& value){const auto* bytes=reinterpret_cast<const unsigned char*>(&value);output.insert(output.end(),bytes,bytes+sizeof(value));}
struct Renderer::Impl {
    // D3D9 may hand sequential DDI calls between the producer and its worker.
    // Retain exclusive ownership through the original draw and restoration.
    std::recursive_mutex mutex;std::unique_lock<std::recursive_mutex> draw_lock;
    struct Pair {std::string vertex_key,pixel_key,assets_key;std::unique_ptr<VertexShader> vertex;std::unique_ptr<PixelShader> pixel;DWORD target=0,raster=0,confidence=0,sampler=0;
        On12Graphics::PoseBindings globals,pixel_globals,vertex_inputs,pixel_inputs,material_inputs;On12Graphics::PlacementBindings placement;On12Graphics::PreviousPoseConstants previous_constants;bool direct_constants=false;
        std::unique_ptr<On12Graphics::MaterialPoseBindings> material_pose;std::unique_ptr<On12Graphics::CompiledPoseBindings> canonical_pose,history_pose;bool metadata_ready=false,alpha_history=false,colour_motion=false;};
    // Read without the lock by the four checks every draw passes; written with it held.
    std::atomic<bool> active{false},poisoned{false},frame_active{false};
    DWORD owner=0;bool applied=false,restore_pose=true,pose_texture_bound=false,colour_bound=false;
    // variant: 0 full, 1 binary zero-alpha, 2 alpha, 3 additive RGB, 4 additive RGB*alpha
// (bits 16-23: coverage scale n/255, 0 = 1.0),
// 0x100|v constant v/255 (graded water). See On12Graphics::ReactiveGrade.
struct Coverage {std::string key;bool water=false;DWORD variant=0;std::unique_ptr<PixelShader> pixel;DWORD target=0;};
    std::vector<Coverage> coverage;
    std::vector<Pair> pairs;std::unique_ptr<Resource> previous;
    On12Graphics::PackedShaderPose uploaded_pose{};bool uploaded_pose_valid=false;
    std::shared_ptr<Work> work;VertexShader* old_vertex=nullptr;PixelShader* old_pixel=nullptr;
    BoundRenderTarget old_target,old_coverage_target;Resource* old_texture=nullptr;SamplerStateID old_sampler;BlendStateID old_blend;bool old_srgb=false;
    Resource* old_alpha_texture=nullptr;SamplerStateID old_alpha_sampler;bool old_alpha_srgb=false,alpha_bound=false;
    On12Graphics::ShaderPose old_vs,old_ps;UINT sampler=0,target=0;
    OffsetArg vertex_offset=OffsetArg::AsOffsetInVertices(0),index_offset=OffsetArg::AsOffsetInIndices(0);
    On12Graphics::PoseHistory history{8192};HistoryStatistics history_stats;
    std::map<std::vector<std::uint64_t>,std::pair<std::uint64_t,std::uint64_t>> geometry_ids;
    std::map<std::string,std::pair<std::uint64_t,std::uint64_t>> program_ids;
    std::map<std::vector<unsigned char>,std::pair<std::uint64_t,std::uint64_t>> material_ids;
    std::map<std::vector<unsigned char>,std::pair<std::uint64_t,std::uint64_t>> placement_ids;
    std::uint64_t identity_sequence=0,frame=0,epoch=0,stream_cookie=0,stream_resource=0,output_key=0,signal=0;
    bool frame_valid=false,untracked_allowed=false;std::uint64_t untracked_draws=0;Resource* depth_target=nullptr;Resource* depth_stencil=nullptr;CComPtr<ID3D12Fence> fence;
    std::uint64_t reactive_output=0,reactive_colour=0;
    DWORD frame_width=0,frame_height=0;
    UINT history_trace=0;
    struct AlphaAtlas {std::array<std::unique_ptr<Resource>,2> images;On12Graphics::AlphaHistoryState state;
        UINT64 bytes=0,last_frame=0,last_epoch=0;D3D12_RESOURCE_DESC description{};};
    std::map<UINT64,AlphaAtlas> alpha_atlases;UINT64 alpha_bytes=0;
    struct AlphaRead {Resource* image=nullptr;bool normalized=false,ready=false;};
    AlphaRead AlphaSnapshot(Device& device,Resource& source,UINT64 frame_number,UINT64 frame_epoch,UINT64 version){
        AlphaRead fallback{&source,false,true};auto* underlying=source.GetUnderlyingResource();
        auto* native=underlying?underlying->GetUnderlyingResource():nullptr;if(!native||source.GetD3DFormat()!=D3DFMT_A8R8G8B8)return fallback;
        const auto desc=native->GetDesc();if(desc.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D||desc.DepthOrArraySize!=1||desc.SampleDesc.Count!=1
            ||!desc.MipLevels||desc.MipLevels>15||!(desc.Flags&D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))return fallback;
        constexpr UINT64 budget=64ull*1024*1024;if(desc.Width>16384||desc.Height>16384)return fallback;
        auto allocation_desc=desc;allocation_desc.Flags=D3D12_RESOURCE_FLAG_NONE;allocation_desc.Alignment=0;allocation_desc.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;
        const auto allocation=device.GetDevice().GetResourceAllocationInfo(0,1,&allocation_desc);
        if(!allocation.SizeInBytes||allocation.SizeInBytes>budget/2)return fallback;const UINT64 bytes=allocation.SizeInBytes*2;
        const auto id=source.ID();auto found=alpha_atlases.find(id);
        try{
            if(found==alpha_atlases.end()){
                while(alpha_atlases.size()>=8||alpha_bytes>budget-bytes){auto oldest=alpha_atlases.end();
                    for(auto it=alpha_atlases.begin();it!=alpha_atlases.end();++it)if((it->second.last_frame!=frame_number||it->second.last_epoch!=frame_epoch)
                        &&(oldest==alpha_atlases.end()||it->second.last_frame<oldest->second.last_frame))oldest=it;
                    if(oldest==alpha_atlases.end())return fallback;alpha_bytes-=oldest->second.bytes;alpha_atlases.erase(oldest);}
                AlphaAtlas atlas;atlas.bytes=bytes;atlas.description=desc;D3DDDI_RESOURCEFLAGS flags{};flags.Texture=1;flags.NotLockable=1;
                for(auto& image:atlas.images){image=std::make_unique<Resource>(nullptr,&device);
                    if(FAILED(image->Init(static_cast<UINT>(desc.Width),desc.Height,D3DFMT_A8R8G8B8,flags,desc.MipLevels)))return fallback;
                    const auto& copy=image->GetDesc();if(copy.Width!=desc.Width||copy.Height!=desc.Height||copy.MipLevels!=desc.MipLevels||copy.Format!=desc.Format)return fallback;}
                found=alpha_atlases.emplace(id,std::move(atlas)).first;alpha_bytes+=bytes;
            }
            auto& atlas=found->second;const auto& shape=atlas.description;
            if(shape.Width!=desc.Width||shape.Height!=desc.Height||shape.MipLevels!=desc.MipLevels||shape.Format!=desc.Format)return fallback;
            const auto read=atlas.state.Observe(frame_number,frame_epoch,id,version);atlas.last_frame=frame_number;atlas.last_epoch=frame_epoch;
            if(read.copy){device.GetContext().ResourceCopy(atlas.images[read.current_slot]->GetUnderlyingResource(),underlying);
                if(!atlas.state.CopyRecorded(frame_number,frame_epoch,id,version))return fallback;}
            return {read.previous?atlas.images[read.previous_slot].get():&source,true,read.previous};
        }catch(...){if(found!=alpha_atlases.end())found->second.state.Reset();
            if(FAILED(device.GetDevice().GetDeviceRemovedReason()))throw;return fallback;}
    }
    void Unsupported(DWORD reasons,const On12NativeMailbox::Message& marker,const On12NativeMailbox::Geometry& geometry,
        On12Graphics::PoseStatus status,const std::string& vertex={},const std::string& pixel={},DWORD vertex_samplers=0,DWORD pixel_samplers=0)noexcept {
        if(!reasons)reasons=ReasonBit(UnsupportedReason::HistoryRejected);
        for(UINT n=0;n<history_stats.unsupported_reasons.size();++n)if(reasons&(1u<<n))++history_stats.unsupported_reasons[n];
        auto& sample=history_stats.unsupported_sample;if(sample.reasons)return;
        sample.reasons=reasons;sample.pose_status=static_cast<DWORD>(status);sample.frame=marker.frame;sample.geometry=geometry;
        sample.vertex_samplers=vertex_samplers;sample.pixel_samplers=pixel_samplers;
        if(vertex.size()==64)std::memcpy(sample.vertex.data(),vertex.c_str(),65);
        if(pixel.size()==64)std::memcpy(sample.pixel.data(),pixel.c_str(),65);
    }
    HRESULT Upload(Device& device,const On12Graphics::PackedShaderPose& pose){
        // Only this renderer owns and writes the retained texture. Byte equality
        // allows adjacent draws to share its contents without discard/rename.
        // Command ordering and resource lifetime remain unchanged.
        if(previous&&uploaded_pose_valid&&!std::memcmp(uploaded_pose.data(),pose.data(),sizeof(pose))){++history_stats.pose_upload_reuses;return S_OK;}
        uploaded_pose_valid=false;Elapsed elapsed(history_stats.pose_upload_ticks);
        if(!previous){auto resource=std::make_unique<Resource>(nullptr,&device);D3DDDI_RESOURCEFLAGS flags{};flags.Texture=1;flags.NotLockable=1;
            const auto hr=resource->Init(288,1,D3DFMT_A32B32G32R32F,flags);if(FAILED(hr))return hr;
            const auto access=resource->GetUnderlyingResource()->AppDesc()->CPUAccessFlags();
            if(access)return E_UNEXPECTED;
            previous=std::move(resource);}
        // Copy through the translation layer's fence-retained upload allocator.
        // Each update owns its source bytes until GPU consumption, while the
        // sampled texture keeps its identity instead of being renamed per draw.
        // This is internal data and must not inherit the game's predication.
        auto* resource=previous->GetUnderlyingResource();
        const D3D11_SUBRESOURCE_DATA data{pose.data(),static_cast<UINT>(sizeof(pose)),static_cast<UINT>(sizeof(pose))};
        device.GetContext().UpdateSubresources(resource,resource->GetFullSubresourceSubset(),&data,nullptr,
            D3D12TranslationLayer::ImmediateContext::UpdateSubresourcesFlags::ScenarioImmediateContextInternalOp);
        uploaded_pose=pose;uploaded_pose_valid=true;++history_stats.pose_uploads;return S_OK;
    }
    Pair* Resolve(Device& device,const On12Graphics::MotionShaderAsset& asset,const std::string& assets_key,VertexShader* original_vertex,PixelShader* original_pixel){
        for(auto& pair:pairs)if(pair.assets_key==assets_key&&pair.vertex_key==asset.vertex_key&&pair.pixel_key==asset.pixel_key)return &pair;
        if(pairs.size()>=256)return nullptr;Pair pair;pair.vertex_key=asset.vertex_key;pair.pixel_key=asset.pixel_key;pair.assets_key=assets_key;
        const auto vb=asset.vertex.size()*sizeof(DWORD),pb=asset.pixel.size()*sizeof(DWORD);
        std::vector<DWORD> direct;pair.direct_constants=pair.previous_constants.Build(asset.vertex,direct);const auto& vertex_code=pair.direct_constants?direct:asset.vertex;const auto vertex_bytes=vertex_code.size()*4;
        pair.vertex=std::make_unique<VertexShader>(device,*reinterpret_cast<const byte*>(vertex_code.data()),vertex_bytes,HashData(vertex_code.data(),vertex_bytes));
        pair.pixel=std::make_unique<PixelShader>(device,*reinterpret_cast<const byte*>(asset.pixel.data()),pb,HashData(asset.pixel.data(),pb));
        pair.target=asset.target;pair.raster=asset.raster;pair.confidence=asset.confidence;pair.sampler=VERTEX_SAMPLER0+asset.previous_sampler;
        pair.alpha_history=asset.alpha_history;
        pair.colour_motion=asset.colour_motion;
        if(original_vertex&&original_pixel){const auto& original_vs=original_vertex->GetLegacyByteCode();const auto& original_ps=original_pixel->GetLegacyByteCode();
            pair.metadata_ready=pair.globals.Load(asset.vertex.data(),vb)&&pair.pixel_globals.Load(asset.pixel.data(),pb)
                &&pair.vertex_inputs.Load(original_vs.m_ptr,original_vs.m_size,false)&&pair.pixel_inputs.Load(original_ps.m_ptr,original_ps.m_size,false);
            pair.placement.Load(asset.coverage_vertex.empty()?asset.vertex.data():asset.coverage_vertex.data(),asset.coverage_vertex.empty()?vb:asset.coverage_vertex.size()*4);
            pair.material_inputs=pair.pixel_inputs;
            if(pair.colour_motion){On12Graphics::AlphaDependencies live;
                if(!On12Graphics::BuildAlphaDependencies(original_ps.m_ptr,original_ps.m_size,live)||!live.binary_alpha||live.source_zero_rgb||live.source_zero_samples!=1
                    ||live.material.floats!=asset.coverage.material.floats||live.material.integers!=asset.coverage.material.integers||live.material.booleans!=asset.coverage.material.booleans
                    ||live.material.samplers!=asset.coverage.material.samplers||live.source_zero_coordinate_samplers!=asset.coverage.source_zero_coordinate_samplers)pair.metadata_ready=false;
                pair.material_inputs=asset.coverage.material;
                if(!asset.coverage_vertex.empty()){On12Graphics::PoseBindings pose_coverage;
                    if(!pose_coverage.Load(asset.coverage_vertex.data(),asset.coverage_vertex.size()*4)||pose_coverage.samplers)pair.metadata_ready=false;
                    for(UINT n=0;n<256;++n)if(pose_coverage.floats[n]&&!pair.globals.floats[n])pair.metadata_ready=false;
                    for(UINT n=0;n<16;++n)if((pose_coverage.integers[n]&&!pair.globals.integers[n])||(pose_coverage.booleans[n]&&!pair.globals.booleans[n]))pair.metadata_ready=false;
                    if(pair.metadata_ready)pair.history_pose=std::make_unique<On12Graphics::CompiledPoseBindings>(pose_coverage);
                }
            }
        }
        if(pair.alpha_history&&(!(pair.pixel_inputs.samplers&1u)||(pair.pixel_inputs.samplers&(1u<<15))||pair.vertex_inputs.samplers))pair.metadata_ready=false;
        if(pair.metadata_ready){pair.material_pose=std::make_unique<On12Graphics::MaterialPoseBindings>(pair.colour_motion?pair.material_inputs:pair.pixel_globals);pair.canonical_pose=std::make_unique<On12Graphics::CompiledPoseBindings>(pair.globals);}
        pairs.push_back(std::move(pair));return &pairs.back();
    }
    Coverage* ResolveCoverage(Device& device,PixelShader& original,const std::string& key,DWORD variant){
        for(auto& item:coverage)if(item.key==key&&item.water==original.IsWaterCompat()&&item.variant==variant)return &item;
        if(coverage.size()>=256)return nullptr;On12Graphics::ReactivePixelProgram program;const auto& code=original.GetLegacyByteCode();
        bool built=false;
        if(variant&0x100u)built=On12Graphics::BuildReactivePixel(code.m_ptr,code.m_size,program,static_cast<float>(variant&0xffu)/255.0f);
        else if(variant)built=On12Graphics::BuildReactivePixelIgnoringZeroAlpha(code.m_ptr,code.m_size,program,static_cast<On12Graphics::ReactiveGrade>((variant&0xffu)-1),(variant>>16)?static_cast<float>(variant>>16)/255.0f:1.0f);
        else built=On12Graphics::BuildReactivePixel(code.m_ptr,code.m_size,program);
        if(!built)return nullptr;
        Coverage item;item.key=key;item.water=original.IsWaterCompat();item.variant=variant;item.target=program.target;const auto bytes=program.code.size()*4;
        item.pixel=std::make_unique<PixelShader>(device,*reinterpret_cast<const byte*>(program.code.data()),bytes,HashData(program.code.data(),bytes));
        item.pixel->MotionWaterCompat(item.water);coverage.push_back(std::move(item));return &coverage.back();
    }
};
Renderer::Renderer():impl_(std::make_unique<Impl>()){}
Renderer::~Renderer()=default;
bool Renderer::Safe()const noexcept{return !impl_->poisoned.load(std::memory_order_acquire);}
HRESULT Renderer::Begin(Device& device,const On12NativeMailbox::Geometry& geometry,std::shared_ptr<Work> work,OffsetArg vertex,OffsetArg index)noexcept {
    auto& state=*impl_;std::unique_lock<std::recursive_mutex> lock(state.mutex);if(!work)return E_INVALIDARG;
    const auto reject=[&](HRESULT hr,WORD reason=0){Report(work->packet.marker,SUCCEEDED(hr)&&reason?MAKE_HRESULT(SEVERITY_SUCCESS,FACILITY_ITF,reason):hr,false,false);return hr;};
    if(state.poisoned||state.active)return reject(E_UNEXPECTED);
    state.owner=GetCurrentThreadId();
    try {
        const auto& packet=work->packet;auto* output=static_cast<Resource*>(work->output);
        if(!Valid(packet))return reject(S_FALSE,1);if(!packet.flags&&!SameGeometry(packet.expected,geometry))return reject(S_FALSE,2);
        if(!work->assets)return reject(S_FALSE,3);if(!output)return reject(S_FALSE,4);if(output->GetParent()!=&device)return reject(S_FALSE,5);
        const auto& desc=output->GetLogicalDesc();auto& pipeline=device.GetPipelineState();auto& ps=pipeline.GetPixelStage();auto& vs=pipeline.GetVertexStage();
        const auto& viewport=vs.MotionViewport();auto* color=ps.GetRenderTarget(0).m_pResource;
        if(desc.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D||desc.Width!=packet.width||desc.Height!=packet.height
            ||desc.SampleDesc.Count!=1||output->GetD3DFormat()!=D3DFMT_A32B32G32R32F||!color||color==output
            ||color->GetLogicalDesc().Width!=packet.width||color->GetLogicalDesc().Height!=packet.height||color->GetLogicalDesc().SampleDesc.Count!=1)return reject(S_FALSE,6);
        if(viewport.TopLeftX!=0||viewport.TopLeftY!=0||viewport.Width!=static_cast<float>(packet.width)||viewport.Height!=static_cast<float>(packet.height))return reject(S_FALSE,7);
        const bool colour=work->colour!=nullptr;const auto original_blend=ps.MotionBlend();
        if(!colour&&original_blend.AlphaBlendEnable)return reject(S_FALSE,8);
        if(colour&&(!original_blend.AlphaBlendEnable||original_blend.AlphaToCoverageEnable||!On12Graphics::ZeroAlphaRgbNoop(original_blend.SrcBlend,original_blend.DstBlend,original_blend.BlendOp)))return reject(S_FALSE,8);
        if(!vs.GetCurrentD3D9VertexShader()||!ps.GetCurrentD3D9PixelShader())return reject(S_FALSE,9);
        if(vs.GetCurrentD3D9VertexShader()->IsWaterCompat()||ps.GetCurrentD3D9PixelShader()->IsWaterCompat())return reject(S_FALSE,10);
        std::string vertex_key,pixel_key;
        const bool executable=work->assets->HasExecutableKeys();
        if(!ShaderKey(vs.GetCurrentD3D9VertexShader(),vertex_key,executable)||!ShaderKey(ps.GetCurrentD3D9PixelShader(),pixel_key,executable))return reject(S_FALSE,11);
        const auto* asset=work->assets->Find(vertex_key,pixel_key,executable);if(!asset)return reject(S_FALSE,12);
        if(asset->colour_motion!=colour)return reject(S_FALSE,13);
        Resource* coverage=nullptr;
        if(colour){const auto& request=*work->colour;coverage=static_cast<Resource*>(work->colour_reactive_output);
            if(!Valid(request)||work->assets->Find(request.vertex_key,request.pixel_key,true)!=asset||!coverage||coverage==output||coverage==color||coverage->GetParent()!=&device)return reject(S_FALSE,14);
            const auto& shape=coverage->GetLogicalDesc();auto* native_colour=color->GetUnderlyingResource();auto* native_coverage=coverage->GetUnderlyingResource();
            if(shape.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D||shape.Width!=packet.width||shape.Height!=packet.height||shape.SampleDesc.Count!=1||coverage->GetD3DFormat()!=D3DFMT_R32F
                ||!native_colour||!native_coverage||reinterpret_cast<std::uintptr_t>(native_colour->GetUnderlyingResource())!=request.colour12
                ||reinterpret_cast<std::uintptr_t>(native_coverage->GetUnderlyingResource())!=request.reactive_output12
                ||(color->GetD3DFormat()!=D3DFMT_A8R8G8B8&&color->GetD3DFormat()!=D3DFMT_X8R8G8B8)||asset->target!=1||asset->reactive_target!=2)return reject(S_FALSE,15);
            const auto& depth=ps.GetDepthStencilStateID();
            if(!depth.ZEnable||depth.ZWriteEnable||depth.ZFunc!=D3DCMP_EQUAL-1||!ps.GetDepthStencil()||ps.GetDepthStencil()!=state.depth_stencil
                ||viewport.MinDepth!=0||viewport.MaxDepth!=1)return reject(S_FALSE,16);
        }
        auto* pair=state.Resolve(device,*asset,work->assets->Fingerprint(),vs.GetCurrentD3D9VertexShader(),ps.GetCurrentD3D9PixelShader());if(!pair)return reject(E_OUTOFMEMORY);
        if(colour&&!pair->metadata_ready)return reject(S_FALSE,17);
        if(!pair->direct_constants){const auto uploaded=state.Upload(device,packet.previous);if(FAILED(uploaded))return reject(uploaded);}
        if(!ReadPose(device.GetConstantsManager().GetVertexShaderConstants(),state.old_vs)||!ReadPose(device.GetConstantsManager().GetPixelShaderConstants(),state.old_ps))return reject(E_FAIL);
        state.work=work;state.old_vertex=vs.GetCurrentD3D9VertexShader();state.old_pixel=ps.GetCurrentD3D9PixelShader();
        state.target=pair->target;state.sampler=pair->sampler;state.old_target=ps.GetRenderTarget(pair->target);
        state.old_texture=ps.GetSRV(pair->sampler);state.old_sampler=ps.GetSamplerID(pair->sampler);state.old_srgb=ps.MotionSRGB(pair->sampler);state.old_blend=original_blend;
        if(colour)state.old_coverage_target=ps.GetRenderTarget(2);
        state.alpha_bound=pair->alpha_history;
        if(state.alpha_bound){state.old_alpha_texture=ps.GetSRV(15);state.old_alpha_sampler=ps.GetSamplerID(15);state.old_alpha_srgb=ps.MotionSRGB(15);}
        state.vertex_offset=vertex;state.index_offset=index;state.draw_lock=std::move(lock);state.active=true;state.applied=false;state.restore_pose=true;state.pose_texture_bound=!pair->direct_constants;state.colour_bound=colour;
        vs.SetVertexShader(pair->vertex.get());ps.SetPixelShader(pair->pixel.get());ps.SetRenderTarget(pair->target,BoundRenderTarget(output,0));
        auto blend=state.old_blend;blend.ColorWriteMasks[pair->target]=0xf;
        if(colour){ps.SetRenderTarget(2,BoundRenderTarget(coverage,0));blend.ColorWriteMasks[2]=1;blend.ReactiveTarget=5;}
        ps.MotionBlend(blend);
        auto hr=S_OK;if(pair->direct_constants){auto& values=device.GetConstantsManager().GetVertexShaderConstants().GetConstantBufferData(ShaderConv::CB_FLOAT);
            for(const auto& binding:pair->previous_constants.Bindings())values.SetData(packet.previous.data()+binding.texel*4,binding.constant,1);
        }else hr=ps.SetSRV(device,state.previous.get(),pair->sampler);if(FAILED(hr)){End(device);return reject(hr);}
        SamplerStateID sampler;sampler.MinFilter=sampler.MagFilter=D3DTEXF_POINT;sampler.AddressU=sampler.AddressV=sampler.AddressW=D3DTADDRESS_CLAMP;sampler.MaxAnisotropy=1;
        if(state.pose_texture_bound){ps.MotionSampler(pair->sampler,sampler);ps.SetSRGBTexture(pair->sampler,false);}
        if(state.alpha_bound){auto* image=static_cast<Resource*>(work->alpha_previous);if(!image)image=ps.GetSRV(0);
            hr=ps.SetSRV(device,image,15);if(FAILED(hr)){End(device);return reject(hr);}ps.MotionSampler(15,ps.GetSamplerID(0));ps.SetSRGBTexture(15,ps.MotionSRGB(0));}
        const float raster[]{packet.width*.5f,-static_cast<float>(packet.height)*.5f,packet.jitter_x,packet.jitter_y},confidence[]{packet.confidence,state.alpha_bound&&work->alpha_material?1.f:0.f,0,0};
        auto& constants=device.GetConstantsManager().GetPixelShaderConstants().GetConstantBufferData(ShaderConv::CB_FLOAT);
        constants.SetData(raster,pair->raster,1);constants.SetData(confidence,pair->confidence,1);
        {Elapsed elapsed(state.history_stats.resolve_ticks);hr=device.ResolveDeferredState(vertex,index);}if(FAILED(hr)){End(device);return reject(hr);}
        state.applied=true;Report(packet.marker,S_OK,true,false);return S_OK;
    }catch(const _com_error& error){if(state.active)End(device);return reject(error.Error());}
    catch(...){if(state.active)End(device);return reject(E_OUTOFMEMORY);}
}
HRESULT Renderer::End(Device& device)noexcept {
    auto& state=*impl_;if(!state.active.load(std::memory_order_acquire))return state.poisoned?E_FAIL:S_OK;
    std::lock_guard<std::recursive_mutex> lock(state.mutex);if(!state.active)return state.poisoned?E_FAIL:S_OK;
    if(state.owner!=GetCurrentThreadId()){state.poisoned=true;return RPC_E_WRONG_THREAD;}
    HRESULT hr=E_FAIL;
    Elapsed elapsed(state.history_stats.restore_ticks);
    try {
        auto& pipeline=device.GetPipelineState();auto& ps=pipeline.GetPixelStage();
        pipeline.GetVertexStage().SetVertexShader(state.old_vertex);ps.SetPixelShader(state.old_pixel);ps.SetRenderTarget(state.target,state.old_target);
        if(state.colour_bound)ps.SetRenderTarget(2,state.old_coverage_target);
        hr=S_OK;ps.MotionBlend(state.old_blend);
        if(state.restore_pose){if(state.pose_texture_bound){hr=ps.SetSRV(device,state.old_texture,state.sampler);ps.MotionSampler(state.sampler,state.old_sampler);ps.SetSRGBTexture(state.sampler,state.old_srgb);}
            if(state.alpha_bound){const auto alpha_hr=ps.SetSRV(device,state.old_alpha_texture,15);if(SUCCEEDED(hr))hr=alpha_hr;ps.MotionSampler(15,state.old_alpha_sampler);ps.SetSRGBTexture(15,state.old_alpha_srgb);}
            WritePose(device.GetConstantsManager().GetVertexShaderConstants(),state.old_vs);WritePose(device.GetConstantsManager().GetPixelShaderConstants(),state.old_ps);}
        // Setters restore the complete original logical state and mark its
        // deferred bindings dirty. DrawProlog resolves those bindings before
        // every subsequent original draw. Resolving here would upload/bind the
        // same state once more even when the next DDI changes it immediately.
    }catch(const _com_error& error){hr=error.Error();}catch(...){hr=E_OUTOFMEMORY;}
        if(SUCCEEDED(hr)){state.active=false;state.alpha_bound=false;state.colour_bound=false;Report(state.work->packet.marker,S_OK,false,state.applied);state.work.reset();}
    else {state.poisoned=true;Report(state.work->packet.marker,hr,false,false);}
    if(state.draw_lock.owns_lock())state.draw_lock.unlock();return hr;
}
HRESULT Renderer::BeginReactive(Device& device,std::shared_ptr<Work> work,OffsetArg vertex,OffsetArg index)noexcept {
    auto& state=*impl_;std::unique_lock<std::recursive_mutex> lock(state.mutex);if(!work||!work->reactive)return E_INVALIDARG;
    const auto& input=*work->reactive;const auto& marker=work->packet.marker;
    Elapsed elapsed(state.history_stats.reactive_ticks);
    const auto reject=[&](HRESULT hr,WORD reason=0){state.frame_valid=false;const auto status=SUCCEEDED(hr)&&reason?MAKE_HRESULT(SEVERITY_SUCCESS,FACILITY_ITF,reason):hr;
        state.history_stats.result=status;Report(marker,status,false,false);return hr;};
    if(state.poisoned||state.active)return reject(E_UNEXPECTED);state.owner=GetCurrentThreadId();
    try {
        if(!Valid(input)||!state.frame_active||state.frame!=marker.frame||state.epoch!=input.epoch||state.stream_cookie!=marker.cookie
            ||state.stream_resource!=marker.resource12)return reject(S_FALSE,41);
        if(input.width!=state.frame_width||input.height!=state.frame_height)return reject(S_FALSE,49);
        if(state.reactive_output&&(state.reactive_output!=input.output12||state.reactive_colour!=input.colour12))return reject(S_FALSE,48);
        auto& pipeline=device.GetPipelineState();auto& ps=pipeline.GetPixelStage();auto& vs=pipeline.GetVertexStage();
        auto* output=static_cast<Resource*>(work->output);auto* colour=ps.GetRenderTarget(0).m_pResource;
        if(!output||!colour||output==colour||output->GetParent()!=&device||colour->GetParent()!=&device)return reject(S_FALSE,42);
        const auto& description=output->GetLogicalDesc();const auto& source=colour->GetLogicalDesc();const auto& viewport=vs.MotionViewport();
        auto* underlying=colour->GetUnderlyingResource();
        if(!underlying||reinterpret_cast<std::uintptr_t>(underlying->GetUnderlyingResource())!=input.colour12
            ||description.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D||description.Width!=input.width||description.Height!=input.height
            ||description.SampleDesc.Count!=1||output->GetD3DFormat()!=D3DFMT_R32F
            ||(colour->GetD3DFormat()!=D3DFMT_A8R8G8B8&&colour->GetD3DFormat()!=D3DFMT_X8R8G8B8)
            ||source.Width!=input.width||source.Height!=input.height||source.SampleDesc.Count!=1)return reject(S_FALSE,43);
        if(ps.GetRenderTarget(0).m_subresource||viewport.MinDepth!=0||viewport.MaxDepth!=1
            ||viewport.TopLeftX!=0||viewport.TopLeftY!=0||viewport.Width!=static_cast<float>(input.width)||viewport.Height!=static_cast<float>(input.height)
            ||(!ps.MotionBlend().AlphaBlendEnable&&!input.flags))return reject(S_FALSE,44);
        auto* original=ps.GetCurrentD3D9PixelShader();std::string vk,pk;
        if(!original||!ShaderKey(vs.GetCurrentD3D9VertexShader(),vk,true)||!ShaderKey(original,pk,true))return reject(S_FALSE,45);
        const auto matches=[](const auto& bytes,const std::string& key){const char hex[]="0123456789abcdef";if(key.size()!=64)return false;
            for(size_t n=0;n<bytes.size();++n)if(key[n*2]!=hex[bytes[n]>>4]||key[n*2+1]!=hex[bytes[n]&15])return false;return true;};
        if(!matches(input.vertex_key,vk)||!matches(input.pixel_key,pk))return reject(S_FALSE,46);
        const auto blend_state=ps.MotionBlend();
        const bool water=original->IsWaterCompat()||input.flags;
        const bool zero_alpha_noop=!water&&blend_state.AlphaBlendEnable
            &&On12Graphics::ZeroAlphaRgbNoop(blend_state.SrcBlend,blend_state.DstBlend,blend_state.BlendOp);
        const bool additive=!water&&blend_state.AlphaBlendEnable&&On12Graphics::AdditiveRgb(blend_state.SrcBlend,blend_state.DstBlend,blend_state.BlendOp);
        DWORD variant=zero_alpha_noop?1u:0u;
        // Graded coverage (alpha, additive brightness, reduced water value) lets
        // FSR keep history behind faint smoke/fire and along water edges.
        if(input.grade&On12NativeMotion::GradedReactive){
            const DWORD scale=(input.grade>>8)&0xffu;
            if(zero_alpha_noop)variant=2u|(scale<<16);
            else if(additive)variant=(blend_state.SrcBlend==D3DBLEND_SRCALPHA?4u:3u)|(scale<<16);
            else if(water&&(input.grade&0xffu)<255u)variant=0x100u|(input.grade&0xffu);
        }
        auto* coverage=state.ResolveCoverage(device,*original,pk,variant);if(!coverage)return reject(S_FALSE,47);
        state.reactive_output=input.output12;state.reactive_colour=input.colour12;
        state.work=work;state.old_vertex=vs.GetCurrentD3D9VertexShader();state.old_pixel=original;state.target=coverage->target;
        state.old_target=ps.GetRenderTarget(state.target);state.old_blend=ps.MotionBlend();state.vertex_offset=vertex;state.index_offset=index;
        state.draw_lock=std::move(lock);state.active=true;state.applied=false;state.restore_pose=false;state.colour_bound=false;
        ps.SetPixelShader(coverage->pixel.get());ps.SetRenderTarget(state.target,BoundRenderTarget(output,0));
        auto blend=state.old_blend;blend.ColorWriteMasks[state.target]=1;blend.ReactiveTarget=state.target+1;ps.MotionBlend(blend);
        HRESULT hr;{Elapsed resolve(state.history_stats.resolve_ticks);hr=device.ResolveDeferredState(vertex,index);}if(FAILED(hr)){End(device);return reject(hr);}
        state.applied=true;Report(marker,S_OK,true,false);return S_OK;
    }catch(const _com_error& error){if(state.active)End(device);return reject(error.Error());}
    catch(...){if(state.active)End(device);return reject(E_OUTOFMEMORY);}
}
RestoreGuard::~RestoreGuard(){if(auto* renderer=device_.PeekMotionRenderer())renderer->End(device_);}
void Renderer::Untracked(Device& device)noexcept {
    auto& state=*impl_;if(!state.frame_active.load(std::memory_order_acquire))return;
    std::lock_guard<std::recursive_mutex> lock(state.mutex);if(state.frame_active&&device.GetPipelineState().GetPixelStage().GetRenderTarget(0).m_pResource==state.depth_target){if(state.untracked_allowed)++state.untracked_draws;else state.frame_valid=false;}
}
HRESULT Renderer::AutomaticDraw(Device& device,const On12NativeMailbox::Geometry& geometry,std::shared_ptr<Work> work,OffsetArg vertex,OffsetArg index)noexcept {
    auto& state=*impl_;std::lock_guard<std::recursive_mutex> lock(state.mutex);if(!work||!work->automatic||work->automatic->kind!=On12NativeMotion::AutomaticDraw)return E_INVALIDARG;
    const auto& input=*work->automatic;const auto& marker=work->packet.marker;
    Elapsed elapsed(state.history_stats.motion_ticks);
    const auto failed=[&](HRESULT hr,WORD reason=0){state.frame_valid=false;++state.history_stats.unsupported;
        state.Unsupported(ReasonBit(UnsupportedReason::HistoryRejected),marker,geometry,On12Graphics::PoseStatus::Invalid);
        state.history_stats.result=SUCCEEDED(hr)&&reason?MAKE_HRESULT(SEVERITY_SUCCESS,FACILITY_ITF,reason):hr;Report(marker,state.history_stats.result,false,false);return hr;};
    if(state.poisoned||state.active)return failed(E_UNEXPECTED);state.owner=GetCurrentThreadId();
    try {
        const bool stream_changed=state.stream_cookie!=marker.cookie||state.stream_resource!=marker.resource12||state.output_key!=input.output12;
        if(state.frame_active&&(state.frame!=marker.frame||stream_changed)){state.history.Abort();state.frame_active=false;++state.history_stats.aborted;}
        if(stream_changed){state.history.Abort();state.geometry_ids.clear();state.program_ids.clear();state.material_ids.clear();state.placement_ids.clear();state.history_stats={};}
        if(!state.frame_active){
            state.frame=marker.frame;state.epoch=input.epoch;state.stream_cookie=marker.cookie;state.stream_resource=marker.resource12;state.output_key=input.output12;
            state.frame_width=input.width;state.frame_height=input.height;
            state.depth_target=device.GetPipelineState().GetPixelStage().GetRenderTarget(0).m_pResource;
            state.depth_stencil=device.GetPipelineState().GetPixelStage().GetDepthStencil();
            state.untracked_allowed=input.reserved==On12NativeMotion::CameraMotionFrame;
            state.frame_active=true;state.frame_valid=state.history.Begin(marker.frame,input.epoch);state.history_stats.ready_frame=0;state.history_stats.frame_valid=0;state.history_stats.result=S_OK;
            state.history_stats.missing_vertex={};state.history_stats.missing_pixel={};
            state.reactive_output=state.reactive_colour=0;
            Prune(state.geometry_ids,marker.frame);Prune(state.program_ids,marker.frame);Prune(state.material_ids,marker.frame);Prune(state.placement_ids,marker.frame);
        }
        state.history_stats.instance_capture_attempts+=geometry.instance_capture_attempts;state.history_stats.instance_capture_bytes+=geometry.instance_capture_bytes;
        state.history_stats.instance_capture_ticks+=geometry.instance_capture_ticks;state.history_stats.instance_cache_hits+=geometry.instance_cache_hits;
        if(state.frame!=marker.frame||state.epoch!=input.epoch||(!work->colour&&state.depth_target!=device.GetPipelineState().GetPixelStage().GetRenderTarget(0).m_pResource))return failed(S_FALSE,21);
        auto& pipeline=device.GetPipelineState();auto& vs=pipeline.GetVertexStage();auto& ps=pipeline.GetPixelStage();
        std::string vertex_key,pixel_key;const bool executable=work->assets&&work->assets->HasExecutableKeys();
        if(!work->assets||!ShaderKey(vs.GetCurrentD3D9VertexShader(),vertex_key,executable)||!ShaderKey(ps.GetCurrentD3D9PixelShader(),pixel_key,executable))return failed(S_FALSE,22);
        const auto* asset=work->assets->Find(vertex_key,pixel_key,executable);if(!asset){
            if(!state.history_stats.missing_vertex[0]){std::memcpy(state.history_stats.missing_vertex.data(),vertex_key.c_str(),65);std::memcpy(state.history_stats.missing_pixel.data(),pixel_key.c_str(),65);}
            return failed(S_FALSE,23);}
        if(asset->colour_motion!=(work->colour!=nullptr)||(work->colour&&work->assets->Find(work->colour->vertex_key,work->colour->pixel_key,true)!=asset))return failed(S_FALSE,23);
        auto* pair=state.Resolve(device,*asset,work->assets->Fingerprint(),vs.GetCurrentD3D9VertexShader(),ps.GetCurrentD3D9PixelShader());
        if(!pair)return failed(E_OUTOFMEMORY);if(!pair->metadata_ready||!pair->material_pose)return failed(S_FALSE,24);
        const auto& globals=*pair->canonical_pose;const auto& vertex_inputs=pair->vertex_inputs;const auto& pixel_inputs=pair->material_inputs;
        On12Graphics::ShaderPose physical,pixel_pose;
        if(!ReadPose(device.GetConstantsManager().GetVertexShaderConstants(),physical)||!ReadPose(device.GetConstantsManager().GetPixelShaderConstants(),pixel_pose))return failed(S_FALSE,27);
        if(!globals.Matches(input.current,physical,input.projection,input.jitter_x,input.jitter_y,input.width,input.height)){
            if(state.history_stats.unsupported<4){auto expected=globals.Canonical(input.current);const auto actual=globals.Canonical(physical);
                if(input.projection)for(UINT c=0;c<4;++c){const auto r=input.projection+c;if(input.jitter_x)expected.floats[r*4]+=2*input.jitter_x/static_cast<float>(input.width)*expected.floats[r*4+3];if(input.jitter_y)expected.floats[r*4+1]-=2*input.jitter_y/static_cast<float>(input.height)*expected.floats[r*4+3];}
                for(UINT n=0;n<1024;++n)if(std::memcmp(&expected.floats[n],&actual.floats[n],4)){std::fprintf(stderr,"auto pose mismatch frame=%llu register=%u component=%u expected=%.9g actual=%.9g\n",marker.frame,n/4,n%4,expected.floats[n],actual.floats[n]);break;}}
            return failed(S_FALSE,28);
        }
        const auto current=(pair->history_pose?*pair->history_pose:globals).Canonical(input.current);On12Graphics::PackedShaderPose packed;
        if(!On12Graphics::PackShaderPose(current,packed))return failed(S_FALSE,29);
        auto qualified=geometry;On12NativeMailbox::QualifyBuffers(qualified);bool supported=!qualified.unsupported&&!vertex_inputs.samplers;DWORD unsupported_reasons=0;
        if(qualified.unsupported)unsupported_reasons|=ReasonBit(UnsupportedReason::GeometryBuffers);
        if(!On12NativeMailbox::InstanceLayoutReady(geometry))unsupported_reasons|=ReasonBit(UnsupportedReason::Instancing);
        if(vertex_inputs.samplers)unsupported_reasons|=ReasonBit(UnsupportedReason::VertexTextures);
        std::vector<unsigned char> material;
        if(!pair->material_pose->Key(pixel_pose,material)){supported=false;unsupported_reasons|=ReasonBit(UnsupportedReason::PixelPose);}
        const auto alpha=ps.MotionAlpha();Bytes(material,alpha);Impl::AlphaRead alpha_image;
        for(UINT sampler=0;sampler<16;++sampler)if(pixel_inputs.samplers&(1u<<sampler)){
            auto* texture=ps.GetSRV(sampler);On12NativeMailbox::BufferStamp stamp;if(texture)stamp=texture->MotionTextureStamp();
            if(texture)for(UINT target=0;target<ps.GetNumBoundRenderTargets();++target)if(ps.GetRenderTarget(target).m_pResource==texture)stamp.unsupported=1;
            if(stamp.unsupported||!stamp.lifetime||!stamp.version){supported=false;unsupported_reasons|=ReasonBit(UnsupportedReason::PixelTextures);}
            DWORD guarded=0;if(pair->alpha_history&&sampler==0&&texture&&!stamp.unsupported&&stamp.lifetime&&stamp.version){
                alpha_image=state.AlphaSnapshot(device,*texture,marker.frame,input.epoch,stamp.version);guarded=alpha_image.normalized?1u:0u;}
            auto material_stamp=stamp;if(guarded)material_stamp.version=1;
            Bytes(material,sampler);Bytes(material,guarded);Bytes(material,material_stamp);Bytes(material,ps.GetSamplerID(sampler));
            const DWORD srgb=ps.MotionSRGB(sampler)?1u:0u;Bytes(material,srgb);
        }
        On12Graphics::PreviousPose previous;
        std::uint64_t geometry_id=0,program_id=0,material_id=0;
        if(supported){
            geometry_id=Identity(state.geometry_ids,GeometryIdentity(geometry),marker.frame,state.identity_sequence);
            program_id=Identity(state.program_ids,work->assets->Fingerprint()+vertex_key+pixel_key,marker.frame,state.identity_sequence);
            material_id=Identity(state.material_ids,material,marker.frame,state.identity_sequence);
            std::uint64_t object=marker.object,domain=0;
            if(!object&&input.projection==12){std::vector<unsigned char> placement;
                if(pair->placement.Key(current,placement)){object=Identity(state.placement_ids,placement,marker.frame,state.identity_sequence);domain=1;}}
            if(!object)unsupported_reasons|=ReasonBit(UnsupportedReason::Placement);
            if(!geometry_id||!program_id||!material_id)unsupported_reasons|=ReasonBit(UnsupportedReason::IdentityCapacity);
            if(object&&geometry_id&&program_id&&material_id)previous=state.history.Observe({object,geometry_id,program_id,material_id,domain},current,On12Graphics::AllPoseProofs);
        }
        if(state.history_trace++<16)std::fprintf(stderr,"auto observe frame=%llu object=%llu geometry=%llu program=%llu material=%llu status=%u timer=%.9g\n",marker.frame,marker.object,geometry_id,program_id,material_id,static_cast<UINT>(previous.status),current.floats[63*4]);
        if(previous.status==On12Graphics::PoseStatus::FirstSeen)++state.history_stats.first;
        else if(previous.status==On12Graphics::PoseStatus::Previous||previous.status==On12Graphics::PoseStatus::Duplicate){if(previous.previous)++state.history_stats.previous;else ++state.history_stats.first;}
        else {++state.history_stats.unsupported;state.Unsupported(unsupported_reasons,marker,geometry,previous.status,vertex_key,pixel_key,vertex_inputs.samplers,pixel_inputs.samplers);
            if(previous.status==On12Graphics::PoseStatus::Conflict){++state.history_stats.conflicts;state.frame_valid=false;}}
        // ConsumeDraw has removed this work item from the mailbox. The render
        // worker owns it until End, so reuse its packet rather than allocating
        // and clearing another 5 KiB packet for every depth draw.
        auto generated=std::move(work);
        if(pair->alpha_history){generated->alpha_previous=alpha_image.image;bool stable_uv=false;
            if(previous.previous){auto before=*previous.previous,now=packed;
                // The opted-in billboard's main VP affects position/depth only;
                // all other observed vertex inputs, including view selection,
                // remain an exact material-coordinate/coverage qualifier.
                for(UINT n=12*4;n<16*4;++n)before[n]=now[n]=0;
                stable_uv=!std::memcmp(before.data(),now.data(),sizeof(now));}
            generated->alpha_material=alpha_image.ready&&stable_uv;}
        generated->packet.marker=marker;generated->packet.output12=input.output12;generated->packet.width=input.width;generated->packet.height=input.height;
        generated->packet.jitter_x=input.jitter_x;generated->packet.jitter_y=input.jitter_y;generated->packet.expected=geometry;
        if(previous.previous){generated->packet.previous=*previous.previous;generated->packet.proofs=On12Graphics::AllPoseProofs;generated->packet.confidence=input.confidence;}
        else {generated->packet.previous=packed;generated->packet.flags=1;generated->packet.proofs=0;generated->packet.confidence=0;}
        const auto result=Begin(device,geometry,std::move(generated),vertex,index);if(result!=S_OK){state.frame_valid=false;state.history_stats.result=MAKE_HRESULT(SEVERITY_SUCCESS,FACILITY_ITF,30);}return result;
    }catch(const _com_error& error){return failed(error.Error());}catch(...){return failed(E_OUTOFMEMORY);}
}
HRESULT Renderer::Finish(Device& device,std::shared_ptr<Work> work)noexcept {
    auto& state=*impl_;std::lock_guard<std::recursive_mutex> lock(state.mutex);if(!work||!work->automatic||work->automatic->kind!=AutomaticEnd)return E_INVALIDARG;const auto& marker=work->packet.marker;
    if(state.active&&state.owner!=GetCurrentThreadId()){Report(marker,RPC_E_WRONG_THREAD,false,false);return RPC_E_WRONG_THREAD;}state.owner=GetCurrentThreadId();
    HRESULT result=S_FALSE;
    try {
        if(state.frame_active&&state.frame==marker.frame&&state.stream_cookie==marker.cookie&&state.stream_resource==marker.resource12
            &&state.epoch==work->automatic->epoch&&state.frame_valid&&state.history.Healthy()&&SUCCEEDED(End(device))){
            if(!state.fence){result=device.GetDevice().CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&state.fence));if(FAILED(result))throw _com_error(result);}
            result=device.FlushWork(false);if(SUCCEEDED(result))result=device.GetCommandQueue().Signal(state.fence,++state.signal);
            if(SUCCEEDED(result)&&state.history.Commit()){++state.history_stats.committed;state.history_stats.ready_frame=marker.frame;state.history_stats.frame_valid=1;state.history_stats.fence_value=state.signal;}
            else result=FAILED(result)?result:E_FAIL;
        }
    }catch(const _com_error& error){result=error.Error();}catch(...){result=E_OUTOFMEMORY;}
    if(result!=S_OK){state.history.Abort();++state.history_stats.aborted;state.history_stats.ready_frame=0;state.history_stats.frame_valid=0;}
    state.frame_active=false;if(result==S_OK||state.history_stats.result==S_OK)state.history_stats.result=result;state.history_stats.owner=GetCurrentThreadId();
    LARGE_INTEGER frequency{};if(QueryPerformanceFrequency(&frequency))state.history_stats.qpc_frequency=frequency.QuadPart;
    state.history_stats.completed_sequence=marker.sequence;state.history_stats.completed_frame=marker.frame;ReportHistory(marker,state.history_stats);return result;
}
}
