#pragma once
// Frame generation on the SDK worker (x64): the worker owns an FFX
// frame-generation swap chain on a child window of the game window and
// presents every game frame (final colour with UI) plus generated frames.
#include "on12_reconstruction_worker_protocol.h"
namespace On12Graphics::Reconstruction::PresentWire {
using Header=Wire::Header;using Type=Wire::Type;using Nonce=Wire::Nonce;
#pragma pack(push,8)
// Sent once after Bind/Bound. texture: shared output-size colour copy of the
// game back buffer (with UI); ready: producer signals after the copy; done:
// worker signals once it no longer reads the texture or the frame inputs.
struct Bind {Header header;std::uint64_t window=0,texture=0,ready_fence=0,done_fence=0;std::uint32_t width=0,height=0,format=0,flags=0;};
// One per game present. frame_sequence names the reconstruction frame whose
// depth/motion inputs describe this colour (0: none, generation resets).
struct Present {Header header;std::uint64_t sequence=0,frame_sequence=0,ready_value=0,done_value=0;std::uint32_t flags=0,reserved=0;};
#pragma pack(pop)
static_assert(sizeof(Bind)==88&&sizeof(Present)==80,"Frame generation wire ABI");
enum Flags:std::uint32_t {Reset=1};
template<class T> inline void Stamp(T& p,Type type,const Nonce& nonce){p.header.size=sizeof(T);p.header.version=2;p.header.type=type;p.header.nonce=nonce;}
inline bool Valid(const Bind& b,const Nonce& nonce)noexcept{
    if(!WorkerWire::Valid(b.header,Type::PresentBind,sizeof(b),nonce)||!b.window||b.window>0xffffffffull||!b.width||!b.height||b.width>16384||b.height>16384||b.flags)return false;
    if(b.format!=87/*DXGI_FORMAT_B8G8R8A8_UNORM*/&&b.format!=28/*DXGI_FORMAT_R8G8B8A8_UNORM*/)return false;
    const std::uint64_t handles[]{b.texture,b.ready_fence,b.done_fence};for(int n=0;n<3;++n){if(!Wire::Handle(handles[n]))return false;for(int p=0;p<n;++p)if(handles[n]==handles[p])return false;}return true;
}
inline bool Valid(const Present& p,const Nonce& nonce,std::uint64_t previous)noexcept{
    return WorkerWire::Valid(p.header,Type::Present,sizeof(p),nonce)&&p.sequence==previous+1&&p.ready_value==p.sequence&&p.done_value==p.sequence&&p.flags<=Reset&&!p.reserved;
}
}
