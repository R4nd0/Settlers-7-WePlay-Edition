#include "remaster_graph.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace On12Graphics::Remaster {
namespace {
constexpr UINT TableSize=Graph::MaxReads+Graph::MaxWrites,ConstantStep=256;
constexpr UINT SlotConstants=ConstantStep*(1+Graph::MaxPasses);
constexpr UINT SlotQueries=2*(1+Graph::MaxPasses+Graph::MaxStages);
D3D12_HEAP_PROPERTIES HeapType(D3D12_HEAP_TYPE type){D3D12_HEAP_PROPERTIES h{};h.Type=type;h.CreationNodeMask=h.VisibleNodeMask=1;return h;}
D3D12_RESOURCE_DESC BufferDesc(UINT64 bytes){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=bytes;d.Height=1;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;return d;}
UINT Divided(UINT size,UINT divisor){return (size+divisor-1)/divisor;}
struct Barriers {
    std::vector<D3D12_RESOURCE_BARRIER> list;
    void Move(ID3D12Resource* resource,D3D12_RESOURCE_STATES& state,D3D12_RESOURCE_STATES wanted){
        D3D12_RESOURCE_BARRIER b{};
        if(state==wanted){if(wanted!=D3D12_RESOURCE_STATE_UNORDERED_ACCESS)return;b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;b.UAV.pResource=resource;}
        else{b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={resource,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,state,wanted};}
        list.push_back(b);state=wanted;
    }
    void Flush(ID3D12GraphicsCommandList* commands){if(!list.empty())commands->ResourceBarrier(static_cast<UINT>(list.size()),list.data());list.clear();}
};
}

bool BuildFrameConstants(const Frame& f,FrameConstants& r)noexcept {
    r={};if(!f.width||!f.height||f.width>16384||f.height>16384)return false;
    r.size[0]=static_cast<float>(f.width);r.size[1]=static_cast<float>(f.height);r.size[2]=1/r.size[0];r.size[3]=1/r.size[1];
    if(!Reconstruction::ValidDepth(f.depth)||!std::isfinite(f.jitter_x)||!std::isfinite(f.jitter_y)||!(f.units_to_meters>0))return false;
    r.depth[0]=f.depth.a;r.depth[1]=f.depth.b;r.depth[2]=f.depth.scale;r.depth[3]=f.depth.clear;r.depth_flags=f.depth.flags;
    r.index=static_cast<std::uint32_t>(f.sequence);r.flags=f.reset?1u:0u;
    Reconstruction::CameraBasis basis;if(!Reconstruction::DeriveCameraBasis(f.camera,basis))return false;
    double slope[2]{},offset[2]{};
    for(unsigned axis=0;axis<2;++axis){const float* a=axis?basis.up:basis.right;
        for(unsigned c=0;c<3;++c){slope[axis]+=static_cast<double>(f.camera[c*4+axis])*a[c];offset[axis]+=static_cast<double>(f.camera[c*4+axis])*basis.forward[c];}
        if(!(slope[axis]>1e-6))return false;}
    // clip.x/w = slope*x/w + offset; pixel = (clip.x/w+1)*width/2 - origin + jitter.
    r.ray[0]=static_cast<float>(2/(f.width*slope[0]));r.ray[1]=static_cast<float>(-2/(f.height*slope[1]));
    r.ray[2]=static_cast<float>((-1-offset[0]+2*(f.raster_origin-static_cast<double>(f.jitter_x))/f.width)/slope[0]);
    r.ray[3]=static_cast<float>((1-offset[1]-2*(f.raster_origin-static_cast<double>(f.jitter_y))/f.height)/slope[1]);
    for(unsigned c=0;c<3;++c){r.right[c]=basis.right[c];r.up[c]=basis.up[c];r.forward[c]=basis.forward[c];r.eye[c]=basis.position[c];}
    r.right[3]=1/r.ray[0];r.up[3]=-1/r.ray[1];r.forward[3]=f.units_to_meters;
    double length=0;for(float v:f.sun.direction)length+=static_cast<double>(v)*v;
    if(f.sun.valid&&std::isfinite(length)&&length>1e-6){length=std::sqrt(length);
        for(unsigned c=0;c<3;++c){r.sun[c]=static_cast<float>(f.sun.direction[c]/length);r.sun_colour[c]=f.sun.colour[c];}r.sun[3]=1;}
    return true;
}

