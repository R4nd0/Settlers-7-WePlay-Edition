#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
#include <cmath>

namespace On12Graphics::Reconstruction::Wire {
using Nonce=std::array<std::uint32_t,4>;
constexpr std::uint64_t Magic=0x31434f5250583753ull;
enum class Type:std::uint32_t {Bind=1,Bound=2,Frame=3,Complete=4,Stop=5,Stopped=6,PresentBind=7,PresentBound=8,Present=9};
enum Role:std::size_t {Color,NormalizedDepth,GeometryMotion,Reactive,Output,DeviceDepth,DepthValidity,ResourceCount};
#pragma pack(push,8)
struct Header {std::uint64_t magic=Magic;std::uint32_t size=0,version=1;Type type=Type::Bind;std::uint32_t reserved=0;Nonce nonce{};};
struct Bind {
    Header header;std::uint32_t producer=0,worker=0;std::uint64_t producer_started=0,worker_started=0,adapter=0;
    std::uint32_t width=0,height=0,reserved0=0,reserved1=0;
    std::array<std::uint64_t,ResourceCount> resources{};std::uint64_t ready_fence=0,done_fence=0;
};
struct Frame {Header header;std::uint64_t sequence=0,epoch=0,ready_value=0,done_value=0;
    std::array<float,16> camera{};float depth_scale=0;std::uint32_t flags=0;};
struct Status {Header header;std::int32_t result=0;std::uint32_t reserved=0;std::uint64_t sequence=0,epoch=0;};
#pragma pack(pop)
static_assert(sizeof(Header)==40&&sizeof(Bind)==160&&sizeof(Frame)==144&&sizeof(Status)==64,"Cross-architecture reconstruction wire ABI");
static_assert(offsetof(Bind,resources)==88&&offsetof(Frame,camera)==72,"Reconstruction wire offsets");
template<class T> inline void Stamp(T& packet,Type type,const Nonce& nonce){packet.header.size=sizeof(T);packet.header.type=type;packet.header.nonce=nonce;}
inline bool Valid(const Header& h,Type type,std::size_t size,const Nonce& nonce)noexcept {
    return h.magic==Magic&&h.size==size&&h.version==1&&h.type==type&&!h.reserved&&h.nonce==nonce;
}
inline bool Handle(std::uint64_t value)noexcept{return value&&value<0xfffffff0ull;}
inline bool Valid(const Bind& b,const Nonce& nonce)noexcept {
    if(!Valid(b.header,Type::Bind,sizeof(b),nonce)||!b.producer||!b.worker||b.producer==b.worker||!b.producer_started||!b.worker_started
        ||!b.adapter||!b.width||!b.height||b.width>16384||b.height>16384||b.reserved0||b.reserved1)return false;
    std::array<std::uint64_t,ResourceCount+2> handles{};for(std::size_t i=0;i<ResourceCount;++i)handles[i]=b.resources[i];handles[ResourceCount]=b.ready_fence;handles[ResourceCount+1]=b.done_fence;
    for(std::size_t i=0;i<handles.size();++i){if(!Handle(handles[i]))return false;for(std::size_t j=0;j<i;++j)if(handles[i]==handles[j])return false;}return true;
}
class Timeline {
public:
    bool Accept(const Frame& f,const Nonce& nonce)const noexcept {
        if(!Valid(f.header,Type::Frame,sizeof(f),nonce)||!f.sequence||f.sequence>UINT64_MAX/2||f.sequence!=sequence_+1
            ||!f.epoch||f.flags>1||f.ready_value!=2*f.sequence-1||f.done_value!=f.sequence
            ||!std::isfinite(f.depth_scale)||f.depth_scale<=0||f.depth_scale>1e9f)return false;
        for(float value:f.camera)if(!std::isfinite(value))return false;
        const bool reset=!sequence_||f.epoch!=epoch_;
        return f.flags==static_cast<std::uint32_t>(reset)&&(!sequence_?f.epoch==1:!reset||f.epoch==epoch_+1);
    }
    // Commit only after GPU work and the single-owner completion signal queued.
    bool Commit(const Frame& f,const Nonce& nonce)noexcept{if(!Accept(f,nonce))return false;sequence_=f.sequence;epoch_=f.epoch;return true;}
    std::uint64_t Sequence()const noexcept{return sequence_;}std::uint64_t Epoch()const noexcept{return epoch_;}
private:std::uint64_t sequence_=0,epoch_=0;
};
}
