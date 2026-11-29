#include "on12_reconstruction_protocol.h"
#include <cstdio>
#include <limits>
using namespace On12Graphics::Reconstruction::Wire;
namespace{unsigned checks=0;bool Check(bool okay,unsigned line){++checks;if(!okay)std::fprintf(stderr,"reconstruction wire check failed at %u\n",line);return okay;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
}
int main(){
    const Nonce nonce{1,2,3,4};Bind bind;Stamp(bind,Type::Bind,nonce);bind.producer=1;bind.worker=2;bind.producer_started=3;bind.worker_started=4;bind.adapter=5;bind.width=64;bind.height=64;
    for(std::size_t n=0;n<ResourceCount;++n)bind.resources[n]=100+n;bind.ready_fence=200;bind.done_fence=201;REQUIRE(Valid(bind,nonce));
    auto bad=bind;bad.resources[1]=bad.resources[0];REQUIRE(!Valid(bad,nonce));bad=bind;bad.done_fence=bad.ready_fence;REQUIRE(!Valid(bad,nonce));
    for(auto handle:{0ull,0xffffffffull,0x100000000ull}){bad=bind;bad.resources[0]=handle;REQUIRE(!Valid(bad,nonce));}
    bad=bind;bad.header.nonce[0]++;REQUIRE(!Valid(bad,nonce));bad=bind;bad.header.size++;REQUIRE(!Valid(bad,nonce));bad=bind;bad.reserved0=1;REQUIRE(!Valid(bad,nonce));
    Timeline state;Frame frame;Stamp(frame,Type::Frame,nonce);frame.sequence=frame.epoch=frame.ready_value=frame.done_value=1;frame.flags=1;frame.depth_scale=1000;
    REQUIRE(state.Accept(frame,nonce)&&state.Commit(frame,nonce)&&!state.Accept(frame,nonce));
    frame.sequence=2;frame.ready_value=3;frame.done_value=2;frame.flags=0;REQUIRE(state.Accept(frame,nonce));
    auto wrong=frame;wrong.ready_value=2;REQUIRE(!state.Accept(wrong,nonce));wrong=frame;wrong.flags=1;REQUIRE(!state.Accept(wrong,nonce));
    wrong=frame;wrong.epoch=2;REQUIRE(!state.Accept(wrong,nonce));wrong=frame;wrong.depth_scale=(std::numeric_limits<float>::quiet_NaN)();REQUIRE(!state.Accept(wrong,nonce));
    REQUIRE(state.Commit(frame,nonce));frame.sequence=3;frame.ready_value=5;frame.done_value=3;frame.epoch=2;frame.flags=1;REQUIRE(state.Commit(frame,nonce));
    frame.sequence=4;frame.ready_value=7;frame.done_value=4;frame.flags=0;REQUIRE(state.Commit(frame,nonce));
    wrong=frame;wrong.sequence=6;wrong.ready_value=11;wrong.done_value=6;REQUIRE(!state.Accept(wrong,nonce));
    REQUIRE(state.Sequence()==4&&state.Epoch()==2);
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"header_bytes\":%zu,\"bind_bytes\":%zu,\"frame_bytes\":%zu,\"status_bytes\":%zu,\"pointer_bytes\":%zu}\n",checks,sizeof(Header),sizeof(Bind),sizeof(Frame),sizeof(Status),sizeof(void*));return 0;
}