HRESULT Graph::Initialize(ID3D12Device* device,std::uint32_t frames){
    if(!device||!frames||frames>8||device_)return E_INVALIDARG;
    D3D12_DESCRIPTOR_RANGE ranges[2]{};ranges[0]={D3D12_DESCRIPTOR_RANGE_TYPE_SRV,MaxReads,0,0,0};ranges[1]={D3D12_DESCRIPTOR_RANGE_TYPE_UAV,MaxWrites,0,0,MaxReads};
    D3D12_ROOT_PARAMETER parameters[3]{};
    for(unsigned n=0;n<2;++n){parameters[n].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;parameters[n].Descriptor.ShaderRegister=n;}
    parameters[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;parameters[2].DescriptorTable={2,ranges};
    D3D12_STATIC_SAMPLER_DESC samplers[2]{};
    for(unsigned n=0;n<2;++n){auto& s=samplers[n];s.Filter=n?D3D12_FILTER_MIN_MAG_MIP_LINEAR:D3D12_FILTER_MIN_MAG_MIP_POINT;s.AddressU=s.AddressV=s.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.ComparisonFunc=D3D12_COMPARISON_FUNC_NEVER;s.MaxLOD=D3D12_FLOAT32_MAX;s.ShaderRegister=n;}
    const D3D12_ROOT_SIGNATURE_DESC root{3,parameters,2,samplers,D3D12_ROOT_SIGNATURE_FLAG_NONE};
    Ptr<ID3DBlob> blob,message;HRESULT hr=D3D12SerializeRootSignature(&root,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&message);
    if(SUCCEEDED(hr))hr=device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root_));
    const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,frames*MaxStages*TableSize,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
    if(SUCCEEDED(hr))hr=device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&heap_));
    const auto up=HeapType(D3D12_HEAP_TYPE_UPLOAD);const auto constants=BufferDesc(static_cast<UINT64>(frames)*SlotConstants);
    if(SUCCEEDED(hr))hr=device->CreateCommittedResource(&up,D3D12_HEAP_FLAG_NONE,&constants,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload_));
    const D3D12_RANGE none{};if(SUCCEEDED(hr))hr=upload_->Map(0,&none,reinterpret_cast<void**>(&mapped_));
    if(FAILED(hr))return hr;
    step_=device->GetDescriptorHandleIncrementSize(heap.Type);device_=device;slots_.resize(frames);
    for(auto& c:chain_)c.desc={L"remaster colour",DXGI_FORMAT_R16G16B16A16_FLOAT,1,false};
    return S_OK;
}
Id Graph::Texture(const TextureDesc& desc){Transient t;t.desc=desc;textures_.push_back(std::move(t));return FirstTransient+static_cast<Id>(textures_.size()-1);}
int Graph::Find(const std::string& name)const{for(size_t n=0;n<passes_.size();++n)if(passes_[n].desc.name==name)return static_cast<int>(n);return -1;}

