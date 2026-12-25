#pragma once
#include "on12_reconstruction_depth.h"
#include <windows.h>
#include <d3d12.h>
#include <limits>

namespace On12Graphics::Reconstruction {
// Perceptual carries display-encoded LDR without asserting a specific transfer
// curve. Use Srgb only when the source's exact sRGB transfer is established.
enum class ColorEncoding:std::uint32_t {Unknown=0,Linear=1,Srgb=2,Perceptual=3};
struct BackendConfig {
    std::uint32_t render_width=0,render_height=0,output_width=0,output_height=0,depth_flags=0;
    ColorEncoding color=ColorEncoding::Unknown;bool debug=false;
    std::uint32_t jitter_phases=0;  // cycle of the running jitter; 0: no calm still view (on12_fsr_still.h)
};
struct BackendFrame {
    // Caller retains resources until the committed GPU fence completes. All
    // inputs enter/leave in NON_PIXEL_SHADER_RESOURCE; output stays UAV.
    // SDK alpha is not a preserved scene channel. The final scene compositor
    // must restore the source alpha before the native UI draws.
    ID3D12Resource* color=nullptr;ID3D12Resource* depth=nullptr;ID3D12Resource* motion=nullptr;
    ID3D12Resource* reactive=nullptr;ID3D12Resource* output=nullptr;
    DepthProjection projection;std::uint64_t sequence=0,epoch=0;
    // Actual geometry displacement in render pixels; not an additional offset.
    float jitter_x=0,jitter_y=0,frame_ms=0,pre_exposure=1,fov_y=0,view_units_to_meters=0;
    bool reset=false;
    // For the still view: the game's picture before the remaster passes, how far the
    // camera moved since the last frame at most (render pixels), whether the passes changed,
    // and whether they change the light slowly all the time.
    ID3D12Resource* game=nullptr;float camera_pixels=(std::numeric_limits<float>::infinity)();bool look_changed=false;std::array<float,3> drift{};
    bool camera_moves=false;  // the camera differs from the last frame's, however little
};
inline bool ValidBackendConfig(const BackendConfig& c)noexcept {
    return c.render_width&&c.render_height&&c.output_width>=c.render_width&&c.output_height>=c.render_height
        &&c.output_width<=16384&&c.output_height<=16384&&static_cast<std::uint64_t>(c.render_width)*c.output_height==static_cast<std::uint64_t>(c.render_height)*c.output_width
        &&c.depth_flags<=3&&(c.color==ColorEncoding::Linear||c.color==ColorEncoding::Srgb||c.color==ColorEncoding::Perceptual);
}
inline bool ProjectionFovY(const std::array<float,16>& matrix,float& output)noexcept {
    output=0;for(float value:matrix)if(!std::isfinite(value))return false;double norm=0,dot=0,vertical=0;
    for(unsigned c=0;c<3;++c){const double w=matrix[c*4+3],y=matrix[c*4+1];norm+=w*w;dot+=w*y;vertical+=y*y;}
    if(std::fabs(norm-1)>0.001)return false;const double scale=vertical-dot*dot/norm;
    if(!std::isfinite(scale)||scale<=1e-8)return false;output=static_cast<float>(2*std::atan(1/std::sqrt(scale)));return output>0&&output<3.14159265f;
}
inline bool ValidBackendFrame(const BackendConfig& c,const BackendFrame& f)noexcept {
    return ValidBackendConfig(c)&&f.sequence&&f.epoch&&ValidDepth(f.projection.parameters)
        &&f.projection.parameters.width==c.render_width&&f.projection.parameters.height==c.render_height&&f.projection.parameters.flags==c.depth_flags
        &&std::isfinite(f.projection.near_plane)&&f.projection.near_plane>0
        &&((c.depth_flags&Infinite)?f.projection.far_plane==0:std::isfinite(f.projection.far_plane)&&f.projection.far_plane>f.projection.near_plane)
        &&std::isfinite(f.jitter_x)&&std::isfinite(f.jitter_y)&&std::fabs(f.jitter_x)<=.5f&&std::fabs(f.jitter_y)<=.5f
        &&std::isfinite(f.frame_ms)&&f.frame_ms>0&&f.frame_ms<=10000&&std::isfinite(f.pre_exposure)&&f.pre_exposure>0
        &&std::isfinite(f.fov_y)&&f.fov_y>0&&f.fov_y<3.14159265f&&std::isfinite(f.view_units_to_meters)&&f.view_units_to_meters>0;
}
}
