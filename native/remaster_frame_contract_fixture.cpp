// ABI and rejection rules of the frame contract extension, built for x86 and x64.
#include "remaster_frame_contract.h"
#include <cstdio>
#include <limits>
using namespace On12Graphics::Remaster::Wire;
static unsigned checks=0,failures=0;
static void Check(bool value,const char* what){++checks;if(!value){++failures;std::fprintf(stderr,"FAILED %s\n",what);}}
template<class T,class F> static void Reject(T packet,F change,const char* what,bool(*valid)(const T&)){Check(valid(packet),"unchanged packet is valid");change(packet);Check(!valid(packet),what);}
static const Nonce nonce{1,2,3,4};
static ExtendPacket Offer(){ExtendPacket p;StampPacket(p,Extend,nonce);p.roles=(1u<<MaterialId)|(1u<<ShadowMask);p.fields=FieldMask;p.resources[MaterialId]=0x40;p.resources[ShadowMask]=0x44;return p;}
static ExtendedPacket Answer(){ExtendedPacket p;StampPacket(p,Extended,nonce);p.roles=1u<<ShadowMask;p.fields=HasSun|HasAmbient|HasCascades|HasClock|HasPreviousCamera|HasFog;p.passes=4;return p;}
static ExtrasPacket Frame(){ExtrasPacket p;StampPacket(p,Extras,nonce);p.sequence=7;p.epoch=2;p.roles=1u<<ShadowMask;p.fields=HasSun|HasAmbient|HasCascades|HasClock;p.cascades=3;p.sun_direction={.6f,0,.8f,0};p.clock_seconds=12;return p;}
int main(){
    const float nan=(std::numeric_limits<float>::quiet_NaN)();
    const auto offer=[](const ExtendPacket& p){return Valid(p,nonce);};const auto answer=[](const ExtendedPacket& p){return Valid(p,Offer(),nonce);};
    const auto extras=[](const ExtrasPacket& p){return Valid(p,Answer(),nonce,7,2);};
    const auto control=[](const ControlPacket& p){return Valid(p,nonce,3,4);};const auto report=[](const ReportPacket& p){return Valid(p,nonce);};
    Reject<ExtendPacket>(Offer(),[](auto& p){p.header.nonce[0]=9;},"foreign session",offer);
    Reject<ExtendPacket>(Offer(),[](auto& p){p.header.version=1;},"old header",offer);
    Reject<ExtendPacket>(Offer(),[](auto& p){p.version=Version+1;},"newer extension version",offer);Reject<ExtendPacket>(Offer(),[](auto& p){p.version=Version-1;},"older extension version",offer);
    Reject<ExtendPacket>(Offer(),[](auto& p){p.roles|=1u<<RoleCount;},"unknown role",offer);
    Reject<ExtendPacket>(Offer(),[](auto& p){p.fields|=FieldMask+1;},"unknown field",offer);
    Reject<ExtendPacket>(Offer(),[](auto& p){p.resources[PreGradeColor]=0x48;},"handle without role",offer);
    Reject<ExtendPacket>(Offer(),[](auto& p){p.resources[MaterialId]=0;},"role without handle",offer);
    Reject<ExtendPacket>(Offer(),[](auto& p){p.resources[MaterialId]=p.resources[ShadowMask];},"aliased handle",offer);
    Reject<ExtendPacket>(Offer(),[](auto& p){p.roles=p.fields=0;p.resources={};},"empty offer",offer);
    Reject<ExtendedPacket>(Answer(),[](auto& p){p.roles|=1u<<SurfaceNormal;},"answer widens roles",answer);
    Reject<ExtendedPacket>(Answer(),[](auto& p){p.passes=MaxPasses+1;},"too many passes",answer);
    Reject<ExtendedPacket>(Answer(),[](auto& p){p.result=-1;},"failure with accepted parts",answer);
    Reject<ExtrasPacket>(Frame(),[](auto& p){p.sequence=8;},"wrong frame",extras);
    Reject<ExtrasPacket>(Frame(),[](auto& p){p.epoch=1;},"wrong epoch",extras);
    Reject<ExtrasPacket>(Frame(),[](auto& p){p.roles|=1u<<MaterialId;},"role not agreed",extras);
    Reject<ExtrasPacket>(Frame(),[](auto& p){p.sun_direction={};},"zero sun direction",extras);
    Reject<ExtrasPacket>(Frame(),[=](auto& p){p.sun_diffuse[1]=nan;},"NaN sun colour",extras);
    Reject<ExtrasPacket>(Frame(),[=](auto& p){p.ambient[5][3]=nan;},"NaN ambient cube",extras);
    Reject<ExtrasPacket>(Frame(),[](auto& p){p.cascades=0;},"cascade bit without matrices",extras);
    Reject<ExtrasPacket>(Frame(),[](auto& p){p.cascades=5;},"too many cascades",extras);
    Reject<ExtrasPacket>(Frame(),[=](auto& p){p.cascade[2][15]=nan;},"NaN cascade",extras);
    Reject<ExtrasPacket>(Frame(),[](auto& p){p.clock_seconds=-1;},"negative clock",extras);
    {auto p=Frame();p.fields=0;p.roles=0;p.cascades=0;p.sun_direction={};Check(extras(p),"a frame may carry nothing");}
    ControlPacket c;StampPacket(c,PassControl,nonce);c.sequence=4;c.enabled=5;
    Reject<ControlPacket>(c,[](auto& p){p.sequence=3;},"stale control",control);Reject<ControlPacket>(c,[](auto& p){p.enabled=16;},"unknown pass",control);
    c.look=2;Reject<ControlPacket>(c,[](auto& p){p.look=3;},"unknown look",control);Reject<ControlPacket>(c,[](auto& p){p.reserved=1;},"control reserved",control);c.look=0;
    ReportPacket r;StampPacket(r,PassReport,nonce);r.count=4;r.ran=5;
    Reject<ReportPacket>(r,[](auto& p){p.ran=16;},"unknown pass ran",report);Reject<ReportPacket>(r,[=](auto& p){p.milliseconds[0]=nan;},"NaN timing",report);
    // The running protocol is untouched and rejects the new packets.
    {namespace W=On12Graphics::Reconstruction::WorkerWire;W::Timeline t;W::Frame f;W::Stamp(f,Type::Frame,nonce);f.sequence=1;f.epoch=1;f.ready_value=1;f.done_value=1;f.flags=1;f.depth_scale=1;f.frame_ms=16;f.units_to_meters=.01f;
        Check(t.Accept(f,nonce),"base frame accepted");f.header.type=Extras;Check(!t.Accept(f,nonce),"extras are not a frame");}
    std::printf("{\"format\":\"s7-remaster-frame-contract-v1\",\"pointer_bytes\":%zu,\"checks\":%u,\"failures\":%u,\"extras_bytes\":%zu}\n",sizeof(void*),checks,failures,sizeof(ExtrasPacket));
    return failures?1:0;
}