HRESULT Graph::Add(PassDesc desc){
    if(!device_||desc.name.empty()||(desc.stages.empty()&&desc.helper)||passes_.size()>=MaxPasses||Find(desc.name)>=0)return E_INVALIDARG;
    size_t stages=desc.stages.size();for(const auto& p:passes_)stages+=p.desc.stages.size();if(stages>MaxStages)return E_INVALIDARG;
    Pass pass;
    for(const auto* names:{&desc.needs,&desc.follows})for(const auto& name:*names){const int at=Find(name);if(at<0)return E_INVALIDARG;
        (names==&desc.needs?pass.needs:pass.follows)|=1u<<at;}
    const auto known=[&](Id id){return id>=FirstTransient&&id-FirstTransient<textures_.size();};
    for(const auto& stage:desc.stages){
        if(!stage.code||!stage.bytes||!stage.divisor||stage.reads.size()>MaxReads||stage.writes.empty()||stage.writes.size()>MaxWrites)return E_INVALIDARG;
        for(Id id:stage.reads){const Id base=id&~Previous;
            if((id&Previous)?(!known(base)||!textures_[base-FirstTransient].desc.history):(base>=InputCount&&!known(base)))return E_INVALIDARG;
            if(std::find(stage.writes.begin(),stage.writes.end(),id)!=stage.writes.end())return E_INVALIDARG;}
        for(Id id:stage.writes)if(id!=ColorOut&&!known(id))return E_INVALIDARG;
        D3D12_COMPUTE_PIPELINE_STATE_DESC p{};p.pRootSignature=root_.Get();p.CS={stage.code,stage.bytes};Ptr<ID3D12PipelineState> pipeline;
        const HRESULT hr=device_->CreateComputePipelineState(&p,IID_PPV_ARGS(&pipeline));if(FAILED(hr))return hr;pass.pipelines.push_back(std::move(pipeline));
    }
    pass.desc=std::move(desc);passes_.push_back(std::move(pass));return S_OK;
}
bool Graph::Enable(const std::string& name,bool on){const int at=Find(name);if(at<0||passes_[at].desc.helper)return false;passes_[at].enabled=on;return true;}
bool Graph::Enabled(const std::string& name)const{const int at=Find(name);return at>=0&&passes_[at].enabled;}
void Graph::EnableAll(bool on){for(auto& p:passes_)if(!p.desc.helper)p.enabled=on;}
void Graph::Profile(ID3D12CommandQueue* queue,bool stages){
    UINT64 frequency=0;if(!device_||!queue||queries_||FAILED(queue->GetTimestampFrequency(&frequency))||!frequency)return;
    const UINT count=static_cast<UINT>(slots_.size())*SlotQueries;const D3D12_QUERY_HEAP_DESC desc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,count,0};
    const auto heap=HeapType(D3D12_HEAP_TYPE_READBACK);const auto buffer=BufferDesc(static_cast<UINT64>(count)*8);
    Ptr<ID3D12QueryHeap> queries;if(FAILED(device_->CreateQueryHeap(&desc,IID_PPV_ARGS(&queries))))return;
    if(FAILED(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback_))))return;
    queries_=queries;stage_times_=stages;tick_ms_=1000./static_cast<double>(frequency);
}

// Bit per pass that will run for this frame.
std::uint32_t Graph::Select(const Frame& frame)const{
    std::uint32_t have=0;for(Id n=0;n<InputCount;++n)if(frame.inputs[n])have|=Need(n);
    FrameConstants probe;if(BuildFrameConstants(frame,probe)){have|=NeedCamera;if(probe.sun[3]>0)have|=NeedSun;}
    std::uint32_t able=0,active=0;
    for(size_t n=0;n<passes_.size();++n){const auto& p=passes_[n];if((p.desc.inputs&~have)==0&&(p.needs&~able)==0)able|=1u<<n;}
    for(size_t n=0;n<passes_.size();++n){const auto& p=passes_[n];const std::uint32_t bit=1u<<n;if(!(able&bit))continue;
        if(p.follows?((p.follows&active)!=0&&(p.desc.helper||p.enabled)):(p.enabled&&!p.desc.helper&&!(p.desc.idle&&p.desc.idle(frame))))active|=bit;}
    for(size_t n=passes_.size();n--;)if(active&(1u<<n))active|=passes_[n].needs;
    return active;
}

