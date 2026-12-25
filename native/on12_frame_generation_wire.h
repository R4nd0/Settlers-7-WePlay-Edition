#pragma once
// Worker presentation (x64 SDK worker): while bound, the worker owns the only
// swap chain of the game's top-level window. The producer suppresses its own
// D3D9 presentation into that window (runtime external-presentation mark) and
// hands every finished frame (final colour with UI, optional HUD-less colour)
// to the worker through a ring of shared slots.
//
// Frame lifetime, per present sequence n (slot = Present::slot):
//   producer: wait latency semaphore -> GPU wait done >= previous use of slot
//             -> copy into color[slot] (+ hudless[slot]) -> signal ready = n
//             -> send Present
//   worker:   GPU wait ready >= n -> record copy + FG prepare -> signal done = n
//             -> present -> release latency semaphore (once per Present)
// Every producer GPU wait targets a value whose signal the worker submitted
// before it released the semaphore, so no queue waits on a future signal.
#include "on12_reconstruction_worker_protocol.h"
namespace On12Graphics::Reconstruction::PresentWire {
using Header=Wire::Header;using Type=Wire::Type;using Nonce=Wire::Nonce;
// Presentation control packets continue the reconstruction packet numbering
// (Wire::Type ends at Present = 9); the shared base protocol stays unchanged.
inline constexpr Type PresentControl=static_cast<Type>(10),PresentStop=static_cast<Type>(11),PresentStopped=static_cast<Type>(12);
static_assert(static_cast<std::uint32_t>(Type::Present)==9,"Presentation packet numbering");
constexpr std::uint32_t Slots=3;
// Frames the producer may have in flight to the worker (latency semaphore).
constexpr std::uint32_t Depth=2;
enum Generation:std::uint32_t {Off=0,On=1,Automatic=2};
#pragma pack(push,8)
// Sent once per presentation binding; answered with Status PresentBound.
// window: top-level game window; latency: semaphore (initial count Depth).
struct Bind {Header header;std::uint64_t window=0,latency=0,ready_fence=0,done_fence=0;std::array<std::uint64_t,Slots> color{},hudless{};
    std::uint32_t width=0,height=0,format=0,generation=0,flags=0,reserved=0;};
// One per producer frame. frame_sequence names the reconstruction frame whose
// depth/motion describe this colour (0: none, generation resets).
struct Present {Header header;std::uint64_t sequence=0,frame_sequence=0;std::uint32_t slot=0,flags=0;float frame_ms=0;std::uint32_t reserved=0;};
// Runtime generation change without rebinding.
struct Control {Header header;std::uint32_t generation=0,reserved=0;};
#pragma pack(pop)
static_assert(sizeof(Bind)==144&&sizeof(Present)==72&&sizeof(Control)==48,"Worker presentation wire ABI");
enum Flags:std::uint32_t {Reset=1,Hudless=2};
// HybridPacing: sleep between presents instead of the SDK's default spin
// (recommended: same game rate as without frame generation).
// DebugGeneratedOnly: diagnostics, present only generated frames.
// FrameLatency: the worker bounds the FFX swap chain queue to one frame (frame
// latency waitable) before it records the next frame.
// ShownFeedback: while bound, each Complete status carries the counters of the
// worker's swap chain (Pacing::PackShown) in Status::shown; the host moves its
// release point by them.
// MoverMotion: the worker finds the motion of small movers in the picture
// (on12_frame_generation_movers.hlsl) before it generates.
enum BindFlags:std::uint32_t {HudlessSlots=1,HybridPacing=2,DebugGeneratedOnly=4,FrameLatency=8,MoverMotion=16,ShownFeedback=32};
template<class T> inline void Stamp(T& p,Type type,const Nonce& nonce){p.header.size=sizeof(T);p.header.version=2;p.header.type=type;p.header.nonce=nonce;}
inline bool Valid(const Bind& b,const Nonce& nonce)noexcept{
    if(!WorkerWire::Valid(b.header,Type::PresentBind,sizeof(b),nonce)||!b.window||b.window>0xffffffffull||!b.width||!b.height||b.width>16384||b.height>16384
        ||b.generation>Automatic||b.flags>(HudlessSlots|HybridPacing|DebugGeneratedOnly|FrameLatency|MoverMotion|ShownFeedback)||b.reserved)return false;
    if(b.format!=87/*DXGI_FORMAT_B8G8R8A8_UNORM*/&&b.format!=28/*DXGI_FORMAT_R8G8B8A8_UNORM*/)return false;
    std::array<std::uint64_t,4+2*Slots> handles{b.latency,b.ready_fence,b.done_fence};std::size_t count=3;
    for(auto h:b.color)handles[count++]=h;if(b.flags&HudlessSlots)for(auto h:b.hudless)handles[count++]=h;else for(auto h:b.hudless)if(h)return false;
    for(std::size_t n=0;n<count;++n){if(!Wire::Handle(handles[n]))return false;for(std::size_t p=0;p<n;++p)if(handles[n]==handles[p])return false;}return true;
}
inline bool Valid(const Present& p,const Nonce& nonce,std::uint64_t previous,bool hudless)noexcept{
    return WorkerWire::Valid(p.header,Type::Present,sizeof(p),nonce)&&p.sequence==previous+1&&p.slot==p.sequence%Slots
        &&p.flags<=(Reset|Hudless)&&(hudless||!(p.flags&Hudless))&&std::isfinite(p.frame_ms)&&p.frame_ms>0&&p.frame_ms<=10000&&!p.reserved;
}
inline bool Valid(const Control& c,const Nonce& nonce)noexcept{return WorkerWire::Valid(c.header,PresentControl,sizeof(c),nonce)&&c.generation<=Automatic&&!c.reserved;}
}
