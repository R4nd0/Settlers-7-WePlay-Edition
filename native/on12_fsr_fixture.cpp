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
    REQUIRE(FsrCreateFlags(config)==0&&FsrDispatchFlags(config)==0);
    config.color=ColorEncoding::Srgb;REQUIRE(ValidBackendConfig(config)&&FsrCreateFlags(config)==FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE&&FsrDispatchFlags(config)==FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB);
    config.color=ColorEncoding::Perceptual;REQUIRE(ValidBackendConfig(config)&&FsrCreateFlags(config)==FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE&&FsrDispatchFlags(config)==0);
    config.debug=true;config.depth_flags=Reversed|Infinite;REQUIRE(FsrCreateFlags(config)==(FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE|FFX_UPSCALE_ENABLE_DEBUG_CHECKING|FFX_UPSCALE_ENABLE_DEPTH_INVERTED|FFX_UPSCALE_ENABLE_DEPTH_INFINITE));config.debug=false;config.depth_flags=0;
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
    // Which version runs: the SDK's list decides, every version passed over is named.
    const std::vector<std::string> all{"2.3.4","4.1.2","3.1.6"},older{"3.1.6","2.3.4"};const auto families=[](const std::vector<FsrStep>& plan){unsigned order=0;for(const auto& s:plan)order=order*10+s.family;return order;};
    auto plan=PlanFsr(all,FsrSelection::Automatic);REQUIRE(families(plan)==432&&plan[0].offered&&plan[0].index==1&&plan[1].index==2&&plan[2].index==0);
    plan=PlanFsr(older,FsrSelection::Automatic);REQUIRE(families(plan)==432&&!plan[0].offered&&plan[1].offered&&plan[1].index==0);
    REQUIRE(families(PlanFsr(all,FsrSelection::MachineLearning41))==432&&families(PlanFsr(all,FsrSelection::Analytic31))==342&&families(PlanFsr(all,FsrSelection::Fsr23))==243);
    const FsrTuning tuned;REQUIRE(FsrSharpness(-1,tuned,0,16,false)==1.f&&FsrSharpness(1,tuned,5,16,true)==.65f);  // the first picture and a cut: at once
    float sharp=1;for(int n=0;n<3;++n){const float next=FsrSharpness(sharp,tuned,5,16,false);REQUIRE(next<sharp&&next>.65f);sharp=next;}
    for(int n=0;n<20;++n)sharp=FsrSharpness(sharp,tuned,5,16,false);REQUIRE(sharp==.65f);
    for(int n=0;n<10;++n)sharp=FsrSharpness(sharp,tuned,0,16,false);REQUIRE(sharp>.72f&&sharp<.74f);
    for(int n=0;n<30;++n)sharp=FsrSharpness(sharp,tuned,0,16,false);REQUIRE(sharp==1.f);
    plan=PlanFsr({"3.1.6","3.1.10","3.0.9"},FsrSelection::Automatic);REQUIRE(plan[1].offered&&plan[1].index==1);
    plan=PlanFsr({"","unknown","5.0.0"},FsrSelection::Automatic);REQUIRE(!plan[0].offered&&!plan[1].offered&&!plan[2].offered);
    REQUIRE(FsrFamily("4.1.2")==4&&FsrFamily("3.1.6")==3&&FsrFamily("2.3.4")==2&&!FsrFamily("")&&!FsrFamily("41")&&!FsrFamily("5.0.0"));
    REQUIRE(FsrDescription("4.1.2",{})=="4.1.2"&&FsrDescription("2.3.4",{{4,0},{3,3}})=="2.3.4 (4.1 not offered, 3.1 failed 3)"&&FsrDescription("3.1.6",{{2,0xffffffffu},{4,0xffffffffu}}).size()<64);
    FsrBackend backend;REQUIRE(backend.Initialize(nullptr,L"invalid",config)==E_INVALIDARG&&backend.Shutdown()==S_OK);
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"sdk_loaded\":false,\"gpu_created\":false}\n",checks);return 0;
}
