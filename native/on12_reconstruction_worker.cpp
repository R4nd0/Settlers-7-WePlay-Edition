// Parent-launched x64 runtime. GPU work remains on the source adapter; this
// process never reads scene pixels back to the CPU and never launches a child.
#include "on12_temporal_camera.h"
#include "on12_reconstruction_link.h"
#include "on12_reconstruction_provider.h"
#include "on12_fsr_device.h"
#include "on12_frame_generation.h"
#include "on12_frame_generation_movers.h"
#include "on12_frame_generation_shrink.shader.h"
#include "on12_frame_generation_search.shader.h"
#include "on12_frame_generation_choose.shader.h"
#include "on12_frame_generation_wire.h"
#include "on12_frame_pacing_policy.h"
#include "on12_remaster_worker.h"
#include <sstream>
#include <limits>
#include <thread>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <deque>
using namespace On12Graphics::Reconstruction;namespace L=On12Graphics::Reconstruction::Link;namespace W=On12Graphics::Reconstruction::WorkerWire;
namespace {
// A test build of the worker can hide or refuse FSR versions (hide,refuse bit
// masks by generation, hide bit 5: ML frame generation); the release build script never defines this.
#ifdef WEPLAY_FSR_FIXTURE
constexpr FsrFixture Fixture{WEPLAY_FSR_FIXTURE};
#else
constexpr FsrFixture Fixture{};
#endif
// The graphics card did not finish within the limit: a list may still use what would
// be freed next. Ending the process is safe, freeing is not; the host's watchdog
// then releases its own waits.
[[noreturn]] void Retire()noexcept{TerminateProcess(GetCurrentProcess(),21);for(;;)Sleep(INFINITE);}
struct Guard {L::Queue& queue;Provider& backend;~Guard(){try{queue.Drain();}catch(...){Retire();}
    try{backend.Shutdown();}catch(...){backend.Abort();}}};
namespace P=On12Graphics::Reconstruction::PresentWire;namespace X=On12Graphics::Remaster::Wire;using Microsoft::WRL::ComPtr;
// Monitor refresh rate of the window's current display (Hz, 0 if unknown).
unsigned RefreshRate(HWND window){MONITORINFOEXW info{};info.cbSize=sizeof(info);const auto monitor=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
    if(!monitor||!GetMonitorInfoW(monitor,&info))return 0;DEVMODEW mode{};mode.dmSize=sizeof(mode);if(!EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode))return 0;
    return mode.dmDisplayFrequency>1?mode.dmDisplayFrequency:0;}
