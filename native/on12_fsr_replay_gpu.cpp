// Runs one FSR version on recorded game frames (tools/graphics_lab/on12_fsr_replay.py
// packs them) and writes its pictures, GPU time and still-view flicker. The
// only fixture that may use the software adapter or hide versions and features.
#include "on12_fsr_backend.h"
#include "on12_fsr_parameters.h"
#include "on12_fsr_device.h"
#include "on12_reconstruction_transport_gpu.h"
#include <algorithm>
#include <iomanip>
using namespace ReconstructionTransportGpu;using namespace On12Graphics::Reconstruction;
namespace {
struct Head {std::uint32_t magic=0,width=0,height=0,frames=0;};
struct Meta {std::array<float,16> camera{};float depth_scale=0,jitter_x=0,jitter_y=0,frame_ms=0;};
// repeat: how often the first frame is shown, as a still view with a held jitter
// phase; with --loop the whole set runs that often, a still view whose jitter runs,
// and --hold frames of the last phase follow, as after a camera stop. In the
// middle of the picture --light F N changes the brightness by the factor F over
// N frames from the sixth held frame on (the game's highlight of a building does
// that), --cover N shows foreign content for N frames, as a passing unit does.
// --calm: with --loop, the recorded frames are one whole jitter cycle and the still view
// pass (on12_fsr_still.h) runs.
// --lit gives the reference: the new brightness from the first frame on.
struct Options {float light=1;unsigned fade=1,cover=0;bool lit=false;bool loop=false,calm=false;FsrSelection selection=FsrSelection::Automatic;unsigned repeat=1,capture=4,hold=0;UINT width=0,height=0;bool software=false;unsigned features=0;FsrFixture fixture;FsrTuning tuning;bool tuned=false;};
std::string Quote(const std::string& text){std::string out="\"";for(char c:text){if(c=='"'||c=='\\')out+='\\';if(static_cast<unsigned char>(c)>=32)out+=c;}return out+'"';}
constexpr unsigned EventFrame=6;
unsigned short ToHalf(float v){if(!(v>0))return 0;int e=0;const float m=std::frexp(v,&e);if(e<-13)return static_cast<unsigned short>(std::lround(std::ldexp(v,24)));return static_cast<unsigned short>(((e+14)<<10)+std::lround((m*2-1)*1024));}
float Half(unsigned short value){const unsigned e=(value>>10)&31,m=value&1023;const float result=e==0?std::ldexp(static_cast<float>(m),-24):e==31?(m?NAN:INFINITY):std::ldexp(1.f+static_cast<float>(m)/1024,static_cast<int>(e)-15);return value&0x8000?-result:result;}
// Feature masks: 1 no wave operations, 2 no 16-bit types, 4 no typed UAV loads,
// 8 shader model 6.2 at most, 16 shader model 6.0, 32 shader model 5.1. The
// device answers the SDK's questions as an older card would.
using Check=HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*,D3D12_FEATURE,void*,UINT);Check original=nullptr;unsigned masked=0,asked=0;
HRESULT STDMETHODCALLTYPE Masked(ID3D12Device* device,D3D12_FEATURE feature,void* data,UINT bytes){
    const HRESULT hr=original(device,feature,data,bytes);++asked;if(FAILED(hr))return hr;
    if(feature==D3D12_FEATURE_SHADER_MODEL){auto& m=*static_cast<D3D12_FEATURE_DATA_SHADER_MODEL*>(data);const auto limit=(masked&32)?D3D_SHADER_MODEL_5_1:(masked&16)?D3D_SHADER_MODEL_6_0:(masked&8)?D3D_SHADER_MODEL_6_2:m.HighestShaderModel;if(m.HighestShaderModel>limit)m.HighestShaderModel=limit;}
    if(feature==D3D12_FEATURE_D3D12_OPTIONS1&&(masked&1))static_cast<D3D12_FEATURE_DATA_D3D12_OPTIONS1*>(data)->WaveOps=FALSE;
    if(feature==D3D12_FEATURE_D3D12_OPTIONS4&&(masked&2))static_cast<D3D12_FEATURE_DATA_D3D12_OPTIONS4*>(data)->Native16BitShaderOpsSupported=FALSE;
    if(feature==D3D12_FEATURE_D3D12_OPTIONS&&(masked&4))static_cast<D3D12_FEATURE_DATA_D3D12_OPTIONS*>(data)->TypedUAVLoadAdditionalFormats=FALSE;
    return hr;
}
void Mask(ID3D12Device* device,unsigned bits){if(!bits)return;masked=bits;void** table=*reinterpret_cast<void***>(device);constexpr unsigned Slot=13;  // ID3D12Device::CheckFeatureSupport
    DWORD old=0;Need(!!VirtualProtect(table+Slot,sizeof(void*),PAGE_READWRITE,&old),"device table");original=reinterpret_cast<Check>(table[Slot]);table[Slot]=reinterpret_cast<void*>(&Masked);VirtualProtect(table+Slot,sizeof(void*),old,&old);}
