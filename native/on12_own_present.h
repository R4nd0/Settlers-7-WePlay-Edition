#pragma once
// Own swap chain for On12 frames the D3D9 runtime cannot show, x86 game process.
// On notebooks whose display hangs on the integrated GPU, the D3D9 runtime
// refuses every Present of a D3D9On12 device on the NVIDIA GPU (E_INVALIDARG,
// also with Microsoft's own d3d9on12.dll): the window stays white. A D3D12
// swap chain on the same device works, DXGI carries the picture to the display.
// The caller releases it before another process binds the window, and before
// Reset. One owner thread, outside BeginScene/EndScene.
#include <windows.h>
#include <d3d9.h>
#include <d3d9on12.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <array>
#include <cstdint>

namespace On12Graphics {
class OwnPresent {
public:
    struct Stats {std::uint64_t presents=0,failures=0,creates=0;HRESULT result=S_FALSE;};
    // The runtime's answer that means "this device cannot present here".
    static bool Refused(HRESULT presented){return presented==E_INVALIDARG;}
    bool Active()const{return swap_!=nullptr;}
    const Stats& Report()const{return stats_;}
    // Shows the finished back buffer in the window. tearing: present at once.
    HRESULT Present(IDirect3DDevice9* device,HWND window,bool tearing){
        const HRESULT hr=Show(device,window,tearing);stats_.result=hr;
        if(SUCCEEDED(hr))++stats_.presents;else{++stats_.failures;Release();}
        return hr;
    }
    // Waits for the GPU and gives the window back.
    void Release()noexcept{
        if(queue_&&fence_&&next_>1&&fence_->GetCompletedValue()<next_-1&&SUCCEEDED(fence_->SetEventOnCompletion(next_-1,event_)))WaitForSingleObject(event_,2000);
        for(auto& buffer:buffers_)buffer.Reset();swap_.Reset();list_.Reset();for(auto& allocator:allocators_)allocator.Reset();
        copy_.Reset();fence_.Reset();queue_.Reset();native_.Reset();bridge_.Reset();
        if(event_){CloseHandle(event_);event_=nullptr;}window_=nullptr;device_=nullptr;width_=height_=0;next_=1;pending_={};
    }
private:
    static constexpr UINT Count=3;
    HRESULT Create(IDirect3DDevice9* device,HWND window,UINT width,UINT height){
        HRESULT hr=device->QueryInterface(IID_PPV_ARGS(&bridge_));if(FAILED(hr))return hr;
        hr=bridge_->GetD3D12Device(IID_PPV_ARGS(&native_));if(FAILED(hr))return hr;
        D3D12_COMMAND_QUEUE_DESC queue{};queue.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        hr=native_->CreateCommandQueue(&queue,IID_PPV_ARGS(&queue_));if(FAILED(hr))return hr;
        hr=native_->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence_));if(FAILED(hr))return hr;
        event_=CreateEventW(nullptr,FALSE,FALSE,nullptr);if(!event_)return HRESULT_FROM_WIN32(GetLastError());
        for(auto& allocator:allocators_){hr=native_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator));if(FAILED(hr))return hr;}
        hr=native_->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocators_[0].Get(),nullptr,IID_PPV_ARGS(&list_));if(FAILED(hr))return hr;
        hr=list_->Close();if(FAILED(hr))return hr;
        hr=device->CreateRenderTarget(width,height,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&copy_,nullptr);if(FAILED(hr))return hr;
        Microsoft::WRL::ComPtr<IDXGIFactory5> factory;hr=CreateDXGIFactory2(0,IID_PPV_ARGS(&factory));if(FAILED(hr))return hr;
        BOOL allowed=FALSE;tearing_=SUCCEEDED(factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,&allowed,sizeof(allowed)))&&allowed;
        DXGI_SWAP_CHAIN_DESC1 desc{};desc.Width=width;desc.Height=height;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount=Count;desc.Scaling=DXGI_SCALING_STRETCH;desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;desc.AlphaMode=DXGI_ALPHA_MODE_IGNORE;desc.Flags=tearing_?DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING:0;
        Microsoft::WRL::ComPtr<IDXGISwapChain1> chain;hr=factory->CreateSwapChainForHwnd(queue_.Get(),window,&desc,nullptr,nullptr,&chain);if(FAILED(hr))return hr;
        factory->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER|DXGI_MWA_NO_WINDOW_CHANGES);
        for(UINT n=0;n<Count;++n){hr=chain->GetBuffer(n,IID_PPV_ARGS(&buffers_[n]));if(FAILED(hr))return hr;}
        hr=chain.As(&swap_);if(FAILED(hr))return hr;
        device_=device;window_=window;width_=width;height_=height;++stats_.creates;return S_OK;
    }
    HRESULT Show(IDirect3DDevice9* device,HWND window,bool tearing){
        if(!device||!window)return E_POINTER;
        Microsoft::WRL::ComPtr<IDirect3DSurface9> back;HRESULT hr=device->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back);if(FAILED(hr))return hr;
        D3DSURFACE_DESC desc{};hr=back->GetDesc(&desc);if(FAILED(hr))return hr;
        if(swap_&&(device!=device_||window!=window_||desc.Width!=width_||desc.Height!=height_))Release();
        if(!swap_){hr=Create(device,window,desc.Width,desc.Height);if(FAILED(hr))return hr;}
        hr=device->StretchRect(back.Get(),nullptr,copy_.Get(),nullptr,D3DTEXF_NONE);if(FAILED(hr))return hr;
        const UINT slot=static_cast<UINT>(next_%Count);
        if(pending_[slot]&&fence_->GetCompletedValue()<pending_[slot]){
            hr=fence_->SetEventOnCompletion(pending_[slot],event_);if(FAILED(hr))return hr;
            if(WaitForSingleObject(event_,2000)!=WAIT_OBJECT_0)return HRESULT_FROM_WIN32(WAIT_TIMEOUT);}
        hr=allocators_[slot]->Reset();if(FAILED(hr))return hr;hr=list_->Reset(allocators_[slot].Get(),nullptr);if(FAILED(hr))return hr;
        // Unwrap submits the pending D3D9 work and lets the own queue wait for it; the surface arrives in COMMON.
        Microsoft::WRL::ComPtr<ID3D12Resource> source;hr=bridge_->UnwrapUnderlyingResource(copy_.Get(),queue_.Get(),IID_PPV_ARGS(&source));
        if(FAILED(hr)){list_->Close();return hr;}
        ID3D12Resource* target=buffers_[swap_->GetCurrentBackBufferIndex()].Get();
        D3D12_RESOURCE_BARRIER barriers[2]{};for(auto& barrier:barriers)barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barriers[0].Transition.pResource=target;barriers[0].Transition.StateBefore=D3D12_RESOURCE_STATE_PRESENT;barriers[0].Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_DEST;
        barriers[1].Transition.pResource=source.Get();barriers[1].Transition.StateBefore=D3D12_RESOURCE_STATE_COMMON;barriers[1].Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
        list_->ResourceBarrier(2,barriers);
        D3D12_TEXTURE_COPY_LOCATION to{},from{};to.pResource=target;from.pResource=source.Get();to.Type=from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list_->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        for(auto& barrier:barriers){const auto before=barrier.Transition.StateBefore;barrier.Transition.StateBefore=barrier.Transition.StateAfter;barrier.Transition.StateAfter=before;}
        list_->ResourceBarrier(2,barriers);
        const HRESULT closed=list_->Close();if(SUCCEEDED(closed)){ID3D12CommandList* lists[]{list_.Get()};queue_->ExecuteCommandLists(1,lists);}
        UINT64 value=next_++;const HRESULT signalled=queue_->Signal(fence_.Get(),value);pending_[slot]=value;
        // The surface goes back to D3D9 in every case, else its Release would wait for ever.
        ID3D12Fence* fence=fence_.Get();hr=SUCCEEDED(signalled)?bridge_->ReturnUnderlyingResource(copy_.Get(),1,&value,&fence):bridge_->ReturnUnderlyingResource(copy_.Get(),0,nullptr,nullptr);
        if(FAILED(closed))return closed;if(FAILED(signalled))return signalled;if(FAILED(hr))return hr;
        const bool now=tearing&&tearing_;return swap_->Present(now||tearing?0:1,now?DXGI_PRESENT_ALLOW_TEARING:0);
    }
    Microsoft::WRL::ComPtr<IDirect3DDevice9On12> bridge_;Microsoft::WRL::ComPtr<ID3D12Device> native_;Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;std::array<Microsoft::WRL::ComPtr<ID3D12CommandAllocator>,Count> allocators_;Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list_;
    Microsoft::WRL::ComPtr<IDXGISwapChain3> swap_;std::array<Microsoft::WRL::ComPtr<ID3D12Resource>,Count> buffers_;Microsoft::WRL::ComPtr<IDirect3DSurface9> copy_;
    IDirect3DDevice9* device_=nullptr;HWND window_=nullptr;HANDLE event_=nullptr;UINT width_=0,height_=0;UINT64 next_=1;std::array<UINT64,Count> pending_{};bool tearing_=false;Stats stats_;
};
}
