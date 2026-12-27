// Authored x86 client only. The runtime worker never performs these readbacks.
#include "on12_reconstruction_link.h"
#include "on12_reconstruction_resolve.h"
#include "on12_reconstruction_transport_gpu.h"
#include "on12_spatial_pass.h"
#include "on12_remaster_passes.h"
#include <sstream>
#include <iomanip>
namespace T=ReconstructionTransportGpu;namespace L=On12Graphics::Reconstruction::Link;namespace W=On12Graphics::Reconstruction::WorkerWire;
using Microsoft::WRL::ComPtr;using namespace On12Graphics::Reconstruction;
namespace {
ComPtr<ID3D12Resource> Image(ID3D12Device* device,DXGI_FORMAT format,UINT width,UINT height,bool target){auto desc=T::Texture(T::Wire::Color,width,height);desc.Format=format;desc.Flags=target?D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET:D3D12_RESOURCE_FLAG_NONE;const auto heap=T::Heap(D3D12_HEAP_TYPE_DEFAULT);
    ComPtr<ID3D12Resource> r;T::HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,target?D3D12_RESOURCE_STATE_RENDER_TARGET:D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&r)),"SDK client image");return r;}
ComPtr<ID3D12DescriptorHeap> Views(ID3D12Device* device,const std::vector<ID3D12Resource*>& resources){D3D12_DESCRIPTOR_HEAP_DESC d{};d.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;d.NumDescriptors=static_cast<UINT>(resources.size());d.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;ComPtr<ID3D12DescriptorHeap> heap;T::HR(device->CreateDescriptorHeap(&d,IID_PPV_ARGS(&heap)),"SDK client SRVs");
    auto h=heap->GetCPUDescriptorHandleForHeapStart();for(auto* r:resources){D3D12_SHADER_RESOURCE_VIEW_DESC v{};v.Format=r->GetDesc().Format;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.Texture2D.MipLevels=1;device->CreateShaderResourceView(r,&v,h);h.ptr+=device->GetDescriptorHandleIncrementSize(d.Type);}return heap;}
float Half(const std::vector<unsigned char>& bytes,size_t at){unsigned short h=0;std::memcpy(&h,bytes.data()+at,2);const unsigned e=(h>>10)&31,m=h&1023;const float result=e==0?std::ldexp(static_cast<float>(m),-24):e==31?(m?NAN:INFINITY):std::ldexp(1.f+static_cast<float>(m)/1024,static_cast<int>(e)-15);return h&0x8000?-result:result;}
float Mask(const std::vector<unsigned char>& mask,UINT x,UINT y,UINT sw,UINT sh,UINT ow,UINT oh,float jitter_x,float jitter_y){
    // Same float pixel-grid contract as the compositor, without a UV round-trip.
    // At exact centres, side rows/columns have zero cubic weight and do not
    // authorize rejecting an otherwise known SDK pixel.
    const float px=(x+.5f)*(static_cast<float>(sw)/ow)-.5f+jitter_x,py=(y+.5f)*(static_cast<float>(sh)/oh)-.5f+jitter_y;
    const int ix=static_cast<int>(std::floor(px)),iy=static_cast<int>(std::floor(py));const float fx=px-std::floor(px),fy=py-std::floor(py);float result=0;
    for(int by=-1;by<=2;++by)for(int bx=-1;bx<=2;++bx){if((fx==0&&bx!=0)||(fy==0&&by!=0))continue;
        const auto sx=(std::max)(0,(std::min)(static_cast<int>(sw)-1,ix+bx)),sy=(std::max)(0,(std::min)(static_cast<int>(sh)-1,iy+by));result=(std::max)(result,mask[static_cast<size_t>(sy)*sw+sx]/255.f);}return result;}
