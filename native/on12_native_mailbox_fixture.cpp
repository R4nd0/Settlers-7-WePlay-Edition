#include "on12_native_mailbox.h"
#include "on12_buffer_version.h"
#include <cstdio>
#include <thread>
namespace {
unsigned checks=0;bool Check(bool value,unsigned line){++checks;if(!value)std::fprintf(stderr,"native mailbox check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
}
int main(){
    On12NativeMailbox::BufferVersion version;
    const auto initial=version.Read();REQUIRE(initial);version.BeginMap();REQUIRE(!version.Read());
    version.BeginMap();version.EndMap();REQUIRE(!version.Read());version.EndMap();REQUIRE(version.Read()>initial);
    const auto before_copy=version.Read();version.Changed();REQUIRE(version.Read()>before_copy);
    std::atomic<bool> mapped{false},release{false};std::thread writer([&]{version.BeginMap();mapped.store(true);while(!release.load())std::this_thread::yield();version.EndMap();});
    while(!mapped.load())std::this_thread::yield();const bool rejected_mapped=!version.Read();release.store(true);writer.join();REQUIRE(rejected_mapped&&version.Read()>before_copy);
    version.External();REQUIRE(!version.Read());version.Changed();REQUIRE(!version.Read());
    On12NativeMailbox::BufferVersion unbalanced;unbalanced.EndMap();REQUIRE(!unbalanced.Read());
    using namespace On12NativeMailbox;State device,alias,foreign;
    REQUIRE(device.Register(reinterpret_cast<void*>(0x123400))&&alias.Register(reinterpret_cast<void*>(0x123400))&&foreign.Register(reinterpret_cast<void*>(0x999900)));
    Registration registration;registration.device12=0x123400;registration.resource12=0x456700;registration.cookie=0x12345678;
    REQUIRE(Register(registration)==Accepted);auto malformed=registration;malformed.reserved=1;REQUIRE(Register(malformed)==Malformed);
    malformed=registration;malformed.device12=0x111100;REQUIRE(Register(malformed)==NoDevice);
    Message first;first.device12=registration.device12;first.resource12=registration.resource12;first.cookie=registration.cookie;first.sequence=1;first.frame=100;first.object=42;
    REQUIRE(Queue(first)==Accepted&&first.token);Query query;query.device12=first.device12;query.resource12=first.resource12;query.cookie=first.cookie;
    REQUIRE(Snapshot(query)&&query.queued==1&&query.received==0&&query.consumed==0&&!query.rendering_enabled);
    GeometryQuery geometry_query;geometry_query.device12=first.device12;geometry_query.resource12=first.resource12;geometry_query.cookie=first.cookie;
    REQUIRE(!SnapshotGeometry(geometry_query));
    auto stale=first;stale.token=0;REQUIRE(Queue(stale)==Stale);
    Message second=first;second.sequence=2;second.object=43;second.token=0;REQUIRE(Queue(second)==Accepted&&second.token!=first.token);
    REQUIRE(!device.Receive(reinterpret_cast<void*>(0x222200),first.token)&&!foreign.Receive(reinterpret_cast<void*>(first.resource12),first.token));
    REQUIRE(!device.Receive(reinterpret_cast<void*>(first.resource12),second.token)&&device.ConsumeDraw()==WrongOwner);
    bool ordered=false;DWORD producer_status=Accepted;
    std::thread worker([&]{
        auto message=second;message.sequence=3;message.token=0;producer_status=Queue(message);
        device.ObserveDrawOwner();
        Geometry geometry;geometry.streams=1;geometry.unsupported=0;geometry.vertices[0]={123,7,1024,16,24,0,0};
        ordered=device.Receive(reinterpret_cast<void*>(first.resource12),first.token)&&device.ConsumeDraw(&geometry)==Accepted
            &&!alias.Receive(reinterpret_cast<void*>(second.resource12),second.token)
            &&device.Receive(reinterpret_cast<void*>(second.resource12),second.token)&&device.ConsumeDraw(&geometry)==Accepted;
    });worker.join();REQUIRE(ordered&&producer_status==WrongProducer&&device.ConsumeDraw()==WrongOwner);
    REQUIRE(Snapshot(query)&&query.queued==2&&query.received==2&&query.consumed==2&&query.last_sequence==2&&query.last_object==43&&query.consumer!=query.producer&&!query.rendering_enabled);
    REQUIRE(SnapshotGeometry(geometry_query)&&geometry_query.sequence==2&&geometry_query.frame==100&&geometry_query.object==43
        &&geometry_query.geometry.streams==1&&!geometry_query.geometry.unsupported&&geometry_query.geometry.vertices[0].lifetime==123&&geometry_query.geometry.vertices[0].version==7);
    geometry_query.sequence=1;REQUIRE(!SnapshotGeometry(geometry_query));geometry_query.sequence=0;
    Message third=second;third.token=0;third.sequence=3;third.frame=101;third.object=44;REQUIRE(Queue(third)==Accepted);
    Message fourth=third;fourth.token=0;fourth.sequence=4;fourth.object=45;REQUIRE(Queue(fourth)==Accepted);
    std::thread overwrite([&]{device.ObserveDrawOwner();ordered=device.Receive(reinterpret_cast<void*>(third.resource12),third.token)
        &&device.Receive(reinterpret_cast<void*>(fourth.resource12),fourth.token)&&device.ConsumeDraw()==Accepted;});overwrite.join();
    REQUIRE(ordered&&Snapshot(query)&&query.dropped==1&&query.consumed==3&&query.last_sequence==4&&query.last_frame==101);
    REQUIRE(SnapshotGeometry(geometry_query)&&geometry_query.sequence==4&&geometry_query.geometry.unsupported);
    auto disable=registration;disable.flags=1;REQUIRE(Register(disable)==Accepted&&!Snapshot(query));
    fourth.token=0;fourth.sequence=5;REQUIRE(Queue(fourth)==WrongResource);
    std::thread empty([&]{device.ObserveDrawOwner();ordered=device.ConsumeDraw()==NoMessage;});empty.join();REQUIRE(ordered);
    REQUIRE(Register(registration)==Stale);registration.cookie+=1;
    REQUIRE(Register(registration)==Accepted);Registration other=registration;other.cookie+=1;REQUIRE(Register(other)==WrongResource);
    disable=registration;disable.flags=1;REQUIRE(Register(disable)==Accepted);
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"ordered_metadata\":true,\"draw_owner_required\":true,\"foreign_producer_rejected\":true,\"rendering_enabled\":false}\n",checks);
}