HRESULT Graph::Create(Transient& t,std::uint32_t width,std::uint32_t height){
    if(t.width==width&&t.height==height&&t.physical[0].resource)return S_OK;
    std::array<Physical,2> made;
    for(unsigned n=0;n<(t.desc.history?2u:1u);++n){
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=width;d.Height=height;d.DepthOrArraySize=1;d.MipLevels=1;d.Format=t.desc.format;d.SampleDesc.Count=1;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        const auto heap=HeapType(D3D12_HEAP_TYPE_DEFAULT);
        const HRESULT hr=device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&made[n].resource));if(FAILED(hr))return hr;
        made[n].resource->SetName(t.desc.name);made[n].bytes=device_->GetResourceAllocationInfo(0,1,&d).SizeInBytes;
    }
    // Lists of the other slots may still use the old size: free it with the
    // newest of them. With one slot the caller has already waited for it.
    auto& retired=slots_[static_cast<size_t>((serial_+slots_.size()-1)%slots_.size())].retired;
    for(auto& old:t.physical)if(old.resource){texture_bytes_-=old.bytes;retired.push_back(std::move(old.resource));}
    t.physical=std::move(made);for(const auto& p:t.physical)texture_bytes_+=p.bytes;
    t.width=width;t.height=height;t.current=0;return S_OK;
}
HRESULT Graph::Prepare(const Frame& frame,std::uint32_t active){
    bool colour[2]{};unsigned next=0;std::vector<bool> used(textures_.size());
    for(size_t n=0;n<passes_.size();++n)if(active&(1u<<n))for(const auto& stage:passes_[n].desc.stages)for(Id id:stage.writes){
        if(id==ColorOut){colour[next]=true;next^=1;}else used[id-FirstTransient]=true;}
    for(unsigned n=0;n<2;++n)if(colour[n]){const HRESULT hr=Create(chain_[n],frame.width,frame.height);if(FAILED(hr))return hr;}
    for(size_t n=0;n<textures_.size();++n)if(used[n]){auto& t=textures_[n];const HRESULT hr=Create(t,t.desc.fixed?t.desc.fixed:Divided(frame.width,t.desc.divisor),t.desc.fixed?t.desc.fixed:Divided(frame.height,t.desc.divisor));if(FAILED(hr))return hr;}
    for(size_t n=0;n<textures_.size();++n)if(used[n]&&textures_[n].desc.history)textures_[n].current^=1;
    return S_OK;
}
void Graph::Collect(Slot& slot){
    slot.retired.clear();if(!slot.queries||!readback_)return;
    const UINT64 first=static_cast<UINT64>(&slot-slots_.data())*SlotQueries;const D3D12_RANGE range{static_cast<SIZE_T>(first*8),static_cast<SIZE_T>((first+slot.queries)*8)};void* data=nullptr;
    if(SUCCEEDED(readback_->Map(0,&range,&data))){const auto* ticks=static_cast<const UINT64*>(data)+first;timings_.clear();
        for(size_t n=0;n<slot.names.size();++n){const auto a=ticks[2*n],b=ticks[2*n+1];timings_.push_back({slot.names[n],b>a?static_cast<double>(b-a)*tick_ms_:0});}
        const D3D12_RANGE none{};readback_->Unmap(0,&none);}
    slot.names.clear();slot.queries=0;
}

