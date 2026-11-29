#include "on12_reconstruction_worker_protocol.h"
#include <cstdio>
#include <limits>
using namespace On12Graphics::Reconstruction;namespace W=WorkerWire;
namespace{unsigned checks=0;bool Check(bool okay,unsigned line){++checks;if(!okay)std::fprintf(stderr,"SDK worker ABI check failed at %u\n",line);return okay;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
}
int main(){const W::Nonce nonce{1,2,3,4};W::Bind bind;W::Stamp(bind,W::Type::Bind,nonce);bind.producer=1;bind.worker=2;bind.producer_started=3;bind.worker_started=4;bind.adapter=5;
    bind.width=640;bind.height=360;bind.output_width=960;bind.output_height=540;bind.color_encoding=1;bind.backend=W::FsrAutomatic;
    for(size_t n=0;n<W::ResourceCount;++n)bind.resources[n]=100+n;bind.ready_fence=200;bind.done_fence=201;REQUIRE(W::Valid(bind,nonce));
    auto bad=bind;bad.output_height=541;REQUIRE(!W::Valid(bad,nonce));bad=bind;bad.header.version=1;REQUIRE(!W::Valid(bad,nonce));bad=bind;bad.color_encoding=0;REQUIRE(!W::Valid(bad,nonce));
    bad=bind;bad.resources[1]=bad.resources[0];REQUIRE(!W::Valid(bad,nonce));bad=bind;bad.done_fence=bad.ready_fence;REQUIRE(!W::Valid(bad,nonce));
    for(unsigned mode=1;mode<=5;++mode){bad=bind;bad.backend=mode;REQUIRE(W::Valid(bad,nonce));}bad=bind;bad.backend=6;REQUIRE(!W::Valid(bad,nonce));
    for(unsigned encoding=1;encoding<=3;++encoding){bad=bind;bad.color_encoding=encoding;REQUIRE(W::Valid(bad,nonce));}bad=bind;bad.color_encoding=4;REQUIRE(!W::Valid(bad,nonce));
    W::Timeline timeline;W::Frame f;W::Stamp(f,W::Type::Frame,nonce);f.sequence=f.epoch=f.ready_value=f.done_value=1;f.flags=1;f.depth_scale=2000;f.frame_ms=16.667f;f.units_to_meters=1;
    REQUIRE(timeline.Commit(f,nonce)&&!timeline.Accept(f,nonce));f.sequence=2;f.ready_value=3;f.done_value=2;f.flags=0;REQUIRE(timeline.Accept(f,nonce));
    auto wrong=f;wrong.jitter_x=.6f;REQUIRE(!timeline.Accept(wrong,nonce));wrong=f;wrong.frame_ms=0;REQUIRE(!timeline.Accept(wrong,nonce));wrong=f;wrong.units_to_meters=0;REQUIRE(!timeline.Accept(wrong,nonce));
    wrong=f;wrong.depth_scale=(std::numeric_limits<float>::quiet_NaN)();REQUIRE(!timeline.Accept(wrong,nonce));wrong=f;wrong.header.version=1;REQUIRE(!timeline.Accept(wrong,nonce));
    REQUIRE(timeline.Commit(f,nonce));f.sequence=3;f.ready_value=5;f.done_value=3;f.epoch=2;f.flags=1;REQUIRE(timeline.Commit(f,nonce));
    REQUIRE(sizeof(Wire::Bind)==160&&sizeof(Wire::Frame)==144&&sizeof(Wire::Status)==64);
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"pointer_bytes\":%zu,\"bind_bytes\":%zu,\"frame_bytes\":%zu,\"status_bytes\":%zu,\"legacy_abi_unchanged\":true}\n",checks,sizeof(void*),sizeof(W::Bind),sizeof(W::Frame),sizeof(W::Status));return 0;}
