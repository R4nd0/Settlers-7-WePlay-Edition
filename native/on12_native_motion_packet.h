#pragma once
#include "on12_native_mailbox.h"
#include "on12_pose_history.h"
#include "on12_motion_assets.h"
#include <memory>
#include <cmath>

namespace On12NativeMotion {
struct Configuration {
    DWORD size=56,version=1;std::uint64_t device12=0,resource12=0,cookie=0,assets=0,asset_bytes=0;DWORD flags=0,reserved=0;
};
struct Packet {
    DWORD size=5744,version=3;On12NativeMailbox::Message marker;
    std::uint64_t output12=0;DWORD width=0,height=0,proofs=0,flags=0;
    float jitter_x=0,jitter_y=0,confidence=0,reserved2=0;
    On12NativeMailbox::Geometry expected;On12Graphics::PackedShaderPose previous{};
};
template<size_t Bytes> struct LegacyPacketBytes {
    DWORD size=112+Bytes+sizeof(On12Graphics::PackedShaderPose),version=Bytes==736?1:2;On12NativeMailbox::Message marker;
    std::uint64_t output12=0;DWORD width=0,height=0,proofs=0,flags=0;
    float jitter_x=0,jitter_y=0,confidence=0,reserved2=0;
    std::array<unsigned char,Bytes> expected{};On12Graphics::PackedShaderPose previous{};
};
using LegacyPacket=LegacyPacketBytes<736>;
using LegacyPacketV2=LegacyPacketBytes<864>;
struct Statistics {
    DWORD size=80,version=1;std::uint64_t device12=0,resource12=0,cookie=0;
    std::uint64_t applied=0,restored=0,rejected=0,failures=0,last_frame=0;HRESULT result=S_OK;DWORD owner=0;
};
enum AutomaticKind:DWORD {AutomaticDraw=1,AutomaticEnd=2};
constexpr DWORD CameraMotionFrame=1;
struct Automatic {
    DWORD size=4536,version=1;On12NativeMailbox::Message marker;std::uint64_t output12=0,epoch=0;
    // reserved: 0 = every depth draw needs per-draw motion; CameraMotionFrame (1)
    // on the frame's first draw = static depth draws may stay untracked (their
    // motion comes from the camera reprojection in the reconstruction prepare).
    DWORD width=0,height=0,projection=0,kind=AutomaticDraw;float jitter_x=0,jitter_y=0,confidence=1;DWORD reserved=0;
    On12Graphics::ShaderPose current;
};
// Exact shader and colour-resource identity accompany every coverage draw.
// This is a diagnostic input; it does not establish complete scene coverage.
struct Reactive {
    DWORD size=176,version=1;On12NativeMailbox::Message marker;
    std::uint64_t output12=0,colour12=0,epoch=0;
    // grade: 0 = binary coverage (original). GradedReactive|water selects
    // alpha/additive-graded coverage and a water value of water/255.
    DWORD width=0,height=0,flags=0,grade=0;
    std::array<unsigned char,32> vertex_key{},pixel_key{};
};
static_assert(sizeof(Reactive)==176,"Native reactive submission ABI");
constexpr DWORD GradedReactive=0x80000000u;
// bits 0-7 water value, bits 8-15 particle coverage scale (0 = 1.0, else n/255).
inline bool ValidGrade(DWORD grade)noexcept{return !grade||((grade&GradedReactive)&&!(grade&0x7fff0000u)&&(grade&0xffu));}
inline float GradeParticleScale(DWORD grade)noexcept{const DWORD n=(grade>>8)&0xffu;return n?static_cast<float>(n)/255.0f:1.0f;}
enum class UnsupportedReason:UINT {GeometryBuffers,Instancing,VertexTextures,PixelPose,PixelTextures,Placement,IdentityCapacity,HistoryRejected,Count};
constexpr DWORD ReasonBit(UnsupportedReason reason){return 1u<<static_cast<UINT>(reason);}
struct UnsupportedSample {
    DWORD reasons=0,pose_status=0;std::uint64_t frame=0;
    std::array<char,65> vertex{},pixel{};DWORD vertex_samplers=0,pixel_samplers=0;
    On12NativeMailbox::Geometry geometry;
};
struct HistoryStatistics {
    DWORD size=1608,version=6;std::uint64_t device12=0,resource12=0,cookie=0;
    std::uint64_t first=0,previous=0,unsupported=0,conflicts=0,committed=0,aborted=0,ready_frame=0,fence_value=0;
    HRESULT result=S_OK;DWORD owner=0,frame_valid=0,reserved=0;
    std::array<char,65> missing_vertex{},missing_pixel{};
    std::uint64_t completed_sequence=0,completed_frame=0;
    // QPC elapsed ticks, including driver waits, not thread CPU time. Motion
    // includes upload/resolve; those nested measurements must not be summed.
    std::uint64_t pose_uploads=0,pose_upload_reuses=0,pose_upload_ticks=0;
    std::uint64_t motion_ticks=0,reactive_ticks=0,resolve_ticks=0,restore_ticks=0,qpc_frequency=0;
    // Reasons may overlap. Retain one bounded sample with logical resource
    // lifetime/version tokens, never raw geometry contents or staging pointers.
    std::array<std::uint64_t,static_cast<UINT>(UnsupportedReason::Count)> unsupported_reasons{};
    UnsupportedSample unsupported_sample;
    std::uint64_t instance_capture_attempts=0,instance_capture_bytes=0,instance_capture_ticks=0,instance_cache_hits=0;
};
inline bool HistoryLayout(DWORD size,DWORD version){return(size==sizeof(HistoryStatistics)&&version==6)||(size==1416&&version==5)||(size==1288&&version==4)||(size==328&&version==3)||(size==264&&version==2);}
static_assert(sizeof(UnsupportedSample)==1184&&sizeof(Automatic)==4536&&sizeof(HistoryStatistics)==1608
    &&offsetof(HistoryStatistics,pose_uploads)==264&&offsetof(HistoryStatistics,unsupported_reasons)==328,"Automatic pose history ABI");
static_assert(sizeof(Configuration)==56&&sizeof(Packet)==5744&&sizeof(LegacyPacket)==5456&&sizeof(LegacyPacketV2)==5584&&sizeof(Statistics)==80
    &&offsetof(Packet,expected)==112&&offsetof(LegacyPacket,expected)==112,"Native motion submission ABI");
struct ColourAutomatic;
struct Work {Packet packet;std::shared_ptr<const On12Graphics::MotionShaderAssets> assets;void* output=nullptr;std::shared_ptr<const Automatic> automatic;std::shared_ptr<const Reactive> reactive;
    // Internal worker-owned state only; these fields are never wire payloads.
    void* alpha_previous=nullptr;bool alpha_material=false;
    std::shared_ptr<const ColourAutomatic> colour;void* colour_reactive_output=nullptr;};
inline bool Valid(const Packet& packet)noexcept {
    if(packet.size!=sizeof(packet)||packet.version!=3||packet.flags>1||packet.reserved2!=0||!packet.output12
        ||!packet.width||packet.width>16384||!packet.height||packet.height>16384
        ||(packet.flags==0?packet.proofs!=On12Graphics::AllPoseProofs:(packet.proofs!=0||packet.confidence!=0))
        ||!std::isfinite(packet.jitter_x)||!std::isfinite(packet.jitter_y)||std::fabs(packet.jitter_x)>.5f||std::fabs(packet.jitter_y)>.5f
        ||!std::isfinite(packet.confidence)||packet.confidence<0||packet.confidence>1)return false;
    if(!packet.flags){auto geometry=packet.expected;On12NativeMailbox::QualifyBuffers(geometry);if(geometry.unsupported)return false;}
    if(!On12Graphics::FinitePoseFloats(packet.previous.data(),packet.previous.size()))return false;
    for(size_t n=1024;n<1088;++n)if(!On12Graphics::PackedPoseInteger(packet.previous[n]))return false;
    for(size_t n=1088;n<1152;n+=4){const auto first=On12Graphics::PoseFloatBits(packet.previous[n]);
        if(((first&0x7fffffffu)!=0&&first!=0x3f800000u)||(On12Graphics::PoseFloatBits(packet.previous[n+1])&0x7fffffffu)
            ||(On12Graphics::PoseFloatBits(packet.previous[n+2])&0x7fffffffu)||(On12Graphics::PoseFloatBits(packet.previous[n+3])&0x7fffffffu))return false;}
    return true;
}
template<size_t Bytes> inline bool Expand(const LegacyPacketBytes<Bytes>& legacy,Packet& current)noexcept {
    if(legacy.size!=sizeof(legacy)||legacy.version!=(Bytes==736?1u:2u))return false;current={};
    std::memcpy(&current,&legacy,offsetof(Packet,expected));current.size=sizeof(current);current.version=3;
    std::memcpy(&current.expected,legacy.expected.data(),legacy.expected.size());current.previous=legacy.previous;
    // Old packets cannot prove instance step rates or input bounds.
    if(Bytes==736&&!current.flags&&(current.expected.instance_mask||current.expected.draw.instances!=1))return false;
    return Valid(current);
}
template<size_t Bytes> inline bool Contract(const Packet& current,LegacyPacketBytes<Bytes>& legacy)noexcept {
    if(!Valid(current)||(Bytes==736&&(current.expected.instance_mask||current.expected.draw.instances!=1)))return false;legacy={};
    std::memcpy(&legacy,&current,offsetof(Packet,expected));legacy.size=sizeof(legacy);legacy.version=Bytes==736?1:2;
    std::memcpy(legacy.expected.data(),&current.expected,legacy.expected.size());legacy.previous=current.previous;return true;
}
inline bool SameGeometry(const On12NativeMailbox::Geometry& before,const On12NativeMailbox::Geometry& now)noexcept {
    auto qualified=now;On12NativeMailbox::QualifyBuffers(qualified);
    if(qualified.unsupported||before.layout!=now.layout||before.used_mask!=now.used_mask||before.instance_mask!=now.instance_mask
        ||std::memcmp(&before.draw,&now.draw,sizeof(now.draw)))return false;
    const auto same=[](const On12NativeMailbox::BufferStamp& a,const On12NativeMailbox::BufferStamp& b){return !a.unsupported&&!b.unsupported
        &&a.lifetime==b.lifetime&&a.version==b.version&&a.bytes==b.bytes&&a.offset==b.offset&&a.stride==b.stride;};
    for(DWORD n=0;n<16;++n)if(now.used_mask&(1u<<n)){
        const auto& a=before.vertices[n];const auto& b=now.vertices[n];
        const bool content=(now.instance_mask&(1u<<n))&&before.instance_contents[n]&&now.instance_contents[n];
        if(content){if(before.instance_contents[n]!=now.instance_contents[n]||a.unsupported||!a.version||a.lifetime!=b.lifetime||a.bytes!=b.bytes||a.stride!=b.stride)return false;}
        else if(!same(a,b))return false;
        if(before.instance_step_rates[n]!=now.instance_step_rates[n])return false;
        if((now.instance_mask&(1u<<n))&&before.stream_element_bytes[n]!=now.stream_element_bytes[n])return false;
    }
    return !now.draw.indices||same(before.index,now.index);
}
DWORD Configure(const Configuration&,std::shared_ptr<const On12Graphics::MotionShaderAssets>);
DWORD Queue(Packet&);
DWORD Queue(Automatic&);
DWORD Queue(Reactive&);
inline bool Valid(const Reactive& input)noexcept {
    const auto key=[](const auto& bytes){for(const auto value:bytes)if(value)return true;return false;};
    return input.size==sizeof(input)&&input.version==1&&input.output12&&input.colour12&&input.output12!=input.colour12&&input.epoch
        &&input.width&&input.width<=16384&&input.height&&input.height<=16384&&input.flags<=1&&ValidGrade(input.grade)&&key(input.vertex_key)&&key(input.pixel_key);
}
inline bool Valid(const Automatic& input)noexcept {
    return input.size==sizeof(input)&&input.version==1&&(input.kind==AutomaticDraw||input.kind==AutomaticEnd)&&input.output12&&input.epoch
        &&input.width&&input.width<=16384&&input.height&&input.height<=16384&&(input.projection==0||input.projection==12||input.projection==64)
        &&std::isfinite(input.jitter_x)&&std::isfinite(input.jitter_y)&&std::fabs(input.jitter_x)<=.5f&&std::fabs(input.jitter_y)<=.5f
        &&std::isfinite(input.confidence)&&input.confidence>=0&&input.confidence<=1&&input.reserved<=CameraMotionFrame;
}
bool Snapshot(Statistics&);
bool Snapshot(HistoryStatistics&);
void Report(const On12NativeMailbox::Message&,HRESULT,bool applied,bool restored);
void ReportHistory(const On12NativeMailbox::Message&,const HistoryStatistics&);
}
