#include "on12_reconstruction_resolve.h"
#include "on12_reconstruction_transport_gpu.h"
#include "on12_spatial_pass.h"
#include <thread>
using namespace ReconstructionTransportGpu;using namespace On12Graphics::Reconstruction;
namespace {
float Half(unsigned short h){const unsigned e=(h>>10)&31,m=h&1023;const float v=e==0?std::ldexp(static_cast<float>(m),-24):e==31?(m?NAN:INFINITY):std::ldexp(1.f+static_cast<float>(m)/1024,static_cast<int>(e)-15);return h&0x8000?-v:v;}
float HalfAt(const std::vector<unsigned char>& bytes,size_t at){unsigned short h=0;std::memcpy(&h,bytes.data()+at,2);return Half(h);}
void HalfPut(std::vector<unsigned char>& bytes,size_t at,unsigned short h){std::memcpy(bytes.data()+at,&h,2);}
unsigned short UnormHalf(unsigned char value){if(!value)return 0;const float normalized=value/255.f;std::uint32_t bits=0;std::memcpy(&bits,&normalized,4);
    // D3D high-to-low float precision conversion rounds toward zero. Every
    // nonzero UNORM8 value lies in FP16's normal range, so no denorm rule applies.
    return static_cast<unsigned short>((((bits>>23)&255)-127+15)<<10|((bits>>13)&1023));}
ComPtr<ID3D12Resource> Image(ID3D12Device* device,DXGI_FORMAT format,UINT w,UINT h,bool target){auto desc=Texture(Wire::Color,w,h);desc.Format=format;desc.Flags=target?D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET:D3D12_RESOURCE_FLAG_NONE;
    const auto heap=Heap(D3D12_HEAP_TYPE_DEFAULT);ComPtr<ID3D12Resource> r;HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,target?D3D12_RESOURCE_STATE_RENDER_TARGET:D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&r)),"resolve texture");return r;}
ComPtr<ID3D12DescriptorHeap> Views(ID3D12Device* device,const std::vector<ID3D12Resource*>& images){D3D12_DESCRIPTOR_HEAP_DESC desc{};desc.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;desc.NumDescriptors=static_cast<UINT>(images.size());desc.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> heap;HR(device->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heap)),"resolve SRV heap");auto handle=heap->GetCPUDescriptorHandleForHeapStart();const auto step=device->GetDescriptorHandleIncrementSize(desc.Type);
    for(auto* image:images){D3D12_SHADER_RESOURCE_VIEW_DESC view{};view.Format=image->GetDesc().Format;view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;view.Texture2D.MipLevels=1;device->CreateShaderResourceView(image,&view,handle);handle.ptr+=step;}return heap;}
std::array<double,4> Cubic(double t){const double t2=t*t,t3=t2*t;return {-.5*t+t2-.5*t3,1-2.5*t2+1.5*t3,.5*t+2*t2-1.5*t3,-.5*t2+.5*t3};}
struct Reference{std::array<double,4> color{};double mask=0;};
Reference Reconstruct(const std::vector<unsigned char>& scene,const std::vector<unsigned char>& mask,UINT sw,UINT sh,UINT ow,UINT oh,UINT x,UINT y,bool bgra,float jitter_x=0,float jitter_y=0){
    // Multiply before dividing: normalizing a 37->74 grid first can itself
    // put the exact coordinate 28 one double ULP below its texel boundary.
    const double px=(x+.5)*sw/ow-.5+jitter_x,py=(y+.5)*sh/oh-.5+jitter_y;const int ix=static_cast<int>(std::floor(px)),iy=static_cast<int>(std::floor(py));const auto wx=Cubic(px-ix),wy=Cubic(py-iy);
    Reference r;std::array<double,4> lo{1,1,1,1},hi{};for(int by=0;by<4;++by)for(int bx=0;bx<4;++bx){const int sx=(std::max)(0,(std::min)(static_cast<int>(sw)-1,ix+bx-1));const int sy=(std::max)(0,(std::min)(static_cast<int>(sh)-1,iy+by-1));const size_t i=static_cast<size_t>(sy)*sw+sx;
        const double weight=wx[bx]*wy[by];if(std::fabs(weight)>1e-12)r.mask=(std::max)(r.mask,mask[i]/255.);
        for(unsigned c=0;c<4;++c){const unsigned channel=bgra&&c<3?2-c:c;const double value=scene[i*4+channel]/255.;r.color[c]+=value*weight;
            if(bx>=1&&bx<=2&&by>=1&&by<=2){lo[c]=(std::min)(lo[c],value);hi[c]=(std::max)(hi[c],value);}}}
    for(unsigned c=0;c<4;++c)r.color[c]=(std::max)(lo[c],(std::min)(hi[c],r.color[c]));return r;
}
struct Counters{unsigned known=0,current=0,partial=0,nonfinite=0,alpha=0,antialiased=0;
    unsigned jitter_cases=0,jitter_pixels=0,jitter_alpha_mismatches=0,jitter_known_mismatches=0,jitter_current_mismatches=0,jitter_cubic_mismatches=0,nonpower_cases=0;double jitter_max_error=0,fence_squared=0,fence_min_contrast=2;};
