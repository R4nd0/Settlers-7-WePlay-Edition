#pragma once
#include "on12_reconstruction_protocol.h"
namespace On12Graphics::Reconstruction::WorkerWire {
using Header=Wire::Header;using Type=Wire::Type;using Nonce=Wire::Nonce;
enum Role:std::size_t {Color,Depth,Motion,Reactive,Output,ResourceCount};
enum Backend:std::uint32_t {FsrAutomatic=1,Fsr31=2,Fsr41=3,Automatic=4,Dlss=5,Fsr23=6};
#pragma pack(push,8)
struct Bind {Header header;std::uint32_t producer=0,worker=0;std::uint64_t producer_started=0,worker_started=0,adapter=0;
    std::uint32_t width=0,height=0,output_width=0,output_height=0,depth_flags=0,color_encoding=0,backend=0,reserved=0;
    std::array<std::uint64_t,ResourceCount> resources{};std::uint64_t ready_fence=0,done_fence=0;};
struct Frame {Header header;std::uint64_t sequence=0,epoch=0,ready_value=0,done_value=0;std::array<float,16> camera{};
    float depth_scale=0;std::uint32_t flags=0;float jitter_x=0,jitter_y=0,frame_ms=0,pre_exposure=1,units_to_meters=0;std::uint32_t reserved=0;};
// shown: 0 unless the presentation binding asked for it (PresentWire::ShownFeedback).
struct Status {Header header;std::int32_t result=0;std::uint32_t shown=0;std::uint64_t sequence=0,epoch=0;std::array<char,64> provider{};};
#pragma pack(pop)
static_assert(sizeof(Bind)==160&&sizeof(Frame)==168&&sizeof(Status)==128,"SDK worker cross-architecture ABI");
static_assert(offsetof(Bind,resources)==104&&offsetof(Frame,jitter_x)==144,"SDK worker offsets");
template<class T> inline void Stamp(T& p,Type type,const Nonce& nonce){p.header.size=sizeof(T);p.header.version=2;p.header.type=type;p.header.nonce=nonce;}
inline bool Valid(const Header& h,Type type,std::size_t size,const Nonce& nonce)noexcept{return h.magic==Wire::Magic&&h.size==size&&h.version==2&&h.type==type&&!h.reserved&&h.nonce==nonce;}
inline bool Valid(const Bind& b,const Nonce& nonce)noexcept{
    if(!WorkerWire::Valid(b.header,Type::Bind,sizeof(b),nonce)||!b.producer||!b.worker||b.producer==b.worker||!b.producer_started||!b.worker_started||!b.adapter
        ||!b.width||!b.height||b.output_width<b.width||b.output_height<b.height||b.output_width>16384||b.output_height>16384
        ||static_cast<std::uint64_t>(b.width)*b.output_height!=static_cast<std::uint64_t>(b.height)*b.output_width
        ||b.depth_flags>3||(b.color_encoding<1||b.color_encoding>3)||b.backend<FsrAutomatic||b.backend>Fsr23||b.reserved)return false;
    std::array<std::uint64_t,ResourceCount+2> handles{};for(std::size_t n=0;n<ResourceCount;++n)handles[n]=b.resources[n];handles[ResourceCount]=b.ready_fence;handles[ResourceCount+1]=b.done_fence;
    for(std::size_t n=0;n<handles.size();++n){if(!Wire::Handle(handles[n]))return false;for(std::size_t p=0;p<n;++p)if(handles[n]==handles[p])return false;}return true;
}
class Timeline {
public:
    bool Accept(const Frame& f,const Nonce& nonce)const noexcept{
        if(!WorkerWire::Valid(f.header,Type::Frame,sizeof(f),nonce)||f.reserved||!f.sequence||f.sequence>UINT64_MAX/2||f.sequence!=sequence_+1||!f.epoch
            ||f.ready_value!=f.sequence*2-1||f.done_value!=f.sequence||f.flags>1||!std::isfinite(f.depth_scale)||f.depth_scale<=0||f.depth_scale>1e9f
            ||!std::isfinite(f.jitter_x)||!std::isfinite(f.jitter_y)||std::fabs(f.jitter_x)>.5f||std::fabs(f.jitter_y)>.5f
            ||!std::isfinite(f.frame_ms)||f.frame_ms<=0||f.frame_ms>10000||!std::isfinite(f.pre_exposure)||f.pre_exposure<=0
            ||!std::isfinite(f.units_to_meters)||f.units_to_meters<=0)return false;
        for(float v:f.camera)if(!std::isfinite(v))return false;const bool reset=!sequence_||f.epoch!=epoch_;
        return f.flags==static_cast<std::uint32_t>(reset)&&(!sequence_?f.epoch==1:!reset||f.epoch==epoch_+1);
    }
    bool Commit(const Frame& f,const Nonce& nonce)noexcept{if(!Accept(f,nonce))return false;sequence_=f.sequence;epoch_=f.epoch;return true;}
    std::uint64_t Sequence()const noexcept{return sequence_;}std::uint64_t Epoch()const noexcept{return epoch_;}
private:std::uint64_t sequence_=0,epoch_=0;
};
}
