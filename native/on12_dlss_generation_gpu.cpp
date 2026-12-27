// RTX 40+ check of DLSS frame generation against a known answer: a panning
// textured plane, a nearer object moving the other way and a fixed HUD are drawn
// at whole frames; the generated frame is compared with the true half frame and
// with the two real ones. on12_dlss_generation_gpu.exe <adapter-luid> [bitmap-directory]
// "window" instead of a directory presents through FramePresenter; "fail" also
// makes DLSS refuse a frame halfway, so AMD's version has to take over.
#include "on12_dlss_backend.h"
#include "on12_dlss_generation.h"
#include "on12_reconstruction_depth.h"
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace On12Graphics::Reconstruction;using Microsoft::WRL::ComPtr;
namespace {
constexpr UINT W=1920,H=1080,RW=1280,RH=720;constexpr float Pan=24,Object=-18,Near=1,Far=1000,Depth=100,Fov=0.8f;
using Picture=std::vector<std::uint32_t>;
void Check(HRESULT hr,const char* what){if(FAILED(hr)){std::printf("{\"passed\":false,\"error\":\"%s\",\"hr\":\"0x%08lx\"}\n",what,static_cast<unsigned long>(hr));std::fflush(stdout);TerminateProcess(GetCurrentProcess(),3);}}
double Lattice(int x,int y){std::uint32_t h=static_cast<std::uint32_t>(x)*374761393u+static_cast<std::uint32_t>(y)*668265263u;h=(h^(h>>13))*1274126177u;return ((h^(h>>16))&0xffff)/65535.0;}
double Noise(double x,double y){const double fx=std::floor(x),fy=std::floor(y),u=x-fx,v=y-fy;const int i=static_cast<int>(fx),j=static_cast<int>(fy);
    return (Lattice(i,j)*(1-u)+Lattice(i+1,j)*u)*(1-v)+(Lattice(i,j+1)*(1-u)+Lattice(i+1,j+1)*u)*v;}
bool Inside(double x,double y,double t){const double cx=1100+Object*t;return x>=cx&&x<cx+300&&y>=350&&y<700;}
bool Hud(UINT x,UINT y){return x>=60&&x<460&&y>=900&&y<1040;}
Picture Draw(double t,bool hud){Picture p(W*H);for(UINT y=0;y<H;++y)for(UINT x=0;x<W;++x){int r,g,b;
        if(hud&&Hud(x,y)){r=g=b=((x/10+y/10)&1)?230:40;}
        else if(Inside(x,y,t)){const double n=Noise((x-Object*t)/9.0,y/9.0);r=static_cast<int>(120+130*n);g=static_cast<int>(40+60*n);b=30;}
        else{const double n=0.65*Noise((x-Pan*t)/14.0+1000,y/14.0)+0.35*Noise((x-Pan*t)/5.0+1000,y/5.0);r=static_cast<int>(30+90*n);g=static_cast<int>(60+150*n);b=static_cast<int>(50+90*n);}
        p[y*W+x]=static_cast<std::uint32_t>(b|g<<8|r<<16|255<<24);}return p;}
double Psnr(const Picture& a,const Picture& b,int part){double e=0,n=0;for(UINT y=40;y<H-40;++y)for(UINT x=60;x<W-60;++x){if((part==1)!=Hud(x,y))continue;for(int c=0;c<24;c+=8){const double d=static_cast<double>((a[y*W+x]>>c)&255)-((b[y*W+x]>>c)&255);e+=d*d;++n;}}return e>0?10*std::log10(255*255/(e/n)):99;}
void Bitmap(const std::wstring& path,const Picture& p){BITMAPFILEHEADER f{};BITMAPINFOHEADER i{};i.biSize=sizeof(i);i.biWidth=W;i.biHeight=-static_cast<LONG>(H);i.biPlanes=1;i.biBitCount=32;f.bfType=0x4d42;f.bfOffBits=sizeof(f)+sizeof(i);f.bfSize=f.bfOffBits+W*H*4;
    FILE* o=nullptr;if(_wfopen_s(&o,path.c_str(),L"wb")||!o)return;fwrite(&f,sizeof(f),1,o);fwrite(&i,sizeof(i),1,o);fwrite(p.data(),4,p.size(),o);fclose(o);}
struct Texture {ComPtr<ID3D12Resource> texture,upload;D3D12_PLACED_SUBRESOURCE_FOOTPRINT place{};};
}
int wmain(int argc,wchar_t** argv){
    if(argc<2)return 2;const auto id=_wcstoui64(argv[1],nullptr,10);
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> adapter;ComPtr<ID3D12Device> device;ComPtr<ID3D12CommandQueue> queue;ComPtr<ID3D12Fence> fence;ComPtr<ID3D12CommandAllocator> allocator;ComPtr<ID3D12GraphicsCommandList> list;
    Check(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)),"factory");Check(factory->EnumAdapterByLuid(LUID{static_cast<DWORD>(id),static_cast<LONG>(id>>32)},IID_PPV_ARGS(&adapter)),"adapter");Check(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device)),"device");
    D3D12_COMMAND_QUEUE_DESC q{};Check(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"queue");Check(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");Check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)),"allocator");
    Check(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"list");list->Close();
    wchar_t image[32768]{},directory[32768]{};GetModuleFileNameW(nullptr,image,32768);GetCurrentDirectoryW(32768,directory);std::wstring runtime(image);runtime.resize(runtime.find_last_of(L"\\/"));const auto cache=std::wstring(directory)+L"\\ngx-cache";CreateDirectoryW(cache.c_str(),nullptr);
    BackendConfig bc;bc.render_width=RW;bc.render_height=RH;bc.output_width=W;bc.output_height=H;bc.color=ColorEncoding::Srgb;DlssBackend upscaler;Check(upscaler.Initialize(device.Get(),runtime,cache,bc),"DLSS upscaler");
    PresenterConfig pc;pc.width=W;pc.height=H;pc.render_width=RW;pc.render_height=RH;pc.format=DXGI_FORMAT_B8G8R8A8_UNORM;
    const bool fail=argc>2&&!wcscmp(argv[2],L"fail"),window=fail||(argc>2&&!wcscmp(argv[2],L"window"));FramePresenter presenter;HWND target=nullptr;constexpr int Shown=240;
    if(window){WNDCLASSW k{};k.lpfnWndProc=DefWindowProcW;k.hInstance=GetModuleHandleW(nullptr);k.lpszClassName=L"WePlayDlssFrames";RegisterClassW(&k);target=CreateWindowExW(WS_EX_NOACTIVATE,k.lpszClassName,L"DLSS",WS_POPUP|WS_VISIBLE,0,0,W,H,nullptr,nullptr,k.hInstance,nullptr);
        pc.window=target;pc.hudless=true;pc.dlss=true;pc.max_frame_latency=1;pc.dlss_fail_at=fail?Shown/2:0;Check(presenter.Initialize(device.Get(),queue.Get(),runtime+L"\\amd_fidelityfx_loader_dx12.dll",pc),"presenter");}
    DlssGenerator generator;const auto made=generator.Initialize(device.Get(),queue.Get(),pc);
    if(FAILED(made)){std::printf("{\"passed\":false,\"offered\":%s,\"hr\":\"0x%08lx\",\"ngx\":\"0x%08x\"}\n",made==DXGI_ERROR_UNSUPPORTED?"false":"true",static_cast<unsigned long>(made),generator.LastResult());return 4;}
    auto buffer=[&](UINT64 size,D3D12_HEAP_TYPE type){D3D12_HEAP_PROPERTIES h{};h.Type=type;D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=size;d.Height=d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> r;Check(device->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,type==D3D12_HEAP_TYPE_READBACK?D3D12_RESOURCE_STATE_COPY_DEST:D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&r)),"buffer");return r;};
    auto texture=[&](UINT w,UINT h,DXGI_FORMAT format){Texture t;D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;d.DepthOrArraySize=d.MipLevels=1;d.Format=format;d.SampleDesc.Count=1;
        Check(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&t.texture)),"texture");UINT64 total=0;device->GetCopyableFootprints(&d,0,1,0,&t.place,nullptr,nullptr,&total);t.upload=buffer(total,D3D12_HEAP_TYPE_UPLOAD);return t;};
    auto color=texture(W,H,DXGI_FORMAT_B8G8R8A8_UNORM),hudless=texture(W,H,DXGI_FORMAT_B8G8R8A8_UNORM),depth=texture(RW,RH,DXGI_FORMAT_R32_FLOAT),motion=texture(RW,RH,DXGI_FORMAT_R16G16_FLOAT);
    const auto rows=color.place.Footprint.RowPitch;auto readback=buffer(static_cast<UINT64>(rows)*H,D3D12_HEAP_TYPE_READBACK);
    auto barrier=[&](ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){D3D12_RESOURCE_BARRIER x{};x.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;x.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};list->ResourceBarrier(1,&x);};
    auto fill=[&](Texture& t,const void* data,UINT stride){unsigned char* m=nullptr;Check(t.upload->Map(0,nullptr,reinterpret_cast<void**>(&m)),"map");for(UINT y=0;y<t.place.Footprint.Height;++y)memcpy(m+y*t.place.Footprint.RowPitch,static_cast<const unsigned char*>(data)+y*stride,stride);t.upload->Unmap(0,nullptr);
        D3D12_TEXTURE_COPY_LOCATION to{},from{};to.pResource=t.texture.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;from.pResource=t.upload.Get();from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;from.PlacedFootprint=t.place;
        barrier(t.texture.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);list->CopyTextureRegion(&to,0,0,0,&from,nullptr);barrier(t.texture.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COMMON);};
    const float ys=1/std::tan(Fov/2),xs=ys*H/W,a=Far/(Far-Near),b=-Near*Far/(Far-Near);auto half=[](float v){std::uint32_t u;memcpy(&u,&v,4);if(!(u&0x7fffffff))return std::uint16_t(0);return static_cast<std::uint16_t>(((u>>16)&0x8000)|((((u>>23)&255)-112)<<10)|((u>>13)&1023));};
    UINT64 serial=0;HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);Picture before,now,result(W*H);constexpr int Frames=8;double milliseconds=0;
    ComPtr<ID3D12QueryHeap> times;D3D12_QUERY_HEAP_DESC qh{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,2,0};Check(device->CreateQueryHeap(&qh,IID_PPV_ARGS(&times)),"timestamps");auto stamps=buffer(16,D3D12_HEAP_TYPE_READBACK);
    if(window){  // two pictures, then a still one: enough for swap chain, pacing and takeover
        Picture pictures[2]{Draw(0,true),Draw(1,true)};std::vector<float> z(RW*RH,a+b/Depth);std::vector<std::uint16_t> mv(RW*RH*2);
        for(size_t n=0;n<mv.size();n+=2)mv[n]=half(-Pan*RW/W);
        const auto from=GetTickCount64();
        for(int f=0;f<Shown;++f){MSG g;while(PeekMessageW(&g,nullptr,0,0,PM_REMOVE))DispatchMessageW(&g);Check(presenter.WaitFrameLatency(1000),"latency");
            Check(allocator->Reset(),"reset");Check(list->Reset(allocator.Get(),nullptr),"reset");if(f<2)fill(color,pictures[f].data(),W*4);if(!f){fill(depth,z.data(),RW*4);fill(motion,mv.data(),RW*4);}
            GenerationInputs in;in.color=color.texture.Get();in.depth=depth.texture.Get();in.motion=motion.texture.Get();in.near_plane=Near;in.far_plane=Far;in.fov_y=Fov;in.reset=f==0;in.view_projection={xs,0,0,0, 0,ys,0,0, 0,0,a,1, 0,0,b,0};in.camera_valid=DeriveCameraBasis(in.view_projection,in.camera);
            Check(presenter.Record(list.Get(),in),"record");Check(list->Close(),"close");ID3D12CommandList* lists[]{list.Get()};queue->ExecuteCommandLists(1,lists);Check(presenter.Present(),"present");
            Check(queue->Signal(fence.Get(),++serial),"signal");Check(fence->SetEventOnCompletion(serial,event),"event");if(WaitForSingleObject(event,10000)!=WAIT_OBJECT_0)Check(E_FAIL,"wait");Check(device->GetDeviceRemovedReason(),"device removed");}
        const auto info=presenter.Info();const auto elapsed=GetTickCount64()-from;Check(presenter.Shutdown(),"presenter shutdown");generator.Shutdown();Check(upscaler.Shutdown(),"upscaler shutdown");DestroyWindow(target);CloseHandle(event);
        const auto wanted=static_cast<std::uint64_t>(fail?Shown/2-1:Shown);const bool passed=info.presented==Shown&&info.generated_enabled==Shown&&info.dlss!=fail&&info.dlss_delivered+2>=wanted&&info.dlss_delivered<=wanted;
        std::printf("{\"passed\":%s,\"provider\":\"%s\",\"swapchain\":\"%s\",\"presented\":%llu,\"generated\":%llu,\"dlss_delivered\":%llu,\"dlss_running\":%s,\"ms\":%llu}\n",passed?"true":"false",info.provider.c_str(),info.swapchain.c_str(),info.presented,info.generated_enabled,info.dlss_delivered,info.dlss?"true":"false",elapsed);return passed?0:1;}
    for(int f=0;f<Frames;++f){before=now;now=Draw(f,true);const auto clean=Draw(f,false);std::vector<float> z(RW*RH);std::vector<std::uint16_t> mv(RW*RH*2);
        for(UINT y=0;y<RH;++y)for(UINT x=0;x<RW;++x){const bool object=Inside((x+.5)*W/RW,(y+.5)*H/RH,f);z[y*RW+x]=a+b/(object?Depth/2:Depth);mv[(y*RW+x)*2]=half(-(object?Object:Pan)*RW/W);}
        Check(allocator->Reset(),"reset");Check(list->Reset(allocator.Get(),nullptr),"reset");fill(color,now.data(),W*4);fill(hudless,clean.data(),W*4);fill(depth,z.data(),RW*4);fill(motion,mv.data(),RW*4);
        GenerationInputs in;in.color=color.texture.Get();in.hudless=hudless.texture.Get();in.depth=depth.texture.Get();in.motion=motion.texture.Get();in.near_plane=Near;in.far_plane=Far;in.fov_y=Fov;in.reset=f==0;
        const float eye=-static_cast<float>(f)*Pan*2/W*Depth/xs;in.view_projection={xs,0,0,0, 0,ys,0,0, 0,0,a,1, -eye*xs,0,b,0};in.camera_valid=DeriveCameraBasis(in.view_projection,in.camera);if(!in.camera_valid)Check(E_FAIL,"camera");
        list->EndQuery(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);const auto hr=generator.Record(list.Get(),in);if(FAILED(hr)){std::printf("NGX 0x%08x\n",generator.LastResult());Check(hr,"generation");}
        list->EndQuery(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);list->ResolveQueryData(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,stamps.Get(),0);
        D3D12_TEXTURE_COPY_LOCATION to{},from{};to.pResource=readback.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;to.PlacedFootprint=color.place;from.pResource=generator.Output();from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        barrier(generator.Output(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);list->CopyTextureRegion(&to,0,0,0,&from,nullptr);barrier(generator.Output(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
        Check(list->Close(),"close");ID3D12CommandList* lists[]{list.Get()};queue->ExecuteCommandLists(1,lists);Check(queue->Signal(fence.Get(),++serial),"signal");Check(fence->SetEventOnCompletion(serial,event),"event");if(WaitForSingleObject(event,10000)!=WAIT_OBJECT_0)Check(E_FAIL,"wait");Check(device->GetDeviceRemovedReason(),"device removed");
        UINT64* t=nullptr;stamps->Map(0,nullptr,reinterpret_cast<void**>(&t));UINT64 frequency=1;queue->GetTimestampFrequency(&frequency);milliseconds=1000.0*(t[1]-t[0])/frequency;stamps->Unmap(0,nullptr);}
    const unsigned char* m=nullptr;Check(readback->Map(0,nullptr,reinterpret_cast<void**>(const_cast<unsigned char**>(&m))),"readback");for(UINT y=0;y<H;++y)memcpy(&result[y*W],m+y*rows,W*4);readback->Unmap(0,nullptr);
    const auto truth=Draw(Frames-1.5,true);const double scene=Psnr(result,truth,0),hud=Psnr(result,truth,1),last=Psnr(now,truth,0),first=Psnr(before,truth,0),still=Psnr(result,now,0);
    if(argc>2){const std::wstring d(argv[2]);Bitmap(d+L"\\generated.bmp",result);Bitmap(d+L"\\truth.bmp",truth);Bitmap(d+L"\\before.bmp",before);Bitmap(d+L"\\now.bmp",now);}
    generator.Shutdown();const auto closed=upscaler.Shutdown();const bool passed=scene>last+6&&scene>first+6&&hud>30&&SUCCEEDED(closed);
    std::printf("{\"passed\":%s,\"scene_db\":%.2f,\"hud_db\":%.2f,\"real_before_db\":%.2f,\"real_after_db\":%.2f,\"generated_vs_after_db\":%.2f,\"gpu_ms\":%.3f}\n",passed?"true":"false",scene,hud,first,last,still,milliseconds);CloseHandle(event);return passed?0:1;
}
