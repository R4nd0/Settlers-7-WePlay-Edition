#pragma once
#include <windows.h>
#include <d3d9.h>
#include <cstdint>
#include <cstddef>
#include <memory>
#include "on12_temporal_camera.h"
#include "on12_reconstruction_session.h"

namespace On12Graphics {
struct SpatialSettings {
    DWORD size = sizeof(SpatialSettings), version = 1, enabled = 0;
    float antialiasing = 1.0f;
};
static_assert(sizeof(SpatialSettings) == 16, "On12 spatial settings ABI");
// Last source line that rejected a frame with E_INVALIDARG (diagnostic).
inline volatile long on12_invalid_line=0;
// Lab timing (QPC ticks): whole scene render, reconstruction submit round trip.
inline volatile long long on12_render_ticks=0,on12_submit_ticks=0,on12_unwrap_ticks=0,on12_return_ticks=0,on12_prepare_ticks=0;
struct On12Ticks{volatile long long& total;LARGE_INTEGER start;explicit On12Ticks(volatile long long& t):total(t){QueryPerformanceCounter(&start);}~On12Ticks(){LARGE_INTEGER end;QueryPerformanceCounter(&end);total+=end.QuadPart-start.QuadPart;}};
inline HRESULT On12Invalid(long line){on12_invalid_line=line;return E_INVALIDARG;}
struct FrameStats {
    std::uint64_t applied = 0, disabled = 0, busy = 0, unsupported = 0;
    std::uint64_t checkouts = 0, returns = 0, failed_returns = 0;
    std::uint64_t temporal_applied=0,temporal_rejected=0,temporal_reused=0;
    std::uint64_t reconstruction_applied=0,reconstruction_fallbacks=0;
};
struct TemporalSceneSettings {
    IDirect3DSurface9* normalized_depth=nullptr;
    IDirect3DSurface9* static_confidence=nullptr;
    IDirect3DSurface9* reactive=nullptr;
    IDirect3DSurface9* geometry_motion=nullptr;
    std::uint64_t geometry_motion_frame=0;
    Temporal::Frame frame;Temporal::CameraParameters camera;Temporal::Parameters quality;
};
struct ReconstructionSceneSettings {
    IDirect3DSurface9* normalized_depth=nullptr;IDirect3DSurface9* reactive=nullptr;IDirect3DSurface9* geometry_motion=nullptr;
    std::uint64_t geometry_motion_frame=0;Temporal::Frame frame;Temporal::CameraMatrix camera{};
    float depth_scale=0,frame_ms=0,pre_exposure=1,fallback_antialiasing=0;
    // Camera-only motion for pixels without per-draw motion (static scene).
    bool camera_motion=false,sky_motion=false;Temporal::CameraParameters motion_camera{};
    const SceneLight* light=nullptr;
    IDirect3DSurface9* sun_mask=nullptr;  // copy of the game's shadow result (A8R8G8B8, 0 = sunlit), only while a pass uses it
};
// One owner thread. All D3D9 state queries happen before checkout; native work
// uses its own D3D12 command lists. The host must Drain before D3D9 Reset.
class FrameContext {
public:
    FrameContext();
    ~FrameContext();
    FrameContext(const FrameContext&) = delete;
    FrameContext& operator=(const FrameContext&) = delete;
    HRESULT Initialize(IDirect3DDevice9*, const void* vs, size_t vs_bytes, const void* ps, size_t ps_bytes);
    // A rejected temporal frame still contains the verified projection jitter.
    // Remove it in the spatial fallback without accepting unproven history.
    HRESULT Render(IDirect3DSurface9* source, IDirect3DSurface9* target, const SpatialSettings&,float jitter_x=0,float jitter_y=0);
    HRESULT PrepareTemporal(const void* vs,size_t vs_bytes,const void* ps,size_t ps_bytes,
        const void* camera_vs,size_t camera_vs_bytes,const void* camera_ps,size_t camera_ps_bytes);
    HRESULT RenderTemporal(IDirect3DSurface9* source,IDirect3DSurface9* target,const SpatialSettings&,const TemporalSceneSettings&);
    HRESULT PrepareReconstruction(const Reconstruction::Connection&,const void* vs,size_t vb,const void* prepare,size_t pb,const void* compose,size_t cb,bool* pipes_consumed=nullptr);
    HRESULT RenderReconstruction(IDirect3DSurface9*,IDirect3DSurface9*,const SpatialSettings&,const ReconstructionSceneSettings&);
    bool ReconstructionReady()const;Reconstruction::SessionStats ReconstructionStats()const;
    HRESULT PrepareRestHold(const void* vs,size_t vb,const void* ps,size_t pb);void SetRestHold(bool enabled);
    HRESULT ControlPasses(std::uint32_t enabled,std::uint32_t view,std::uint32_t look);Reconstruction::PassState Passes()const;
    // Worker presentation (frame generation): the SDK worker owns the only swap
    // chain of the top-level game window. Every finished frame (an A8R8G8B8
    // copy of the back buffer including UI, output size; optionally the same
    // frame before the UI) is handed over before D3D9 Present, which the
    // runtime then suppresses for that window.
    HRESULT InitializeFramePresent(HWND window,std::uint32_t generation,std::uint32_t flags,std::uint32_t queue,std::array<char,64>* provider=nullptr);bool FramePresentReady()const;
    // S_OK: handed to the worker; S_FALSE: no latency slot within timeout_ms (frame not shown).
    HRESULT PresentCopy(IDirect3DSurface9* frame,IDirect3DSurface9* hudless,float frame_ms,DWORD timeout_ms);
    HRESULT ControlFramePresent(std::uint32_t generation);
    // S_OK once the worker released the window (acknowledged or exited).
    HRESULT StopFramePresent();bool FrameWorkerExited()const;
    // Wait for current publication without destroying temporal/SDK history.
    HRESULT WaitForIdle(DWORD timeout_ms);
    HRESULT Drain(DWORD timeout_ms);
    HRESULT Shutdown(DWORD timeout_ms);
    // Borrowed native D3D9 interface from the On12 COM identity. Obtain render
    // targets through this interface, never pass wrapper surfaces to interop.
    IDirect3DDevice9* NativeDevice() const;
    bool SafeForD3D9() const;
    FrameStats Stats() const;
private:
    HRESULT RenderScene(IDirect3DSurface9*,IDirect3DSurface9*,const SpatialSettings&,const TemporalSceneSettings*,const ReconstructionSceneSettings*,float jitter_x=0,float jitter_y=0);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
