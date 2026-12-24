// Lossless window capture for the evidence bench (Windows.Graphics.Capture).
// Records every composed frame of one window's client area, also while other
// windows cover it. Nothing is captured or allocated between two bursts, so
// timings taken in between are undisturbed.
//
//   bench_capture <hwnd>          commands on stdin, one JSON answer per line
//   begin <frames> <bgra|luma> <name>   answers after the first frame arrived
//   end <timeout ms>                    waits, writes raw frames into the named
//                                       shared memory of the caller, answers times
#include <windows.h>
#include <d3d11_4.h>
#include <dwmapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <sstream>
#include <string>
#include <vector>
namespace wf=winrt::Windows::Foundation;
namespace wg=winrt::Windows::Graphics;
namespace wc=winrt::Windows::Graphics::Capture;
using winrt::check_hresult;using winrt::com_ptr;

struct Recorder {
    HWND window;com_ptr<ID3D11Device> device;com_ptr<ID3D11DeviceContext> context;
    wg::DirectX::Direct3D11::IDirect3DDevice wrapped{nullptr};
    std::vector<com_ptr<ID3D11Texture2D>> images;UINT width=0,height=0;D3D11_BOX box{};
    std::mutex lock;std::condition_variable changed;std::vector<long long> times;size_t wanted=0;bool resized=false;
    wc::Direct3D11CaptureFramePool pool{nullptr};wc::GraphicsCaptureSession session{nullptr};
    std::string memory;bool luma=false;

    explicit Recorder(HWND target):window(target) {
        check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,device.put(),nullptr,context.put()));
        context.as<ID3D11Multithread>()->SetMultithreadProtected(TRUE);
        com_ptr<::IInspectable> inspectable;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(),inspectable.put()));
        wrapped=inspectable.as<wg::DirectX::Direct3D11::IDirect3DDevice>();
    }
    void Client() {
        RECT frame{},client{};POINT origin{};
        check_hresult(DwmGetWindowAttribute(window,DWMWA_EXTENDED_FRAME_BOUNDS,&frame,sizeof(frame)));
        if(!GetClientRect(window,&client)||!ClientToScreen(window,&origin))winrt::throw_last_error();
        box={static_cast<UINT>(origin.x-frame.left),static_cast<UINT>(origin.y-frame.top),0,static_cast<UINT>(origin.x-frame.left+client.right),static_cast<UINT>(origin.y-frame.top+client.bottom),1};
        if(static_cast<UINT>(client.right)!=width||static_cast<UINT>(client.bottom)!=height)images.clear();
        width=client.right;height=client.bottom;
        if(!width||!height)throw std::runtime_error("empty client area");
    }
    void Begin(size_t frames,bool gray,std::string path) {
        Stop();Client();
        while(images.size()<frames) {
            D3D11_TEXTURE2D_DESC desc{};desc.Width=width;desc.Height=height;desc.MipLevels=desc.ArraySize=1;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
            desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            com_ptr<ID3D11Texture2D> texture;check_hresult(device->CreateTexture2D(&desc,nullptr,texture.put()));images.push_back(texture);
        }
        times.clear();wanted=frames;resized=false;luma=gray;memory=std::move(path);
        wc::GraphicsCaptureItem item{nullptr};
        check_hresult(winrt::get_activation_factory<wc::GraphicsCaptureItem,IGraphicsCaptureItemInterop>()->CreateForWindow(window,winrt::guid_of<wc::GraphicsCaptureItem>(),winrt::put_abi(item)));
        const auto size=item.Size();
        pool=wc::Direct3D11CaptureFramePool::CreateFreeThreaded(wrapped,wg::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,4,size);
        session=pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);
        const auto has=[](const wchar_t* name){return wf::Metadata::ApiInformation::IsPropertyPresent(L"Windows.Graphics.Capture.GraphicsCaptureSession",name);};
        if(has(L"IsBorderRequired"))session.IsBorderRequired(false);
        if(has(L"MinUpdateInterval"))session.MinUpdateInterval(std::chrono::milliseconds(1));
        pool.FrameArrived([this,size](const wc::Direct3D11CaptureFramePool& source,const auto&) {
            const std::lock_guard guard(lock);
            while(const auto frame=source.TryGetNextFrame()) {
                const auto now=frame.ContentSize();
                if(now.Width!=size.Width||now.Height!=size.Height)resized=true;
                if(times.size()<wanted) {
                    com_ptr<ID3D11Texture2D> texture;
                    const auto access=frame.Surface().as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
                    if(FAILED(access->GetInterface(IID_PPV_ARGS(texture.put()))))return;
                    context->CopySubresourceRegion(images[times.size()].get(),0,0,0,0,texture.get(),0,&box);
                    times.push_back(frame.SystemRelativeTime().count());
                }
                changed.notify_all();
            }
        });
        session.StartCapture();
        std::unique_lock guard(lock);
        if(!changed.wait_for(guard,std::chrono::seconds(5),[&]{return !times.empty();}))throw std::runtime_error("no frame arrived");
    }
    void Stop() {
        if(session)session.Close();
        if(pool)pool.Close();
        session=nullptr;pool=nullptr;
    }
    std::string End(int timeout) {
        std::vector<long long> stamps;
        {std::unique_lock guard(lock);changed.wait_for(guard,std::chrono::milliseconds(timeout),[&]{return times.size()>=wanted;});stamps=times;wanted=0;}
        Stop();
        const winrt::handle mapping{OpenFileMappingA(FILE_MAP_WRITE,FALSE,memory.c_str())};
        if(!mapping)winrt::throw_last_error();
        const std::unique_ptr<void,decltype(&UnmapViewOfFile)> view(MapViewOfFile(mapping.get(),FILE_MAP_WRITE,0,0,0),UnmapViewOfFile);
        if(!view)winrt::throw_last_error();
        MEMORY_BASIC_INFORMATION region{};
        const auto frame_bytes=static_cast<size_t>(width)*height*(luma?1:4);
        if(!VirtualQuery(view.get(),&region,sizeof(region))||region.RegionSize<frame_bytes*stamps.size())throw std::runtime_error("window larger than expected");
        std::vector<unsigned char> row(static_cast<size_t>(width)*4);
        auto* target=static_cast<unsigned char*>(view.get());
        for(size_t n=0;n<stamps.size();++n) {
            D3D11_MAPPED_SUBRESOURCE map{};check_hresult(context->Map(images[n].get(),0,D3D11_MAP_READ,0,&map));
            for(UINT y=0;y<height;++y) {
                const auto* source=static_cast<const unsigned char*>(map.pData)+static_cast<size_t>(y)*map.RowPitch;
                if(luma) {
                    memcpy(row.data(),source,row.size());  // BT.709 weights, 8-bit
                    for(UINT x=0;x<width;++x)*target++=static_cast<unsigned char>((row[x*4]*18u+row[x*4+1]*183u+row[x*4+2]*55u+128u)>>8);
                } else {memcpy(target,source,row.size());target+=row.size();}
            }
            context->Unmap(images[n].get(),0);
        }
        std::ostringstream text;text<<"{\"ok\":true,\"width\":"<<width<<",\"height\":"<<height<<",\"channels\":"<<(luma?1:4)<<",\"resized\":"<<(resized?"true":"false")<<",\"times\":[";
        for(size_t n=0;n<stamps.size();++n)text<<(n?",":"")<<stamps[n];
        text<<"]}";return text.str();
    }
};

