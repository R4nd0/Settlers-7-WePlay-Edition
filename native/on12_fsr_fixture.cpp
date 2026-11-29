#include "on12_fsr_backend.h"
#include "on12_fsr_parameters.h"
#include "on12_reconstruction_depth_cases.h"
#include <cstdio>
#include <limits>
using namespace On12Graphics::Reconstruction;
namespace{unsigned checks=0;bool Check(bool okay,unsigned line){++checks;if(!okay)std::fprintf(stderr,"FSR CPU check failed at %u\n",line);return okay;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
}
int main(){
    BackendConfig config;config.render_width=config.render_height=64;config.output_width=config.output_height=96;
    REQUIRE(!ValidBackendConfig(config));config.color=ColorEncoding::Linear;REQUIRE(ValidBackendConfig(config));
    REQUIRE(FsrCreateFlags(config)==FFX_UPSCALE_ENABLE_AUTO_EXPOSURE&&FsrDispatchFlags(config)==0);
    config.color=ColorEncoding::Srgb;REQUIRE(ValidBackendConfig(config)&&FsrCreateFlags(config)==(FFX_UPSCALE_ENABLE_AUTO_EXPOSURE|FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE)&&FsrDispatchFlags(config)==FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB);
    config.color=ColorEncoding::Perceptual;REQUIRE(ValidBackendConfig(config)&&FsrCreateFlags(config)==(FFX_UPSCALE_ENABLE_AUTO_EXPOSURE|FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE)&&FsrDispatchFlags(config)==0);
    config.debug=true;config.depth_flags=Reversed|Infinite;REQUIRE(FsrCreateFlags(config)==(FFX_UPSCALE_ENABLE_AUTO_EXPOSURE|FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE|FFX_UPSCALE_ENABLE_DEBUG_CHECKING|FFX_UPSCALE_ENABLE_DEPTH_INVERTED|FFX_UPSCALE_ENABLE_DEPTH_INFINITE));config.debug=false;config.depth_flags=0;
    auto unknown=config;unknown.color=static_cast<ColorEncoding>(4);REQUIRE(!ValidBackendConfig(unknown));
    auto bad_config=config;bad_config.output_width=95;REQUIRE(!ValidBackendConfig(bad_config));bad_config=config;bad_config.depth_flags=4;REQUIRE(!ValidBackendConfig(bad_config));
    for(bool reversed:{false,true})for(bool infinite:{false,true})for(double yaw:{0.,.6}){
        const auto camera=DepthFixture::Camera(.1,1000,reversed,infinite,yaw,.003,3);float fov=0;REQUIRE(ProjectionFovY(camera,fov)&&std::fabs(fov-2*std::atan(1.f/1.7f))<1e-5);
        BackendFrame frame;REQUIRE(BuildDepth(camera,2000,64,64,frame.projection));config.depth_flags=frame.projection.parameters.flags;frame.fov_y=fov;
        frame.sequence=61;frame.epoch=1;frame.reset=true;frame.frame_ms=16.667f;frame.view_units_to_meters=1;REQUIRE(ValidBackendFrame(config,frame));
        auto bad=frame;bad.frame_ms=0;REQUIRE(!ValidBackendFrame(config,bad));bad=frame;bad.pre_exposure=0;REQUIRE(!ValidBackendFrame(config,bad));
        bad=frame;bad.view_units_to_meters=0;REQUIRE(!ValidBackendFrame(config,bad));bad=frame;bad.jitter_x=.6f;REQUIRE(!ValidBackendFrame(config,bad));
        bad=frame;bad.jitter_y=(std::numeric_limits<float>::quiet_NaN)();REQUIRE(!ValidBackendFrame(config,bad));
    }
    FsrBackend backend;REQUIRE(backend.Initialize(nullptr,L"invalid",config)==E_INVALIDARG&&backend.Shutdown()==S_OK);
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"sdk_loaded\":false,\"gpu_created\":false}\n",checks);return 0;
}
