// Part of on12_spatial_hook.cpp: projection jitter and camera of the frame.
// Owns: both jitter links, the scene camera with its history, the still-camera
// hold and the reasons for rejected temporal frames.
#pragma once

namespace {
On12Graphics::NativeTemporalLink* native_temporal=nullptr;
DWORD native_jitter_remaining=0;bool native_frame_ended=true;HRESULT native_jitter_hr=E_NOINTERFACE;
On12Graphics::ProjectionJitter* projection_jitter=nullptr;DWORD projection_jitter_remaining=0;HRESULT projection_jitter_hr=E_NOINTERFACE;
On12Graphics::ProjectionJitterStats automatic_projection_stats;
ComPtr<IDirect3DSurface9> automatic_depth,temporal_static_surface;
ComPtr<IDirect3DTexture9> temporal_static_texture;
On12Graphics::Temporal::CameraMatrix temporal_camera{},temporal_previous_camera{};
std::uint64_t temporal_camera_frame=0,temporal_previous_frame=0,temporal_ready_frame=0,temporal_skipped=0;
float temporal_depth_scale=0;bool temporal_camera_valid=false,temporal_requested=false,temporal_frame_active=false;
bool temporal_shaders_ready=false;
std::uint64_t temporal_start_applied=0,temporal_start_reused=0;HRESULT temporal_hr=S_FALSE;
On12Graphics::Temporal::CameraMatrix pacing_camera{};
std::uint64_t pacing_camera_frame=0,pacing_camera_changes=0,pacing_camera_invalid_frames=0;
bool pacing_camera_seen=false,pacing_camera_valid=false;
DWORD temporal_reject_reason=0;
// Consecutive rejected temporal frames; a long run stops the projection jitter
// (apart from short retry windows) so an unusable scene is not left shimmering.
On12Graphics::RejectedScene rejected_scene;std::uint64_t jitter_suspended_frames=0,temporal_composites=0;
// Static-view jitter hold: the phase advances only after a frame whose camera
// changed, so a still camera (e.g. paused game) feeds FSR identical samples
// and the image converges instead of shimmering with the phase cycle.
// The game camera eases out for ~2 s after a move; sub-pixel steps count as still.
constexpr float JitterHoldMotionPixels=1.0f;float pacing_camera_motion=0;
std::uint64_t jitter_sequence=0,jitter_held_frames=0;bool pacing_camera_still=false;
// Rejected reconstruction frames per condition bit of temporal_reject_reason.
std::array<std::uint64_t,10> temporal_reject_counts{};

HRESULT PrepareGameTemporal(){
    if(temporal_shaders_ready)return S_OK;
    std::array<ComPtr<ID3DBlob>,4> shaders;ComPtr<ID3DBlob> compile_errors;
    const UINT flags=D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS|D3DCOMPILE_OPTIMIZATION_LEVEL3;
    for(UINT n=0;n<4;++n){const char* source=n<2?On12TemporalShader:On12TemporalCameraShader;compile_errors.Reset();
        const auto hr=D3DCompile(source,std::strlen(source),"on12-temporal-host",nullptr,nullptr,n%2?"PS":"VS",n%2?"ps_5_0":"vs_5_0",flags,0,&shaders[n],&compile_errors);
        if(FAILED(hr))return hr;}
    const auto hr=context->PrepareTemporal(shaders[0]->GetBufferPointer(),shaders[0]->GetBufferSize(),shaders[1]->GetBufferPointer(),shaders[1]->GetBufferSize(),
        shaders[2]->GetBufferPointer(),shaders[2]->GetBufferSize(),shaders[3]->GetBufferPointer(),shaders[3]->GetBufferSize());
    if(SUCCEEDED(hr))temporal_shaders_ready=true;return hr;
}
}
