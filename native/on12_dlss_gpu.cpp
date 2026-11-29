#include "on12_dlss_backend.h"
#include "on12_reconstruction_transport_gpu.h"
#include <iomanip>
using namespace ReconstructionTransportGpu;
using namespace On12Graphics::Reconstruction;
namespace {
float Half(unsigned short value){const unsigned e=(value>>10)&31,m=value&1023;const float result=e==0?std::ldexp(static_cast<float>(m),-24):e==31?(m?NAN:INFINITY):std::ldexp(1.f+static_cast<float>(m)/1024,static_cast<int>(e)-15);return value&0x8000?-result:result;}
struct Guard{Queue& queue;DlssBackend& backend;~Guard(){try{queue.Drain();backend.Shutdown();}catch(...){backend.Abort();}}};
int Run(std::uint64_t adapter_luid=0,bool require_inference=false){
    constexpr UINT width=640,height=360;wchar_t directory[32768]{};const auto length=GetCurrentDirectoryW(32768,directory);Need(length&&length<32768,"DLSS fixture directory");const std::wstring cache=std::wstring(directory)+L"\\cache";Need(CreateDirectoryW(cache.c_str(),nullptr)!=FALSE,"fresh DLSS cache");
    auto device=Device(adapter_luid);Need(!adapter_luid||Luid(device->GetAdapterLuid())==adapter_luid,"requested DLSS adapter identity");
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter1> adapter;HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"DLSS adapter factory");HR(factory->EnumAdapterByLuid(device->GetAdapterLuid(),IID_PPV_ARGS(&adapter)),"DLSS fixture adapter");DXGI_ADAPTER_DESC1 adapter_desc{};HR(adapter->GetDesc1(&adapter_desc),"DLSS adapter metadata");Need(!(adapter_desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE),"hardware adapter required for DLSS evidence");
    std::ostringstream identity;identity<<",\"adapter_luid\":"<<Luid(device->GetAdapterLuid())<<",\"vendor_id\":"<<adapter_desc.VendorId<<",\"device_id\":"<<adapter_desc.DeviceId<<",\"software\":false";
    Queue queue(device.Get());BackendConfig config;config.render_width=width;config.render_height=height;config.output_width=960;config.output_height=540;config.color=ColorEncoding::Linear;
    DlssBackend backend;const auto initialized=backend.Initialize(device.Get(),directory,cache,config);const auto queried=backend.Info();
    std::fprintf(stderr,"DLSS init=%08lx requirements=%08x support=%08x NGX=%08x\n",initialized,queried.requirements_result,queried.support,queried.init_result);
    if(initialized!=S_OK){Need(!queried.retire_required&&backend.Shutdown()==S_OK,"unsupported DLSS did not shut down safely");std::ostringstream out;out<<"{\"passed\":true,\"availability_probe\":true,\"available\":false,\"sdk_executed\":true,\"inference_executed\":false,\"game_executed\":false,\"synthetic_only\":true,\"initialize_hr\":"<<static_cast<long>(initialized)<<",\"requirements_result\":"<<queried.requirements_result<<",\"support\":"<<queried.support<<",\"init_result\":"<<queried.init_result<<",\"frames\":0,\"shutdown_passed\":true"<<identity.str()<<"}\n";
        Report(L"dlss-result.private.json",out.str());std::fputs(out.str().c_str(),stdout);return require_inference?3:0;}
    std::array<ComPtr<ID3D12Resource>,5> resources;std::array<Transfer,4> uploads;Transfer readback;
    const DXGI_FORMAT formats[]{DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R16G16_FLOAT,DXGI_FORMAT_R8_UNORM,DXGI_FORMAT_R16G16B16A16_FLOAT};const unsigned pixel_bytes[]{8,4,4,1,8};
    constexpr auto readable=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    for(unsigned n=0;n<5;++n){auto desc=Texture(n==4?Wire::Output:Wire::Color,n==4?config.output_width:width,n==4?config.output_height:height);desc.Format=formats[n];desc.Flags=n==4?D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS:D3D12_RESOURCE_FLAG_NONE;const auto heap=Heap(D3D12_HEAP_TYPE_DEFAULT);
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,n==4?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&resources[n])),"DLSS fixture resource");if(n<4)uploads[n].Create(device.Get(),desc,true,pixel_bytes[n]);else readback.Create(device.Get(),desc,false,pixel_bytes[n]);}
    Guard guard{queue,backend};BackendFrame frame;frame.color=resources[0].Get();frame.depth=resources[1].Get();frame.motion=resources[2].Get();frame.reactive=resources[3].Get();frame.output=resources[4].Get();
    const auto camera=DepthFixture::Camera(.1,1000,false,false,0,0,0);Need(BuildDepth(camera,2000,width,height,frame.projection)&&ProjectionFovY(camera,frame.fov_y),"DLSS fixture camera");frame.frame_ms=16.667f;frame.view_units_to_meters=1;
    unsigned changed=0;float minimum=1e30f,maximum=-1e30f;std::vector<unsigned char> previous;
    for(unsigned sequence=1;sequence<=4;++sequence){frame.sequence=sequence;frame.epoch=sequence<4?1:2;frame.reset=sequence==1||sequence==4;const float jitter[4][2]{{0,-1.f/6},{-.25f,1.f/6},{.25f,-7.f/18},{-.375f,-1.f/18}};frame.jitter_x=jitter[sequence-1][0];frame.jitter_y=jitter[sequence-1][1];
        std::array<std::vector<unsigned char>,4> input;for(unsigned n=0;n<4;++n)input[n].resize(static_cast<size_t>(width)*height*pixel_bytes[n]);const float z=frame.projection.parameters.a+frame.projection.parameters.b/10;
        for(unsigned y=0;y<height;++y)for(unsigned x=0;x<width;++x){const auto i=y*width+x;const bool light=std::fmod(x+.5f-frame.jitter_x,7.f)<.45f||std::fmod(y+.5f-frame.jitter_y,11.f)<.45f;const unsigned short c=light?0x3c00:0x3400,color[]{c,c,c,0x3c00};std::memcpy(input[0].data()+i*8,color,8);std::memcpy(input[1].data()+i*4,&z,4);}
        queue.Begin();for(unsigned n=0;n<4;++n){uploads[n].Upload(input[n]);Barrier(queue.list.Get(),resources[n].Get(),sequence==1?D3D12_RESOURCE_STATE_COMMON:readable,D3D12_RESOURCE_STATE_COPY_DEST);uploads[n].Copy(queue.list.Get(),resources[n].Get(),true);Barrier(queue.list.Get(),resources[n].Get(),D3D12_RESOURCE_STATE_COPY_DEST,readable);}
        auto bad=frame;bad.frame_ms=0;Need(backend.Record(queue.list.Get(),bad)==E_INVALIDARG,"invalid DLSS frame accepted");HR(backend.Record(queue.list.Get(),frame),"official DLSS dispatch");Need(backend.Record(queue.list.Get(),frame)==E_INVALIDARG,"DLSS pending frame replay accepted");
        Barrier(queue.list.Get(),resources[4].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);readback.Copy(queue.list.Get(),resources[4].Get(),false);Barrier(queue.list.Get(),resources[4].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        queue.Execute();HR(backend.Commit(queue.local.Get(),queue.serial),"DLSS fixture publication");queue.Drain();const auto output=readback.Read();
        for(size_t n=0;n<output.size()/2;++n){unsigned short bits=0;std::memcpy(&bits,output.data()+n*2,2);const auto value=Half(bits);Need(std::isfinite(value),"nonfinite DLSS output");if(n%4<3){minimum=(std::min)(minimum,value);maximum=(std::max)(maximum,value);}}
        if(!previous.empty())for(size_t n=0;n<output.size();n+=8)if(std::memcmp(output.data()+n,previous.data()+n,6))++changed;previous=output;}
    Need(changed>100&&maximum-minimum>.1f,"DLSS output did not respond to source frames");queue.Drain();HR(backend.Shutdown(),"DLSS normal shutdown");const auto& info=backend.Info();std::ostringstream out;out<<std::setprecision(9)<<"{\"passed\":true,\"availability_probe\":true,\"available\":true,\"sdk_executed\":true,\"inference_executed\":true,\"game_executed\":false,\"synthetic_only\":true,\"frames\":"<<info.committed<<",\"recorded\":"<<info.recorded<<",\"changed_rgb_pixels\":"<<changed<<",\"minimum\":"<<minimum<<",\"maximum\":"<<maximum<<",\"checks\":"<<checks<<",\"shutdown_passed\":true"<<identity.str()<<"}\n";
    Report(L"dlss-result.private.json",out.str());std::fputs(out.str().c_str(),stdout);return 0;
}
}
int wmain(int argc,wchar_t** argv){try{if(argc<2||wcscmp(argv[1],L"--gpu"))return 2;std::uint64_t luid=0;bool require_inference=false;
    for(int n=2;n<argc;++n){if(!wcscmp(argv[n],L"--require-inference")&&!require_inference)require_inference=true;
        else if(!wcscmp(argv[n],L"--adapter-luid")&&!luid&&n+1<argc){const auto* text=argv[++n];luid=Number(text);Need(std::to_wstring(luid)==text,"canonical DLSS adapter LUID");}
        else return 2;}return Run(luid,require_inference);
}catch(const std::exception& error){std::fprintf(stderr,"DLSS fixture: %s (win32=%lu)\n",error.what(),GetLastError());return 20;}}
