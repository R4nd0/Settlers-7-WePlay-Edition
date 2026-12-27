#pragma once
// x64 SDK worker only: AMD FSR frame generation (FFX API, SDK 2.4.0) or, on RTX 40
// and newer, DLSS frame generation (on12_dlss_generation.h), both through
// the FFX frame-generation swap chain on the game's top-level window. The
// game process (another process) owns the window; this swap chain is that
// window's only presenter while it exists. One owner thread at a time.
#include "on12_frame_generation_camera.h"
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <cstdint>
#include <memory>
#include <string>

namespace On12Graphics::Reconstruction {
struct GenerationInputs {
    ID3D12Resource* color=nullptr;   // final colour with UI, output size, COMMON
    ID3D12Resource* hudless=nullptr; // optional: the same frame before the UI, COMMON
    ID3D12Resource* depth=nullptr;   // reconstruction depth (render size, R32F), COMMON; null: no generation inputs
    ID3D12Resource* motion=nullptr;  // reconstruction motion (render size, pixels), COMMON
    float jitter_x=0,jitter_y=0,frame_ms=16.7f,near_plane=1,far_plane=1000,fov_y=1,units_to_meters=1;
    CameraBasis camera;std::array<float,16> view_projection{};bool camera_valid=false;bool reset=true;
};
enum class FramePacing:std::uint32_t {Sdk=0,HybridSleep=1};
struct PresenterConfig {
    HWND window=nullptr;UINT width=0,height=0,render_width=0,render_height=0;DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
    std::uint32_t depth_flags=0;bool legacy=false,hudless=false,generated_only=false;FramePacing pacing=FramePacing::Sdk;
    // 0: no limit; n: at most n frames queued in the swap chain (frame latency waitable, see WaitFrameLatency).
    UINT max_frame_latency=0;
    bool dlss=false;  // NGX runs on this device: DLSS generates the frames if the card offers it
    std::uint64_t dlss_fail_at=0;  // fixtures only: DLSS refuses this frame
    bool hide_ml=false;  // fixtures only: the ML version counts as not offered
};
struct GenerationInfo {std::string swapchain,provider,pacing;std::uint64_t presented=0,generated_enabled=0,recorded=0,latency_waits=0,latency_timeouts=0,dlss_delivered=0;std::int32_t last_result=0;UINT frame_latency=0;bool generation=false,dlss=false;std::int32_t dlss_result=0;};
class FramePresenter {
public:
    FramePresenter();~FramePresenter();FramePresenter(const FramePresenter&)=delete;FramePresenter& operator=(const FramePresenter&)=delete;
    // legacy: the analytic FSR 3.1 frame generation and swap chain (paired with
    // the FSR 3.1 and 2.3 upscalers) instead of the ML variants. Without it the
    // ML version must be offered: DXGI_ERROR_UNSUPPORTED before the window is touched.
    HRESULT Initialize(ID3D12Device*,ID3D12CommandQueue*,const std::wstring& loader,const PresenterConfig&);
    // Generation on/off from the next recorded frame; presentation continues 1x when off.
    void SetGeneration(bool enabled){generation_=enabled;}
    // Records the colour copy into the swap-chain back buffer and the frame-
    // generation preparation. The caller executes the list on the presenter's
    // queue, then calls Present.
    HRESULT Record(ID3D12GraphicsCommandList*,const GenerationInputs&);
    HRESULT Present();
    // With max_frame_latency: blocks until the swap chain accepts another frame
    // (S_FALSE after timeout_ms). Call before Record. S_OK without a limit.
    HRESULT WaitFrameLatency(DWORD timeout_ms);
    // Pacing::PackShown of the display's own counters, 0 when it reports none.
    std::uint32_t Shown();
    // Waits for queued presents, then releases the swap chain and contexts.
    HRESULT Shutdown();
    // Hand the presenter to the calling thread (one owner thread at a time).
    void Adopt();
    const GenerationInfo& Info()const{return info_;}
private:struct Impl;std::unique_ptr<Impl> impl_;GenerationInfo info_;bool generation_=true;
};
}
