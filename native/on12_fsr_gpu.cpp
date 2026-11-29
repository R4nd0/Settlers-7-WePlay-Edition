#include "on12_fsr_backend.h"
#include "on12_reconstruction_transport_gpu.h"
#include <iomanip>
using namespace ReconstructionTransportGpu;
using On12Graphics::Reconstruction::BackendConfig;using On12Graphics::Reconstruction::BackendFrame;
using On12Graphics::Reconstruction::ColorEncoding;using On12Graphics::Reconstruction::FsrBackend;using On12Graphics::Reconstruction::FsrSelection;
namespace {
float Half(unsigned short value){const unsigned e=(value>>10)&31,m=value&1023;const float result=e==0?std::ldexp(static_cast<float>(m),-24):e==31?(m?NAN:INFINITY):std::ldexp(1.f+static_cast<float>(m)/1024,static_cast<int>(e)-15);return value&0x8000?-result:result;}
struct BackendGuard {Queue& gpu;FsrBackend& backend;~BackendGuard(){try{gpu.Drain();backend.Shutdown();}catch(...){backend.Abort();}}};
std::string Quote(const std::string& text){std::string out="\"";for(char c:text){if(c=='"'||c=='\\')out+='\\';if(static_cast<unsigned char>(c)>=32)out+=c;}return out+'"';}
int Run(const wchar_t* selection,UINT width,UINT height){
    const FsrSelection mode=!wcscmp(selection,L"auto")?FsrSelection::Automatic:!wcscmp(selection,L"fsr31")?FsrSelection::Analytic31:FsrSelection::MachineLearning41;
    Need(!wcscmp(selection,L"auto")||!wcscmp(selection,L"fsr31")||!wcscmp(selection,L"fsr41"),"FSR selection argument");
    wchar_t current[32768]{};const auto length=GetCurrentDirectoryW(32768,current);Need(length&&length<32768,"fixture directory");const std::wstring loader=std::wstring(current)+L"\\amd_fidelityfx_loader_dx12.dll";
    Need(width>=64&&height>=64&&width<=1920&&height<=1080&&width%2==0&&height%2==0,"fixture extents");
    auto device=Device();Queue gpu(device.Get());FsrBackend backend;BackendConfig config;config.render_width=width;config.render_height=height;config.output_width=width*3/2;config.output_height=height*3/2;config.color=ColorEncoding::Linear;config.debug=true;
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter1> adapter;HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"adapter factory");HR(factory->EnumAdapterByLuid(device->GetAdapterLuid(),IID_PPV_ARGS(&adapter)),"fixture adapter");DXGI_ADAPTER_DESC1 adapter_desc{};HR(adapter->GetDesc1(&adapter_desc),"adapter metadata");
    std::fprintf(stderr,"FSR GPU vendor=%04x device=%04x\n",adapter_desc.VendorId,adapter_desc.DeviceId);
    const auto init=backend.Initialize(device.Get(),loader,config,mode);
    std::fprintf(stderr,"FSR initialize hr=%08lx SDK=%u selected=%s\n",init,backend.Info().sdk_result,backend.Info().selected.c_str());
    for(const auto& name:backend.Info().available)std::fprintf(stderr,"FSR available: %s\n",name.c_str());HR(init,"official FSR context creation");
    std::fprintf(stderr,"FSR requirements result=%u required=%llx optional=%llx\n",backend.Info().requirements_result,backend.Info().required_resources,backend.Info().optional_resources);
    std::array<ComPtr<ID3D12Resource>,5> resources;std::array<Transfer,4> uploads;Transfer readback;
    const DXGI_FORMAT formats[]{DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R16G16_FLOAT,DXGI_FORMAT_R8_UNORM,DXGI_FORMAT_R16G16B16A16_FLOAT};
    const unsigned pixel_bytes[]{8,4,4,1,8};
    constexpr auto readable=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    for(unsigned n=0;n<5;++n){auto desc=Texture(n==4?Wire::Output:Wire::Color,n==4?config.output_width:width,n==4?config.output_height:height);desc.Format=formats[n];desc.Flags=n==4?D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS:D3D12_RESOURCE_FLAG_NONE;
        const auto heap=Heap(D3D12_HEAP_TYPE_DEFAULT);HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,n==4?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&resources[n])),"FSR resource");
        if(n<4)uploads[n].Create(device.Get(),desc,true,pixel_bytes[n]);else readback.Create(device.Get(),desc,false,pixel_bytes[n]);}
    BackendGuard guard{gpu,backend};BackendFrame frame;frame.color=resources[0].Get();frame.depth=resources[1].Get();frame.motion=resources[2].Get();frame.reactive=resources[3].Get();frame.output=resources[4].Get();
    const auto camera=DepthFixture::Camera(.1,1000,false,false,0,0,0);Need(BuildDepth(camera,2000,width,height,frame.projection)&&On12Graphics::Reconstruction::ProjectionFovY(camera,frame.fov_y),"FSR camera");
    frame.frame_ms=16.667f;frame.view_units_to_meters=1;unsigned changed=0,changed_rgb=0;std::vector<unsigned char> previous;float minimum=1e30f,maximum=-1e30f,alpha_minimum=1e30f,alpha_maximum=-1e30f;
    for(unsigned sequence=1;sequence<=4;++sequence){frame.sequence=sequence;frame.epoch=sequence<4?1:2;frame.reset=sequence==1||sequence==4;
        const float jitter[4][2]{{0,-1.f/6},{-.25f,1.f/6},{.25f,-7.f/18},{-.375f,-1.f/18}};frame.jitter_x=jitter[sequence-1][0];frame.jitter_y=jitter[sequence-1][1];
        std::array<std::vector<unsigned char>,4> input;for(unsigned n=0;n<4;++n)input[n].resize(static_cast<size_t>(width)*height*pixel_bytes[n]);
        const float z=frame.projection.parameters.a+frame.projection.parameters.b/10;
        for(unsigned y=0;y<height;++y)for(unsigned x=0;x<width;++x){const auto i=y*width+x;const float sx=x+.5f-frame.jitter_x,sy=y+.5f-frame.jitter_y;
            const bool light=std::fmod(sx,7.f)<.45f||std::fmod(sy,11.f)<.45f;const unsigned short c=light?0x3c00:0x3400,color[]{c,c,c,0x3c00};std::memcpy(input[0].data()+i*8,color,8);std::memcpy(input[1].data()+i*4,&z,4);}
        gpu.Begin();for(unsigned n=0;n<4;++n){uploads[n].Upload(input[n]);Barrier(gpu.list.Get(),resources[n].Get(),sequence==1?D3D12_RESOURCE_STATE_COMMON:readable,D3D12_RESOURCE_STATE_COPY_DEST);uploads[n].Copy(gpu.list.Get(),resources[n].Get(),true);Barrier(gpu.list.Get(),resources[n].Get(),D3D12_RESOURCE_STATE_COPY_DEST,readable);}
        auto bad=frame;bad.frame_ms=0;Need(backend.Record(gpu.list.Get(),bad)==E_INVALIDARG,"invalid FSR frame was accepted");
        HR(backend.Record(gpu.list.Get(),frame),"official FSR dispatch");Need(backend.Record(gpu.list.Get(),frame)==E_INVALIDARG,"pending FSR frame replay accepted");
        Barrier(gpu.list.Get(),resources[4].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);readback.Copy(gpu.list.Get(),resources[4].Get(),false);Barrier(gpu.list.Get(),resources[4].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        gpu.Execute();HR(backend.Commit(gpu.local.Get(),gpu.serial),"FSR publication");gpu.Drain();const auto output=readback.Read();
        for(size_t i=0;i<output.size()/2;++i){unsigned short bits=0;std::memcpy(&bits,output.data()+i*2,2);const float value=Half(bits);Need(std::isfinite(value),"nonfinite FSR output");
            if(i%4<3){minimum=(std::min)(minimum,value);maximum=(std::max)(maximum,value);}else{alpha_minimum=(std::min)(alpha_minimum,value);alpha_maximum=(std::max)(alpha_maximum,value);}}
        if(!previous.empty()){for(size_t n=0;n<output.size();++n)if(output[n]!=previous[n])++changed;
            for(size_t n=0;n<output.size();n+=8)if(std::memcmp(output.data()+n,previous.data()+n,6))++changed_rgb;}previous=output;
        std::fprintf(stderr,"FSR frame=%u input_hash=%llu output_hash=%llu changed=%u min=%.9g max=%.9g\n",sequence,Hash(input[0]),Hash(output),changed,minimum,maximum);}
    Need(changed_rgb>100&&maximum-minimum>.1f,"FSR RGB output did not respond to source frames");gpu.Drain();HR(backend.Shutdown(),"FSR context shutdown");
    const auto& info=backend.Info();std::ostringstream out;out<<std::setprecision(9)<<"{\"passed\":true,\"sdk_executed\":true,\"game_executed\":false,\"synthetic_only\":true,\"frames\":"<<info.committed
        <<",\"recorded\":"<<info.recorded<<",\"render_size\":["<<width<<","<<height<<"],\"output_size\":["<<config.output_width<<","<<config.output_height<<"],\"selected\":"<<Quote(info.selected)<<",\"available\":[";
    for(size_t n=0;n<info.available.size();++n)out<<(n?",":"")<<Quote(info.available[n]);out<<"],\"checks\":"<<checks<<",\"changed_bytes\":"<<changed<<",\"changed_rgb_pixels\":"<<changed_rgb<<",\"minimum\":"<<minimum<<",\"maximum\":"<<maximum
        <<",\"alpha_minimum\":"<<alpha_minimum<<",\"alpha_maximum\":"<<alpha_maximum<<",\"cpu_readbacks_for_verification_only\":true}\n";
    Report(L"fsr-result.private.json",out.str());std::fputs(out.str().c_str(),stdout);return 0;
}
}
int wmain(int argc,wchar_t** argv){try{if((argc!=3&&argc!=5)||wcscmp(argv[1],L"--gpu"))return 2;
    if(argc==5){const auto width=Number(argv[3]),height=Number(argv[4]);Need(width<=1920&&height<=1080,"fixture extent range");return Run(argv[2],static_cast<UINT>(width),static_cast<UINT>(height));}return Run(argv[2],640,360);
}catch(const std::exception& error){std::fprintf(stderr,"FSR fixture: %s (win32=%lu)\n",error.what(),GetLastError());return 20;}}
