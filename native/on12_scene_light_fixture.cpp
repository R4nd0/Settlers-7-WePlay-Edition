// Acceptance rules of the light constant tap and the packet it fills. x86.
#include "on12_scene_light.h"
#include <cstdio>
#include <limits>
using namespace On12Graphics;namespace X=Remaster::Wire;
static unsigned checks=0,failures=0;
static void Check(bool value,const char* what){++checks;if(!value){++failures;std::fprintf(stderr,"FAILED %s\n",what);}}
// World-to-clip of a camera at `eye` looking along -y and down (row vectors).
static std::array<float,16> Camera(const float (&eye)[3]){
    const double f[3]{0,-.8,-.6},r[3]{1,0,0},u[3]{0,-.6,.8};std::array<float,16> m{};const double sx=1.2,sy=2.1,a=1.0001,b=-100.01;
    const auto put=[&](unsigned j,const double* axis,double scale){double d=0;for(unsigned i=0;i<3;++i){m[i*4+j]=static_cast<float>(axis[i]*scale);d-=axis[i]*scale*eye[i];}m[12+j]=static_cast<float>(d);};
    put(0,r,sx);put(1,u,sy);put(2,f,a);m[14]+=static_cast<float>(b);put(3,f,1);return m;}
int main(){
    const float eye[3]{66000,85500,7200};const auto camera=Camera(eye);SceneLight::Block block{};
    for(unsigned n=0;n<SceneLight::Registers;++n)block[n]={n+.1f,n+.2f,n+.3f,n+.4f};
    block[3]={eye[0]+.3f,eye[1]-.3f,eye[2],1};block[5]={-.5417f,-.5417f,.6428f,0};
    SceneLight light;Check(SceneLight::Read(block,camera,light)==SceneLight::Accepted,"main view");
    Check(light.fields==(X::HasSun|X::HasAmbient|X::HasFog),"fields");Check(light.shadow_factor==block[2]&&light.sun_diffuse==block[6]&&light.sun_specular==block[7]&&light.sky==block[8]&&light.fog==std::array<float,4>{}&&light.fog_colour==block[22],"registers");
    for(unsigned n=0;n<6;++n)Check(light.ambient[n]==block[12+n],"ambient cube");
    const auto expect=[&](SceneLight::Result wanted,auto change,const char* what){auto b=block;auto c=camera;change(b,c);SceneLight l;Check(SceneLight::Read(b,c,l)==wanted&&!l.fields,what);};
    expect(SceneLight::OtherView,[](auto& b,auto&){b[3][0]+=2;},"camera two units away");
    expect(SceneLight::OtherView,[](auto& b,auto&){b[3]={};},"no eye position");
    expect(SceneLight::NoSun,[](auto& b,auto&){b[5][2]=.7f;},"direction too long");
    expect(SceneLight::NoSun,[](auto& b,auto&){b[5]={};},"no direction");
    expect(SceneLight::NotFinite,[](auto& b,auto&){b[22][1]=(std::numeric_limits<float>::quiet_NaN)();},"NaN fog colour");
    expect(SceneLight::NotFinite,[](auto& b,auto&){b[14][0]=(std::numeric_limits<float>::infinity)();},"infinite ambient");
    expect(SceneLight::NoCamera,[](auto&,auto& c){c={};},"no camera");
    // The packet passes the worker's own check for exactly this frame.
    const X::Nonce nonce{1,2,3,4};X::ExtendPacket offer;X::StampPacket(offer,X::Extend,nonce);offer.fields=light.fields;Check(X::Valid(offer,nonce),"offer");
    X::ExtendedPacket answer;X::StampPacket(answer,X::Extended,nonce);answer.fields=offer.fields;answer.passes=8;Check(X::Valid(answer,offer,nonce),"answer");
    X::ExtrasPacket extras;X::StampPacket(extras,X::Extras,nonce);extras.sequence=5;extras.epoch=2;light.Fill(extras,answer.fields);
    Check(X::Valid(extras,answer,nonce,5,2)&&extras.fields==answer.fields&&extras.fog_colour==block[22]&&extras.ambient[5]==block[17],"extras");Check(!X::Valid(extras,answer,nonce,6,2),"extras of another frame");
    X::ExtrasPacket empty;X::StampPacket(empty,X::Extras,nonce);empty.sequence=5;empty.epoch=2;SceneLight{}.Fill(empty,answer.fields);Check(X::Valid(empty,answer,nonce,5,2)&&!empty.fields,"frame without light");
    std::printf("{\"format\":\"s7-on12-scene-light-v1\",\"checks\":%u,\"failures\":%u}\n",checks,failures);return failures?1:0;
}