// Automatic generation without a host limiter: the game runs at the fixed 60 fps
// cap, and doubled frames are even only on whole multiples of 120 Hz. With the
// limiter the host settles it and sends On or Off (on12_frame_pacing_policy.h).
constexpr double FixedCap=On12Graphics::Pacing::PreferredFps;
// Worker presentation: owns the FFX frame-generation swap chain on the game's
// top-level window. Runs on its own thread so display pacing never blocks
// reconstruction. Frame lifetime is described in on12_frame_generation_wire.h.
// Frame generation reads depth/motion and the HUD-less colour after the
// producer may already reuse its shared copies, so they are copied into
// worker-private rings; an entry is reused only after the present that read
// it has signalled done.
class PresentationService {
public:
    static constexpr unsigned Ring=4;
    PresentationService(ID3D12Device* d,L::Queue& source,HANDLE producer,const P::Bind& b,const W::Bind& session,unsigned upscaler,bool dlss,const std::wstring& runtime):device_(d),source_(source),bind_(b){
        for(unsigned n=0;n<P::Slots;++n){color_[n]=L::Open<ID3D12Resource>(device_,b.color[n]);Check(color_[n].Get());
            if(b.flags&P::HudlessSlots){hudless_[n]=L::Open<ID3D12Resource>(device_,b.hudless[n]);Check(hudless_[n].Get());}}
        ready_=L::Open<ID3D12Fence>(device_,b.ready_fence);done_=L::Open<ID3D12Fence>(device_,b.done_fence);
        // The producer duplicated its latency semaphore into this process.
        latency_.value=reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(b.latency));static_cast<void>(producer);
        D3D12_COMMAND_QUEUE_DESC q{};L::HR(device_->CreateCommandQueue(&q,IID_PPV_ARGS(&queue_)),"presentation queue");
        for(auto& a:allocators_){L::HR(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&a.allocator)),"presentation allocator");}
        L::HR(device_->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocators_[0].allocator.Get(),nullptr,IID_PPV_ARGS(&list_)),"presentation list");L::HR(list_->Close(),"presentation list close");
        event_.value=CreateEventW(nullptr,FALSE,FALSE,nullptr);L::Need(!!event_.value,"presentation event");
        PresenterConfig c;c.window=reinterpret_cast<HWND>(static_cast<std::uintptr_t>(b.window));c.width=b.width;c.height=b.height;c.format=static_cast<DXGI_FORMAT>(b.format);
        c.render_width=session.width;c.render_height=session.height;c.depth_flags=session.depth_flags;c.legacy=upscaler==3||upscaler==2;c.dlss=dlss;c.hide_ml=((Fixture.hide>>5)&1)!=0;c.hudless=(b.flags&P::HudlessSlots)!=0;c.pacing=(b.flags&P::HybridPacing)?FramePacing::HybridSleep:FramePacing::Sdk;c.generated_only=(b.flags&P::DebugGeneratedOnly)!=0;c.max_frame_latency=(b.flags&P::FrameLatency)?1u:0u;
        window_=c.window;depth_flags_=session.depth_flags;
        const auto loader=runtime+L"\\amd_fidelityfx_loader_dx12.dll";result_=presenter_.Initialize(device_,queue_.Get(),loader,c);
        // FG 4 (ML) belongs to FSR 4 and needs hardware support; the analytic FG 3.1
        // runs on any DX12 GPU and with every upscaler: it reads the game's depth
        // and motion, not the upscaler's state.
        if(FAILED(result_)&&!c.legacy){note_=result_==DXGI_ERROR_UNSUPPORTED?" (4.0 not offered)":" (4.0 failed "+std::to_string(presenter_.Info().last_result)+")";static_cast<void>(presenter_.Shutdown());c.legacy=true;c.dlss=false;result_=presenter_.Initialize(device_,queue_.Get(),loader,c);fallback_=SUCCEEDED(result_);}
        if(dlss&&!presenter_.Info().dlss)dlss_note_=presenter_.Info().dlss_result==DXGI_ERROR_UNSUPPORTED?" (DLSS-FG not offered)":" (DLSS-FG failed)";
        if(FAILED(result_)){static_cast<void>(presenter_.Shutdown());return;}
        SetGeneration(b.generation);
        thread_=std::thread([this]{Run();});
    }
    ~PresentationService(){try{Stop();}catch(...){Retire();}}
    HRESULT Result()const{return result_;}
    std::int32_t SdkResult()const{return presenter_.Info().last_result;}
    bool HudlessSlots()const{return (bind_.flags&P::HudlessSlots)!=0;}
    std::uint32_t Shown()const{return generating_.load()?shown_.load():0;}
    std::string Provider()const{const auto& i=presenter_.Info();return i.provider+" "+i.swapchain+" "+i.pacing+(i.frame_latency?" latency"+std::to_string(i.frame_latency):"")+(fallback_?note_:"")+dlss_note_;}
    void SetGeneration(std::uint32_t mode){mode_.store(mode);refresh_.store(RefreshRate(window_));Decide();}
    // Pipe thread, reconstruction frame: copy the generation inputs into the
    // ring before the producer can reuse its shared depth/motion. Issues the
    // queue waits on `queue` and records the copies into `list`.
    void Capture(ID3D12CommandQueue* queue,ID3D12GraphicsCommandList* list,ID3D12Resource* depth,ID3D12Resource* motion,ID3D12Resource* picture,const BackendFrame& frame,const std::array<float,16>& camera){
        auto& e=inputs_[frame.sequence%Ring];std::uint64_t last=0;{std::unique_lock<std::mutex> lock(mutex_);last=e.last_read;
            // The present that last read this entry must have queued its done signal.
            if(last&&!submitted_cv_.wait_for(lock,std::chrono::seconds(2),[&]{return submitted_>=last||failed_;}))L::Need(false,"frame generation input reuse timeout");
            L::HR(error_,"frame generation presentation");e.frame=0;}
        if(last)L::HR(queue->Wait(done_.Get(),last),"frame generation input reuse");
        Match(depth,e.depth);Match(motion,e.motion,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        CopyFrom(list,e.depth.Get(),depth);CopyFrom(list,e.motion.Get(),motion);
        // An optional improvement of the private copy: without it generation still runs.
        if((bind_.flags&P::MoverMotion)&&generating_.load()){
            // Built on a thread of its own: the driver can take seconds for the search
            // program, and the game's render thread waits for the answer to this frame.
            if(!movers_asked_){movers_asked_=true;movers_building_=std::async(std::launch::async,[device=device_,w=static_cast<UINT>(motion->GetDesc().Width),h=motion->GetDesc().Height]{auto made=std::make_unique<MoverMotion>();
                if(FAILED(made->Initialize(device,w,h,{{g_Shrink,sizeof(g_Shrink)},{g_Search,sizeof(g_Search)},{g_Choose,sizeof(g_Choose)}})))made.reset();return made;});}
            if(movers_building_.valid()&&movers_building_.wait_for(std::chrono::seconds(0))==std::future_status::ready){try{movers_=movers_building_.get();}catch(...){}}
            if(movers_){constexpr auto Common=D3D12_RESOURCE_STATE_COMMON,Read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,Write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
                L::Barrier(list,picture,Common,Read);L::Barrier(list,motion,Common,Read);L::Barrier(list,e.motion.Get(),Common,Write);
                movers_->Record(list,picture,motion,e.motion.Get(),frame.sequence,frame.reset);
                L::Barrier(list,e.motion.Get(),Write,Common);L::Barrier(list,motion,Read,Common);L::Barrier(list,picture,Read,Common);}}
        e.pending=frame;e.pending_camera=camera;e.pending_sequence=frame.sequence;
    }
    // After the reconstruction list carrying Capture executed and signalled `serial` on `completion`.
    void Captured(std::uint64_t sequence,ID3D12Fence* completion,std::uint64_t serial){auto& e=inputs_[sequence%Ring];std::lock_guard<std::mutex> lock(mutex_);
        if(e.pending_sequence!=sequence)return;e.params=e.pending;e.camera=e.pending_camera;e.frame=sequence;e.completion=completion;e.copied=serial;}
    void Post(const P::Present& p){std::lock_guard<std::mutex> lock(mutex_);L::HR(error_,"frame generation presentation");
        L::Need(jobs_.size()<P::Slots,"frame generation latency contract");jobs_.push_back(p);wake_.notify_one();}
    void Stop(){
        {std::lock_guard<std::mutex> lock(mutex_);if(stop_)return;stop_=true;}wake_.notify_one();if(thread_.joinable())thread_.join();
        presenter_.Adopt();
        // Frames that were never presented still complete their contract.
        for(const auto& p:jobs_){queue_->Wait(ready_.Get(),p.sequence);queue_->Signal(done_.Get(),p.sequence);ReleaseSemaphore(latency_.value,1,nullptr);}jobs_.clear();
        static_cast<void>(presenter_.Shutdown());
        // Two queues use the input ring: Capture's last copy runs on the reconstruction
        // queue. Freeing its target under that list would remove the device.
        try{Drain();source_.Drain();}catch(...){Retire();}}
    struct Stats {std::uint64_t presented=0,generated=0,recorded=0,max_queue=0,latency_waits=0,latency_timeouts=0;unsigned refresh=0;std::uint32_t mode=0;bool generating=false;std::uint64_t dlss=0;};
    Stats Report()const{Stats s;const auto& i=presenter_.Info();s.presented=i.presented;s.generated=i.generated_enabled;s.recorded=i.recorded;s.max_queue=max_queue_;s.latency_waits=i.latency_waits;s.latency_timeouts=i.latency_timeouts;s.refresh=refresh_.load();s.mode=mode_.load();s.generating=generating_.load();s.dlss=i.dlss_delivered;return s;}
private:
    struct Input {ComPtr<ID3D12Resource> depth,motion;BackendFrame params,pending;std::array<float,16> camera{},pending_camera{};std::uint64_t frame=0,pending_sequence=0,last_read=0,copied=0;ID3D12Fence* completion=nullptr;};
    struct Allocator {ComPtr<ID3D12CommandAllocator> allocator;std::uint64_t last=0;};
    void Check(ID3D12Resource* r)const{const auto d=r->GetDesc();L::Need(d.Width==bind_.width&&d.Height==bind_.height&&d.Format==static_cast<DXGI_FORMAT>(bind_.format),"frame generation slot");}
    void Decide(){const auto mode=mode_.load();generating_.store(mode==P::On||(mode==P::Automatic&&On12Graphics::Pacing::GenerationFits(refresh_.load(),FixedCap)));}
    void Match(ID3D12Resource* source,ComPtr<ID3D12Resource>& target,D3D12_RESOURCE_FLAGS add=D3D12_RESOURCE_FLAG_NONE){
        auto desc=source->GetDesc();desc.Flags&=~D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;desc.Flags|=add;
        if(target){const auto t=target->GetDesc();if(t.Width==desc.Width&&t.Height==desc.Height&&t.Format==desc.Format)return;target.Reset();}
        D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;L::HR(device_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&target)),"frame generation ring");}
    static void CopyFrom(ID3D12GraphicsCommandList* list,ID3D12Resource* target,ID3D12Resource* source){
        L::Barrier(list,source,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);L::Barrier(list,target,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(target,source);
        L::Barrier(list,target,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COMMON);L::Barrier(list,source,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);}
    void WaitDone(std::uint64_t value){if(done_->GetCompletedValue()>=value)return;L::HR(done_->SetEventOnCompletion(value,event_.value),"presentation allocator wait");
        L::Need(WaitForSingleObject(event_.value,10000)==WAIT_OBJECT_0,"presentation allocator timeout");}
    void Drain(){std::uint64_t last=0;for(const auto& a:allocators_)last=(std::max)(last,a.last);if(last)WaitDone(last);}
    void Run(){presenter_.Adopt();std::uint64_t presents=0,last_generated=0;
        for(;;){P::Present p;{std::unique_lock<std::mutex> lock(mutex_);wake_.wait(lock,[&]{return stop_||!jobs_.empty();});if(stop_)return;p=jobs_.front();jobs_.pop_front();}
            HRESULT hr=S_OK;bool submitted=false;
            try{
                // Low-latency binding: the FFX swap chain holds at most one frame.
                // A timeout (occluded or stalled display) only skips the bound.
                L::HR(presenter_.WaitFrameLatency(100),"frame latency wait");
                auto& a=allocators_[p.sequence%Ring];WaitDone(a.last);L::HR(a.allocator->Reset(),"presentation allocator reset");L::HR(list_->Reset(a.allocator.Get(),nullptr),"presentation list reset");
                L::HR(queue_->Wait(ready_.Get(),p.sequence),"presentation source wait");
                GenerationInputs in;in.color=color_[p.slot].Get();in.frame_ms=p.frame_ms;
                if(p.flags&P::Hudless){auto& h=hudless_private_[p.sequence%Ring];Match(hudless_[p.slot].Get(),h);CopyFrom(list_.Get(),h.Get(),hudless_[p.slot].Get());in.hudless=h.Get();}
                const bool generate=generating_.load();
                if(generate&&p.frame_sequence){std::lock_guard<std::mutex> lock(mutex_);auto& e=inputs_[p.frame_sequence%Ring];
                    if(e.frame==p.frame_sequence){L::HR(queue_->Wait(e.completion,e.copied),"frame generation input wait");e.last_read=p.sequence;
                        const auto& f=e.params;in.view_projection=e.camera;in.depth=e.depth.Get();in.motion=e.motion.Get();in.jitter_x=f.jitter_x;in.jitter_y=f.jitter_y;
                        in.near_plane=static_cast<float>(f.projection.near_plane);in.far_plane=(depth_flags_&Infinite)?(std::numeric_limits<float>::max)():static_cast<float>(f.projection.far_plane);
                        in.fov_y=f.fov_y;in.units_to_meters=f.view_units_to_meters;in.camera_valid=DeriveCameraBasis(e.camera,in.camera);
                        in.reset=f.reset||(p.flags&P::Reset)||last_generated+1!=p.frame_sequence;last_generated=p.frame_sequence;}}
                presenter_.SetGeneration(generate);
                L::HR(presenter_.Record(list_.Get(),in),"frame generation record");L::HR(list_->Close(),"presentation list close");
                ID3D12CommandList* lists[]{list_.Get()};queue_->ExecuteCommandLists(1,lists);
            }catch(...){hr=E_FAIL;static_cast<void>(list_->Close());}
            // Always complete the contract so the producer never waits on a missing signal.
            const auto signalled=queue_->Signal(done_.Get(),p.sequence);allocators_[p.sequence%Ring].last=p.sequence;submitted=SUCCEEDED(signalled);if(FAILED(signalled))hr=signalled;
            {std::lock_guard<std::mutex> lock(mutex_);submitted_=p.sequence;if(FAILED(hr))error_=hr,failed_=true;}submitted_cv_.notify_all();
            if(SUCCEEDED(hr)){const auto shown=presenter_.Present();if(FAILED(shown)){std::lock_guard<std::mutex> lock(mutex_);error_=shown;failed_=true;}else if(bind_.flags&P::ShownFeedback)shown_.store(presenter_.Shown());}
            ReleaseSemaphore(latency_.value,1,nullptr);
            if(++presents%300==0){refresh_.store(RefreshRate(window_));Decide();}
            {std::lock_guard<std::mutex> lock(mutex_);max_queue_=(std::max<std::uint64_t>)(max_queue_,jobs_.size()+1);}
            static_cast<void>(submitted);}
    }
    ID3D12Device* device_;L::Queue& source_;P::Bind bind_;FramePresenter presenter_;HRESULT result_=E_FAIL;bool fallback_=false;std::string note_,dlss_note_;HWND window_=nullptr;std::uint32_t depth_flags_=0;
    std::array<ComPtr<ID3D12Resource>,P::Slots> color_,hudless_;std::array<ComPtr<ID3D12Resource>,Ring> hudless_private_;
    ComPtr<ID3D12Fence> ready_,done_;L::Handle latency_,event_;ComPtr<ID3D12CommandQueue> queue_;ComPtr<ID3D12GraphicsCommandList> list_;std::array<Allocator,Ring> allocators_;
    std::unique_ptr<MoverMotion> movers_;std::future<std::unique_ptr<MoverMotion>> movers_building_;bool movers_asked_=false; // pipe thread only
    std::array<Input,Ring> inputs_;std::mutex mutex_;std::condition_variable wake_,submitted_cv_;std::deque<P::Present> jobs_;bool stop_=false,failed_=false;HRESULT error_=S_OK;std::uint64_t submitted_=0,max_queue_=0;
    std::atomic<std::uint32_t> mode_{0};std::atomic<unsigned> refresh_{0};std::atomic<std::uint32_t> shown_{0};std::atomic<bool> generating_{false};std::thread thread_;
};
std::string Quote(const std::string& value){std::string out="\"";for(char c:value){if(c=='"'||c=='\\')out+='\\';if(static_cast<unsigned char>(c)>=32)out+=c;}return out+'"';}
template<class T> T ReadRest(const W::Header& header,HANDLE producer){T packet;packet.header=header;L::Read(reinterpret_cast<unsigned char*>(&packet)+sizeof(header),sizeof(packet)-sizeof(header),10000,producer);return packet;}
// Which version runs and why a better one does not, for the launcher (it reads
// the file in the worker's own fresh directory). Never stops the worker.
void Tell(const wchar_t* path,const std::string& text)noexcept{try{L::Report(path,text);}catch(const std::exception& error){std::fprintf(stderr,"SDK worker report: %s\n",error.what());}}
std::string BackendReport(ID3D12Device* device,const W::Bind& bind,const ProviderInfo& info,HRESULT hr){
    std::ostringstream out;out<<"{\"format\":\"s7-on12-worker-backend-v1\",\"requested\":"<<bind.backend<<",\"result\":"<<static_cast<long>(hr)<<",\"selected\":"<<Quote(info.selected)<<",\"skipped\":"<<Quote(info.skipped)<<",\"offered\":[";
    for(size_t n=0;n<info.available.size();++n)out<<(n?",":"")<<Quote(info.available[n]);out<<"],\"device\":"<<DeviceReport(device)<<"}\n";return out.str();
}
int Run(const W::Nonce& nonce){
    // The parent may publish while the source is inside a video-mode dialog.
    // No GPU state exists yet; block on the private pipe until Bind or EOF.
    L::Need(sizeof(void*)==8,"SDK worker must be x64");const auto bind=L::Receive<W::Bind>(W::Type::Bind,nonce,INFINITE);
    L::Need(W::Valid(bind,nonce)&&bind.worker==GetCurrentProcessId()&&bind.worker_started==L::Started(GetCurrentProcess()),"SDK worker bind identity");L::Sibling(bind.producer);
    L::Handle producer(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,bind.producer));L::Need(!!producer.value&&L::Started(producer.value)==bind.producer_started,"SDK producer identity");
    auto device=L::Device(bind.adapter);L::Need(L::Luid(device->GetAdapterLuid())==bind.adapter,"SDK adapter identity");L::SharedFrames shared;shared.Import(device.Get(),bind);L::Queue queue(device.Get());
    BackendConfig config;config.render_width=bind.width;config.render_height=bind.height;config.output_width=bind.output_width;config.output_height=bind.output_height;config.depth_flags=bind.depth_flags;config.color=static_cast<ColorEncoding>(bind.color_encoding);
    config.jitter_phases=On12Graphics::Temporal::UpscaleJitterPhases(bind.width,bind.height,bind.output_width,bind.output_height);
    wchar_t directory[32768]{},image[32768]{};const auto length=GetCurrentDirectoryW(32768,directory);L::Need(length&&length<32768,"SDK working directory");const auto cache=std::wstring(directory)+L"\\ngx-cache";
    const auto image_length=GetModuleFileNameW(nullptr,image,32768);L::Need(image_length&&image_length<32768,"SDK image directory");const std::wstring image_path(image);const auto split=image_path.find_last_of(L"\\/");L::Need(split!=std::wstring::npos,"SDK image path");const auto runtime=image_path.substr(0,split);
    if(bind.backend==W::Automatic||bind.backend==W::Dlss)L::Need(CreateDirectoryW(cache.c_str(),nullptr)!=FALSE,"fresh SDK cache");
    // Declared before the backend: its guard drains the queue first, then the
    // pass textures may go.
    On12Graphics::Remaster::WorkerPasses passes;passes.Initialize(device.Get(),queue.queue.Get());std::array<float,3> haze{};bool haze_known=false;std::uint64_t control=0,remastered=0;
    Provider backend;const auto created=backend.Initialize(device.Get(),runtime,cache,config,static_cast<ProviderChoice>(bind.backend),Fixture);
    Tell(L"worker-backend.private.json",BackendReport(device.Get(),bind,backend.Info(),created));L::HR(created,"SDK backend initialization");Guard guard{queue,backend};
    W::Timeline timeline;std::array<float,16> last_camera{};std::array<std::uint32_t,3> look{};bool look_changed=false;unsigned resets=0;bool disconnected=false;L::Status(W::Type::Bound,nonce,0,0,backend.Info().description);
    // Frame contract: the host offers right after Bound. No frame is accepted
    // without it, so an older host cannot be paired with this worker unnoticed.
    X::ExtendedPacket agreed;bool extended=false;X::ExtrasPacket extras,none;std::uint64_t lit=0;
    // Optional worker presentation (frame generation), see PresentationService.
    std::unique_ptr<PresentationService> presentation;std::uint64_t presents=0,binds=0;PresentationService::Stats last_stats;std::string fg_provider;
    auto finish_presentation=[&]{if(!presentation)return;presentation->Stop();last_stats=presentation->Report();presentation.reset();};
    for(;;){W::Header header;if(!L::ReadHeader(header)){disconnected=true;break;}if(W::Valid(header,W::Type::Stop,sizeof(header),nonce))break;
        if(W::Valid(header,W::Type::PresentBind,sizeof(P::Bind),nonce)){const auto pb=ReadRest<P::Bind>(header,producer.value);
            L::Need(!presentation&&P::Valid(pb,nonce)&&pb.width==bind.output_width&&pb.height==bind.output_height,"frame generation bind");
            presentation=std::make_unique<PresentationService>(device.Get(),queue,producer.value,pb,bind,backend.Info().family,backend.Info().selected.rfind("DLSS",0)==0,runtime);presents=0;++binds;
            const auto hr=presentation->Result();fg_provider=presentation->Provider();
            W::Status status;W::Stamp(status,W::Type::PresentBound,nonce);status.result=SUCCEEDED(hr)?0:static_cast<std::int32_t>(hr);
            strncpy_s(status.provider.data(),status.provider.size(),fg_provider.c_str(),_TRUNCATE);
            Tell((L"worker-presentation-"+std::to_wstring(binds)+L".private.json").c_str(),"{\"format\":\"s7-on12-worker-presentation-v1\",\"result\":"+std::to_string(static_cast<long>(hr))+",\"sdk_result\":"+std::to_string(presentation->SdkResult())+",\"provider\":"+Quote(fg_provider)+"}\n");
            if(FAILED(hr))presentation.reset();L::Send(status);continue;}
        if(W::Valid(header,W::Type::Present,sizeof(P::Present),nonce)){const auto pp=ReadRest<P::Present>(header,producer.value);
            L::Need(presentation&&P::Valid(pp,nonce,presents,presentation->HudlessSlots()),"frame generation present");presents=pp.sequence;presentation->Post(pp);continue;}
        if(W::Valid(header,P::PresentControl,sizeof(P::Control),nonce)){const auto pc=ReadRest<P::Control>(header,producer.value);
            L::Need(presentation&&P::Valid(pc,nonce),"frame generation control");presentation->SetGeneration(pc.generation);continue;}
        if(W::Valid(header,P::PresentStop,sizeof(header),nonce)){finish_presentation();L::Status(P::PresentStopped,nonce,presents,0,fg_provider);continue;}
        if(W::Valid(header,X::Extend,sizeof(X::ExtendPacket),nonce)){const auto offer=ReadRest<X::ExtendPacket>(header,producer.value);
            L::Need(!extended&&!timeline.Sequence()&&X::Valid(offer,nonce),"frame contract offer");
            X::StampPacket(agreed,X::Extended,nonce);agreed.fields=offer.fields&(X::HasSun|X::HasAmbient|X::HasFog|X::HasSunMask|(backend.Info().still_view?X::StillView:0));agreed.passes=On12Graphics::Remaster::Switches;L::Send(agreed);extended=true;continue;}
        if(W::Valid(header,X::Extras,sizeof(X::ExtrasPacket),nonce)){extras=ReadRest<X::ExtrasPacket>(header,producer.value);
            L::Need(extended&&X::Valid(extras,agreed,nonce,timeline.Sequence()+1,extras.epoch),"frame contract extras");continue;}
        if(W::Valid(header,X::PassControl,sizeof(X::ControlPacket),nonce)){const auto pc=ReadRest<X::ControlPacket>(header,producer.value);
            L::Need(extended&&X::Valid(pc,nonce,control,agreed.passes),"remaster pass control");control=pc.sequence;look_changed|=pc.enabled!=look[0]||pc.view!=look[1]||pc.look!=look[2];look={pc.enabled,pc.view,pc.look};passes.Control(pc);L::Send(passes.Report(nonce,control));continue;}
        L::Need(W::Valid(header,W::Type::Frame,sizeof(W::Frame),nonce),"SDK frame header");L::Need(extended,"host without the frame contract");const auto packet=ReadRest<W::Frame>(header,producer.value);L::Need(timeline.Accept(packet,nonce),"SDK frame continuity");
        L::Need(!extras.sequence||(extras.sequence==packet.sequence&&extras.epoch==packet.epoch),"frame contract continuity");const bool light=extras.sequence!=0;if(light)++lit;
        BackendFrame frame;frame.color=shared.textures[W::Color].Get();frame.depth=shared.textures[W::Depth].Get();frame.motion=shared.textures[W::Motion].Get();frame.reactive=shared.textures[W::Reactive].Get();frame.output=shared.textures[W::Output].Get();
        L::Need(BuildDepth(packet.camera,packet.depth_scale,bind.width,bind.height,frame.projection)&&ProjectionFovY(packet.camera,frame.fov_y),"SDK frame camera");
        frame.sequence=packet.sequence;frame.epoch=packet.epoch;frame.reset=packet.flags!=0;frame.jitter_x=packet.jitter_x;frame.jitter_y=packet.jitter_y;frame.frame_ms=packet.frame_ms;frame.pre_exposure=packet.pre_exposure;frame.view_units_to_meters=packet.units_to_meters;
        frame.camera_moves=packet.camera!=last_camera;frame.camera_pixels=!frame.camera_moves?0.f:On12Graphics::Temporal::CameraPixelMotion(packet.camera,last_camera,packet.depth_scale,bind.width,bind.height);last_camera=packet.camera;
        frame.game=frame.color;frame.look_changed=passes.Adopt()||look_changed;look_changed=false;
        {const auto from=std::chrono::steady_clock::now();queue.Begin();passes.Waited(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-from).count());}
        L::HR(queue.queue->Wait(shared.ready.Get(),packet.ready_value),"SDK wait source frame");
        for(size_t r=0;r<W::ResourceCount;++r)L::Barrier(queue.list.Get(),shared.textures[r].Get(),D3D12_RESOURCE_STATE_COMMON,r==W::Output?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        if(light&&(extras.fields&X::HasFog)){haze={extras.fog_colour[0],extras.fog_colour[1],extras.fog_colour[2]};haze_known=true;}
        if(passes.Active()){On12Graphics::Remaster::Frame scene;scene.inputs[On12Graphics::Remaster::Color]=frame.color;scene.inputs[On12Graphics::Remaster::Depth]=frame.depth;
            scene.inputs[On12Graphics::Remaster::Motion]=frame.motion;scene.inputs[On12Graphics::Remaster::Reactive]=frame.reactive;scene.width=bind.width;scene.height=bind.height;
            scene.depth=frame.projection.parameters;scene.camera=packet.camera;scene.jitter_x=frame.jitter_x;scene.jitter_y=frame.jitter_y;scene.sequence=frame.sequence;scene.reset=frame.reset;
            if(light&&(extras.fields&X::HasSun)){for(unsigned n=0;n<3;++n){scene.sun.direction[n]=extras.sun_direction[n];scene.sun.colour[n]=extras.sun_diffuse[n];}scene.sun.valid=true;}
            if(light&&(extras.fields&X::HasAmbient))for(unsigned n=0;n<6;++n)for(unsigned k=0;k<3;++k)scene.ambient[n][k]=extras.ambient[n][k];
            scene.sun_mask=light&&(extras.fields&X::HasSunMask)!=0;
            if(haze_known)scene.haze=haze;
            L::HR(passes.Record(queue.list.Get(),scene,&frame.color),"remaster passes");frame.drift=passes.Drift();++remastered;}
        L::HR(backend.Record(queue.list.Get(),frame),"SDK frame dispatch");
        for(size_t r=0;r<W::ResourceCount;++r)L::Barrier(queue.list.Get(),shared.textures[r].Get(),r==W::Output?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COMMON);
        if(presentation)presentation->Capture(queue.queue.Get(),queue.list.Get(),shared.textures[W::Depth].Get(),shared.textures[W::Motion].Get(),shared.textures[W::Output].Get(),frame,packet.camera);
        queue.Execute();L::HR(backend.Commit(queue.completion.Get(),queue.serial),"SDK frame publication");
        if(presentation)presentation->Captured(frame.sequence,queue.completion.Get(),queue.serial);
        L::HR(queue.queue->Signal(shared.done.Get(),packet.done_value),"SDK shared completion");
        L::Need(timeline.Commit(packet,nonce),"SDK wire publication");if(packet.flags)++resets;if(light)extras=none;L::Status(W::Type::Complete,nonce,packet.sequence,packet.epoch,backend.Info().description,presentation?presentation->Shown():0);
    }
    finish_presentation();
    queue.Drain();L::HR(backend.Shutdown(),"SDK worker shutdown");if(!disconnected)L::Status(W::Type::Stopped,nonce,timeline.Sequence(),timeline.Epoch(),backend.Info().description);
    std::ostringstream result;result<<"{\"passed\":true,\"worker_x64\":true,\"sdk_executed\":true,\"game_started_by_worker\":false,\"frames\":"<<timeline.Sequence()<<",\"epochs\":"<<timeline.Epoch()<<",\"resets\":"<<resets<<",\"contract_fields\":"<<agreed.fields<<",\"lit_frames\":"<<lit<<",\"remaster_frames\":"<<remastered<<",\"remaster_texture_bytes\":"<<passes.TextureBytes()
        <<",\"recorded\":"<<backend.Info().recorded<<",\"committed\":"<<backend.Info().committed<<",\"calmed\":"<<backend.Info().calmed<<",\"still_view\":"<<(backend.Info().still_view?"true":"false")<<",\"selected\":"<<Quote(backend.Info().selected)<<",\"skipped\":"<<Quote(backend.Info().skipped)<<",\"color_encoding\":"<<bind.color_encoding
        <<",\"dlss_attempted\":"<<(backend.Info().dlss_attempted?"true":"false")<<",\"dlss_initialize_hr\":"<<static_cast<long>(backend.Info().dlss_result)<<",\"dlss_requirements_result\":"<<backend.Info().dlss_requirements<<",\"dlss_init_result\":"<<backend.Info().dlss_init
        <<",\"presentation_binds\":"<<binds<<",\"presents\":"<<last_stats.presented<<",\"presents_recorded\":"<<last_stats.recorded<<",\"generation_enabled\":"<<last_stats.generated<<",\"generation_mode\":"<<last_stats.mode
        <<",\"refresh_hz\":"<<last_stats.refresh<<",\"max_present_queue\":"<<last_stats.max_queue<<",\"swap_latency_waits\":"<<last_stats.latency_waits<<",\"swap_latency_timeouts\":"<<last_stats.latency_timeouts<<",\"generation_dlss\":"<<last_stats.dlss<<",\"fg_provider\":"<<Quote(fg_provider)
        <<",\"fallback_used\":"<<(backend.Info().fallback_used?"true":"false")<<",\"pixel_readbacks\":0,\"peer_disconnected\":"<<(disconnected?"true":"false")<<"}\n";
    L::Report(L"worker-result.private.json",result.str());return 0;
}
}
int wmain(int argc,wchar_t** argv){try{if(argc!=3||wcscmp(argv[1],L"--worker"))return 2;return Run(L::Nonce(argv[2]));}catch(const std::exception& error){std::fprintf(stderr,"SDK worker: %s (win32=%lu)\n",error.what(),GetLastError());return 20;}}
