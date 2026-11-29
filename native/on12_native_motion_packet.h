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
    DWORD size=5456,version=1;On12NativeMailbox::Message marker;
    std::uint64_t output12=0;DWORD width=0,height=0,proofs=0,reserved=0;
    float jitter_x=0,jitter_y=0,confidence=0,reserved2=0;
    On12NativeMailbox::Geometry expected;On12Graphics::PackedShaderPose previous{};
};
struct Statistics {
    DWORD size=80,version=1;std::uint64_t device12=0,resource12=0,cookie=0;
    std::uint64_t applied=0,restored=0,rejected=0,failures=0,last_frame=0;HRESULT result=S_OK;DWORD owner=0;
};
static_assert(sizeof(Configuration)==56&&sizeof(Packet)==5456&&sizeof(Statistics)==80,"Native motion submission ABI");
struct Work {Packet packet;std::shared_ptr<const On12Graphics::MotionShaderAssets> assets;void* output=nullptr;};
inline bool Valid(const Packet& packet)noexcept {
    if(packet.size!=sizeof(packet)||packet.version!=1||packet.reserved||packet.reserved2!=0||!packet.output12
        ||!packet.width||packet.width>16384||!packet.height||packet.height>16384||packet.proofs!=On12Graphics::AllPoseProofs
        ||!std::isfinite(packet.jitter_x)||!std::isfinite(packet.jitter_y)||std::fabs(packet.jitter_x)>.5f||std::fabs(packet.jitter_y)>.5f
        ||!std::isfinite(packet.confidence)||packet.confidence<0||packet.confidence>1)return false;
    auto geometry=packet.expected;On12NativeMailbox::QualifyBuffers(geometry);if(geometry.unsupported)return false;
    for(const auto value:packet.previous)if(!std::isfinite(value))return false;
    for(size_t n=1024;n<1088;++n)if(packet.previous[n]<-16777216||packet.previous[n]>16777216||std::trunc(packet.previous[n])!=packet.previous[n])return false;
    for(size_t n=1088;n<1152;n+=4)if((packet.previous[n]!=0&&packet.previous[n]!=1)||packet.previous[n+1]!=0||packet.previous[n+2]!=0||packet.previous[n+3]!=0)return false;
    return true;
}
inline bool SameGeometry(const On12NativeMailbox::Geometry& before,const On12NativeMailbox::Geometry& now)noexcept {
    auto qualified=now;On12NativeMailbox::QualifyBuffers(qualified);
    if(qualified.unsupported||before.layout!=now.layout||before.used_mask!=now.used_mask||before.instance_mask!=now.instance_mask
        ||std::memcmp(&before.draw,&now.draw,sizeof(now.draw)))return false;
    const auto same=[](const On12NativeMailbox::BufferStamp& a,const On12NativeMailbox::BufferStamp& b){return !a.unsupported&&!b.unsupported
        &&a.lifetime==b.lifetime&&a.version==b.version&&a.bytes==b.bytes&&a.offset==b.offset&&a.stride==b.stride;};
    for(DWORD n=0;n<16;++n)if((now.used_mask&(1u<<n))&&!same(before.vertices[n],now.vertices[n]))return false;
    return !now.draw.indices||same(before.index,now.index);
}
DWORD Configure(const Configuration&,std::shared_ptr<const On12Graphics::MotionShaderAssets>);
DWORD Queue(Packet&);
bool Snapshot(Statistics&);
void Report(const On12NativeMailbox::Message&,HRESULT,bool applied,bool restored);
}