int main(int argc,char** argv) {
    if(argc!=2)return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try {
        winrt::init_apartment();
        Recorder recorder(reinterpret_cast<HWND>(static_cast<UINT_PTR>(std::stoull(argv[1]))));
        std::cout<<"{\"ok\":true}"<<std::endl;
        for(std::string line;std::getline(std::cin,line);) {
            std::istringstream words(line);std::string verb;words>>verb;
            try {
                if(verb=="begin") {
                    size_t frames=0;std::string mode,path;words>>frames>>mode>>std::ws;std::getline(words,path);
                    if(!frames||frames>2000||(mode!="bgra"&&mode!="luma")||path.empty())throw std::runtime_error("bad begin");
                    recorder.Begin(frames,mode=="luma",path);std::cout<<"{\"ok\":true}"<<std::endl;
                } else if(verb=="end") {int timeout=0;words>>timeout;std::cout<<recorder.End(timeout)<<std::endl;}
                else throw std::runtime_error("unknown command");
            } catch(const winrt::hresult_error& error) {recorder.Stop();std::cout<<"{\"ok\":false,\"error\":\"hr "<<static_cast<unsigned>(error.code().value)<<"\"}"<<std::endl;}
            catch(const std::exception& error) {recorder.Stop();std::cout<<"{\"ok\":false,\"error\":\""<<error.what()<<"\"}"<<std::endl;}
        }
        recorder.Stop();
    } catch(const winrt::hresult_error& error) {std::cout<<"{\"ok\":false,\"error\":\"hr "<<static_cast<unsigned>(error.code().value)<<"\"}"<<std::endl;return 1;}
    return 0;
}
