#include "on12_reconstruction_transport_gpu.h"
using namespace ReconstructionTransportGpu;
namespace {
using Resources=std::array<ComPtr<ID3D12Resource>,Wire::ResourceCount>;
std::uint64_t Duplicate(ID3D12Device* device,ID3D12DeviceChild* object,HANDLE peer){Handle shared;HR(device->CreateSharedHandle(object,nullptr,GENERIC_ALL,nullptr,&shared.value),"share GPU object");
    HANDLE remote=nullptr;Need(!!DuplicateHandle(GetCurrentProcess(),shared.value,peer,&remote,0,FALSE,DUPLICATE_SAME_ACCESS),"duplicate GPU object to worker");
    const auto value=static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(remote));Need(Wire::Handle(value),"wire handle range");return value;}
template<class T> ComPtr<T> Open(ID3D12Device* device,std::uint64_t value){Need(Wire::Handle(value),"import handle range");Handle handle(reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(value)));ComPtr<T> object;HR(device->OpenSharedHandle(handle.value,IID_PPV_ARGS(&object)),"open shared GPU object");return object;}
std::array<std::vector<unsigned char>,4> Inputs(UINT width,UINT height,const Wire::Frame& frame,const DepthParameters& p){
    std::array<std::vector<unsigned char>,4> result;for(unsigned r=0;r<4;++r)result[r].resize(static_cast<std::size_t>(width)*height*PixelBytes(r));
    const unsigned short half[]{0,0x3400,0x3800,0x3a00,0x3c00};
    for(UINT y=0;y<height;++y)for(UINT x=0;x<width;++x){const auto i=static_cast<std::size_t>(y)*width+x;unsigned short color[4]{};
        for(unsigned c=0;c<3;++c)color[c]=half[(x+3*y+static_cast<unsigned>(frame.sequence)+c)%5];color[3]=0x3c00;std::memcpy(result[0].data()+i*8,color,8);
        const float depth=static_cast<float>((-static_cast<double>(p.b)/p.a)*(2+(x+y+frame.sequence)%20)/p.scale);std::memcpy(result[1].data()+i*4,&depth,4);
        const float motion[]{static_cast<float>((x+frame.sequence)%3)-1,static_cast<float>((y+frame.sequence)%3)-1,10.f,x%11?1.f:0.f};std::memcpy(result[2].data()+i*16,motion,16);
        const float reactive=(x+y+frame.sequence)%7?0.f:1.f;std::memcpy(result[3].data()+i*4,&reactive,4);}
    const float invalid[]{0,1,-1,(std::numeric_limits<float>::quiet_NaN)()};std::memcpy(result[1].data(),invalid,sizeof(invalid));return result;
}
int Producer(DWORD worker_pid,std::uint64_t expected_started,const Wire::Nonce& nonce){
    Need(sizeof(void*)==4,"producer must be x86");PROCESS_MITIGATION_CHILD_PROCESS_POLICY policy{};policy.NoChildProcessCreation=1;
    Need(!!SetProcessMitigationPolicy(ProcessChildProcessPolicy,&policy,sizeof(policy)),"producer no-child policy");policy={};
    Need(!!GetProcessMitigationPolicy(GetCurrentProcess(),ProcessChildProcessPolicy,&policy,sizeof(policy))&&policy.NoChildProcessCreation&&!policy.AuditNoChildProcessCreation,"producer child policy verification");
    Handle worker(OpenProcess(PROCESS_DUP_HANDLE|PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,worker_pid));Need(!!worker.value,"open owned sibling worker");Sibling(worker_pid);
    Need(Started(worker.value)==expected_started&&WaitForSingleObject(worker.value,0)==WAIT_TIMEOUT,"worker creation identity changed");
    auto device=Device();Queue gpu(device.Get());Wire::Bind bind;Wire::Stamp(bind,Wire::Type::Bind,nonce);bind.producer=GetCurrentProcessId();bind.worker=worker_pid;
    bind.producer_started=Started(GetCurrentProcess());bind.worker_started=expected_started;bind.adapter=Luid(device->GetAdapterLuid());bind.width=bind.height=64;
    Resources resources;for(std::size_t r=0;r<resources.size();++r){const auto heap=Heap(D3D12_HEAP_TYPE_DEFAULT);const auto desc=Texture(r,bind.width,bind.height);
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_SHARED,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&resources[r])),"shared frame resource");bind.resources[r]=Duplicate(device.Get(),resources[r].Get(),worker.value);}
    ComPtr<ID3D12Fence> ready,done;HR(device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&ready)),"ready fence");HR(device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&done)),"done fence");
    bind.ready_fence=Duplicate(device.Get(),ready.Get(),worker.value);bind.done_fence=Duplicate(device.Get(),done.Get(),worker.value);Need(Wire::Valid(bind,nonce),"local bind validation");
    Send(bind);CheckStatus(Receive<Wire::Status>(Wire::Type::Bound,nonce,worker.value));
    std::array<Transfer,4> uploads;for(unsigned r=0;r<4;++r)uploads[r].Create(device.Get(),resources[r]->GetDesc(),true,PixelBytes(r));
    std::array<Transfer,3> readbacks;for(unsigned n=0;n<3;++n)readbacks[n].Create(device.Get(),resources[Wire::Output+n]->GetDesc(),false,PixelBytes(Wire::Output+n));
    DrainGuard drain{gpu};
    Wire::Timeline timeline;std::vector<std::array<std::uint64_t,4>> hashes;double maximum_depth_error=0;
    for(std::uint64_t sequence=1;sequence<=4;++sequence){Wire::Frame frame;Wire::Stamp(frame,Wire::Type::Frame,nonce);frame.sequence=frame.done_value=sequence;frame.ready_value=sequence*2-1;
        frame.epoch=sequence<3?1:2;frame.flags=sequence==1||sequence==3?1u:0u;
        frame.camera=DepthFixture::Camera(sequence<3?100:.5,sequence<3?1000000:5000,false,false,.6,.003,sequence<3?3000:15);frame.depth_scale=sequence<3?2000000.f:10000.f;
        Need(timeline.Accept(frame,nonce),"producer frame continuity");DepthProjection projection;Need(BuildDepth(frame.camera,frame.depth_scale,bind.width,bind.height,projection),"producer depth projection");
        const auto data=Inputs(bind.width,bind.height,frame,projection.parameters);std::array<std::uint64_t,4> row{};gpu.Begin();
        for(unsigned r=0;r<4;++r){uploads[r].Upload(data[r]);row[r]=Hash(data[r]);Barrier(gpu.list.Get(),resources[r].Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
            uploads[r].Copy(gpu.list.Get(),resources[r].Get(),true);Barrier(gpu.list.Get(),resources[r].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COMMON);}
        gpu.Execute();HR(gpu.queue->Signal(ready.Get(),frame.ready_value),"publish producer inputs");Send(frame);CheckStatus(Receive<Wire::Status>(Wire::Type::Complete,nonce,worker.value),sequence,frame.epoch);
        gpu.Begin();HR(gpu.queue->Wait(done.Get(),frame.done_value),"wait worker output");
        for(unsigned n=0;n<3;++n){const auto r=Wire::Output+n;Barrier(gpu.list.Get(),resources[r].Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);readbacks[n].Copy(gpu.list.Get(),resources[r].Get(),false);
            Barrier(gpu.list.Get(),resources[r].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);}
        gpu.Execute();gpu.Drain();Need(readbacks[0].Read()==data[0],"cross-process output color mismatch");const auto depth=readbacks[1].Read(),valid=readbacks[2].Read();
        for(std::size_t i=0;i<static_cast<std::size_t>(bind.width)*bind.height;++i){float normalized=0,actual=0,expected=0;std::memcpy(&normalized,data[1].data()+i*4,4);std::memcpy(&actual,depth.data()+i*4,4);
            const bool eligible=DeviceDepth(normalized,projection.parameters,expected);Need(valid[i]==(eligible?255:0),"cross-process depth validity mismatch");
            Need(std::isfinite(actual),"cross-process nonfinite depth");const auto error=std::fabs(static_cast<double>(actual)-expected);maximum_depth_error=(std::max)(maximum_depth_error,error);Need(error<2e-5,"cross-process depth mismatch");}
        Need(timeline.Commit(frame,nonce),"producer timeline commit");hashes.push_back(row);}
    SendHeader(Wire::Type::Stop,nonce);CheckStatus(Receive<Wire::Status>(Wire::Type::Stopped,nonce,worker.value),timeline.Sequence(),timeline.Epoch());gpu.Drain();
    std::ostringstream report;report<<"{\"passed\":true,\"producer_x86\":true,\"no_child_process_creation\":true,\"frames\":4,\"epochs\":2,\"checks\":"<<checks
        <<",\"maximum_depth_error\":"<<maximum_depth_error<<",\"input_hashes\":"<<HashRows(hashes)<<",\"sdk_executed\":false,\"game_executed\":false}\n";
    Report(L"producer-result.private.json",report.str());return 0;
}
int Worker(const Wire::Nonce& nonce){
    Need(sizeof(void*)==8,"worker must be x64");const auto bind=Receive<Wire::Bind>(Wire::Type::Bind,nonce);Need(Wire::Valid(bind,nonce)&&bind.worker==GetCurrentProcessId()&&bind.worker_started==Started(GetCurrentProcess()),"worker bind identity");Sibling(bind.producer);
    Handle producer(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,bind.producer));Need(!!producer.value&&Started(producer.value)==bind.producer_started,"producer creation identity");
    auto device=Device(bind.adapter);Need(Luid(device->GetAdapterLuid())==bind.adapter,"adapter LUID mismatch");Queue gpu(device.Get());Resources resources;
    for(std::size_t r=0;r<resources.size();++r){resources[r]=Open<ID3D12Resource>(device.Get(),bind.resources[r]);CheckTexture(resources[r].Get(),r,bind.width,bind.height);}
    auto ready=Open<ID3D12Fence>(device.Get(),bind.ready_fence),done=Open<ID3D12Fence>(device.Get(),bind.done_fence);
    const auto vs=Read(L"depth-vs.bin"),ps=Read(L"depth-ps.bin");On12Graphics::Reconstruction::DepthPass pass;HR(pass.Initialize(device.Get(),vs.data(),vs.size(),ps.data(),ps.size()),"worker depth pass");
    D3D12_DESCRIPTOR_HEAP_DESC sd{};sd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;sd.NumDescriptors=1;sd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;ComPtr<ID3D12DescriptorHeap> srv;HR(device->CreateDescriptorHeap(&sd,IID_PPV_ARGS(&srv)),"worker depth SRV heap");
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};view.Format=DXGI_FORMAT_R32_FLOAT;view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;view.Texture2D.MipLevels=1;
    device->CreateShaderResourceView(resources[Wire::NormalizedDepth].Get(),&view,srv->GetCPUDescriptorHandleForHeapStart());
    D3D12_DESCRIPTOR_HEAP_DESC rd{};rd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;rd.NumDescriptors=2;ComPtr<ID3D12DescriptorHeap> rtv;HR(device->CreateDescriptorHeap(&rd,IID_PPV_ARGS(&rtv)),"worker depth RTV heap");
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE,2> targets{};for(unsigned n=0;n<2;++n){targets[n]=rtv->GetCPUDescriptorHandleForHeapStart();targets[n].ptr+=static_cast<SIZE_T>(n)*device->GetDescriptorHandleIncrementSize(rd.Type);device->CreateRenderTargetView(resources[Wire::DeviceDepth+n].Get(),nullptr,targets[n]);}
    std::array<Transfer,4> readbacks;for(unsigned r=0;r<4;++r)readbacks[r].Create(device.Get(),resources[r]->GetDesc(),false,PixelBytes(r));
    DrainGuard drain{gpu};
    Wire::Timeline timeline;std::vector<std::array<std::uint64_t,4>> hashes;unsigned resets=0;Status(Wire::Type::Bound,nonce);
    for(;;){Wire::Header header;ReadBytes(&header,sizeof(header),producer.value);
        if(Wire::Valid(header,Wire::Type::Stop,sizeof(header),nonce))break;
        Need(Wire::Valid(header,Wire::Type::Frame,sizeof(Wire::Frame),nonce),"worker frame header");Wire::Frame frame;frame.header=header;
        ReadBytes(reinterpret_cast<unsigned char*>(&frame)+sizeof(header),sizeof(frame)-sizeof(header),producer.value);Need(timeline.Accept(frame,nonce),"worker frame continuity");
        DepthProjection projection;Need(BuildDepth(frame.camera,frame.depth_scale,bind.width,bind.height,projection),"worker depth projection");gpu.Begin();HR(gpu.queue->Wait(ready.Get(),frame.ready_value),"wait producer inputs");
        Barrier(gpu.list.Get(),resources[Wire::Color].Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);Barrier(gpu.list.Get(),resources[Wire::Output].Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
        gpu.list->CopyResource(resources[Wire::Output].Get(),resources[Wire::Color].Get());Barrier(gpu.list.Get(),resources[Wire::Output].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COMMON);
        Barrier(gpu.list.Get(),resources[Wire::NormalizedDepth].Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        for(unsigned n=0;n<2;++n)Barrier(gpu.list.Get(),resources[Wire::DeviceDepth+n].Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_RENDER_TARGET);
        HR(pass.Record(gpu.list.Get(),srv.Get(),targets,projection.parameters),"worker depth record");
        for(unsigned n=0;n<2;++n)Barrier(gpu.list.Get(),resources[Wire::DeviceDepth+n].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COMMON);
        for(unsigned r=0;r<4;++r){if(r)Barrier(gpu.list.Get(),resources[r].Get(),r==Wire::NormalizedDepth?D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE:D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);
            readbacks[r].Copy(gpu.list.Get(),resources[r].Get(),false);Barrier(gpu.list.Get(),resources[r].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);}
        gpu.Execute();HR(gpu.queue->Signal(done.Get(),frame.done_value),"publish worker outputs");Need(timeline.Commit(frame,nonce),"worker timeline commit");gpu.Drain();
        std::array<std::uint64_t,4> row{};for(unsigned r=0;r<4;++r)row[r]=Hash(readbacks[r].Read());hashes.push_back(row);if(frame.flags)++resets;Status(Wire::Type::Complete,nonce,frame.sequence,frame.epoch);}
    gpu.Drain();Queue::Wait(done.Get(),timeline.Sequence());Status(Wire::Type::Stopped,nonce,timeline.Sequence(),timeline.Epoch());
    std::ostringstream report;report<<"{\"passed\":true,\"worker_x64\":true,\"frames\":"<<timeline.Sequence()<<",\"epochs\":"<<timeline.Epoch()<<",\"resets\":"<<resets
        <<",\"resources\":"<<Wire::ResourceCount<<",\"checks\":"<<checks<<",\"input_hashes\":"<<HashRows(hashes)<<",\"sdk_executed\":false,\"game_executed\":false}\n";
    Report(L"worker-result.private.json",report.str());return 0;
}
}
int wmain(int argc,wchar_t** argv){try{
    if(argc==3&&!wcscmp(argv[1],L"--worker"))return Worker(Nonce(argv[2]));
    if(argc==5&&!wcscmp(argv[1],L"--producer")){const auto pid=Number(argv[2]);Need(pid<=UINT32_MAX,"worker PID range");return Producer(static_cast<DWORD>(pid),Number(argv[3]),Nonce(argv[4]));}
    return 2;
}catch(const std::exception& error){std::fprintf(stderr,"reconstruction transport: %s (win32=%lu)\n",error.what(),GetLastError());return 20;}}
