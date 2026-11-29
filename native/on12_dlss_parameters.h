#pragma once
#include "on12_reconstruction_backend.h"
#pragma warning(push,0)
#include <nvsdk_ngx_helpers_d3d.h>
#pragma warning(pop)

namespace On12Graphics::Reconstruction {
inline bool DlssQualityMatchesExtent(const BackendConfig& c,NVSDK_NGX_PerfQuality_Value quality)noexcept {
    const bool native=c.render_width==c.output_width&&c.render_height==c.output_height;
    return ValidBackendConfig(c)&&quality>=NVSDK_NGX_PerfQuality_Value_MaxPerf&&quality<=NVSDK_NGX_PerfQuality_Value_DLAA
        &&native==(quality==NVSDK_NGX_PerfQuality_Value_DLAA);
}
inline bool DlssCreateParameters(const BackendConfig& c,NVSDK_NGX_PerfQuality_Value quality,NVSDK_NGX_DLSS_Create_Params& out)noexcept {
    if(!DlssQualityMatchesExtent(c,quality))return false;
    out={};out.Feature.InWidth=c.render_width;out.Feature.InHeight=c.render_height;out.Feature.InTargetWidth=c.output_width;out.Feature.InTargetHeight=c.output_height;out.Feature.InPerfQualityValue=quality;
    out.InFeatureCreateFlags=NVSDK_NGX_DLSS_Feature_Flags_MVLowRes|NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
    if(c.color==ColorEncoding::Linear)out.InFeatureCreateFlags|=NVSDK_NGX_DLSS_Feature_Flags_IsHDR;
    if(c.depth_flags&Reversed)out.InFeatureCreateFlags|=NVSDK_NGX_DLSS_Feature_Flags_DepthInverted;
    // Source alpha is restored by our compositor. Motion vectors are already
    // unjittered current-to-previous render pixels; MVJittered stays disabled.
    return true;
}
inline bool DlssEvaluationParameters(const BackendConfig& c,const BackendFrame& f,NVSDK_NGX_D3D12_DLSS_Eval_Params& out)noexcept {
    if(!ValidBackendFrame(c,f))return false;
    out={};out.Feature.pInColor=f.color;out.Feature.pInOutput=f.output;out.pInDepth=f.depth;out.pInMotionVectors=f.motion;
    out.InJitterOffsetX=f.jitter_x;out.InJitterOffsetY=f.jitter_y;out.InRenderSubrectDimensions={c.render_width,c.render_height};out.InReset=f.reset?1:0;
    out.InMVScaleX=out.InMVScaleY=1;out.InPreExposure=c.color==ColorEncoding::Linear?f.pre_exposure:1;out.InExposureScale=1;out.InFrameTimeDeltaInMsec=f.frame_ms;
    // FSR's reactive mask is not NVIDIA's asset-specific BiasCurrentColor mask.
    // Keep unknown/current-only pixels protected by the shared final compositor.
    return true;
}
}
