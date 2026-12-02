// Parent-launched x64 runtime. GPU work remains on the source adapter; this
// process never reads scene pixels back to the CPU and never launches a child.
#include "on12_reconstruction_link.h"
#include "on12_reconstruction_provider.h"
#include "on12_frame_generation.h"
#include "on12_frame_generation_wire.h"
#include <sstream>
#include <limits>
#include <thread>
#include <mutex>
#include <condition_variable>
using namespace On12Graphics::Reconstruction;namespace L=On12Graphics::Reconstruction::Link;namespace W=On12Graphics::Reconstruction::WorkerWire;
namespace {
struct Guard {L::Queue& queue;Provider& backend;~Guard(){try{queue.Drain();backend.Shutdown();}catch(...){backend.Abort();}}};
namespace P=On12Graphics::Reconstruction::PresentWire;using Microsoft::WRL::ComPtr;
// Presentation runs on its own thread: the frame-generation swap chain may
// block in Present for display pacing (e.g. 2x frames on a 60 Hz display),
// and that must never hold up reconstruction, which the game waits for.
// While a present is still pending, further game frames are not shown via
// frame generation (dropped) instead of queued. The frame-generation swap
// chain gets its own queue that only the presentation thread uses.
struct Presentation {
    FramePresenter& presenter;ID3D12CommandQueue* queue;ID3D12Fence* ready;ID3D12Fence* done;HANDLE drop_event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    ComPtr<ID3D12CommandAllocator> allocator;ComPtr<ID3D12GraphicsCommandList> list;
    std::mutex mutex;std::condition_variable wake,idle;GenerationInputs job;std::uint64_t ready_value=0,done_value=0;
    bool pending=false,submitted=true,stop=false;HRESULT error=S_OK;std::uint64_t dropped=0,shown=0;std::thread thread;
    Presentation(ID3D12Device* device,FramePresenter& p,ID3D12CommandQueue* q,ID3D12Fence* r,ID3D12Fence* d):presenter(p),queue(q),ready(r),done(d){
        L::HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"present allocator");
        L::HR(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"present list");L::HR(list->Close(),"present list close");
        thread=std::thread([this]{Run();});}
    void Run(){presenter.Adopt();ComPtr<ID3D12Fence> completion;std::uint64_t serial=0;HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        ComPtr<ID3D12Device> device;HRESULT hr=list->GetDevice(IID_PPV_ARGS(&device));if(SUCCEEDED(hr))hr=device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&completion));
        for(;;){GenerationInputs in;std::uint64_t r=0,d=0;{std::unique_lock<std::mutex> lock(mutex);wake.wait(lock,[&]{return pending||stop;});if(stop&&!pending)break;in=job;r=ready_value;d=done_value;}
            if(SUCCEEDED(hr)&&completion->GetCompletedValue()<serial){completion->SetEventOnCompletion(serial,event);WaitForSingleObject(event,5000);}
            if(SUCCEEDED(hr))hr=allocator->Reset();if(SUCCEEDED(hr))hr=list->Reset(allocator.Get(),nullptr);
            if(SUCCEEDED(hr))hr=queue->Wait(ready,r);if(SUCCEEDED(hr))hr=presenter.Record(list.Get(),in);
            if(SUCCEEDED(hr))hr=list->Close();if(SUCCEEDED(hr)){ID3D12CommandList* lists[]{list.Get()};queue->ExecuteCommandLists(1,lists);hr=queue->Signal(completion.Get(),++serial);}
            if(SUCCEEDED(hr))hr=queue->Signal(done,d);
            {std::lock_guard<std::mutex> lock(mutex);submitted=true;if(FAILED(hr))error=hr;}idle.notify_all();
            if(SUCCEEDED(hr))hr=presenter.Present();if(SUCCEEDED(hr))++shown;
            {std::lock_guard<std::mutex> lock(mutex);pending=false;if(FAILED(hr))error=hr;}idle.notify_all();}
        if(event)CloseHandle(event);}
    // Called on the pipe thread for every game present.
    void Post(const GenerationInputs& in,std::uint64_t r,std::uint64_t d){std::unique_lock<std::mutex> lock(mutex);L::HR(error,"frame generation presentation");
        if(pending){
            // A dropped frame is never read. Signal its completion from the CPU, but
            // only after the pending job's GPU signal has landed (monotonic values).
            idle.wait(lock,[&]{return submitted;});L::HR(error,"frame generation presentation");const auto previous=done_value;lock.unlock();
            if(done->GetCompletedValue()<previous){L::HR(done->SetEventOnCompletion(previous,drop_event),"frame generation skip wait");L::Need(WaitForSingleObject(drop_event,5000)==WAIT_OBJECT_0,"frame generation skip timeout");}
            L::HR(done->Signal(d),"frame generation skip completion");lock.lock();++dropped;return;}
        job=in;ready_value=r;done_value=d;pending=true;submitted=false;lock.unlock();wake.notify_one();}
    void Stop(){{std::lock_guard<std::mutex> lock(mutex);stop=true;}wake.notify_one();if(thread.joinable())thread.join();presenter.Adopt();}
    ~Presentation(){Stop();if(drop_event)CloseHandle(drop_event);}
};
std::string Quote(const std::string& value){std::string out="\"";for(char c:value){if(c=='"'||c=='\\')out+='\\';if(static_cast<unsigned char>(c)>=32)out+=c;}return out+'"';}
int Run(const W::Nonce& nonce){
    // The parent may publish while the source is inside a video-mode dialog.
    // No GPU state exists yet; block on the private pipe until Bind or EOF.
    L::Need(sizeof(void*)==8,"SDK worker must be x64");const auto bind=L::Receive<W::Bind>(W::Type::Bind,nonce,INFINITE);
    L::Need(W::Valid(bind,nonce)&&bind.worker==GetCurrentProcessId()&&bind.worker_started==L::Started(GetCurrentProcess()),"SDK worker bind identity");L::Sibling(bind.producer);
    L::Handle producer(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,bind.producer));L::Need(!!producer.value&&L::Started(producer.value)==bind.producer_started,"SDK producer identity");
    auto device=L::Device(bind.adapter);L::Need(L::Luid(device->GetAdapterLuid())==bind.adapter,"SDK adapter identity");L::SharedFrames shared;shared.Import(device.Get(),bind);L::Queue queue(device.Get());
    BackendConfig config;config.render_width=bind.width;config.render_height=bind.height;config.output_width=bind.output_width;config.output_height=bind.output_height;config.depth_flags=bind.depth_flags;config.color=static_cast<ColorEncoding>(bind.color_encoding);
    wchar_t directory[32768]{},image[32768]{};const auto length=GetCurrentDirectoryW(32768,directory);L::Need(length&&length<32768,"SDK working directory");const auto cache=std::wstring(directory)+L"\\ngx-cache";
    const auto image_length=GetModuleFileNameW(nullptr,image,32768);L::Need(image_length&&image_length<32768,"SDK image directory");const std::wstring image_path(image);const auto split=image_path.find_last_of(L"\\/");L::Need(split!=std::wstring::npos,"SDK image path");const auto runtime=image_path.substr(0,split);
    if(bind.backend==W::Automatic||bind.backend==W::Dlss)L::Need(CreateDirectoryW(cache.c_str(),nullptr)!=FALSE,"fresh SDK cache");
    Provider backend;L::HR(backend.Initialize(device.Get(),runtime,cache,config,static_cast<ProviderChoice>(bind.backend)),"SDK backend initialization");Guard guard{queue,backend};
    W::Timeline timeline;unsigned resets=0;bool disconnected=false;L::Status(W::Type::Bound,nonce,0,0,backend.Info().selected);
    // Optional frame generation: the producer binds a child window of the
    // game window plus a shared copy of each presented back buffer.
    FramePresenter presenter;ComPtr<ID3D12Resource> present_texture;ComPtr<ID3D12Fence> present_ready,present_done;std::uint64_t presents=0;bool presenting=false;std::unique_ptr<Presentation> presentation;ComPtr<ID3D12CommandQueue> present_queue;
    BackendFrame last;bool have_last=false;
    for(;;){W::Header header;if(!L::ReadHeader(header)){disconnected=true;break;}if(W::Valid(header,W::Type::Stop,sizeof(header),nonce))break;
        if(W::Valid(header,W::Type::PresentBind,sizeof(P::Bind),nonce)){P::Bind pb;pb.header=header;L::Read(reinterpret_cast<unsigned char*>(&pb)+sizeof(header),sizeof(pb)-sizeof(header),10000,producer.value);
            L::Need(!presenting&&P::Valid(pb,nonce)&&pb.width==bind.output_width&&pb.height==bind.output_height,"frame generation bind");
            present_texture=L::Open<ID3D12Resource>(device.Get(),pb.texture);present_ready=L::Open<ID3D12Fence>(device.Get(),pb.ready_fence);present_done=L::Open<ID3D12Fence>(device.Get(),pb.done_fence);
            const auto td=present_texture->GetDesc();L::Need(td.Width==pb.width&&td.Height==pb.height&&td.Format==static_cast<DXGI_FORMAT>(pb.format),"frame generation texture");
            const auto loader=runtime+L"\\amd_fidelityfx_loader_dx12.dll";
            {D3D12_COMMAND_QUEUE_DESC q{};L::HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&present_queue)),"frame generation queue");}
            const auto hr=presenter.Initialize(device.Get(),present_queue.Get(),loader,reinterpret_cast<HWND>(static_cast<std::uintptr_t>(pb.window)),pb.width,pb.height,static_cast<DXGI_FORMAT>(pb.format),bind.width,bind.height,bind.depth_flags,bind.backend==W::Fsr31);
            W::Status status;W::Stamp(status,W::Type::PresentBound,nonce);status.result=SUCCEEDED(hr)?0:static_cast<std::int32_t>(hr);
            strncpy_s(status.provider.data(),status.provider.size(),(presenter.Info().provider+" "+presenter.Info().swapchain).c_str(),_TRUNCATE);L::Send(status);
            L::Need(SUCCEEDED(hr),"frame generation initialization");presenting=true;
            presentation=std::make_unique<Presentation>(device.Get(),presenter,present_queue.Get(),present_ready.Get(),present_done.Get());continue;}
        if(W::Valid(header,W::Type::Present,sizeof(P::Present),nonce)){P::Present pp;pp.header=header;L::Read(reinterpret_cast<unsigned char*>(&pp)+sizeof(header),sizeof(pp)-sizeof(header),10000,producer.value);
            L::Need(presenting&&P::Valid(pp,nonce,presents),"frame generation present");presents=pp.sequence;
            GenerationInputs in;in.color=present_texture.Get();
            if(have_last&&pp.frame_sequence&&pp.frame_sequence==timeline.Sequence()){in.depth=shared.textures[W::Depth].Get();in.motion=shared.textures[W::Motion].Get();
                in.jitter_x=last.jitter_x;in.jitter_y=last.jitter_y;in.frame_ms=last.frame_ms;in.near_plane=static_cast<float>(last.projection.near_plane);
                in.far_plane=(bind.depth_flags&Infinite)?(std::numeric_limits<float>::max)():static_cast<float>(last.projection.far_plane);in.fov_y=last.fov_y;in.units_to_meters=last.view_units_to_meters;in.reset=last.reset||(pp.flags&P::Reset);}
            presentation->Post(in,pp.ready_value,pp.done_value);continue;}
        L::Need(W::Valid(header,W::Type::Frame,sizeof(W::Frame),nonce),"SDK frame header");W::Frame packet;packet.header=header;
        L::Read(reinterpret_cast<unsigned char*>(&packet)+sizeof(header),sizeof(packet)-sizeof(header),10000,producer.value);L::Need(timeline.Accept(packet,nonce),"SDK frame continuity");
        BackendFrame frame;frame.color=shared.textures[W::Color].Get();frame.depth=shared.textures[W::Depth].Get();frame.motion=shared.textures[W::Motion].Get();frame.reactive=shared.textures[W::Reactive].Get();frame.output=shared.textures[W::Output].Get();
        L::Need(BuildDepth(packet.camera,packet.depth_scale,bind.width,bind.height,frame.projection)&&ProjectionFovY(packet.camera,frame.fov_y),"SDK frame camera");
        frame.sequence=packet.sequence;frame.epoch=packet.epoch;frame.reset=packet.flags!=0;frame.jitter_x=packet.jitter_x;frame.jitter_y=packet.jitter_y;frame.frame_ms=packet.frame_ms;frame.pre_exposure=packet.pre_exposure;frame.view_units_to_meters=packet.units_to_meters;
        last=frame;have_last=true;
        queue.Begin();L::HR(queue.queue->Wait(shared.ready.Get(),packet.ready_value),"SDK wait source frame");
        for(size_t r=0;r<W::ResourceCount;++r)L::Barrier(queue.list.Get(),shared.textures[r].Get(),D3D12_RESOURCE_STATE_COMMON,r==W::Output?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        L::HR(backend.Record(queue.list.Get(),frame),"SDK frame dispatch");
        for(size_t r=0;r<W::ResourceCount;++r)L::Barrier(queue.list.Get(),shared.textures[r].Get(),r==W::Output?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COMMON);
        queue.Execute();L::HR(backend.Commit(queue.completion.Get(),queue.serial),"SDK frame publication");L::HR(queue.queue->Signal(shared.done.Get(),packet.done_value),"SDK shared completion");
        L::Need(timeline.Commit(packet,nonce),"SDK wire publication");if(packet.flags)++resets;L::Status(W::Type::Complete,nonce,packet.sequence,packet.epoch,backend.Info().selected);
    }
    std::uint64_t dropped=0;if(presentation){presentation->Stop();dropped=presentation->dropped;presentation.reset();}
    queue.Drain();if(presenting)static_cast<void>(presenter.Shutdown());L::HR(backend.Shutdown(),"SDK worker shutdown");if(!disconnected)L::Status(W::Type::Stopped,nonce,timeline.Sequence(),timeline.Epoch(),backend.Info().selected);
    std::ostringstream result;result<<"{\"passed\":true,\"worker_x64\":true,\"sdk_executed\":true,\"game_started_by_worker\":false,\"frames\":"<<timeline.Sequence()<<",\"epochs\":"<<timeline.Epoch()<<",\"resets\":"<<resets
        <<",\"recorded\":"<<backend.Info().recorded<<",\"committed\":"<<backend.Info().committed<<",\"selected\":"<<Quote(backend.Info().selected)<<",\"color_encoding\":"<<bind.color_encoding
        <<",\"dlss_attempted\":"<<(backend.Info().dlss_attempted?"true":"false")<<",\"dlss_initialize_hr\":"<<static_cast<long>(backend.Info().dlss_result)<<",\"dlss_requirements_result\":"<<backend.Info().dlss_requirements<<",\"dlss_init_result\":"<<backend.Info().dlss_init
        <<",\"frame_generation\":"<<(presenting?"true":"false")<<",\"presents\":"<<presenter.Info().presented<<",\"present_dropped\":"<<dropped<<",\"generation_enabled\":"<<presenter.Info().generated_enabled<<",\"fg_provider\":"<<Quote(presenter.Info().provider)<<",\"fallback_used\":"<<(backend.Info().fallback_used?"true":"false")<<",\"pixel_readbacks\":0,\"peer_disconnected\":"<<(disconnected?"true":"false")<<"}\n";
    L::Report(L"worker-result.private.json",result.str());return 0;
}
}
int wmain(int argc,wchar_t** argv){try{if(argc!=3||wcscmp(argv[1],L"--worker"))return 2;return Run(L::Nonce(argv[2]));}catch(const std::exception& error){std::fprintf(stderr,"SDK worker: %s (win32=%lu)\n",error.what(),GetLastError());return 20;}}