int Run(DWORD worker_pid,std::uint64_t worker_started,const W::Nonce& nonce,std::uint32_t backend,bool disconnect,std::uint32_t encoding,std::uint32_t passes_on,std::uint64_t adapter_luid){
    T::Need(sizeof(void*)==4,"SDK client must be x86");PROCESS_MITIGATION_CHILD_PROCESS_POLICY policy{};policy.NoChildProcessCreation=1;T::Need(!!SetProcessMitigationPolicy(ProcessChildProcessPolicy,&policy,sizeof(policy)),"SDK client no-child policy");policy={};
    T::Need(!!GetProcessMitigationPolicy(GetCurrentProcess(),ProcessChildProcessPolicy,&policy,sizeof(policy))&&policy.NoChildProcessCreation&&!policy.AuditNoChildProcessCreation,"SDK client policy verification");
    L::Handle worker(OpenProcess(PROCESS_DUP_HANDLE|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,worker_pid));T::Need(!!worker.value&&L::Started(worker.value)==worker_started,"SDK worker creation identity");L::Sibling(worker_pid);
    auto device=L::Device(adapter_luid);T::Need(!adapter_luid||L::Luid(device->GetAdapterLuid())==adapter_luid,"requested SDK client adapter");W::Bind bind;W::Stamp(bind,W::Type::Bind,nonce);bind.producer=GetCurrentProcessId();bind.worker=worker_pid;bind.producer_started=L::Started(GetCurrentProcess());bind.worker_started=worker_started;bind.adapter=L::Luid(device->GetAdapterLuid());
    bind.width=640;bind.height=360;bind.output_width=960;bind.output_height=540;bind.color_encoding=encoding;bind.backend=backend;const UINT sw=bind.width,sh=bind.height,ow=bind.output_width,oh=bind.output_height;
    L::SharedFrames shared;shared.Create(device.Get(),bind);shared.Export(device.Get(),worker.value,bind);T::Need(W::Valid(bind,nonce),"SDK client bind validation");L::Send(bind);
    const auto bound=L::Receive<W::Status>(W::Type::Bound,nonce,10000,worker.value);L::CheckStatus(bound);const std::string provider(bound.provider.data(),strnlen_s(bound.provider.data(),bound.provider.size()));T::Need(!provider.empty(),"SDK provider missing");
    namespace X=On12Graphics::Remaster::Wire;X::ExtendPacket offer;X::StampPacket(offer,X::Extend,nonce);offer.fields=X::HasSun|X::HasAmbient|X::HasFog;L::Send(offer);
    const auto agreed=L::Receive<X::ExtendedPacket>(X::Extended,nonce,10000,worker.value);T::Need(X::Valid(agreed,offer,nonce)&&agreed.fields==offer.fields&&agreed.passes==On12Graphics::Remaster::Switches,"SDK frame contract answer");
    std::uint64_t controls=0,sdk_hash=1469598103934665603ull;X::ReportPacket report;
    const auto control=[&](std::uint32_t enabled){X::ControlPacket c;X::StampPacket(c,X::PassControl,nonce);c.sequence=++controls;c.enabled=enabled;L::Send(c);
        report=L::Receive<X::ReportPacket>(X::PassReport,nonce,10000,worker.value);T::Need(X::Valid(report,nonce)&&report.sequence==controls&&!report.result&&report.count==On12Graphics::Remaster::Timers,"SDK pass report");};
    if(passes_on)control(passes_on);
    const auto vs=T::Read(L"resolve-vs.bin"),prep=T::Read(L"prepare-ps.bin"),compose=T::Read(L"compose-ps.bin"),sv=T::Read(L"spatial-vs.bin"),sp=T::Read(L"spatial-ps.bin");ResolvePasses passes;T::HR(passes.Initialize(device.Get(),DXGI_FORMAT_B8G8R8A8_UNORM,vs.data(),vs.size(),prep.data(),prep.size(),compose.data(),compose.size()),"SDK client passes");
    On12Graphics::SpatialPass spatial;T::HR(spatial.Initialize(device.Get(),DXGI_FORMAT_B8G8R8A8_UNORM,sv.data(),sv.size(),sp.data(),sp.size()),"SDK client alpha reference");
    const DXGI_FORMAT source_formats[]{DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R32G32B32A32_FLOAT,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_B8G8R8A8_UNORM};const unsigned source_bytes[]{4,16,4,4};std::array<ComPtr<ID3D12Resource>,4> source;std::array<T::Transfer,4> uploads;
    for(unsigned r=0;r<4;++r){source[r]=Image(device.Get(),source_formats[r],sw,sh,false);uploads[r].Create(device.Get(),source[r]->GetDesc(),true,source_bytes[r]);}
    auto mask=Image(device.Get(),DXGI_FORMAT_R8_UNORM,sw,sh,true),output=Image(device.Get(),DXGI_FORMAT_B8G8R8A8_UNORM,ow,oh,true),reference=Image(device.Get(),DXGI_FORMAT_B8G8R8A8_UNORM,ow,oh,true);
    const std::array<ID3D12Resource*,7> render_targets{shared.textures[W::Depth].Get(),shared.textures[W::Motion].Get(),shared.textures[W::Reactive].Get(),mask.Get(),shared.textures[W::Color].Get(),output.Get(),reference.Get()};
    D3D12_DESCRIPTOR_HEAP_DESC rd{};rd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;rd.NumDescriptors=7;ComPtr<ID3D12DescriptorHeap> rtv;T::HR(device->CreateDescriptorHeap(&rd,IID_PPV_ARGS(&rtv)),"SDK client RTVs");std::array<D3D12_CPU_DESCRIPTOR_HANDLE,7> handles{};
    for(unsigned n=0;n<7;++n){handles[n]=rtv->GetCPUDescriptorHandleForHeapStart();handles[n].ptr+=static_cast<SIZE_T>(n)*device->GetDescriptorHandleIncrementSize(rd.Type);device->CreateRenderTargetView(render_targets[n],nullptr,handles[n]);}
    auto prepare_heap=Views(device.Get(),{source[0].Get(),source[1].Get(),source[2].Get(),source[3].Get()}),compose_heap=Views(device.Get(),{shared.textures[W::Output].Get(),source[3].Get(),mask.Get()}),current_heap=Views(device.Get(),{source[3].Get()});
    std::array<T::Transfer,4> readbacks;const std::array<ID3D12Resource*,4> observed{output.Get(),reference.Get(),shared.textures[W::Output].Get(),mask.Get()};const unsigned observed_bytes[]{4,4,8,1};for(unsigned n=0;n<4;++n)readbacks[n].Create(device.Get(),observed[n]->GetDesc(),false,observed_bytes[n]);
    T::Queue queue(device.Get());T::DrainGuard drain{queue};W::Timeline timeline;std::uint64_t alpha_pixels=0,current_pixels=0,known_pixels=0,changed_rgb=0;std::vector<unsigned char> previous_sdk;
    for(unsigned frame_number=1;frame_number<=4;++frame_number){W::Frame frame;W::Stamp(frame,W::Type::Frame,nonce);frame.sequence=frame.done_value=frame_number;frame.ready_value=frame_number*2-1;frame.epoch=frame_number==4?2:1;frame.flags=frame_number==1||frame_number==4?1u:0u;
        frame.camera=DepthFixture::Camera(.1,1000,false,false,0,0,0);frame.camera[0]=1.7f*sh/sw;frame.depth_scale=2000;frame.frame_ms=16.667f;frame.units_to_meters=1;const float jitter[4][2]{{0,-1.f/6},{-.25f,1.f/6},{.25f,-7.f/18},{-.375f,-1.f/18}};frame.jitter_x=jitter[frame_number-1][0];frame.jitter_y=jitter[frame_number-1][1];T::Need(timeline.Accept(frame,nonce),"SDK client frame timeline");
        DepthProjection projection;T::Need(BuildDepth(frame.camera,frame.depth_scale,sw,sh,projection),"SDK client camera");std::array<std::vector<unsigned char>,4> data;for(unsigned r=0;r<4;++r)data[r].resize(static_cast<size_t>(sw)*sh*source_bytes[r]);
        for(UINT y=0;y<sh;++y)for(UINT x=0;x<sw;++x){const size_t i=static_cast<size_t>(y)*sw+x;const float normalized=10.f/frame.depth_scale;std::memcpy(data[0].data()+i*4,&normalized,4);float motion[]{0,0,10,1};float reactive=0;
            if(y>=50&&y<80){if(x>=50&&x<80)reactive=1;if(x>=120&&x<150)motion[3]=0;if(x>=200&&x<230)motion[2]=motion[3]=0;}
            std::memcpy(data[1].data()+i*16,motion,16);std::memcpy(data[2].data()+i*4,&reactive,4);const bool bright=std::fmod(x+.5f-frame.jitter_x,7.f)<.45f||std::fmod(y+.5f-frame.jitter_y,11.f)<.45f;
            unsigned char color[4]{static_cast<unsigned char>(bright?255:64),static_cast<unsigned char>(bright?255:64),static_cast<unsigned char>(bright?255:64),static_cast<unsigned char>((x+13*y+frame_number)&255)};
            if(reactive||!motion[3]){color[0]=static_cast<unsigned char>(30*frame_number);color[1]=20;color[2]=230;}std::memcpy(data[3].data()+i*4,color,4);}
        queue.Begin();for(unsigned r=0;r<4;++r){uploads[r].Upload(data[r]);if(frame_number>1)T::Barrier(queue.list.Get(),source[r].Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);uploads[r].Copy(queue.list.Get(),source[r].Get(),true);T::Barrier(queue.list.Get(),source[r].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);}
        for(unsigned r=0;r<4;++r)T::Barrier(queue.list.Get(),shared.textures[r].Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_RENDER_TARGET);if(frame_number>1)T::Barrier(queue.list.Get(),mask.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        const std::array<D3D12_CPU_DESCRIPTOR_HANDLE,5> prepared{handles[0],handles[1],handles[2],handles[3],handles[4]};T::HR(passes.Prepare(queue.list.Get(),prepare_heap.Get(),prepared,projection.parameters),"SDK prepare shared inputs");
        for(unsigned r=0;r<4;++r)T::Barrier(queue.list.Get(),shared.textures[r].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COMMON);T::Barrier(queue.list.Get(),mask.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        queue.Execute();T::HR(queue.queue->Signal(shared.ready.Get(),frame.ready_value),"SDK source ready signal");
        // Frames 2 and 4 carry light constants: with and without must both work.
        if(frame_number%2==0){X::ExtrasPacket extras;X::StampPacket(extras,X::Extras,nonce);extras.sequence=frame.sequence;extras.epoch=frame.epoch;extras.fields=agreed.fields;extras.sun_direction={.6f,0,.8f,0};extras.sun_diffuse={1,1,1,1};L::Send(extras);}
        L::Send(frame);const auto complete=L::Receive<W::Status>(W::Type::Complete,nonce,10000,worker.value);L::CheckStatus(complete,frame.sequence,frame.epoch);T::Need(std::string(complete.provider.data())==provider,"SDK provider changed in context");
        queue.Begin();T::HR(queue.queue->Wait(shared.done.Get(),frame.done_value),"SDK source wait completion");T::Barrier(queue.list.Get(),shared.textures[W::Output].Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        if(frame_number>1){T::Barrier(queue.list.Get(),output.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);T::Barrier(queue.list.Get(),reference.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);}
        T::HR(passes.Compose(queue.list.Get(),compose_heap.Get(),handles[5],{sw,sh,ow,oh},0,frame.jitter_x,frame.jitter_y),"SDK native composition");T::HR(spatial.Record(queue.list.Get(),current_heap.Get(),current_heap->GetGPUDescriptorHandleForHeapStart(),handles[6],sw,sh,ow,oh,0,frame.jitter_x,frame.jitter_y),"SDK native alpha reference");
        for(unsigned n=0;n<4;++n){T::Barrier(queue.list.Get(),observed[n],n<2?D3D12_RESOURCE_STATE_RENDER_TARGET:D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_SOURCE);readbacks[n].Copy(queue.list.Get(),observed[n],false);}
        T::Barrier(queue.list.Get(),shared.textures[W::Output].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);T::Barrier(queue.list.Get(),mask.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);queue.Execute();queue.Drain();
        const auto composed=readbacks[0].Read(),current=readbacks[1].Read(),sdk=readbacks[2].Read(),current_mask=readbacks[3].Read();
        for(UINT y=0;y<oh;++y)for(UINT x=0;x<ow;++x){const size_t i=static_cast<size_t>(y)*ow+x;T::Need(composed[i*4+3]==current[i*4+3],"SDK cross-process native alpha mismatch");++alpha_pixels;// The worker's still view marks pixels it has blended itself with alpha 2 (ComposePS).
            const float fallback=Half(sdk,i*8+6)>=1.5f?0.f:Mask(current_mask,x,y,sw,sh,ow,oh,frame.jitter_x,frame.jitter_y);
            bool moved=false;for(unsigned c=0;c<3;++c){const float value=Half(sdk,i*8+c*2);T::Need(std::isfinite(value),"SDK shared output nonfinite");const int actual=composed[i*4+(2-c)];
                if(fallback>=1)T::Need(std::abs(actual-current[i*4+(2-c)])<=1,"SDK current-only RGB mismatch");else if(fallback==0){const int expected=static_cast<int>(std::lround((std::max)(0.f,(std::min)(1.f,value))*255));T::Need(std::abs(actual-expected)<=1,"SDK qualified RGB mismatch");}
                if(!previous_sdk.empty()&&std::memcmp(sdk.data()+i*8+c*2,previous_sdk.data()+i*8+c*2,2))moved=true;}
            if(moved)++changed_rgb;if(fallback>=1)++current_pixels;else if(fallback==0)++known_pixels;}
        for(const auto byte:sdk)sdk_hash=(sdk_hash^byte)*1099511628211ull;previous_sdk=sdk;T::Need(timeline.Commit(frame,nonce),"SDK client publication");}
    if(passes_on){control(passes_on);T::Need((report.ran&1)!=0,"SDK passes did not run");}
    if(!disconnect){W::Header stop;stop.size=sizeof(stop);stop.version=2;stop.type=W::Type::Stop;stop.nonce=nonce;L::Send(stop);L::CheckStatus(L::Receive<W::Status>(W::Type::Stopped,nonce,10000,worker.value),timeline.Sequence(),timeline.Epoch());}queue.Drain();spatial.Reset();T::Need(changed_rgb>100&&known_pixels>100&&current_pixels>100,"SDK cross-process image cases absent");
    std::ostringstream result;result<<"{\"passed\":true,\"producer_x86\":true,\"sdk_executed\":true,\"game_executed\":false,\"no_child_process_creation\":true,\"frames\":4,\"epochs\":2,\"alpha_pixels\":"<<alpha_pixels
        <<",\"current_pixels\":"<<current_pixels<<",\"known_pixels\":"<<known_pixels<<",\"changed_rgb_pixels\":"<<changed_rgb<<",\"checks\":"<<T::checks<<",\"selected\":\""<<provider<<"\",\"color_encoding\":"<<encoding<<",\"passes\":"<<passes_on<<",\"passes_ran\":"<<report.ran<<",\"passes_ms\":"<<report.milliseconds[0]<<",\"sdk_output_fnv1a\":\""<<std::hex<<sdk_hash<<std::dec<<"\",\"native_alpha_exact\":true,\"closed_without_stop\":"<<(disconnect?"true":"false")<<"}\n";
    L::Report(L"producer-result.private.json",result.str());return 0;
}
}
int wmain(int argc,wchar_t** argv){try{if(argc<6||wcscmp(argv[1],L"--producer"))return 2;bool disconnect=false,encoding_seen=false;std::uint64_t encoding=1,passes=0,adapter=0;
    for(int n=6;n<argc;++n){if(!wcscmp(argv[n],L"--disconnect")&&!disconnect)disconnect=true;
        else if(!wcscmp(argv[n],L"--adapter-luid")&&!adapter&&n+1<argc){adapter=T::Number(argv[++n]);T::Need(adapter!=0,"SDK client adapter LUID");}
        else if(!wcscmp(argv[n],L"--passes")&&!passes&&n+1<argc){passes=T::Number(argv[++n]);T::Need(passes&&passes<=On12Graphics::Remaster::AllSwitches,"SDK client passes");}
        else if(!wcscmp(argv[n],L"--color-encoding")&&!encoding_seen&&n+1<argc){encoding_seen=true;encoding=T::Number(argv[++n]);}else return 2;}
    const auto pid=T::Number(argv[2]),backend=T::Number(argv[5]);T::Need(pid<=UINT32_MAX&&backend>=W::FsrAutomatic&&backend<=W::Fsr23&&encoding>=1&&encoding<=3,"SDK client process/mode/color arguments");return Run(static_cast<DWORD>(pid),T::Number(argv[3]),L::Nonce(argv[4]),static_cast<std::uint32_t>(backend),disconnect,static_cast<std::uint32_t>(encoding),static_cast<std::uint32_t>(passes),adapter);
}catch(const std::exception& error){std::fprintf(stderr,"SDK client fixture: %s (win32=%lu)\n",error.what(),GetLastError());return 20;}}
