// Parent-launched x64 runtime. GPU work remains on the source adapter; this
// process never reads scene pixels back to the CPU and never launches a child.
#include "on12_reconstruction_link.h"
#include "on12_reconstruction_provider.h"
#include <sstream>
using namespace On12Graphics::Reconstruction;namespace L=On12Graphics::Reconstruction::Link;namespace W=On12Graphics::Reconstruction::WorkerWire;
namespace {
struct Guard {L::Queue& queue;Provider& backend;~Guard(){try{queue.Drain();backend.Shutdown();}catch(...){backend.Abort();}}};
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
    for(;;){W::Header header;if(!L::ReadHeader(header)){disconnected=true;break;}if(W::Valid(header,W::Type::Stop,sizeof(header),nonce))break;
        L::Need(W::Valid(header,W::Type::Frame,sizeof(W::Frame),nonce),"SDK frame header");W::Frame packet;packet.header=header;
        L::Read(reinterpret_cast<unsigned char*>(&packet)+sizeof(header),sizeof(packet)-sizeof(header),10000,producer.value);L::Need(timeline.Accept(packet,nonce),"SDK frame continuity");
        BackendFrame frame;frame.color=shared.textures[W::Color].Get();frame.depth=shared.textures[W::Depth].Get();frame.motion=shared.textures[W::Motion].Get();frame.reactive=shared.textures[W::Reactive].Get();frame.output=shared.textures[W::Output].Get();
        L::Need(BuildDepth(packet.camera,packet.depth_scale,bind.width,bind.height,frame.projection)&&ProjectionFovY(packet.camera,frame.fov_y),"SDK frame camera");
        frame.sequence=packet.sequence;frame.epoch=packet.epoch;frame.reset=packet.flags!=0;frame.jitter_x=packet.jitter_x;frame.jitter_y=packet.jitter_y;frame.frame_ms=packet.frame_ms;frame.pre_exposure=packet.pre_exposure;frame.view_units_to_meters=packet.units_to_meters;
        queue.Begin();L::HR(queue.queue->Wait(shared.ready.Get(),packet.ready_value),"SDK wait source frame");
        for(size_t r=0;r<W::ResourceCount;++r)L::Barrier(queue.list.Get(),shared.textures[r].Get(),D3D12_RESOURCE_STATE_COMMON,r==W::Output?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        L::HR(backend.Record(queue.list.Get(),frame),"SDK frame dispatch");
        for(size_t r=0;r<W::ResourceCount;++r)L::Barrier(queue.list.Get(),shared.textures[r].Get(),r==W::Output?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COMMON);
        queue.Execute();L::HR(backend.Commit(queue.completion.Get(),queue.serial),"SDK frame publication");L::HR(queue.queue->Signal(shared.done.Get(),packet.done_value),"SDK shared completion");
        L::Need(timeline.Commit(packet,nonce),"SDK wire publication");if(packet.flags)++resets;L::Status(W::Type::Complete,nonce,packet.sequence,packet.epoch,backend.Info().selected);
    }
    queue.Drain();L::HR(backend.Shutdown(),"SDK worker shutdown");if(!disconnected)L::Status(W::Type::Stopped,nonce,timeline.Sequence(),timeline.Epoch(),backend.Info().selected);
    std::ostringstream result;result<<"{\"passed\":true,\"worker_x64\":true,\"sdk_executed\":true,\"game_started_by_worker\":false,\"frames\":"<<timeline.Sequence()<<",\"epochs\":"<<timeline.Epoch()<<",\"resets\":"<<resets
        <<",\"recorded\":"<<backend.Info().recorded<<",\"committed\":"<<backend.Info().committed<<",\"selected\":"<<Quote(backend.Info().selected)<<",\"color_encoding\":"<<bind.color_encoding
        <<",\"dlss_attempted\":"<<(backend.Info().dlss_attempted?"true":"false")<<",\"dlss_initialize_hr\":"<<static_cast<long>(backend.Info().dlss_result)<<",\"dlss_requirements_result\":"<<backend.Info().dlss_requirements<<",\"dlss_init_result\":"<<backend.Info().dlss_init
        <<",\"fallback_used\":"<<(backend.Info().fallback_used?"true":"false")<<",\"pixel_readbacks\":0,\"peer_disconnected\":"<<(disconnected?"true":"false")<<"}\n";
    L::Report(L"worker-result.private.json",result.str());return 0;
}
}
int wmain(int argc,wchar_t** argv){try{if(argc!=3||wcscmp(argv[1],L"--worker"))return 2;return Run(L::Nonce(argv[2]));}catch(const std::exception& error){std::fprintf(stderr,"SDK worker: %s (win32=%lu)\n",error.what(),GetLastError());return 20;}}