void JitterCase(ID3D12Device* device,UINT scale,Counters& totals,UINT sw=16,UINT sh=16){
    const UINT ow=sw*scale,oh=sh*scale;const bool nonpower=sw!=16||sh!=16;const double slope_x=nonpower?.6/sw:.04,slope_y=nonpower?.6/sh:.035;
    const auto vs=Read(L"resolve-vs.bin"),prep=Read(L"prepare-ps.bin"),compose=Read(L"compose-ps.bin"),spatial_vs=Read(L"spatial-vs.bin"),spatial_ps=Read(L"spatial-ps.bin");
    ResolvePasses passes;HR(passes.Initialize(device,DXGI_FORMAT_R8G8B8A8_UNORM,vs.data(),vs.size(),prep.data(),prep.size(),compose.data(),compose.size()),"jitter composition pass");
    On12Graphics::SpatialPass spatial;HR(spatial.Initialize(device,DXGI_FORMAT_R8G8B8A8_UNORM,spatial_vs.data(),spatial_vs.size(),spatial_ps.data(),spatial_ps.size()),"independent unjitter reference");
    std::array<ComPtr<ID3D12Resource>,3> sources;std::array<Transfer,3> uploads;
    const DXGI_FORMAT formats[]{DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R8G8B8A8_UNORM,DXGI_FORMAT_R8_UNORM};const unsigned bytes[]{8,4,1};
    for(unsigned n=0;n<3;++n){sources[n]=Image(device,formats[n],n?sw:ow,n?sh:oh,false);uploads[n].Create(device,sources[n]->GetDesc(),true,bytes[n]);}
    std::array<std::vector<unsigned char>,3> input;input[0].resize(static_cast<size_t>(ow)*oh*8);input[1].resize(sw*sh*4);input[2].assign(sw*sh,255);
    const unsigned short sdk[]{0x3000,0x3a00,0x3800,0x3400};for(size_t i=0;i<input[0].size()/8;++i)for(unsigned c=0;c<4;++c)HalfPut(input[0],i*8+c*2,sdk[c]);
    for(UINT y=0;y<4;++y)for(UINT x=12;x<sw;++x)input[2][y*sw+x]=0;
    auto composition=Views(device,{sources[0].Get(),sources[1].Get(),sources[2].Get()}),current=Views(device,{sources[1].Get()});
    std::array<ComPtr<ID3D12Resource>,2> outputs;std::array<Transfer,2> readbacks;
    D3D12_DESCRIPTOR_HEAP_DESC desc{};desc.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;desc.NumDescriptors=2;ComPtr<ID3D12DescriptorHeap> rtv;HR(device->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&rtv)),"jitter RTV heap");
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE,2> targets{};for(unsigned n=0;n<2;++n){outputs[n]=Image(device,DXGI_FORMAT_R8G8B8A8_UNORM,ow,oh,true);readbacks[n].Create(device,outputs[n]->GetDesc(),false,4);targets[n]=rtv->GetCPUDescriptorHandleForHeapStart();targets[n].ptr+=static_cast<SIZE_T>(n)*device->GetDescriptorHandleIncrementSize(desc.Type);device->CreateRenderTargetView(outputs[n].Get(),nullptr,targets[n]);}
    Queue gpu(device);DrainGuard drain{gpu};const auto radical=[](unsigned n,unsigned base){float value=0,factor=1;while(n){factor/=base;value+=factor*(n%base);n/=base;}return value-.5f;};
    for(unsigned phase=1;phase<=18;++phase){const float jx=radical(phase,2),jy=radical(phase,3);
        for(UINT y=0;y<sh;++y)for(UINT x=0;x<sw;++x){const double sx=x+.5-jx,sy=y+.5-jy;const double color[]{.1+slope_x*sx,.15+slope_y*sy,.5+.25*std::cos(sx*.7853981633974483)*(nonpower?std::cos(sy*1.0471975511965976):1),nonpower?.15+.3*sx/sw+.2*sy/sh:.15+.02*sx+.01*sy};
            for(unsigned c=0;c<4;++c)input[1][(y*sw+x)*4+c]=static_cast<unsigned char>(std::lround(color[c]*255));}
        gpu.Begin();for(unsigned n=0;n<3;++n){uploads[n].Upload(input[n]);if(phase>1)Barrier(gpu.list.Get(),sources[n].Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);uploads[n].Copy(gpu.list.Get(),sources[n].Get(),true);Barrier(gpu.list.Get(),sources[n].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);}
        if(phase>1)for(auto& output:outputs)Barrier(gpu.list.Get(),output.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        if(phase==1)for(float invalid:{-.51f,.51f,(std::numeric_limits<float>::quiet_NaN)(),(std::numeric_limits<float>::infinity)()}){
            Need(passes.Compose(gpu.list.Get(),composition.Get(),targets[0],{sw,sh,ow,oh},0,invalid,0)==E_INVALIDARG,"invalid source jitter X accepted");
            Need(passes.Compose(gpu.list.Get(),composition.Get(),targets[0],{sw,sh,ow,oh},0,0,invalid)==E_INVALIDARG,"invalid source jitter Y accepted");}
        HR(passes.Compose(gpu.list.Get(),composition.Get(),targets[0],{sw,sh,ow,oh},0,jx,jy),"unjitter fallback composition");
        HR(spatial.Record(gpu.list.Get(),current.Get(),current->GetGPUDescriptorHandleForHeapStart(),targets[1],sw,sh,ow,oh,0,jx,jy),"unjittered source reference");
        for(unsigned n=0;n<2;++n){Barrier(gpu.list.Get(),outputs[n].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);readbacks[n].Copy(gpu.list.Get(),outputs[n].Get(),false);}gpu.Execute();gpu.Drain();const auto output=readbacks[0].Read(),reference=readbacks[1].Read();
        double low=1,high=0,expected_low=1,expected_high=0;
        for(UINT y=0;y<oh;++y)for(UINT x=0;x<ow;++x){const size_t i=static_cast<size_t>(y)*ow+x;const auto expected=Reconstruct(input[1],input[2],sw,sh,ow,oh,x,y,false,jx,jy);
            if(output[i*4+3]!=reference[i*4+3])++totals.jitter_alpha_mismatches;
            if(expected.mask==0){for(unsigned c=0;c<3;++c)if(output[i*4+c]!=static_cast<unsigned char>(std::lround(Half(sdk[c])*255)))++totals.jitter_known_mismatches;}
            // Same independently tested cubic kernel, at the correct source
            // phase. Any additional blur or color change fails byte-for-byte.
            if(expected.mask==1&&std::memcmp(output.data()+i*4,reference.data()+i*4,3))++totals.jitter_current_mismatches;
            for(unsigned c=0;c<4;++c)if((c==3||expected.mask==1)&&std::fabs(output[i*4+c]-expected.color[c]*255)>1.01){
                if(totals.jitter_cubic_mismatches<16)std::fprintf(stderr,"cubic coordinate mismatch source=%ux%u scale=%u phase=%u xy=%u,%u channel=%u actual=%u expected=%.9g jitter=%.9g,%.9g mask=%.9g\n",sw,sh,scale,phase,x,y,c,output[i*4+c],expected.color[c]*255,jx,jy,expected.mask);
                ++totals.jitter_cubic_mismatches;}
            if(nonpower)continue;
            const double sx=(x+.5)*sw/ow,sy=(y+.5)*sh/oh;if(sx<3||sx>sw-3||sy<6||sy>sh-3)continue;
            Need(expected.mask==1,"jitter fixture ROI must remain current-only");const double ideal[]{.1+slope_x*sx,.15+slope_y*sy,.5+.25*std::cos(sx*.7853981633974483)};
            for(unsigned c=0;c<2;++c)totals.jitter_max_error=(std::max)(totals.jitter_max_error,std::fabs(output[i*4+c]/255.-ideal[c]));
            const double value=output[i*4+2]/255.,error=value-ideal[2];totals.fence_squared+=error*error;++totals.jitter_pixels;
            low=(std::min)(low,value);high=(std::max)(high,value);expected_low=(std::min)(expected_low,ideal[2]);expected_high=(std::max)(expected_high,ideal[2]);}
        if(!nonpower){Need(expected_high-expected_low>.1,"fence contrast fixture absent");totals.fence_min_contrast=(std::min)(totals.fence_min_contrast,(high-low)/(expected_high-expected_low));}
    }
    ++totals.jitter_cases;if(nonpower)++totals.nonpower_cases;spatial.Reset();
}
void Run(ID3D12Device* device,UINT sw,UINT sh,UINT ow,UINT oh,bool bgra,bool half_output,unsigned flags,Counters& totals){
    const auto vs=Read(L"resolve-vs.bin"),prep=Read(L"prepare-ps.bin"),compose=Read(L"compose-ps.bin"),depth_vs=Read(L"depth-vs.bin"),depth_ps=Read(L"depth-ps.bin"),spatial_vs=Read(L"spatial-vs.bin"),spatial_ps=Read(L"spatial-ps.bin");
    const auto native=bgra?DXGI_FORMAT_B8G8R8A8_UNORM:DXGI_FORMAT_R8G8B8A8_UNORM;const auto final_format=half_output?DXGI_FORMAT_R16G16B16A16_FLOAT:native;
    ResolvePasses passes;HR(passes.Initialize(device,final_format,vs.data(),vs.size(),prep.data(),prep.size(),compose.data(),compose.size()),"resolve pass initialization");DepthPass depth_pass;HR(depth_pass.Initialize(device,depth_vs.data(),depth_vs.size(),depth_ps.data(),depth_ps.size()),"reference depth pass");
    On12Graphics::SpatialPass spatial;HR(spatial.Initialize(device,native,spatial_vs.data(),spatial_vs.size(),spatial_ps.data(),spatial_ps.size()),"reference spatial pass");
    const auto camera=DepthFixture::Camera(.1,1000,(flags&Reversed)!=0,(flags&Infinite)!=0,.6,.003,3);DepthProjection projection;Need(BuildDepth(camera,2000,sw,sh,projection),"resolve depth parameters");
    const size_t count=static_cast<size_t>(sw)*sh;std::vector<float> normalized(count,10.f/2000),reactive(count,0);std::vector<std::array<float,4>> motion(count,{.5f,-.75f,10,1});
    std::vector<bool> coordinates(count,true);std::vector<unsigned char> expected_mask(count,0),scene(count*4);
    for(size_t i=0;i<count;++i){for(unsigned c=0;c<3;++c){const unsigned channel=bgra?2-c:c;scene[i*4+channel]=static_cast<unsigned char>((i*37+c*51)&255);}scene[i*4+3]=static_cast<unsigned char>((i*17)&255);}
    normalized[0]=0;normalized[1]=1;normalized[2]=(std::numeric_limits<float>::quiet_NaN)();normalized[3]=-.2f;normalized[4]=(std::numeric_limits<float>::infinity)();normalized[5]=static_cast<float>(projection.near_plane*.5/2000);
    motion[6][3]=0;motion[7][2]=motion[7][3]=0;motion[8][3]=.25f;motion[9][3]=(std::numeric_limits<float>::quiet_NaN)();motion[10][2]=-1;motion[11][0]=static_cast<float>(sw+1);motion[12][3]=2;
    reactive[13]=(std::numeric_limits<float>::quiet_NaN)();reactive[14]=2;reactive[15]=.5f;for(unsigned x=0;x<15;++x)expected_mask[x]=255;expected_mask[15]=128;
    for(unsigned x:{0u,1u,2u,3u,4u,5u,7u,9u,10u,11u,12u})coordinates[x]=false;
    for(unsigned x=8;x<12;++x){reactive[3*sw+x]=.25f;expected_mask[3*sw+x]=64;}
    motion[5*sw+3][3]=0;expected_mask[5*sw+3]=255;normalized[5*sw+12]=0;coordinates[5*sw+12]=false;expected_mask[5*sw+12]=255;
    motion[8*sw+2][2]=0;coordinates[8*sw+2]=false;expected_mask[8*sw+2]=255;motion[8*sw+4][3]=.25f;expected_mask[8*sw+4]=255;
    const bool detail_case=sw==ow&&sh==oh;
    if(detail_case)for(UINT y=0;y<sh;++y)for(UINT x=0;x<sw;++x){const size_t i=static_cast<size_t>(y)*sw+x;
        if(y>=sh/2||x<sw/2){reactive[i]=1;expected_mask[i]=255;const unsigned char value=y<sh/2?(x>y?255u:0u):x<sw/2?64u:x==3*sw/4?255u:0u;
            scene[i*4]=scene[i*4+1]=scene[i*4+2]=value;}}
    std::array<std::vector<unsigned char>,5> input;input[0].resize(count*4);input[1].resize(count*16);input[2].resize(count*4);input[3]=scene;input[4].resize(static_cast<size_t>(ow)*oh*8);
    std::memcpy(input[0].data(),normalized.data(),input[0].size());std::memcpy(input[1].data(),motion.data(),input[1].size());std::memcpy(input[2].data(),reactive.data(),input[2].size());
    const unsigned short colors[]{0x3400,0x3a00,0x3c00};for(UINT y=0;y<oh;++y)for(UINT x=0;x<ow;++x){const size_t i=static_cast<size_t>(y)*ow+x;for(unsigned c=0;c<3;++c)HalfPut(input[4],i*8+c*2,colors[(x+2*y+c)%3]);HalfPut(input[4],i*8+6,0x3000);}
    const size_t bad=(oh*3/4)*ow+ow/2;HalfPut(input[4],bad*8,0x7e00);HalfPut(input[4],(bad+1)*8+2,0x7c00);
    const DXGI_FORMAT input_formats[]{DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R32G32B32A32_FLOAT,DXGI_FORMAT_R32_FLOAT,native,DXGI_FORMAT_R16G16B16A16_FLOAT};const unsigned input_bytes[]{4,16,4,4,8};
    std::array<ComPtr<ID3D12Resource>,5> sources;std::array<Transfer,5> uploads;for(unsigned n=0;n<5;++n){sources[n]=Image(device,input_formats[n],n==4?ow:sw,n==4?oh:sh,false);uploads[n].Create(device,sources[n]->GetDesc(),true,input_bytes[n]);uploads[n].Upload(input[n]);}
    const DXGI_FORMAT output_formats[]{DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R16G16_FLOAT,DXGI_FORMAT_R8_UNORM,DXGI_FORMAT_R8_UNORM,DXGI_FORMAT_R16G16B16A16_FLOAT,final_format,native,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R8_UNORM};
    const unsigned output_bytes[]{4,4,1,1,8,half_output?8u:4u,4,4,1};std::array<ComPtr<ID3D12Resource>,9> targets;std::array<Transfer,9> readbacks;
    D3D12_DESCRIPTOR_HEAP_DESC rd{};rd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;rd.NumDescriptors=9;ComPtr<ID3D12DescriptorHeap> rtv;HR(device->CreateDescriptorHeap(&rd,IID_PPV_ARGS(&rtv)),"resolve RTV heap");std::array<D3D12_CPU_DESCRIPTOR_HANDLE,9> handles{};
    for(unsigned n=0;n<9;++n){const bool large=n==5||n==6;targets[n]=Image(device,output_formats[n],large?ow:sw,large?oh:sh,true);readbacks[n].Create(device,targets[n]->GetDesc(),false,output_bytes[n]);
        handles[n]=rtv->GetCPUDescriptorHandleForHeapStart();handles[n].ptr+=static_cast<SIZE_T>(n)*device->GetDescriptorHandleIncrementSize(rd.Type);device->CreateRenderTargetView(targets[n].Get(),nullptr,handles[n]);}
    auto preparation=Views(device,{sources[0].Get(),sources[1].Get(),sources[2].Get(),sources[3].Get()});auto composition=Views(device,{sources[4].Get(),sources[3].Get(),targets[3].Get()});auto current=Views(device,{sources[3].Get()});
    Queue gpu(device);DrainGuard drain{gpu};gpu.Begin();for(unsigned n=0;n<5;++n){uploads[n].Copy(gpu.list.Get(),sources[n].Get(),true);Barrier(gpu.list.Get(),sources[n].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);}
    const std::array<D3D12_CPU_DESCRIPTOR_HANDLE,5> prepare_targets{handles[0],handles[1],handles[2],handles[3],handles[4]};
    auto wrong=projection.parameters;wrong.reserved=1;Need(passes.Prepare(gpu.list.Get(),preparation.Get(),prepare_targets,wrong)==E_INVALIDARG,"invalid preparation accepted");
    HRESULT foreign_result=S_OK;std::thread foreign([&]{foreign_result=passes.Prepare(gpu.list.Get(),preparation.Get(),prepare_targets,projection.parameters);});foreign.join();Need(foreign_result==RPC_E_WRONG_THREAD,"foreign preparation thread accepted");
    HR(passes.Prepare(gpu.list.Get(),preparation.Get(),prepare_targets,projection.parameters),"prepare native scene inputs");
    const std::array<D3D12_CPU_DESCRIPTOR_HANDLE,2> depth_targets{handles[7],handles[8]};HR(depth_pass.Record(gpu.list.Get(),preparation.Get(),depth_targets,projection.parameters),"committed depth reference");
    Barrier(gpu.list.Get(),targets[3].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);HR(passes.Compose(gpu.list.Get(),composition.Get(),handles[5],{sw,sh,ow,oh}),"compose reconstruction");
    for(float invalid_strength:{-.1f,1.1f,(std::numeric_limits<float>::quiet_NaN)()})Need(passes.Compose(gpu.list.Get(),composition.Get(),handles[5],{sw,sh,ow,oh},invalid_strength)==E_INVALIDARG,"invalid fallback AA strength accepted");
    HR(spatial.Record(gpu.list.Get(),current.Get(),current->GetGPUDescriptorHandleForHeapStart(),handles[6],sw,sh,ow,oh,0),"legacy alpha reference");
    for(unsigned n=0;n<9;++n){Barrier(gpu.list.Get(),targets[n].Get(),n==3?D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE:D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);readbacks[n].Copy(gpu.list.Get(),targets[n].Get(),false);}
    gpu.Execute();gpu.Drain();std::array<std::vector<unsigned char>,9> output;for(unsigned n=0;n<9;++n)output[n]=readbacks[n].Read();
    Need(output[0]==output[7],"fused device depth differs from committed reference");Need(output[2]==expected_mask&&output[3]==expected_mask,"reactive/current-only policy mismatch");
    for(size_t i=0;i<count;++i){for(unsigned c=0;c<2;++c)Need(HalfAt(output[1],i*4+c*2)==(coordinates[i]?motion[i][c]:0.f),"known geometry coordinates lost or invented");
        for(unsigned c=0;c<4;++c){const auto channel=bgra&&c<3?2-c:c;unsigned short actual=0;std::memcpy(&actual,output[4].data()+i*8+c*2,2);const auto expected=UnormHalf(scene[i*4+channel]);
            if(actual!=expected)std::fprintf(stderr,"prepared color mismatch src=%ux%u bgra=%u pixel=%zu channel=%u actual=%04x expected=%04x byte=%u\n",sw,sh,bgra?1u:0u,i,c,actual,expected,scene[i*4+channel]);
            Need(actual==expected,"scene channel conversion mismatch");}}
    unsigned known=0,current_count=0,partial=0,invalid=0;
    for(UINT y=0;y<oh;++y)for(UINT x=0;x<ow;++x){const size_t i=static_cast<size_t>(y)*ow+x;const auto reference=Reconstruct(scene,expected_mask,sw,sh,ow,oh,x,y,bgra);
        bool finite=true;std::array<float,3> sdk{};for(unsigned c=0;c<3;++c){sdk[c]=HalfAt(input[4],i*8+c*2);finite=finite&&std::isfinite(sdk[c]);}
        if(!finite)++invalid;else if(reference.mask==0)++known;else if(reference.mask>=1)++current_count;else ++partial;
        for(unsigned c=0;c<4;++c){const double expected=c==3?reference.color[3]:!finite||reference.mask>=1?reference.color[c]:sdk[c]*(1-reference.mask)+reference.color[c]*reference.mask;
            if(half_output){const float actual=HalfAt(output[5],i*8+c*2);Need(std::isfinite(actual)&&std::fabs(actual-expected)<.0011,"half reconstruction color/alpha mismatch");if(c<3&&finite&&reference.mask==0)Need(actual==sdk[c],"qualified half SDK RGB changed");}
            else{const unsigned channel=bgra&&c<3?2-c:c;const int actual=output[5][i*4+channel],wanted=static_cast<int>(std::lround(expected*255));Need(std::abs(actual-wanted)<=1,"native reconstruction color/alpha mismatch");
                if(c==3)Need(output[5][i*4+3]==output[6][i*4+3],"native alpha differs from existing spatial path");if(c<3&&finite&&reference.mask==0)Need(actual==wanted,"qualified native SDK RGB changed");}}
    }
    Need(known>10&&current_count>10&&partial>0&&invalid==2,"resolve counterexamples did not cover all paths");
    gpu.Begin();Barrier(gpu.list.Get(),targets[3].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);Barrier(gpu.list.Get(),targets[5].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
    HR(passes.Compose(gpu.list.Get(),composition.Get(),handles[5],{sw,sh,ow,oh},1),"compose current-only fallback AA");
    Barrier(gpu.list.Get(),targets[5].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);readbacks[5].Copy(gpu.list.Get(),targets[5].Get(),false);gpu.Execute();gpu.Drain();const auto antialiased=readbacks[5].Read();
    unsigned changed=0;
    for(UINT y=0;y<oh;++y)for(UINT x=0;x<ow;++x){const size_t i=static_cast<size_t>(y)*ow+x;const auto reference=Reconstruct(scene,expected_mask,sw,sh,ow,oh,x,y,bgra);bool finite=true;
        for(unsigned c=0;c<3;++c)finite=finite&&std::isfinite(HalfAt(input[4],i*8+c*2));bool different=false;
        for(unsigned c=0;c<4;++c){const auto at=i*(half_output?8u:4u)+c*(half_output?2u:1u);const auto bytes=half_output?2u:1u;
            const bool same=std::memcmp(antialiased.data()+at,output[5].data()+at,bytes)==0;
            if(c==3||(finite&&reference.mask==0))Need(same,"fallback AA changed alpha or qualified SDK output");
            if(c<3&&!same)different=true;if(half_output)Need(std::isfinite(HalfAt(antialiased,at)),"fallback AA output nonfinite");}
        if(different)++changed;
        if(detail_case&&y==sh-4&&(x==2||x==3*sw/4))Need(std::memcmp(antialiased.data()+i*4,output[5].data()+i*4,4)==0,"fallback AA erased a flat patch or one-pixel feature");}
    Need(changed>0,"fallback AA did not affect any current-only edge");totals.antialiased+=changed;
    totals.known+=known;totals.current+=current_count;totals.partial+=partial;totals.nonfinite+=invalid;totals.alpha+=ow*oh;spatial.Reset();
}
}
int wmain(int argc,wchar_t** argv){try{if(argc!=2||wcscmp(argv[1],L"--gpu"))return 2;auto device=Device();Counters counts;
    Run(device.Get(),16,16,16,16,false,false,0,counts);Run(device.Get(),16,16,24,24,true,false,Reversed,counts);
    Run(device.Get(),17,11,34,22,true,false,Infinite,counts);Run(device.Get(),32,22,48,33,false,false,Reversed|Infinite,counts);
    Run(device.Get(),16,16,24,24,false,true,0,counts);Run(device.Get(),17,11,34,22,true,true,0,counts);
    JitterCase(device.Get(),1,counts);JitterCase(device.Get(),2,counts);
    JitterCase(device.Get(),1,counts,37,23);JitterCase(device.Get(),2,counts,37,23);
    const double fence_rms=std::sqrt(counts.fence_squared/counts.jitter_pixels);
    std::fprintf(stderr,"SDK fallback jitter: linear_max=%.9g fence_rms=%.9g contrast_ratio=%.9g alpha_mismatches=%u sdk_mismatches=%u current_mismatches=%u pixels=%u\n",counts.jitter_max_error,fence_rms,counts.fence_min_contrast,counts.jitter_alpha_mismatches,counts.jitter_known_mismatches,counts.jitter_current_mismatches,counts.jitter_pixels);
    std::fprintf(stderr,"Cubic pixel-coordinate oracle: nonpower_cases=%u mismatches=%u\n",counts.nonpower_cases,counts.jitter_cubic_mismatches);
    Need(counts.jitter_max_error<=1.5/255&&fence_rms<.006&&!counts.jitter_current_mismatches&&!counts.jitter_alpha_mismatches&&!counts.jitter_known_mismatches&&!counts.jitter_cubic_mismatches,"fallback presentation remains jittered or loses detail");
    std::printf("{\"passed\":true,\"synthetic_only\":true,\"sdk_executed\":false,\"game_executed\":false,\"checks\":%u,\"cases\":6,\"known_pixels\":%u,\"current_pixels\":%u,\"partial_pixels\":%u,\"nonfinite_sdk_pixels\":%u,\"alpha_pixels\":%u,\"antialiased_current_pixels\":%u,\"fallback_antialiasing\":true,\"thin_current_details_preserved\":true,\"legacy_native_alpha_exact\":true,\"fused_depth_reference_exact\":true,\"geometry_coordinates_preserved\":true,\"source_jitter_removed\":true,\"jitter_cases\":%u,\"jitter_phases\":18,\"jitter_pixels\":%u,\"jitter_linear_max_error\":%.9g,\"jitter_fence_rms\":%.9g,\"jitter_source_contrast_ratio\":%.9g,\"jitter_current_rgb_exact\":true,\"jitter_alpha_exact\":true,\"jitter_sdk_exact\":true}\n",checks,counts.known,counts.current,counts.partial,counts.nonfinite,counts.alpha,counts.antialiased,counts.jitter_cases,counts.jitter_pixels,counts.jitter_max_error,fence_rms,counts.fence_min_contrast);return 0;
}catch(const std::exception& error){std::fprintf(stderr,"resolve GPU fixture: %s (win32=%lu)\n",error.what(),GetLastError());return 20;}}