std::uint64_t Software(){ComPtr<IDXGIFactory4> factory;HR(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"factory");ComPtr<IDXGIAdapter1> adapter;HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)),"software adapter");DXGI_ADAPTER_DESC1 d{};HR(adapter->GetDesc1(&d),"software adapter");return Luid(d.AdapterLuid);}
void Event(std::vector<unsigned char>& color,UINT w,UINT h,float light,bool cover){auto* v=reinterpret_cast<unsigned short*>(color.data());const auto source=color;const auto* old=reinterpret_cast<const unsigned short*>(source.data());
    for(UINT y=h/4;y<h*3/4;++y)for(UINT x=w/4;x<w*3/4;++x)for(UINT c=0;c<3;++c){auto& t=v[(static_cast<size_t>(y)*w+x)*4+c];t=cover?old[(static_cast<size_t>(h-1-y)*w+x)*4+2-c]:ToHalf(Half(t)*light);}}
struct BackendGuard {Queue& gpu;FsrBackend& backend;~BackendGuard(){try{gpu.Drain();backend.Shutdown();}catch(...){backend.Abort();}}};
const char* stage="start";
LONG WINAPI Crash(EXCEPTION_POINTERS* e){HMODULE module=nullptr;wchar_t name[MAX_PATH]{};const auto at=e->ExceptionRecord->ExceptionAddress;GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,static_cast<LPCWSTR>(at),&module);GetModuleFileNameW(module,name,MAX_PATH);const auto* tail=wcsrchr(name,L'\\');
    std::fprintf(stderr,"FSR replay crash: %08lx in %ls+%llx during %s\n",e->ExceptionRecord->ExceptionCode,tail?tail+1:name,static_cast<unsigned long long>(static_cast<const char*>(at)-reinterpret_cast<const char*>(module)),stage);std::fflush(stderr);TerminateProcess(GetCurrentProcess(),21);return EXCEPTION_EXECUTE_HANDLER;}
template<class T> void Take(FILE* file,T* target,size_t count){Need(std::fread(target,sizeof(T),count,file)==count,"recorded input");}

