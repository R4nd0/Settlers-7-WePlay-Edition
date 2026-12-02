#include "on12_frame_context.h"
#include "on12_reconstruction_session.h"
#include "on12_reconstruction_link.h"
#include "on12_frame_generation_wire.h"
#include <thread>

namespace On12Graphics::Reconstruction {
namespace L=Link;namespace W=WorkerWire;using Microsoft::WRL::ComPtr;
namespace {
template<class T> bool Write(HANDLE pipe,const T& packet){DWORD bytes=0;return WriteFile(pipe,&packet,sizeof(packet),&bytes,nullptr)&&bytes==sizeof(packet);}
template<class T> HRESULT Read(HANDLE pipe,HANDLE peer,W::Type type,const W::Nonce& nonce,T& packet){auto* target=reinterpret_cast<unsigned char*>(&packet);DWORD remaining=sizeof(packet);const auto deadline=GetTickCount64()+10000;
    // The worker usually answers within well under a millisecond. Sleep(1)
    // costs one scheduler tick (1-15.6 ms) per frame on the render thread, so
    // yield for about 2 ms first and only then fall back to sleeping.
    LARGE_INTEGER frequency{},start{};QueryPerformanceFrequency(&frequency);QueryPerformanceCounter(&start);
    while(remaining){DWORD available=0;if(!PeekNamedPipe(pipe,nullptr,0,nullptr,&available,nullptr))return HRESULT_FROM_WIN32(GetLastError());
        if(!available){if(WaitForSingleObject(peer,0)!=WAIT_TIMEOUT)return HRESULT_FROM_WIN32(ERROR_BROKEN_PIPE);if(GetTickCount64()>=deadline)return HRESULT_FROM_WIN32(WAIT_TIMEOUT);
            LARGE_INTEGER now{};QueryPerformanceCounter(&now);if((now.QuadPart-start.QuadPart)*500<frequency.QuadPart){SwitchToThread();continue;}
            Sleep(1);continue;}
        DWORD bytes=0;if(!ReadFile(pipe,target,(std::min)(remaining,available),&bytes,nullptr)||!bytes)return HRESULT_FROM_WIN32(ERROR_BROKEN_PIPE);target+=bytes;remaining-=bytes;}
    return W::Valid(packet.header,type,sizeof(packet),nonce)&&!packet.result&&!packet.reserved?S_OK:E_FAIL;
}
void View(ID3D12Device* device,ID3D12Resource* resource,D3D12_CPU_DESCRIPTOR_HANDLE handle){D3D12_SHADER_RESOURCE_VIEW_DESC v{};v.Format=resource->GetDesc().Format;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.Texture2D.MipLevels=1;device->CreateShaderResourceView(resource,&v,handle);}
bool Shape(ID3D12Resource* r,UINT width,UINT height){if(!r)return false;const auto d=r->GetDesc();return d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D&&d.Width==width&&d.Height==height&&d.DepthOrArraySize==1&&d.MipLevels==1&&d.SampleDesc.Count==1;}
}
struct Session::Impl {
    ComPtr<ID3D12Device> device;L::Handle worker,input,output;DWORD owner=0;Connection config;DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
    L::SharedFrames shared;ComPtr<ID3D12Resource> mask;ResolvePasses passes;
    struct Slot{ComPtr<ID3D12DescriptorHeap> prepare,compose,rtv;};std::array<Slot,3> slots;
    SessionStats stats;W::Timeline timeline;std::uint64_t source_frame=0,source_epoch=0;W::Frame current;bool acknowledged=false,failed=false;
    ComPtr<ID3D12Resource> present_texture;ComPtr<ID3D12Fence> present_ready,present_done;std::uint64_t presents=0,presented_frame=0;bool presenting=false;
    // If the worker process dies, queue waits on its fences would never be
    // satisfied and D3D9 would hang. The watchdog releases them from the CPU;
    // the next pipe read then fails and reconstruction falls back.
    L::Handle stop_watch;std::thread watchdog;
    void Watch(){HANDLE handles[]{worker.value,stop_watch.value};if(WaitForMultipleObjects(2,handles,FALSE,INFINITE)!=WAIT_OBJECT_0)return;
        constexpr std::uint64_t released=1ull<<62;if(shared.done)shared.done->Signal(released);if(present_done)present_done->Signal(released);}
    ~Impl(){if(stop_watch.value)SetEvent(stop_watch.value);if(watchdog.joinable())watchdog.join();}
    HRESULT Fail(HRESULT hr){failed=true;stats.result=hr;++stats.failed;return hr;}
};
Session::Session()=default;Session::~Session()=default;
bool Session::Ready()const{return impl_&&!impl_->failed;}SessionStats Session::Stats()const{return impl_?impl_->stats:SessionStats{};}
bool Session::Matches(UINT sw,UINT sh,UINT ow,UINT oh,DXGI_FORMAT format)const{return Ready()&&impl_->config.width==sw&&impl_->config.height==sh&&impl_->config.output_width==ow&&impl_->config.output_height==oh&&impl_->format==format;}
HRESULT Session::Initialize(ID3D12Device* device,DXGI_FORMAT format,const Connection& c,const void* vs,size_t vb,const void* prep,size_t pb,const void* compose,size_t cb,bool* pipes_consumed){
    if(pipes_consumed)*pipes_consumed=false;
    if(impl_||!device||c.size!=sizeof(c)||c.version!=1||c.source_pid!=GetCurrentProcessId()||!c.worker_pid||c.reserved||c.reserved2||!Wire::Handle(c.read_pipe)||!Wire::Handle(c.write_pipe)||c.read_pipe==c.write_pipe
        ||!std::isfinite(c.units_to_meters)||c.units_to_meters<=0)return On12Invalid(200000+__LINE__);
    auto p=std::make_unique<Impl>();p->device=device;p->owner=GetCurrentThreadId();p->config=c;p->format=format;
    try{if(L::Started(GetCurrentProcess())!=c.source_started)return E_ACCESSDENIED;L::Sibling(c.worker_pid);p->worker.value=OpenProcess(PROCESS_DUP_HANDLE|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,c.worker_pid);
        if(!p->worker.value)return HRESULT_FROM_WIN32(GetLastError());if(L::Started(p->worker.value)!=c.worker_started)return E_ACCESSDENIED;
        p->input.value=reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(c.read_pipe));p->output.value=reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(c.write_pipe));
        if(pipes_consumed)*pipes_consumed=true;
        if(GetFileType(p->input.value)!=FILE_TYPE_PIPE||GetFileType(p->output.value)!=FILE_TYPE_PIPE)return On12Invalid(200000+__LINE__);
        W::Bind b;W::Stamp(b,W::Type::Bind,c.nonce);b.producer=c.source_pid;b.worker=c.worker_pid;b.producer_started=c.source_started;b.worker_started=c.worker_started;b.adapter=L::Luid(device->GetAdapterLuid());
        b.width=c.width;b.height=c.height;b.output_width=c.output_width;b.output_height=c.output_height;b.depth_flags=c.depth_flags;b.color_encoding=c.color_encoding;b.backend=c.backend;
        // Validate structural fields before allocating/duplicating resources.
        for(size_t n=0;n<W::ResourceCount;++n)b.resources[n]=100+n;b.ready_fence=200;b.done_fence=201;if(!W::Valid(b,c.nonce))return On12Invalid(200000+__LINE__);
        auto hr=p->passes.Initialize(device,format,vs,vb,prep,pb,compose,cb);if(FAILED(hr))return hr;p->shared.Create(device,b);p->shared.Export(device,p->worker.value,b);
        auto md=L::Texture(b,W::Reactive);md.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;const auto heap=L::Heap(D3D12_HEAP_TYPE_DEFAULT);
        hr=device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&md,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&p->mask));if(FAILED(hr))return hr;
        for(auto& s:p->slots){D3D12_DESCRIPTOR_HEAP_DESC d{};d.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;d.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;d.NumDescriptors=4;
            hr=device->CreateDescriptorHeap(&d,IID_PPV_ARGS(&s.prepare));if(FAILED(hr))return hr;d.NumDescriptors=3;hr=device->CreateDescriptorHeap(&d,IID_PPV_ARGS(&s.compose));if(FAILED(hr))return hr;
            d.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;d.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_NONE;d.NumDescriptors=6;hr=device->CreateDescriptorHeap(&d,IID_PPV_ARGS(&s.rtv));if(FAILED(hr))return hr;}
        if(!Write(p->output.value,b))return HRESULT_FROM_WIN32(ERROR_BROKEN_PIPE);W::Status status;hr=Read(p->input.value,p->worker.value,W::Type::Bound,c.nonce,status);if(FAILED(hr))return hr;
        if(status.sequence||status.epoch||!status.provider[0]||status.provider.back()!=0)return E_UNEXPECTED;
        p->stats.provider=status.provider;p->stats.result=S_OK;p->stop_watch.value=CreateEventW(nullptr,TRUE,FALSE,nullptr);if(!p->stop_watch.value)return HRESULT_FROM_WIN32(GetLastError());
        auto* raw=p.get();p->watchdog=std::thread([raw]{raw->Watch();});impl_=std::move(p);return S_OK;
    }catch(...){return E_FAIL;}
}
HRESULT Session::Prepare(ID3D12GraphicsCommandList* list,UINT slot,ID3D12Resource* color,ID3D12Resource* depth,ID3D12Resource* motion,ID3D12Resource* reactive,const DepthParameters& p,const CameraMotionParameters* camera){
    if(!Ready()||!list||slot>=3)return E_UNEXPECTED;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    const auto& c=s.config;if(!ValidDepth(p)||p.flags!=c.depth_flags||p.width!=c.width||p.height!=c.height||!Shape(color,c.width,c.height)||!Shape(depth,c.width,c.height)||!Shape(motion,c.width,c.height)||!Shape(reactive,c.width,c.height))return On12Invalid(200000+__LINE__);
    if(depth->GetDesc().Format!=DXGI_FORMAT_R32_FLOAT||motion->GetDesc().Format!=DXGI_FORMAT_R32G32B32A32_FLOAT||reactive->GetDesc().Format!=DXGI_FORMAT_R32_FLOAT)return On12Invalid(200000+__LINE__);
    auto& f=s.slots[slot];ID3D12Resource* inputs[]{depth,motion,reactive,color};auto h=f.prepare->GetCPUDescriptorHandleForHeapStart();const auto step=s.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for(auto* input:inputs){View(s.device.Get(),input,h);h.ptr+=step;}
    const std::array<ID3D12Resource*,5> targets{s.shared.textures[W::Depth].Get(),s.shared.textures[W::Motion].Get(),s.shared.textures[W::Reactive].Get(),s.mask.Get(),s.shared.textures[W::Color].Get()};
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE,5> handles{};for(unsigned n=0;n<5;++n){handles[n]=f.rtv->GetCPUDescriptorHandleForHeapStart();handles[n].ptr+=static_cast<SIZE_T>(n)*s.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);s.device->CreateRenderTargetView(targets[n],nullptr,handles[n]);L::Barrier(list,targets[n],D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_RENDER_TARGET);}
    const auto hr=s.passes.Prepare(list,f.prepare.Get(),handles,p,camera);if(FAILED(hr))return hr;for(auto* target:targets)L::Barrier(list,target,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COMMON);s.acknowledged=false;return S_OK;
}
HRESULT Session::Submit(ID3D12CommandQueue* queue,const SessionFrame& in){
    if(!Ready()||!queue)return E_UNEXPECTED;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    ComPtr<ID3D12Device> qd;if(FAILED(queue->GetDevice(IID_PPV_ARGS(&qd)))||qd.Get()!=s.device.Get()||queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT)return On12Invalid(200000+__LINE__);
    if((s.source_frame&&in.frame<=s.source_frame)||(s.source_epoch&&in.epoch<s.source_epoch))return On12Invalid(200000+__LINE__);
    W::Frame f;W::Stamp(f,W::Type::Frame,s.config.nonce);f.sequence=s.timeline.Sequence()+1;f.epoch=s.timeline.Epoch();
    const bool reset=!s.source_frame||in.reset||in.frame!=s.source_frame+1||in.epoch!=s.source_epoch;if(reset)++f.epoch;f.flags=reset?1u:0u;f.ready_value=f.sequence*2-1;f.done_value=f.sequence;f.camera=in.camera;f.depth_scale=in.depth_scale;
    f.jitter_x=in.jitter_x;f.jitter_y=in.jitter_y;f.frame_ms=in.frame_ms;f.pre_exposure=in.pre_exposure;f.units_to_meters=s.config.units_to_meters;
    if(!s.timeline.Accept(f,s.config.nonce)||!in.frame||!in.epoch)return On12Invalid(200000+__LINE__);
    auto hr=queue->Signal(s.shared.ready.Get(),f.ready_value);if(FAILED(hr))return s.Fail(hr);++s.stats.submitted;
    if(!Write(s.output.value,f))return s.Fail(HRESULT_FROM_WIN32(ERROR_BROKEN_PIPE));W::Status status;hr=Read(s.input.value,s.worker.value,W::Type::Complete,s.config.nonce,status);if(FAILED(hr))return s.Fail(hr);
    if(status.sequence!=f.sequence||status.epoch!=f.epoch||status.provider!=s.stats.provider||!s.timeline.Commit(f,s.config.nonce))return s.Fail(E_UNEXPECTED);
    s.current=f;s.source_frame=in.frame;s.source_epoch=in.epoch;s.acknowledged=true;s.stats.result=S_OK;return S_OK;
}
HRESULT Session::WaitOutput(ID3D12CommandQueue* queue){if(!Ready()||!queue||!impl_->acknowledged)return E_UNEXPECTED;if(GetCurrentThreadId()!=impl_->owner)return RPC_E_WRONG_THREAD;const auto hr=queue->Wait(impl_->shared.done.Get(),impl_->current.done_value);return FAILED(hr)?impl_->Fail(hr):hr;}
HRESULT Session::Compose(ID3D12GraphicsCommandList* list,UINT slot,ID3D12Resource* color,ID3D12Resource* target,float fallback_antialiasing){
    if(!Ready()||!impl_->acknowledged||!list||slot>=3)return E_UNEXPECTED;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;const auto& c=s.config;
    if(!Shape(color,c.width,c.height)||!Shape(target,c.output_width,c.output_height)||target->GetDesc().Format!=s.format||!std::isfinite(fallback_antialiasing)||fallback_antialiasing<0||fallback_antialiasing>1)return On12Invalid(200000+__LINE__);
    auto& f=s.slots[slot];auto h=f.compose->GetCPUDescriptorHandleForHeapStart();const auto step=s.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);for(auto* r:{s.shared.textures[W::Output].Get(),color,s.mask.Get()}){View(s.device.Get(),r,h);h.ptr+=step;}
    auto out=f.rtv->GetCPUDescriptorHandleForHeapStart();out.ptr+=static_cast<SIZE_T>(5)*s.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);s.device->CreateRenderTargetView(target,nullptr,out);
    L::Barrier(list,s.shared.textures[W::Output].Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);L::Barrier(list,s.mask.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    const auto hr=s.passes.Compose(list,f.compose.Get(),out,{c.width,c.height,c.output_width,c.output_height},fallback_antialiasing,s.current.jitter_x,s.current.jitter_y);if(FAILED(hr))return hr;
    L::Barrier(list,s.shared.textures[W::Output].Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COMMON);L::Barrier(list,s.mask.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COMMON);++s.stats.applied;return S_OK;
}
HRESULT Session::InitializePresent(HWND window,std::array<char,64>* provider){
    if(!Ready()||!window||impl_->presenting)return E_UNEXPECTED;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    try{namespace P=PresentWire;P::Bind b;P::Stamp(b,W::Type::PresentBind,s.config.nonce);b.window=static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(window));
        b.width=s.config.output_width;b.height=s.config.output_height;b.format=DXGI_FORMAT_B8G8R8A8_UNORM;
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=b.width;d.Height=b.height;d.DepthOrArraySize=1;d.MipLevels=1;d.SampleDesc.Count=1;d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        const auto heap=L::Heap(D3D12_HEAP_TYPE_DEFAULT);auto hr=s.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_SHARED,&d,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&s.present_texture));if(FAILED(hr))return hr;
        hr=s.device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&s.present_ready));if(FAILED(hr))return hr;hr=s.device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&s.present_done));if(FAILED(hr))return hr;
        b.texture=L::Duplicate(s.device.Get(),s.present_texture.Get(),s.worker.value);b.ready_fence=L::Duplicate(s.device.Get(),s.present_ready.Get(),s.worker.value);b.done_fence=L::Duplicate(s.device.Get(),s.present_done.Get(),s.worker.value);
        if(!P::Valid(b,s.config.nonce))return On12Invalid(200000+__LINE__);
        if(!Write(s.output.value,b))return s.Fail(HRESULT_FROM_WIN32(ERROR_BROKEN_PIPE));W::Status status;hr=Read(s.input.value,s.worker.value,W::Type::PresentBound,s.config.nonce,status);
        if(provider)*provider=status.provider;if(FAILED(hr))return s.Fail(hr);s.presenting=true;return S_OK;
    }catch(...){return s.Fail(E_FAIL);}
}
bool Session::PresentReady()const{return Ready()&&impl_->presenting;}
ID3D12Resource* Session::PresentTexture()const{return PresentReady()?impl_->present_texture.Get():nullptr;}
HRESULT Session::SubmitPresent(ID3D12CommandQueue* queue){
    if(!PresentReady()||!queue)return E_UNEXPECTED;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    namespace P=PresentWire;P::Present p;P::Stamp(p,W::Type::Present,s.config.nonce);p.sequence=s.presents+1;p.ready_value=p.done_value=p.sequence;
    // Only a frame reconstructed since the previous present carries matching depth/motion.
    if(s.acknowledged&&s.current.sequence&&s.current.sequence!=s.presented_frame)p.frame_sequence=s.current.sequence;else p.flags=P::Reset;
    if(!P::Valid(p,s.config.nonce,s.presents))return On12Invalid(200000+__LINE__);
    auto hr=queue->Signal(s.present_ready.Get(),p.ready_value);if(FAILED(hr))return s.Fail(hr);
    if(!Write(s.output.value,p))return s.Fail(HRESULT_FROM_WIN32(ERROR_BROKEN_PIPE));s.presents=p.sequence;if(p.frame_sequence)s.presented_frame=p.frame_sequence;return S_OK;
}
HRESULT Session::WaitPresented(ID3D12CommandQueue* queue){
    if(!Ready()||!queue)return E_UNEXPECTED;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;if(!s.presenting||!s.presents)return S_FALSE;
    const auto hr=queue->Wait(s.present_done.Get(),s.presents);return FAILED(hr)?s.Fail(hr):S_OK;
}
HRESULT Session::Shutdown(){if(!impl_)return S_OK;auto& s=*impl_;if(GetCurrentThreadId()!=s.owner)return RPC_E_WRONG_THREAD;
    // Caller drains its queue first, so no shared allocation is released while
    // a submitted preparation/composition is live. Peer EOF is also graceful.
    if(!s.failed){W::Header h;h.version=2;h.size=sizeof(h);h.type=W::Type::Stop;h.nonce=s.config.nonce;if(Write(s.output.value,h)){W::Status status;const auto hr=Read(s.input.value,s.worker.value,W::Type::Stopped,s.config.nonce,status);if(FAILED(hr))s.stats.result=hr;}}
    impl_.reset();return S_OK;
}
}
