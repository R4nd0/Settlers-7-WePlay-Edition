#pragma once
// x64 SDK worker only: AMD FSR frame generation (FFX API, SDK 2.4.0) on a
// window owned by the game process. One owner thread.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <cstdint>
#include <memory>
#include <string>

namespace On12Graphics::Reconstruction {
struct GenerationInputs {
    ID3D12Resource* color=nullptr;   // shared copy of the game back buffer (with UI), COMMON
    ID3D12Resource* depth=nullptr;   // reconstruction depth (render size, R32F), COMMON; null: no inputs
    ID3D12Resource* motion=nullptr;  // reconstruction motion (render size, R16G16F, pixels), COMMON
    float jitter_x=0,jitter_y=0,frame_ms=16.7f,near_plane=1,far_plane=1000,fov_y=1,units_to_meters=1;
    bool reset=true;
};
struct GenerationInfo {std::string swapchain,provider;std::uint64_t presented=0,generated_enabled=0;std::int32_t last_result=0;};
class FramePresenter {
public:
    FramePresenter();~FramePresenter();FramePresenter(const FramePresenter&)=delete;FramePresenter& operator=(const FramePresenter&)=delete;
    // legacy: select the analytic FSR 3.1 frame generation and swap chain
    // (paired with the FSR 3.1 upscaler) instead of the default ML variants.
    HRESULT Initialize(ID3D12Device*,ID3D12CommandQueue*,const std::wstring& loader,HWND,UINT width,UINT height,DXGI_FORMAT,UINT render_width,UINT render_height,std::uint32_t depth_flags,bool legacy=false);
    // Records the colour copy and the frame-generation preparation into the
    // list. The caller executes the list on the presentation queue, then calls Present.
    HRESULT Record(ID3D12GraphicsCommandList*,const GenerationInputs&);
    HRESULT Present();
    HRESULT Shutdown();
    // Hand the presenter to the calling thread (one owner thread at a time).
    void Adopt();
    const GenerationInfo& Info()const{return info_;}
private:struct Impl;std::unique_ptr<Impl> impl_;GenerationInfo info_;
};
}
