#include "on12_dlss_backend.h"
#include "on12_dlss_parameters.h"
#include "on12_reconstruction_depth_cases.h"
#include <cstdio>
#include <limits>
using namespace On12Graphics::Reconstruction;
namespace {unsigned checks=0;bool Check(bool value){++checks;return value;}}
int main(){
    BackendConfig c;c.render_width=640;c.render_height=360;c.output_width=960;c.output_height=540;c.color=ColorEncoding::Srgb;
    NVSDK_NGX_DLSS_Create_Params create{};
    if(!Check(DlssCreateParameters(c,NVSDK_NGX_PerfQuality_Value_MaxQuality,create))||!Check(create.Feature.InWidth==640&&create.Feature.InHeight==360&&create.Feature.InTargetWidth==960&&create.Feature.InTargetHeight==540)
        ||!Check(create.InFeatureCreateFlags==(NVSDK_NGX_DLSS_Feature_Flags_MVLowRes|NVSDK_NGX_DLSS_Feature_Flags_AutoExposure))||!Check(!create.InEnableOutputSubrects))return 1;
    c.color=ColorEncoding::Linear;c.depth_flags=Reversed;
    if(!Check(DlssCreateParameters(c,NVSDK_NGX_PerfQuality_Value_MaxQuality,create))||!Check((create.InFeatureCreateFlags&NVSDK_NGX_DLSS_Feature_Flags_IsHDR)!=0)
        ||!Check((create.InFeatureCreateFlags&NVSDK_NGX_DLSS_Feature_Flags_DepthInverted)!=0)||!Check(!(create.InFeatureCreateFlags&NVSDK_NGX_DLSS_Feature_Flags_MVJittered))||!Check(!(create.InFeatureCreateFlags&NVSDK_NGX_DLSS_Feature_Flags_AlphaUpscaling)))return 1;
    BackendFrame f;const auto camera=DepthFixture::Camera(.1,1000,true,false,0,0,0);
    if(!Check(BuildDepth(camera,2000,640,360,f.projection)&&ProjectionFovY(camera,f.fov_y)))return 1;
    f.sequence=1;f.epoch=1;f.reset=true;f.jitter_x=.25f;f.jitter_y=-.375f;f.frame_ms=16.667f;f.pre_exposure=2;f.view_units_to_meters=.01f;
    f.color=reinterpret_cast<ID3D12Resource*>(static_cast<std::uintptr_t>(0x1000));f.output=reinterpret_cast<ID3D12Resource*>(static_cast<std::uintptr_t>(0x2000));f.depth=reinterpret_cast<ID3D12Resource*>(static_cast<std::uintptr_t>(0x3000));f.motion=reinterpret_cast<ID3D12Resource*>(static_cast<std::uintptr_t>(0x4000));f.reactive=reinterpret_cast<ID3D12Resource*>(static_cast<std::uintptr_t>(0x5000));
    NVSDK_NGX_D3D12_DLSS_Eval_Params evaluated{};
    if(!Check(DlssEvaluationParameters(c,f,evaluated))||!Check(evaluated.Feature.pInColor==f.color&&evaluated.Feature.pInOutput==f.output&&evaluated.pInDepth==f.depth&&evaluated.pInMotionVectors==f.motion)
        ||!Check(evaluated.InJitterOffsetX==.25f&&evaluated.InJitterOffsetY==-.375f&&evaluated.InMVScaleX==1&&evaluated.InMVScaleY==1)
        ||!Check(evaluated.InReset==1&&evaluated.InPreExposure==2&&evaluated.InExposureScale==1)||!Check(evaluated.InRenderSubrectDimensions.Width==640&&evaluated.InRenderSubrectDimensions.Height==360)
        ||!Check(evaluated.pInBiasCurrentColorMask==nullptr&&evaluated.pInTransparencyMask==nullptr&&evaluated.pInExposureTexture==nullptr)||!Check(evaluated.Feature.InSharpness==0&&evaluated.InFrameTimeDeltaInMsec==f.frame_ms))return 1;
    c.color=ColorEncoding::Srgb;if(!Check(DlssEvaluationParameters(c,f,evaluated)&&evaluated.InPreExposure==1))return 1;
    c.color=ColorEncoding::Perceptual;if(!Check(DlssEvaluationParameters(c,f,evaluated)&&evaluated.InPreExposure==1)
        ||!Check(DlssCreateParameters(c,NVSDK_NGX_PerfQuality_Value_MaxQuality,create)&&!(create.InFeatureCreateFlags&NVSDK_NGX_DLSS_Feature_Flags_IsHDR)))return 1;
    for(unsigned n=0;n<8;++n){auto bad=f;switch(n){case 0:bad.sequence=0;break;case 1:bad.epoch=0;break;case 2:bad.jitter_x=.6f;break;case 3:bad.jitter_y=std::numeric_limits<float>::quiet_NaN();break;case 4:bad.frame_ms=0;break;case 5:bad.pre_exposure=0;break;case 6:bad.view_units_to_meters=0;break;default:bad.projection.parameters.width=639;break;}
        if(!Check(!DlssEvaluationParameters(c,bad,evaluated)))return 1;}
    if(!Check(!DlssCreateParameters(c,NVSDK_NGX_PerfQuality_Value_DLAA,create)))return 1;
    c.output_width=c.render_width;c.output_height=c.render_height;
    if(!Check(DlssCreateParameters(c,NVSDK_NGX_PerfQuality_Value_DLAA,create))
        ||!Check(create.Feature.InPerfQualityValue==NVSDK_NGX_PerfQuality_Value_DLAA&&create.Feature.InWidth==create.Feature.InTargetWidth&&create.Feature.InHeight==create.Feature.InTargetHeight)
        ||!Check(!DlssCreateParameters(c,NVSDK_NGX_PerfQuality_Value_MaxQuality,create)))return 1;
    c.color=ColorEncoding::Unknown;if(!Check(!DlssCreateParameters(c,NVSDK_NGX_PerfQuality_Value_MaxQuality,create)))return 1;
    DlssBackend backend;if(!Check(backend.Initialize(nullptr,L"invalid",L"invalid",c)==E_INVALIDARG)||!Check(backend.Record(nullptr,f)==E_INVALIDARG)||!Check(backend.Commit(nullptr,1)==E_INVALIDARG)||!Check(backend.Shutdown()==S_OK))return 1;
    std::printf("{\"passed\":true,\"cpu_only\":true,\"gpu_created\":false,\"checks\":%u,\"alpha_external\":true,\"reactive_not_reinterpreted\":true}\n",checks);return 0;
}
