#pragma once
#include <windows.h>
#include <cstdint>
#include <memory>
#include <atomic>

namespace On12NativeMotion {struct Work;}

namespace On12NativeMailbox {
enum Status:DWORD {Accepted,Malformed,NoDevice,WrongProducer,WrongOwner,Stale,Full,NoMessage,WrongResource};
struct Registration {DWORD size=40,version=1;std::uint64_t device12=0,resource12=0,cookie=0;DWORD flags=0,reserved=0;};
struct Message {DWORD size=64,version=1;std::uint64_t device12=0,resource12=0,cookie=0,sequence=0,frame=0,object=0;DWORD token=0,reserved=0;};
struct Query {
    DWORD size=112,version=1;std::uint64_t device12=0,resource12=0,cookie=0;
    std::uint64_t queued=0,received=0,consumed=0,dropped=0,last_sequence=0,last_frame=0,last_object=0;
    DWORD producer=0,receiver=0,consumer=0,rendering_enabled=0,supported=0,reserved=0;
};
struct BufferStamp {std::uint64_t lifetime=0,version=0,bytes=0;DWORD offset=0,stride=0,unsupported=1,reserved=0;};
// Only the converted current shader establishes used streams. A bound but
// unread stream cannot affect this draw. This still proves neither object
// identity, material history nor previous vertex textures.
struct DrawArguments {DWORD vertex_units=0;std::int32_t vertex_offset=0;DWORD vertices=0,index_units=0;std::int32_t index_offset=0;DWORD indices=0,primitive=0,instances=1;};
std::uint64_t NextLayoutIdentity()noexcept;
struct Geometry {DWORD streams=0,unsupported=1,used_mask=0,instance_mask=0;std::uint64_t layout=0;DrawArguments draw;BufferStamp index;BufferStamp vertices[16];};
inline void QualifyBuffers(Geometry& geometry)noexcept {
    if(!geometry.layout||geometry.streams>16||!geometry.used_mask||(geometry.used_mask&~0xffffu)||geometry.instance_mask||geometry.draw.instances!=1){geometry.unsupported=1;return;}
    for(DWORD slot=0;slot<16;++slot)if(geometry.used_mask&(1u<<slot)){
        const auto& buffer=geometry.vertices[slot];
        if(slot>=geometry.streams||buffer.unsupported||!buffer.lifetime||!buffer.version||!buffer.bytes||!buffer.stride){geometry.unsupported=1;return;}
    }
    // DrawPrimitive does not read an index buffer, even if one is still bound.
    // Its absence cannot invalidate the retained vertex streams/topology.
    geometry.unsupported=geometry.draw.indices?geometry.index.unsupported:0;
}
struct GeometryQuery {
    DWORD size=792,version=2;std::uint64_t device12=0,resource12=0,cookie=0;
    std::uint64_t sequence=0,frame=0,object=0;Geometry geometry;
};
static_assert(sizeof(BufferStamp)==40&&sizeof(DrawArguments)==32&&sizeof(GeometryQuery)==792,"Native geometry observation ABI");
static_assert(sizeof(Registration)==40&&sizeof(Message)==64&&sizeof(Query)==112,"Deferred metadata ABI");
// CPU-only submission never changes driver rendering. Receipt is called solely
// by the actual ColorFill DDI entry. Draw consumption requires its observed
// owner; a typed end marker is consumed only by its current DDI receiver.
class State {
public:
    State()=default;State(const State&)=delete;State& operator=(const State&)=delete;
    ~State();bool Register(void* device12);
    bool Receive(void* resource12,DWORD token,bool* control=nullptr);
    void ObserveDrawOwner();bool Pending();DWORD ConsumeDraw(const Geometry* geometry=nullptr,Message* message=nullptr,std::shared_ptr<On12NativeMotion::Work>* motion=nullptr);DWORD DiscardDraw();
    DWORD ConsumeControl(std::shared_ptr<On12NativeMotion::Work>* motion);
    void OfferOutput(void* resource12,void* resource9);
private:
    friend DWORD Register(const Registration&);
    DWORD ConsumeLocked(const Geometry*,Message*,std::shared_ptr<On12NativeMotion::Work>*);
    std::uint64_t key_=0;std::atomic<DWORD> owner_{0};std::atomic<bool> enabled_{false};
    Message pending_{};bool pending_valid_=false;DWORD pending_receiver_=0;
    std::shared_ptr<On12NativeMotion::Work> pending_motion_;
};
DWORD Register(const Registration&);
DWORD Queue(Message&);
bool Snapshot(Query&);
bool SnapshotGeometry(GeometryQuery&);
void ForgetOutput(void* resource9);
}