int Run(const wchar_t* path,const Options& o){
    FILE* file=nullptr;Need(!_wfopen_s(&file,path,L"rb")&&file,"recorded input");Head head;Take(file,&head,1);Need(head.magic==0x52534658&&head.width>=64&&head.height>=64&&head.width<=4096&&head.height<=4096&&head.frames&&head.frames<=64,"recorded header");
    const UINT w=head.width,h=head.height;const unsigned bytes[]{8,4,4,1,8};const DXGI_FORMAT formats[]{DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R16G16_FLOAT,DXGI_FORMAT_R8_UNORM,DXGI_FORMAT_R16G16B16A16_FLOAT};
    std::vector<Meta> metas(head.frames);std::vector<std::array<std::vector<unsigned char>,4>> inputs(head.frames);
    for(unsigned f=0;f<head.frames;++f){Take(file,&metas[f],1);for(unsigned n=0;n<4;++n){inputs[f][n].resize(static_cast<size_t>(w)*h*bytes[n]);Take(file,inputs[f][n].data(),inputs[f][n].size());}}std::fclose(file);
    auto device=Device(o.software?Software():0);const auto card=DeviceReport(device.Get());Mask(device.Get(),o.features);const auto presented=DeviceReport(device.Get());asked=0;
    BackendConfig config;config.render_width=w;config.render_height=h;config.output_width=o.width?o.width:w;config.output_height=o.height?o.height:h;config.color=ColorEncoding::Perceptual;config.debug=true;if(o.calm)config.jitter_phases=head.frames;
    DepthProjection projection;Need(BuildDepth(metas[0].camera,metas[0].depth_scale,w,h,projection),"recorded camera");config.depth_flags=projection.parameters.flags;
    wchar_t current[32768]{};Need(GetCurrentDirectoryW(32768,current)>0,"directory");Queue gpu(device.Get());FsrBackend backend;auto fixture=o.fixture;if(o.tuned)fixture.tuning=&o.tuning;
    LARGE_INTEGER frequency{},t0{},t1{};QueryPerformanceFrequency(&frequency);QueryPerformanceCounter(&t0);stage="creation";
    const auto init=backend.Initialize(device.Get(),std::wstring(current)+L"\\amd_fidelityfx_loader_dx12.dll",config,o.selection,fixture);QueryPerformanceCounter(&t1);const auto& info=backend.Info();
    std::ostringstream out;out<<std::setprecision(6)<<"{\"initialize\":"<<static_cast<long>(init)<<",\"sdk_result\":"<<info.sdk_result<<",\"selected\":"<<Quote(info.selected)<<",\"skipped\":"<<Quote(FsrSkipText(info.skipped))<<",\"description\":"<<Quote(FsrDescription(info.selected,info.skipped))<<",\"offered\":[";
    for(size_t n=0;n<info.available.size();++n)out<<(n?",":"")<<Quote(info.available[n]);out<<"],\"required\":"<<info.required_resources<<",\"optional\":"<<info.optional_resources<<",\"tuning_result\":"<<info.tuning_result
        <<",\"create_ms\":"<<double(t1.QuadPart-t0.QuadPart)*1000/frequency.QuadPart<<",\"device\":"<<card<<",\"presented_as\":"<<presented<<",\"feature_questions\":"<<asked;
    if(FAILED(init)){out<<"}\n";std::fputs(out.str().c_str(),stdout);backend.Shutdown();return 3;}
    std::array<ComPtr<ID3D12Resource>,5> resources;std::array<Transfer,4> uploads;Transfer readback;constexpr auto readable=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    for(unsigned n=0;n<5;++n){auto d=Texture(Wire::Color,n==4?config.output_width:w,n==4?config.output_height:h);d.Format=formats[n];d.Flags=n==4?D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS:D3D12_RESOURCE_FLAG_NONE;const auto heap=Heap(D3D12_HEAP_TYPE_DEFAULT);
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,n==4?D3D12_RESOURCE_STATE_UNORDERED_ACCESS:D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&resources[n])),"replay texture");if(n<4)uploads[n].Create(device.Get(),d,true,bytes[n]);else readback.Create(device.Get(),d,false,bytes[n]);}
    D3D12_QUERY_HEAP_DESC qd{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,2,0};ComPtr<ID3D12QueryHeap> queries;HR(device->CreateQueryHeap(&qd,IID_PPV_ARGS(&queries)),"timer");ComPtr<ID3D12Resource> ticks;{const auto heap=Heap(D3D12_HEAP_TYPE_READBACK);const auto d=Buffer(16);HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&ticks)),"timer readback");}
    UINT64 rate=0;HR(gpu.queue->GetTimestampFrequency(&rate),"timer rate");
    BackendGuard guard{gpu,backend};const unsigned running=o.loop?o.repeat*head.frames:0,still=o.loop?running+o.hold:o.repeat,total=o.loop?still:o.repeat+head.frames-1,watched=still>=16?still/2:0;std::vector<double> times;
    // Still view: a pixel flickers when its brightness turns round twice or more by 3 levels.
    const size_t pixels=static_cast<size_t>(config.output_width)*config.output_height;std::vector<float> low,high;std::vector<signed char> direction;std::vector<unsigned char> turns;
    if(watched){low.assign(pixels,1e9f);high.assign(pixels,-1e9f);direction.assign(pixels,0);turns.assign(pixels,0);}
    for(unsigned sequence=1;sequence<=total;++sequence){const unsigned f=o.loop?((std::min)(sequence,running)-1)%head.frames:sequence<=o.repeat?0:sequence-o.repeat;const auto& meta=metas[f];
        BackendFrame frame;frame.color=resources[0].Get();frame.depth=resources[1].Get();frame.motion=resources[2].Get();frame.reactive=resources[3].Get();frame.output=resources[4].Get();
        Need(BuildDepth(meta.camera,meta.depth_scale,w,h,frame.projection)&&ProjectionFovY(meta.camera,frame.fov_y),"recorded camera");frame.sequence=sequence;frame.epoch=1;frame.reset=sequence==1;frame.jitter_x=meta.jitter_x;frame.jitter_y=meta.jitter_y;frame.frame_ms=meta.frame_ms;frame.view_units_to_meters=.01f;if(o.calm)frame.camera_pixels=0;
        gpu.Begin();if(sequence==1||f||o.loop)for(unsigned n=0;n<4;++n){const unsigned held=sequence>running?sequence-running:0;const bool covered=!n&&o.cover&&held>=EventFrame&&held<EventFrame+o.cover,lit=!n&&o.light!=1&&(o.lit||held>=EventFrame);
            if(covered||lit){auto changed=inputs[f][n];Event(changed,w,h,o.lit?o.light:1+(o.light-1)*(std::min)(1.f,static_cast<float>(held-EventFrame+1)/o.fade),covered);uploads[n].Upload(changed);}else uploads[n].Upload(inputs[f][n]);Barrier(gpu.list.Get(),resources[n].Get(),sequence==1?D3D12_RESOURCE_STATE_COMMON:readable,D3D12_RESOURCE_STATE_COPY_DEST);uploads[n].Copy(gpu.list.Get(),resources[n].Get(),true);Barrier(gpu.list.Get(),resources[n].Get(),D3D12_RESOURCE_STATE_COPY_DEST,readable);}
        stage="dispatch";gpu.list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);const auto recorded=backend.Record(gpu.list.Get(),frame);if(FAILED(recorded))std::fprintf(stderr,"frame %u hr=%08lx sdk=%u\n",sequence,recorded,info.sdk_result);HR(recorded,"replay dispatch");gpu.list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);gpu.list->ResolveQueryData(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,ticks.Get(),0);
        const bool watch=watched&&sequence<=still&&sequence>still-watched,keep=(f&&!o.loop)||(sequence<=still&&sequence+o.capture>still);
        if(watch||keep){Barrier(gpu.list.Get(),resources[4].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);readback.Copy(gpu.list.Get(),resources[4].Get(),false);Barrier(gpu.list.Get(),resources[4].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);}
        stage="execution";gpu.Execute();HR(backend.Commit(gpu.local.Get(),gpu.serial),"replay publication");gpu.Drain();
        UINT64* t=nullptr;HR(ticks->Map(0,nullptr,reinterpret_cast<void**>(&t)),"timer map");times.push_back(double(t[1]-t[0])*1000/rate);ticks->Unmap(0,nullptr);
        if(!watch&&!keep)continue;const auto picture=readback.Read();const auto* v=reinterpret_cast<const unsigned short*>(picture.data());
        std::vector<unsigned char> rgb(keep?pixels*3:0);unsigned bad=0;
        for(size_t n=0;n<pixels;++n){float c[3];for(unsigned k=0;k<3;++k){c[k]=Half(v[n*4+k]);if(!std::isfinite(c[k])){++bad;c[k]=0;}c[k]=(std::max)(0.f,(std::min)(1.f,c[k]))*255;if(keep)rgb[n*3+k]=static_cast<unsigned char>(c[k]+.5f);}
            if(watch){const float luma=.299f*c[0]+.587f*c[1]+.114f*c[2];
                if(direction[n]<=0){if(luma<low[n])low[n]=luma;}if(direction[n]>=0){if(luma>high[n])high[n]=luma;}
                if(direction[n]<=0&&luma>=low[n]+3){if(direction[n])++turns[n];direction[n]=1;high[n]=luma;}else if(direction[n]>=0&&luma<=high[n]-3){if(direction[n])++turns[n];direction[n]=-1;low[n]=luma;}}}
        Need(!bad,"nonfinite FSR output");
        if(keep){FILE* image=nullptr;Need(!_wfopen_s(&image,(L"frame-"+std::to_wstring(sequence)+L".rgb").c_str(),L"wbx")&&image,"fresh picture");const bool okay=std::fwrite(rgb.data(),1,rgb.size(),image)==rgb.size();std::fclose(image);Need(okay,"picture write");}
    }
    gpu.Drain();size_t flicker=0;for(auto t:turns)flicker+=t>=1;auto sorted=times;std::sort(sorted.begin(),sorted.end());
    HR(backend.Shutdown(),"replay shutdown");
    out<<",\"frames\":"<<total<<",\"output\":["<<config.output_width<<","<<config.output_height<<"],\"render\":["<<w<<","<<h<<"],\"gpu_ms_median\":"<<sorted[sorted.size()/2]<<",\"gpu_ms_p95\":"<<sorted[sorted.size()*95/100]
        <<",\"rested\":"<<backend.Info().rested<<",\"calmed\":"<<backend.Info().calmed<<",\"still_frames_watched\":"<<watched<<",\"still_flicker_percent\":"<<(pixels?100.*flicker/pixels:0)<<"}\n";std::fputs(out.str().c_str(),stdout);return 0;
}
}
int wmain(int argc,wchar_t** argv){SetUnhandledExceptionFilter(&Crash);try{
    if(argc<4)return 2;Options o;const std::wstring s=argv[2];o.selection=s==L"fsr41"?FsrSelection::MachineLearning41:s==L"fsr31"?FsrSelection::Analytic31:s==L"fsr23"?FsrSelection::Fsr23:FsrSelection::Automatic;Need(s==L"auto"||o.selection!=FsrSelection::Automatic,"version");
    o.repeat=static_cast<unsigned>(Number(argv[3]));Need(o.repeat<=600,"repeat");
    for(int n=4;n<argc;++n){const std::wstring a=argv[n];if(a==L"--software"){o.software=true;continue;}if(a==L"--loop"){o.loop=true;continue;}if(a==L"--calm"){o.calm=true;continue;}if(a==L"--lit"){o.lit=true;continue;}if(a==L"--no-rest"){o.fixture.no_rest=true;continue;}Need(n+1<argc,"option value");const auto number=[&]{return static_cast<unsigned>(_wtoi(argv[++n]));};const auto real=[&]{o.tuned=true;return static_cast<float>(_wtof(argv[++n]));};
        if(a==L"--hold")o.hold=number();else if(a==L"--cover")o.cover=number();else if(a==L"--light"){o.light=static_cast<float>(_wtof(argv[++n]));Need(n+1<argc,"light");o.fade=(std::max)(1u,number());}else if(a==L"--hide")o.fixture.hide=number();else if(a==L"--refuse")o.fixture.refuse=number();else if(a==L"--without")o.features=number();else if(a==L"--capture")o.capture=number();else if(a==L"--size"){o.width=number();Need(n+1<argc,"size");o.height=number();}
        else if(a==L"--velocity")o.tuning.velocity=real();else if(a==L"--reactiveness")o.tuning.reactiveness=real();else if(a==L"--shading")o.tuning.shading=real();else if(a==L"--accumulation")o.tuning.accumulation=real();else if(a==L"--disocclusion")o.tuning.disocclusion=real();else if(a==L"--sharpness")o.tuning.sharpness=o.tuning.still_sharpness=real();else return 2;}
    return Run(argv[1],o);
}catch(const std::exception& error){std::fprintf(stderr,"FSR replay: %s (win32=%lu)\n",error.what(),GetLastError());return 20;}}