HRESULT Graph::Record(ID3D12GraphicsCommandList* list,const Frame& frame,ID3D12Resource** colour){
    if(!colour)return E_POINTER;*colour=frame.inputs[Color];if(!device_||!list||!frame.inputs[Color])return E_INVALIDARG;
    ran_names_.clear();error_=S_OK;++serial_;const size_t slot_index=static_cast<size_t>(serial_%slots_.size());auto& slot=slots_[slot_index];Collect(slot);
    const std::uint32_t active=Select(frame);if(!active)return S_OK;
    // A card without memory: no new attempt every frame, but at once for another size or other passes.
    const std::array<std::uint32_t,3> wanted{frame.width,frame.height,active};
    if(FAILED(failed_)&&wanted==failed_for_&&serial_<failed_at_+RetryFrames){error_=failed_;return S_OK;}
    error_=failed_=Prepare(frame,active);if(FAILED(error_)){failed_for_=wanted;failed_at_=serial_;return S_OK;}
    const UINT64 constant_base=static_cast<UINT64>(slot_index)*SlotConstants;
    FrameConstants shared;BuildFrameConstants(frame,shared);shared.ran=active;std::memcpy(mapped_+constant_base,&shared,sizeof(shared));
    ID3D12DescriptorHeap* heaps[]{heap_.Get()};list->SetDescriptorHeaps(1,heaps);list->SetComputeRootSignature(root_.Get());
    list->SetComputeRootConstantBufferView(0,upload_->GetGPUVirtualAddress()+constant_base);
    auto cpu=heap_->GetCPUDescriptorHandleForHeapStart();auto gpu=heap_->GetGPUDescriptorHandleForHeapStart();
    const UINT64 table_base=static_cast<UINT64>(slot_index)*MaxStages*TableSize*step_;cpu.ptr+=static_cast<SIZE_T>(table_base);gpu.ptr+=table_base;
    const UINT first_query=static_cast<UINT>(slot_index)*SlotQueries;const auto stamp=[&](UINT n){if(queries_)list->EndQuery(queries_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,first_query+n);};
    Barriers barriers;int current=-1;unsigned next=0;  // chain_ index of the present scene colour, -1 = the input
    std::vector<std::string> names{"total"};stamp(0);  // entry n lies between the queries 2n and 2n+1
    for(size_t n=0;n<passes_.size();++n){if(!(active&(1u<<n)))continue;auto& pass=passes_[n];ran_names_.push_back(pass.desc.name);const UINT entry=static_cast<UINT>(names.size());names.push_back(pass.desc.name);stamp(2*entry);
        const UINT64 at=constant_base+ConstantStep*(1+n);std::memset(mapped_+at,0,ConstantStep);if(pass.desc.constants)pass.desc.constants(frame,mapped_+at,MaxConstants);
        list->SetComputeRootConstantBufferView(1,upload_->GetGPUVirtualAddress()+at);
        for(size_t s=0;s<pass.desc.stages.size();++s){const auto& stage=pass.desc.stages[s];auto view=cpu;bool writes_colour=false;
            for(unsigned r=0;r<MaxReads;++r,view.ptr+=step_){
                ID3D12Resource* resource=nullptr;DXGI_FORMAT format=DXGI_FORMAT_R8_UNORM;
                if(r<stage.reads.size()){const Id id=stage.reads[r]&~Previous;const bool history=(stage.reads[r]&Previous)!=0;
                    if(id==Color&&current>=0){auto& p=chain_[current].physical[0];resource=p.resource.Get();barriers.Move(resource,p.state,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);}
                    else if(id<InputCount)resource=frame.inputs[id];
                    else{auto& t=textures_[id-FirstTransient];auto& p=t.physical[history?t.current^1:t.current];
                        // Content of a pass that did not run reads as zero, never as a stale image.
                        if(p.resource&&p.written&&p.written==(history?serial_-1:serial_)&&!(history&&frame.reset)){resource=p.resource.Get();barriers.Move(resource,p.state,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);}}
                    if(resource)format=resource->GetDesc().Format;}
                D3D12_SHADER_RESOURCE_VIEW_DESC srv{};srv.Format=format;srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;srv.Texture2D.MipLevels=1;
                device_->CreateShaderResourceView(resource,&srv,view);
            }
            for(unsigned w=0;w<MaxWrites;++w,view.ptr+=step_){
                ID3D12Resource* resource=nullptr;DXGI_FORMAT format=DXGI_FORMAT_R32_FLOAT;
                if(w<stage.writes.size()){const Id id=stage.writes[w];auto& t=id==ColorOut?chain_[next]:textures_[id-FirstTransient];auto& p=t.physical[id==ColorOut?0:t.current];
                    resource=p.resource.Get();format=t.desc.format;barriers.Move(resource,p.state,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);p.written=serial_;writes_colour|=id==ColorOut;}
                D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};uav.Format=format;uav.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;device_->CreateUnorderedAccessView(resource,nullptr,&uav,view);
            }
            if(stage_times_){stamp(2*static_cast<UINT>(names.size()));names.push_back(pass.desc.name+'/'+stage.name);}
            barriers.Flush(list);list->SetPipelineState(pass.pipelines[s].Get());list->SetComputeRootDescriptorTable(2,gpu);
            if(stage.fixed)list->Dispatch(Divided(stage.fixed,8),Divided(stage.fixed,8),1);else list->Dispatch(Divided(Divided(frame.width,stage.divisor),8),Divided(Divided(frame.height,stage.divisor),8),1);
            cpu.ptr+=static_cast<SIZE_T>(TableSize)*step_;gpu.ptr+=static_cast<UINT64>(TableSize)*step_;
            if(stage_times_)stamp(2*static_cast<UINT>(names.size())-1);
            if(writes_colour){current=static_cast<int>(next);next^=1;}
        }
        stamp(2*entry+1);
    }
    if(current>=0){auto& p=chain_[current].physical[0];barriers.Move(p.resource.Get(),p.state,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);barriers.Flush(list);*colour=p.resource.Get();}
    stamp(1);
    if(queries_){const UINT query=2*static_cast<UINT>(names.size());list->ResolveQueryData(queries_.Get(),D3D12_QUERY_TYPE_TIMESTAMP,first_query,query,readback_.Get(),static_cast<UINT64>(first_query)*8);slot.names=std::move(names);slot.queries=query;}
    return S_OK;
}
}
