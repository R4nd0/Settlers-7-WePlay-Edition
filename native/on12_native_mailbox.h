#pragma once
#include <windows.h>
#include <cstdint>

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
struct Geometry {DWORD streams=0,unsupported=1;BufferStamp index;BufferStamp vertices[16];};
struct GeometryQuery {
    DWORD size=744,version=1;std::uint64_t device12=0,resource12=0,cookie=0;
    std::uint64_t sequence=0,frame=0,object=0;Geometry geometry;
};
static_assert(sizeof(BufferStamp)==40&&sizeof(GeometryQuery)==744,"Native geometry observation ABI");
static_assert(sizeof(Registration)==40&&sizeof(Message)==64&&sizeof(Query)==112,"Deferred metadata ABI");
// CPU-only submission never changes driver rendering. Receipt is called solely
// by the actual ColorFill DDI entry. Consumption requires the observed draw owner.
class State {
public:
    State()=default;State(const State&)=delete;State& operator=(const State&)=delete;
    ~State();bool Register(void* device12);
    bool Receive(void* resource12,DWORD token);
    void ObserveDrawOwner();bool Pending();DWORD ConsumeDraw(const Geometry* geometry=nullptr);
private:
    friend DWORD Register(const Registration&);
    std::uint64_t key_=0;DWORD owner_=0;
    Message pending_{};bool pending_valid_=false;
};
DWORD Register(const Registration&);
DWORD Queue(Message&);
bool Snapshot(Query&);
bool SnapshotGeometry(GeometryQuery&);
}
