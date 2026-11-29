#pragma once
#include "on12_reconstruction_backend.h"
#pragma warning(push,0)
#include <upscalers/include/ffx_upscale.h>
#pragma warning(pop)

namespace On12Graphics::Reconstruction {
inline std::uint32_t FsrCreateFlags(const BackendConfig& c)noexcept {
    std::uint32_t flags=FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
    if(c.debug)flags|=FFX_UPSCALE_ENABLE_DEBUG_CHECKING;
    if(c.depth_flags&Reversed)flags|=FFX_UPSCALE_ENABLE_DEPTH_INVERTED;
    if(c.depth_flags&Infinite)flags|=FFX_UPSCALE_ENABLE_DEPTH_INFINITE;
    if(c.color==ColorEncoding::Srgb||c.color==ColorEncoding::Perceptual)flags|=FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
    return flags;
}
inline std::uint32_t FsrDispatchFlags(const BackendConfig& c)noexcept {
    return c.color==ColorEncoding::Srgb?FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB:0;
}
}
