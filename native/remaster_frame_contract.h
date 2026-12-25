#pragma once
// Host -> worker extension of the reconstruction protocol: the frame inputs
// native remaster passes need beyond colour, depth, motion and reactive mask.
// Specification: docs/REMASTER-FRAME-CONTRACT.md. Not sent by the product yet.
//
// Existing packets keep their size, version and meaning. A host sends Extend
// only after Bound and only to a worker of the same build; the worker answers
// Extended with the parts it accepted. Then each Frame may be preceded by one
// Extras packet with the same sequence and epoch. A missing Extras packet or an
// unset bit switches the dependent passes off for that frame, nothing else.
#include "on12_reconstruction_worker_protocol.h"

namespace On12Graphics::Remaster::Wire {
using Header=Reconstruction::Wire::Header;using Type=Reconstruction::Wire::Type;using Nonce=Reconstruction::Wire::Nonce;
constexpr std::uint32_t Version=5,HeaderVersion=2,MaxPasses=24,MaxCascades=4;
// Types 1..12 are in use; 13..31 stay free for the presentation protocol.
inline constexpr Type Extend=static_cast<Type>(32),Extended=static_cast<Type>(33),Extras=static_cast<Type>(34),PassControl=static_cast<Type>(35),PassReport=static_cast<Type>(36);
// Optional shared textures, all at render size, producer-owned, same ready/done
// fences as the base roles. Comment: DXGI format and content.
enum Role:std::uint32_t {
    PreGradeColor,    // R16G16B16A16_FLOAT; scene before depth of field, shafts, glow and grade
    MaterialId,       // R8_UINT, enum Material
    SurfaceNormal,    // R10G10B10A2_UNORM; world normal*.5+.5, alpha 1 where valid
    ShadowMask,       // R8_UNORM; 1 = sunlit
    EngineOcclusion,  // R8_UNORM; the game's own ambient occlusion
    RoleCount
};
enum class Material:std::uint8_t {Unknown,Terrain,Cliff,Entity,Clutter,Tree,Mountain,Water,Sky,Decal,Particle,Count};
enum Field:std::uint32_t {HasSun=1,HasAmbient=2,HasFog=4,HasCascades=8,HasPreviousCamera=16,HasClock=32,HasSunMask=64,StillView=128,FieldMask=255};
// HasSunMask: the alpha of the colour texture of this frame is the game's own shadow
// result, 1 = sunlit. Without the bit alpha has no meaning.
// StillView: no content of a frame. Agreed when the worker calms the picture of a still
// view with a running jitter (on12_fsr_still.h); the host then need not repeat one phase.
#pragma pack(push,8)
struct ExtendPacket {Header header;std::uint32_t version=Version,roles=0,fields=0,reserved=0;std::array<std::uint64_t,RoleCount> resources{};};
struct ExtendedPacket {Header header;std::int32_t result=0;std::uint32_t version=Version,roles=0,fields=0,passes=0,reserved=0;};
struct ExtrasPacket {
    Header header;std::uint64_t sequence=0,epoch=0;
    std::uint32_t fields=0,roles=0;               // what this frame really carries
    std::uint32_t cascades=0,reserved=0;
    std::array<float,4> sun_direction{};          // PS c5; world, surface -> sun, unit length; w = 0
    std::array<float,4> sun_diffuse{},sun_specular{},sky{};             // PS c6, c7, c8, as the game's shaders use them
    std::array<std::array<float,4>,6> ambient{};  // PS c12..c17, ambient cube: +x -x +y -y +z -z as uploaded
    std::array<float,4> fog{},fog_colour{};       // PS c11, c22
    std::array<float,4> shadow_factor{};          // PS c2
    std::array<float,16> previous_camera{};       // world -> clip of the previous frame, unjittered
    std::array<std::array<float,16>,MaxCascades> cascade{};             // world -> shadow texture
    double clock_seconds=0;                       // animation time, not simulation state
};
inline constexpr std::uint32_t Looks=3;
struct ControlPacket {Header header;std::uint64_t sequence=0;std::uint32_t enabled=0,view=0,look=0,reserved=0;}; // bit = pass index in graph order; look 0 default, 1 subtle, 2 strong
struct ReportPacket {Header header;std::uint64_t sequence=0;std::int32_t result=0;std::uint32_t ran=0,count=0,reserved=0;std::array<float,MaxPasses> milliseconds{};};
#pragma pack(pop)
static_assert(sizeof(ExtendPacket)==96&&sizeof(ExtendedPacket)==64&&sizeof(ControlPacket)==64&&sizeof(ReportPacket)==160,"Remaster wire ABI");
static_assert(sizeof(ExtrasPacket)==608&&offsetof(ExtrasPacket,sun_direction)==72&&offsetof(ExtrasPacket,previous_camera)==280&&offsetof(ExtrasPacket,clock_seconds)==600,"Remaster frame extras ABI");

template<class T> inline void StampPacket(T& p,Type type,const Nonce& nonce){p.header.size=sizeof(T);p.header.version=HeaderVersion;p.header.type=type;p.header.nonce=nonce;}
inline bool Valid(const ExtendPacket& p,const Nonce& nonce)noexcept {
    if(!Reconstruction::WorkerWire::Valid(p.header,Extend,sizeof(p),nonce)||p.version!=Version||p.reserved||p.roles>>RoleCount||p.fields&~static_cast<std::uint32_t>(FieldMask)||!(p.roles|p.fields))return false;
    for(std::uint32_t n=0;n<RoleCount;++n){if(((p.roles>>n)&1)!=(p.resources[n]?1u:0u)||(p.resources[n]&&!Reconstruction::Wire::Handle(p.resources[n])))return false;
        for(std::uint32_t k=0;k<n;++k)if(p.resources[n]&&p.resources[n]==p.resources[k])return false;}
    return true;
}
// The answer may only narrow the offer.
inline bool Valid(const ExtendedPacket& p,const ExtendPacket& offer,const Nonce& nonce)noexcept {
    return Reconstruction::WorkerWire::Valid(p.header,Extended,sizeof(p),nonce)&&p.version==offer.version&&!p.reserved&&p.passes<=MaxPasses&&!(p.roles&~offer.roles)&&!(p.fields&~offer.fields)&&(p.result>=0||!(p.roles|p.fields));
}
inline bool Finite(const float* values,std::size_t count,float limit=1e9f)noexcept{for(std::size_t n=0;n<count;++n)if(!std::isfinite(values[n])||std::fabs(values[n])>limit)return false;return true;}
// `next` and `epoch` are the values of the Frame packet that will follow.
inline bool Valid(const ExtrasPacket& p,const ExtendedPacket& agreed,const Nonce& nonce,std::uint64_t next,std::uint64_t epoch)noexcept {
    if(!Reconstruction::WorkerWire::Valid(p.header,Extras,sizeof(p),nonce)||p.reserved||p.sequence!=next||p.epoch!=epoch||(p.fields&~agreed.fields)||(p.roles&~agreed.roles)
        ||p.cascades>MaxCascades||((p.fields&HasCascades)!=0)!=(p.cascades!=0))return false;
    if(p.fields&HasSun){double n=0;for(unsigned c=0;c<3;++c)n+=static_cast<double>(p.sun_direction[c])*p.sun_direction[c];
        if(!(n>.98&&n<1.02)||!Finite(p.sun_direction.data(),4)||!Finite(p.sun_diffuse.data(),4)||!Finite(p.sun_specular.data(),4))return false;}
    if(p.fields&HasAmbient){if(!Finite(p.sky.data(),4))return false;for(const auto& side:p.ambient)if(!Finite(side.data(),4))return false;}
    if(p.fields&HasFog&&(!Finite(p.fog.data(),4)||!Finite(p.fog_colour.data(),4)))return false;
    if(p.fields&HasPreviousCamera&&!Finite(p.previous_camera.data(),16))return false;
    for(std::uint32_t n=0;n<p.cascades;++n)if(!Finite(p.cascade[n].data(),16))return false;
    return !(p.fields&HasClock)||(std::isfinite(p.clock_seconds)&&p.clock_seconds>=0);
}
inline bool Valid(const ControlPacket& p,const Nonce& nonce,std::uint64_t previous,std::uint32_t passes)noexcept {
    return Reconstruction::WorkerWire::Valid(p.header,PassControl,sizeof(p),nonce)&&p.sequence>previous&&passes<=MaxPasses&&!(p.enabled>>passes)&&p.view<=3&&p.look<Looks&&!p.reserved;
}
inline bool Valid(const ReportPacket& p,const Nonce& nonce)noexcept {
    if(!Reconstruction::WorkerWire::Valid(p.header,PassReport,sizeof(p),nonce)||p.reserved||p.count>MaxPasses||p.ran>>p.count)return false;
    for(float v:p.milliseconds)if(!std::isfinite(v)||v<0)return false;return true;
}
}
