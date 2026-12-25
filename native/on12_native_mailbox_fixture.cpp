#include "on12_native_mailbox.h"
#include "on12_buffer_version.h"
#include "on12_native_motion_packet.h"
#include "on12_native_colour_packet.h"
#include "on12_instance_contents.h"
#include "on12_alpha_history_state.h"
#include "on12_pose_bindings.h"
#include <cstdio>
#include <thread>
#include <limits>
// Exercise the internal receipt state independently of asset configuration.
// The production export still validates Automatic and its configured assets.
namespace On12NativeMailbox {DWORD Enqueue(Message&,std::shared_ptr<On12NativeMotion::Work>,bool);bool FixtureSeedToken(const Registration&,DWORD);void FixtureFailNextEnqueue();}
extern "C" DWORD WINAPI WePlayOn12MotionHistory(void*);
extern "C" DWORD WINAPI WePlayOn12MailboxGeometry(void*);
extern "C" DWORD WINAPI WePlayOn12MotionAutomatic(void*);
extern "C" DWORD WINAPI WePlayOn12MotionReactive(void*);
extern "C" DWORD WINAPI WePlayOn12MotionColour(void*);
namespace {
unsigned checks=0;bool Check(bool value,unsigned line){++checks;if(!value)std::fprintf(stderr,"native mailbox check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
}
int main(){
    {
        using namespace On12NativeMotion;ColourAutomatic value;value.automatic.epoch=1;value.automatic.width=value.automatic.height=64;
        value.automatic.projection=12;value.automatic.output12=100;value.reactive_output12=200;value.colour12=300;value.vertex_key[0]=1;value.pixel_key[0]=2;
        REQUIRE(Valid(value));value.colour12=200;REQUIRE(!Valid(value));value.colour12=300;value.automatic.confidence=.5f;REQUIRE(!Valid(value));value.automatic.confidence=1;
        REQUIRE(WePlayOn12MotionColour(nullptr)==On12NativeMailbox::Malformed&&WePlayOn12MotionColour(reinterpret_cast<void*>(1))==On12NativeMailbox::Malformed);
        SYSTEM_INFO info{};GetSystemInfo(&info);const size_t pages=(sizeof(value)+info.dwPageSize-1)/info.dwPageSize+1;
        auto* guarded=static_cast<unsigned char*>(VirtualAlloc(nullptr,pages*info.dwPageSize,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));REQUIRE(guarded);
        DWORD before=0;REQUIRE(VirtualProtect(guarded+(pages-1)*info.dwPageSize,info.dwPageSize,PAGE_NOACCESS,&before));
        auto* truncated=guarded+(pages-1)*info.dwPageSize-sizeof(value)+1;std::memcpy(truncated,&value,sizeof(value)-1);
        REQUIRE(WePlayOn12MotionColour(truncated)==On12NativeMailbox::Malformed);
        REQUIRE(VirtualProtect(guarded+(pages-1)*info.dwPageSize,info.dwPageSize,PAGE_READWRITE,&before));
        value.automatic.marker.sequence=value.automatic.marker.frame=1;std::memcpy(truncated,&value,sizeof(value));
        REQUIRE(WePlayOn12MotionColour(truncated)==On12NativeMailbox::WrongResource);
        value.version=2;std::memcpy(truncated,&value,sizeof(value));REQUIRE(WePlayOn12MotionColour(truncated)==On12NativeMailbox::Malformed);
        REQUIRE(VirtualFree(guarded,0,MEM_RELEASE));
    }
    {
        // Independent legacy serialization is the equivalence oracle. Random
        // masks include unobserved poison values, signed zeros and invalid
        // observed integers; nonzero booleans retain their canonical identity.
        const auto reference=[](const On12Graphics::PoseBindings& bindings,const On12Graphics::ShaderPose& pose,std::vector<unsigned char>& output){
            output.clear();On12Graphics::PackedShaderPose packed;
            if(!On12Graphics::PackShaderPose(bindings.Canonical(pose),packed))return false;
            const auto* begin=reinterpret_cast<const unsigned char*>(packed.data());output.assign(begin,begin+sizeof(packed));return true;};
        std::uint32_t random_state=0x98187432;
        const auto random=[&](){random_state^=random_state<<13;random_state^=random_state>>17;return random_state^=random_state<<5;};
        std::vector<unsigned char> old_a,old_b,new_a,new_b;
        for(UINT test=0;test<8192;++test){
            On12Graphics::PoseBindings bindings;On12Graphics::ShaderPose a,b;
            for(UINT r=0;r<256;++r)bindings.floats[r]=(random()&7)==0;
            for(UINT r=0;r<16;++r){bindings.integers[r]=(random()&3)==0;bindings.booleans[r]=(random()&3)==0;}
            for(auto& value:a.floats){const auto bits=random();std::memcpy(&value,&bits,4);}
            for(auto& value:a.integers)value=static_cast<int>(random()%33554433)-16777216;
            for(auto& value:a.booleans)value=static_cast<int>(random());
            b=a;const auto selected=random()%3;
            if(selected==0){const auto index=random()%1024,bits=random();std::memcpy(&b.floats[index],&bits,4);}
            if(selected==1)b.integers[random()%64]=static_cast<int>(random());
            if(selected==2)b.booleans[random()%16]=static_cast<int>(random());
            const On12Graphics::MaterialPoseBindings compiled(bindings);
            const bool oa=reference(bindings,a,old_a),na=compiled.Key(a,new_a),ob=reference(bindings,b,old_b),nb=compiled.Key(b,new_b);
            REQUIRE(oa==na&&ob==nb);if(oa&&ob)REQUIRE((old_a==old_b)==(new_a==new_b));
        }
        On12Graphics::PoseBindings bindings;bindings.floats[0]=bindings.integers[0]=bindings.booleans[0]=true;
        const On12Graphics::MaterialPoseBindings compiled(bindings);On12Graphics::ShaderPose a,b;
        a.floats[4]=std::numeric_limits<float>::quiet_NaN();a.integers[4]=INT32_MAX;
        REQUIRE(compiled.Key(a,new_a));b=a;b.floats[0]=-0.f;REQUIRE(compiled.Key(b,new_b)&&new_a!=new_b);
        a.booleans[0]=1;b=a;b.booleans[0]=-99;REQUIRE(compiled.Key(a,new_a)&&compiled.Key(b,new_b)&&new_a==new_b);
        for(const auto value:{-16777217,-16777216,16777216,16777217}){a.integers[0]=value;REQUIRE(reference(bindings,a,old_a)==compiled.Key(a,new_a));}
    }
    // Fixed-size entry points must reject unreadable/truncated snapshots and
    // malformed ABI headers without touching caller memory or queueing work.
    for(const auto call:{&WePlayOn12MotionAutomatic,&WePlayOn12MotionReactive}){
        REQUIRE(call(nullptr)==On12NativeMailbox::Malformed);
        REQUIRE(call(reinterpret_cast<void*>(1))==On12NativeMailbox::Malformed);
        SYSTEM_INFO info{};GetSystemInfo(&info);
        auto* guarded=static_cast<unsigned char*>(VirtualAlloc(nullptr,info.dwPageSize*3,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));REQUIRE(guarded);
        DWORD before=0;REQUIRE(VirtualProtect(guarded+info.dwPageSize*2,info.dwPageSize,PAGE_NOACCESS,&before));
        const DWORD header[]{call==&WePlayOn12MotionAutomatic?sizeof(On12NativeMotion::Automatic):sizeof(On12NativeMotion::Reactive),1};
        auto* truncated=guarded+info.dwPageSize*2-sizeof(header);std::memcpy(truncated,header,sizeof(header));
        REQUIRE(call(truncated)==On12NativeMailbox::Malformed);
        On12NativeMotion::Automatic automatic;On12NativeMotion::Reactive reactive;
        const size_t size=header[0];std::memcpy(guarded,call==&WePlayOn12MotionAutomatic?static_cast<void*>(&automatic):static_cast<void*>(&reactive),size);
        reinterpret_cast<DWORD*>(guarded)[1]=2;REQUIRE(call(guarded)==On12NativeMailbox::Malformed);
        reinterpret_cast<DWORD*>(guarded)[1]=1;reinterpret_cast<DWORD*>(guarded)[0]=UINT32_MAX;REQUIRE(call(guarded)==On12NativeMailbox::Malformed);
        REQUIRE(VirtualFree(guarded,0,MEM_RELEASE));
    }
    On12Graphics::AlphaHistoryState images;auto image=images.Observe(1,1,10,5);REQUIRE(image.copy&&!image.previous);
    REQUIRE(images.CopyRecorded(1,1,10,5));const auto first_slot=image.current_slot;
    image=images.Observe(1,1,10,5);REQUIRE(!image.copy&&!image.previous);
    image=images.Observe(2,1,10,9);REQUIRE(image.copy&&image.previous&&image.previous_slot==first_slot&&image.current_slot!=first_slot);
    REQUIRE(images.CopyRecorded(2,1,10,9));image=images.Observe(2,1,10,10);REQUIRE(!image.copy&&image.previous);
    image=images.Observe(3,1,10,10);REQUIRE(image.copy&&!image.previous);REQUIRE(!images.CopyRecorded(2,1,10,9));REQUIRE(images.CopyRecorded(3,1,10,10));
    image=images.Observe(5,1,10,10);REQUIRE(image.copy&&!image.previous);REQUIRE(images.CopyRecorded(5,1,10,10));
    image=images.Observe(6,2,10,10);REQUIRE(image.copy&&!image.previous);REQUIRE(images.CopyRecorded(6,2,10,10));
    image=images.Observe(7,2,11,10);REQUIRE(image.copy&&!image.previous);REQUIRE(images.CopyRecorded(7,2,11,10));
    image=images.Observe(8,2,11,0);REQUIRE(!image.copy&&!image.previous);image=images.Observe(9,2,11,11);REQUIRE(image.copy&&!image.previous);
    On12NativeMailbox::InstanceContents contents(2,16,0);bool reused=false;
    const std::vector<unsigned char> a{1,2,3,4},b{4,3,2,1},c{9,8,7,6};
    const auto first_content=contents.Intern(a,&reused);REQUIRE(first_content&&!reused);
    const auto second_content=contents.Intern(b,&reused);REQUIRE(second_content&&second_content!=first_content&&!reused);
    REQUIRE(contents.Intern(a,&reused)==first_content&&reused); // Forced hash collision still compares full contents.
    const auto third_content=contents.Intern(c);REQUIRE(third_content>second_content&&contents.Intern(a)==first_content);
    REQUIRE(contents.Intern(b)>third_content); // Evicted IDs cannot alias a later entry.
    REQUIRE(!contents.Intern({})&&!contents.Intern(std::vector<unsigned char>(17)));
    On12NativeMailbox::BufferVersion version;
    const auto initial=version.Read();REQUIRE(initial);version.BeginMap();REQUIRE(!version.Read());
    version.BeginMap();version.EndMap();REQUIRE(!version.Read());version.EndMap();REQUIRE(version.Read()>initial);
    const auto before_copy=version.Read();version.Changed();REQUIRE(version.Read()>before_copy);
    std::atomic<bool> mapped{false},release{false};std::thread writer([&]{version.BeginMap();mapped.store(true);while(!release.load())std::this_thread::yield();version.EndMap();});
    while(!mapped.load())std::this_thread::yield();const bool rejected_mapped=!version.Read();release.store(true);writer.join();REQUIRE(rejected_mapped&&version.Read()>before_copy);
    version.External();REQUIRE(!version.Read());version.Changed();REQUIRE(!version.Read());
    On12NativeMailbox::BufferVersion unbalanced;unbalanced.EndMap();REQUIRE(!unbalanced.Read());
    using namespace On12NativeMailbox;State device,alias,foreign;
    const auto layout_first=NextLayoutIdentity(),layout_next=NextLayoutIdentity();REQUIRE(layout_first&&layout_next>layout_first);
    Geometry selected;selected.layout=layout_first;selected.streams=7;selected.used_mask=1;selected.index.unsupported=0;selected.vertices[0]={123,7,1024,16,24,0,0};
    QualifyBuffers(selected);REQUIRE(!selected.unsupported&&selected.vertices[2].unsupported);
    selected.used_mask|=4;QualifyBuffers(selected);REQUIRE(selected.unsupported);selected.used_mask=1;
    selected.vertices[0].version=0;QualifyBuffers(selected);REQUIRE(selected.unsupported);selected.vertices[0].version=7;
    selected.instance_mask=1;QualifyBuffers(selected);REQUIRE(selected.unsupported);selected.instance_mask=0;
    selected.draw.instances=2;QualifyBuffers(selected);REQUIRE(!selected.unsupported);selected.draw.instances=0;QualifyBuffers(selected);REQUIRE(selected.unsupported);selected.draw.instances=1;
    selected.layout=0;QualifyBuffers(selected);REQUIRE(selected.unsupported);selected.layout=layout_first;
    selected.used_mask=0x10000;QualifyBuffers(selected);REQUIRE(selected.unsupported);selected.used_mask=0;QualifyBuffers(selected);REQUIRE(selected.unsupported);
    selected.used_mask=1;selected.streams=17;QualifyBuffers(selected);REQUIRE(selected.unsupported);selected.streams=0;QualifyBuffers(selected);REQUIRE(selected.unsupported);
    selected.streams=7;QualifyBuffers(selected);
    auto nonindexed=selected;nonindexed.draw.indices=0;nonindexed.index={};QualifyBuffers(nonindexed);
    REQUIRE(!nonindexed.unsupported&&On12NativeMotion::SameGeometry(nonindexed,nonindexed));
    auto unused_index=nonindexed;unused_index.index={999,99,1024,0,2,0,0};QualifyBuffers(unused_index);
    REQUIRE(!unused_index.unsupported&&On12NativeMotion::SameGeometry(nonindexed,unused_index));
    nonindexed.vertices[0].version=0;QualifyBuffers(nonindexed);REQUIRE(nonindexed.unsupported);
    auto indexed=selected;indexed.draw.indices=3;indexed.index={};QualifyBuffers(indexed);REQUIRE(indexed.unsupported);
    indexed.index.unsupported=0;QualifyBuffers(indexed);REQUIRE(!indexed.unsupported);
    auto instanced=selected;instanced.used_mask=3;instanced.instance_mask=2;instanced.draw.instances=2;
    instanced.vertices[1]={124,9,24,0,12,0,0};instanced.instance_step_rates[1]=1;instanced.stream_element_bytes[1]=12;
    QualifyBuffers(instanced);REQUIRE(!instanced.unsupported&&On12NativeMotion::SameGeometry(instanced,instanced));
    auto changed_instance=instanced;changed_instance.instance_step_rates[1]=2;QualifyBuffers(changed_instance);
    REQUIRE(!changed_instance.unsupported&&!On12NativeMotion::SameGeometry(instanced,changed_instance));
    changed_instance=instanced;changed_instance.stream_element_bytes[1]=8;QualifyBuffers(changed_instance);
    REQUIRE(!changed_instance.unsupported&&!On12NativeMotion::SameGeometry(instanced,changed_instance));
    changed_instance=instanced;changed_instance.instance_step_rates[1]=0;QualifyBuffers(changed_instance);REQUIRE(changed_instance.unsupported);
    changed_instance=instanced;changed_instance.instance_step_rates[0]=1;QualifyBuffers(changed_instance);REQUIRE(changed_instance.unsupported);
    changed_instance=instanced;changed_instance.vertices[1].version=0;QualifyBuffers(changed_instance);REQUIRE(changed_instance.unsupported);
    changed_instance=instanced;changed_instance.draw.instances=3;QualifyBuffers(changed_instance);REQUIRE(changed_instance.unsupported);
    changed_instance.instance_step_rates[1]=2;QualifyBuffers(changed_instance);REQUIRE(!changed_instance.unsupported);
    changed_instance=instanced;changed_instance.vertices[1].offset=UINT32_MAX;QualifyBuffers(changed_instance);REQUIRE(changed_instance.unsupported);
    instanced.instance_contents[1]=first_content;changed_instance=instanced;++changed_instance.vertices[1].version;changed_instance.vertices[1].offset=0;
    REQUIRE(On12NativeMotion::SameGeometry(instanced,changed_instance));
    changed_instance.instance_contents[1]=second_content;REQUIRE(!On12NativeMotion::SameGeometry(instanced,changed_instance));
    changed_instance=instanced;changed_instance.instance_contents[1]=0;++changed_instance.vertices[1].version;REQUIRE(!On12NativeMotion::SameGeometry(instanced,changed_instance));
    On12NativeMotion::Packet packet;packet.output12=1;packet.width=64;packet.height=64;packet.proofs=On12Graphics::AllPoseProofs;packet.expected=selected;
    REQUIRE(On12NativeMotion::Valid(packet)&&On12NativeMotion::SameGeometry(selected,selected));
    On12NativeMotion::LegacyPacket old_packet;On12NativeMotion::Packet expanded;
    REQUIRE(On12NativeMotion::Contract(packet,old_packet)&&On12NativeMotion::Expand(old_packet,expanded)&&On12NativeMotion::SameGeometry(packet.expected,expanded.expected)&&expanded.previous==packet.previous);
    expanded.expected=instanced;REQUIRE(On12NativeMotion::Valid(expanded)&&!On12NativeMotion::Contract(expanded,old_packet));
    REQUIRE(On12NativeMotion::Contract(packet,old_packet));old_packet.version=2;REQUIRE(!On12NativeMotion::Expand(old_packet,expanded));
    On12NativeMotion::LegacyPacketV2 old_packet2;expanded=packet;expanded.expected=instanced;
    REQUIRE(On12NativeMotion::Contract(expanded,old_packet2)&&On12NativeMotion::Expand(old_packet2,expanded)&&expanded.expected.instance_contents[1]==0);
    REQUIRE(expanded.expected.instance_step_rates[1]==1&&expanded.expected.stream_element_bytes[1]==12);
    auto changed=selected;++changed.vertices[0].version;REQUIRE(!On12NativeMotion::SameGeometry(selected,changed));
    changed=selected;++changed.layout;REQUIRE(!On12NativeMotion::SameGeometry(selected,changed));
    changed=selected;++changed.draw.vertex_offset;REQUIRE(!On12NativeMotion::SameGeometry(selected,changed));
    changed=selected;++changed.vertices[2].version;REQUIRE(On12NativeMotion::SameGeometry(selected,changed));
    packet.proofs=0;REQUIRE(!On12NativeMotion::Valid(packet));packet.proofs=On12Graphics::AllPoseProofs;
    packet.previous[1024]=.5f;REQUIRE(!On12NativeMotion::Valid(packet));packet.previous[1024]=0;
    packet.previous[1089]=1;REQUIRE(!On12NativeMotion::Valid(packet));packet.previous[1089]=0;
    packet.confidence=2;REQUIRE(!On12NativeMotion::Valid(packet));packet.confidence=1;
    packet.jitter_x=.6f;REQUIRE(!On12NativeMotion::Valid(packet));packet.jitter_x=.25f;REQUIRE(On12NativeMotion::Valid(packet));
    packet.proofs=0;packet.confidence=0;packet.flags=1;REQUIRE(On12NativeMotion::Valid(packet));packet.confidence=1;REQUIRE(!On12NativeMotion::Valid(packet));
    // Independent scalar oracle for SIMD finiteness and exact packed integers.
    // Exercise every float lane, nonfinite payloads and fractional/subnormal
    // values; valid finite bits (including signed zero) must be copied exactly.
    packet.confidence=0;packet.previous={};On12Graphics::ShaderPose random_pose;On12Graphics::PackedShaderPose random_packed;
#if defined(_M_IX86) || defined(_M_X64) || defined(__SSE2__)
    const auto saved_csr=_mm_getcsr();_mm_setcsr(saved_csr&~0x8040u);
#endif
    std::uint32_t random_bits=0x9e3779b9u;
    for(UINT n=0;n<100000;++n){random_bits^=random_bits<<13;random_bits^=random_bits>>17;random_bits^=random_bits<<5;
        float value;std::memcpy(&value,&random_bits,4);const bool finite=std::isfinite(value);
        const bool integer=finite&&value>=-16777216.0f&&value<=16777216.0f&&std::trunc(value)==value;
        packet.previous[1024]=value;REQUIRE(On12NativeMotion::Valid(packet)==integer);packet.previous[1024]=0;
        const UINT slot=n&1023;packet.previous[slot]=value;REQUIRE(On12NativeMotion::Valid(packet)==finite);packet.previous[slot]=0;
        random_pose.floats[slot]=value;REQUIRE(On12Graphics::PackShaderPose(random_pose,random_packed)==finite);
        if(finite)REQUIRE(On12Graphics::PoseFloatBits(random_packed[slot])==random_bits);random_pose.floats[slot]=0;
    }
    for(const std::uint32_t bits:{0u,0x80000000u,1u,0x80000001u,0x00800000u,0x4b800000u,0x4b800001u,0x7f7fffffu,0x7f800000u,0xff800000u,0x7f800001u,0x7fc00000u}){
        float value;std::memcpy(&value,&bits,4);const float values[]{value,0,1,-1,0};
        REQUIRE(On12Graphics::FinitePoseFloats(values,5)==std::isfinite(value));
        REQUIRE(On12Graphics::FinitePoseFloats(values,3)==std::isfinite(value));
    }
    packet.previous[1088]=-0.f;packet.previous[1089]=-0.f;REQUIRE(On12NativeMotion::Valid(packet));
    packet.previous[1088]=-1;REQUIRE(!On12NativeMotion::Valid(packet));packet.previous[1088]=1;REQUIRE(On12NativeMotion::Valid(packet));
#if defined(_M_IX86) || defined(_M_X64) || defined(__SSE2__)
    const float quiet_nan=std::numeric_limits<float>::quiet_NaN();const auto before_finite=_mm_getcsr();
    REQUIRE(!On12Graphics::FinitePoseFloats(&quiet_nan,1)&&_mm_getcsr()==before_finite);_mm_setcsr(saved_csr);
#endif
    On12NativeMotion::Automatic automatic;automatic.output12=1;automatic.epoch=1;automatic.width=64;automatic.height=64;
    REQUIRE(On12NativeMotion::Valid(automatic));automatic.kind=On12NativeMotion::AutomaticEnd;REQUIRE(On12NativeMotion::Valid(automatic));
    {auto camera=automatic;camera.reserved=On12NativeMotion::CameraMotionFrame;REQUIRE(On12NativeMotion::Valid(camera)==On12NativeMotion::Valid(automatic));
        camera.reserved=2;REQUIRE(!On12NativeMotion::Valid(camera));}
    automatic.kind=3;REQUIRE(!On12NativeMotion::Valid(automatic));automatic.kind=On12NativeMotion::AutomaticDraw;automatic.epoch=0;REQUIRE(!On12NativeMotion::Valid(automatic));
    On12NativeMotion::Reactive reactive;REQUIRE(!On12NativeMotion::Valid(reactive));reactive.output12=1;reactive.colour12=2;reactive.epoch=1;
    reactive.width=reactive.height=64;reactive.vertex_key[0]=reactive.pixel_key[0]=1;REQUIRE(On12NativeMotion::Valid(reactive));
    auto bad_reactive=reactive;bad_reactive.colour12=1;REQUIRE(!On12NativeMotion::Valid(bad_reactive));
    bad_reactive=reactive;bad_reactive.pixel_key={};REQUIRE(!On12NativeMotion::Valid(bad_reactive));
    bad_reactive=reactive;bad_reactive.flags=2;REQUIRE(!On12NativeMotion::Valid(bad_reactive));
    bad_reactive=reactive;bad_reactive.grade=1;REQUIRE(!On12NativeMotion::Valid(bad_reactive));
    bad_reactive=reactive;bad_reactive.grade=On12NativeMotion::GradedReactive;REQUIRE(!On12NativeMotion::Valid(bad_reactive));
    bad_reactive=reactive;bad_reactive.grade=On12NativeMotion::GradedReactive|0x10000u|0x80u;REQUIRE(!On12NativeMotion::Valid(bad_reactive));
    bad_reactive=reactive;bad_reactive.grade=On12NativeMotion::GradedReactive|0x80u;REQUIRE(On12NativeMotion::Valid(bad_reactive));
    // Bits 8 to 15 are the particle coverage scale since that was added; without a water value the grade stays invalid.
    bad_reactive.grade=On12NativeMotion::GradedReactive|0x100u|0x80u;REQUIRE(On12NativeMotion::Valid(bad_reactive));bad_reactive.grade=On12NativeMotion::GradedReactive|0x100u;REQUIRE(!On12NativeMotion::Valid(bad_reactive));
    bad_reactive=reactive;bad_reactive.size--;REQUIRE(!On12NativeMotion::Valid(bad_reactive));
    bad_reactive=reactive;bad_reactive.version++;REQUIRE(!On12NativeMotion::Valid(bad_reactive));
    bad_reactive=reactive;bad_reactive.width=16385;REQUIRE(!On12NativeMotion::Valid(bad_reactive));
    REQUIRE(device.Register(reinterpret_cast<void*>(0x123400))&&alias.Register(reinterpret_cast<void*>(0x123400))&&foreign.Register(reinterpret_cast<void*>(0x999900)));
    Registration registration;registration.device12=0x123400;registration.resource12=0x456700;registration.cookie=0x12345678;
    REQUIRE(Register(registration)==Accepted);auto malformed=registration;malformed.reserved=1;REQUIRE(Register(malformed)==Malformed);
    malformed=registration;malformed.device12=0x111100;REQUIRE(Register(malformed)==NoDevice);
    Message first;first.device12=registration.device12;first.resource12=registration.resource12;first.cookie=registration.cookie;first.sequence=1;first.frame=100;first.object=42;
    REQUIRE(Queue(first)==Accepted&&first.token);Query query;query.device12=first.device12;query.resource12=first.resource12;query.cookie=first.cookie;
    REQUIRE(Snapshot(query)&&query.queued==1&&query.received==0&&query.consumed==0&&!query.rendering_enabled);
    On12NativeMotion::HistoryStatistics history;history.device12=first.device12;history.resource12=first.resource12;history.cookie=first.cookie;
    REQUIRE(On12NativeMotion::Snapshot(history)&&history.version==6&&history.size==1608&&!history.completed_sequence&&!history.missing_vertex[0]);
    auto published_history=history;published_history.unsupported_reasons[0]=7;published_history.unsupported_sample.frame=100;published_history.unsupported_sample.reasons=3;
    published_history.unsupported_sample.geometry=selected;On12NativeMotion::ReportHistory(first,published_history);
    REQUIRE(On12NativeMotion::Snapshot(history)&&history.unsupported_reasons[0]==7&&history.unsupported_sample.frame==100&&history.unsupported_sample.geometry.layout==selected.layout);
    auto legacy_history=history;legacy_history.size=264;legacy_history.version=2;
    REQUIRE(On12NativeMotion::Snapshot(legacy_history)&&legacy_history.size==264&&legacy_history.version==2);
    std::array<unsigned char,272> legacy_bytes;legacy_bytes.fill(0xa5);std::memcpy(legacy_bytes.data(),&legacy_history,264);
    REQUIRE(WePlayOn12MotionHistory(legacy_bytes.data())==1);
    for(size_t n=264;n<legacy_bytes.size();++n)REQUIRE(legacy_bytes[n]==0xa5);
    auto legacy_v3=history;legacy_v3.size=328;legacy_v3.version=3;
    std::array<unsigned char,336> legacy_v3_bytes;legacy_v3_bytes.fill(0x5a);std::memcpy(legacy_v3_bytes.data(),&legacy_v3,328);
    REQUIRE(WePlayOn12MotionHistory(legacy_v3_bytes.data())==1);
    for(size_t n=328;n<legacy_v3_bytes.size();++n)REQUIRE(legacy_v3_bytes[n]==0x5a);
    REQUIRE(On12NativeMotion::Snapshot(legacy_v3)&&legacy_v3.version==3&&legacy_v3.size==328);
    auto legacy_v4=history;legacy_v4.size=1288;legacy_v4.version=4;
    std::array<unsigned char,1296> legacy_v4_bytes;legacy_v4_bytes.fill(0x6b);std::memcpy(legacy_v4_bytes.data(),&legacy_v4,1288);
    REQUIRE(WePlayOn12MotionHistory(legacy_v4_bytes.data())==1);
    for(size_t n=1288;n<legacy_v4_bytes.size();++n)REQUIRE(legacy_v4_bytes[n]==0x6b);
    auto legacy_v5=history;legacy_v5.size=1416;legacy_v5.version=5;
    std::array<unsigned char,1424> legacy_v5_bytes;legacy_v5_bytes.fill(0x7c);std::memcpy(legacy_v5_bytes.data(),&legacy_v5,1416);
    REQUIRE(WePlayOn12MotionHistory(legacy_v5_bytes.data())==1);
    for(size_t n=1416;n<legacy_v5_bytes.size();++n)REQUIRE(legacy_v5_bytes[n]==0x7c);
    legacy_history.version=3;REQUIRE(!On12NativeMotion::Snapshot(legacy_history));
    auto bad_history=history;bad_history.reserved=1;REQUIRE(!On12NativeMotion::Snapshot(bad_history));
    history.version=1;REQUIRE(!On12NativeMotion::Snapshot(history));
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
        Geometry geometry;geometry.layout=layout_first;geometry.streams=1;geometry.used_mask=1;geometry.vertices[0]={123,7,1024,16,24,0,0};geometry.index.unsupported=0;QualifyBuffers(geometry);
        ordered=device.Receive(reinterpret_cast<void*>(first.resource12),first.token)&&device.ConsumeDraw(&geometry)==Accepted
            &&!alias.Receive(reinterpret_cast<void*>(second.resource12),second.token)
            &&device.Receive(reinterpret_cast<void*>(second.resource12),second.token)&&device.ConsumeDraw(&geometry)==Accepted;
    });worker.join();REQUIRE(ordered&&producer_status==WrongProducer&&device.ConsumeDraw()==WrongOwner);
    REQUIRE(Snapshot(query)&&query.queued==2&&query.received==2&&query.consumed==2&&query.last_sequence==2&&query.last_object==43&&query.consumer!=query.producer&&!query.rendering_enabled);
    REQUIRE(SnapshotGeometry(geometry_query)&&geometry_query.sequence==2&&geometry_query.frame==100&&geometry_query.object==43
        &&geometry_query.geometry.streams==1&&!geometry_query.geometry.unsupported&&geometry_query.geometry.vertices[0].lifetime==123&&geometry_query.geometry.vertices[0].version==7);
    auto old_geometry=geometry_query;old_geometry.size=792;old_geometry.version=2;
    std::array<unsigned char,800> old_geometry_bytes;old_geometry_bytes.fill(0x3c);std::memcpy(old_geometry_bytes.data(),&old_geometry,792);
    REQUIRE(WePlayOn12MailboxGeometry(old_geometry_bytes.data())==1);
    for(size_t n=792;n<old_geometry_bytes.size();++n)REQUIRE(old_geometry_bytes[n]==0x3c);
    old_geometry=geometry_query;old_geometry.size=920;old_geometry.version=3;
    std::array<unsigned char,928> old_geometry_v3_bytes;old_geometry_v3_bytes.fill(0x4d);std::memcpy(old_geometry_v3_bytes.data(),&old_geometry,920);
    REQUIRE(WePlayOn12MailboxGeometry(old_geometry_v3_bytes.data())==1);
    for(size_t n=920;n<old_geometry_v3_bytes.size();++n)REQUIRE(old_geometry_v3_bytes[n]==0x4d);
    geometry_query.sequence=1;REQUIRE(!SnapshotGeometry(geometry_query));geometry_query.sequence=0;
    auto legacy_query=geometry_query;legacy_query.version=1;REQUIRE(!SnapshotGeometry(legacy_query));
    Message third=second;third.token=0;third.sequence=3;third.frame=101;third.object=44;REQUIRE(Queue(third)==Accepted);
    Message fourth=third;fourth.token=0;fourth.sequence=4;fourth.object=45;REQUIRE(Queue(fourth)==Accepted);
    std::thread overwrite([&]{device.ObserveDrawOwner();ordered=device.Receive(reinterpret_cast<void*>(third.resource12),third.token)
        &&device.Receive(reinterpret_cast<void*>(fourth.resource12),fourth.token)&&device.ConsumeDraw()==Accepted;});overwrite.join();
    REQUIRE(ordered&&Snapshot(query)&&query.dropped==1&&query.consumed==3&&query.last_sequence==4&&query.last_frame==101);
    REQUIRE(SnapshotGeometry(geometry_query)&&geometry_query.sequence==4&&geometry_query.geometry.unsupported);
    Message failed=fourth;failed.token=0;failed.sequence=5;failed.frame=102;REQUIRE(Queue(failed)==Accepted);
    std::thread rejected([&]{device.ObserveDrawOwner();ordered=!device.Pending()&&device.Receive(reinterpret_cast<void*>(failed.resource12),failed.token)
        &&device.Pending()&&device.DiscardDraw()==Accepted&&!device.Pending()&&device.ConsumeDraw()==NoMessage;});rejected.join();
    REQUIRE(ordered&&Snapshot(query)&&query.dropped==2&&query.consumed==3&&query.last_sequence==4);
    Message ordinary=fourth;ordinary.sequence=6;ordinary.frame=103;ordinary.token=0;REQUIRE(Queue(ordinary)==Accepted);
    std::shared_ptr<On12NativeMotion::Work> control_work;
    REQUIRE(device.Receive(reinterpret_cast<void*>(ordinary.resource12),ordinary.token)&&device.ConsumeControl(&control_work)==Malformed);
    std::thread ordinary_owner([&]{device.ObserveDrawOwner();ordered=device.ConsumeDraw()==Accepted;});ordinary_owner.join();REQUIRE(ordered);
    Message completion=ordinary;completion.sequence=7;completion.frame=104;completion.object=0;completion.token=0;
    auto work=std::make_shared<On12NativeMotion::Work>();auto end=std::make_shared<On12NativeMotion::Automatic>();end->kind=On12NativeMotion::AutomaticEnd;
    work->automatic=end;bool received_control=false;
    REQUIRE(Enqueue(completion,work,true)==Accepted&&device.Receive(reinterpret_cast<void*>(completion.resource12),completion.token,&received_control)&&received_control);
    REQUIRE(device.ConsumeDraw()==WrongOwner);
    DWORD foreign_control=Accepted;std::thread wrong_receiver([&]{foreign_control=device.ConsumeControl(&control_work);});wrong_receiver.join();REQUIRE(foreign_control==WrongOwner);
    REQUIRE(device.ConsumeControl(&control_work)==Accepted&&control_work==work&&control_work->automatic->kind==On12NativeMotion::AutomaticEnd);
    REQUIRE(Snapshot(query)&&query.queued==7&&query.received==7&&query.consumed==5&&query.dropped==2&&query.last_sequence==7&&query.last_frame==104&&query.last_object==0);
    auto disable=registration;disable.flags=1;REQUIRE(Register(disable)==Accepted&&!Snapshot(query));
    fourth.token=0;fourth.sequence=5;REQUIRE(Queue(fourth)==WrongResource);
    std::thread empty([&]{device.ObserveDrawOwner();ordered=device.ConsumeDraw()==NoMessage;});empty.join();REQUIRE(ordered);
    REQUIRE(Register(registration)==Stale);registration.cookie+=1;
    REQUIRE(Register(registration)==Accepted);Registration other=registration;other.cookie+=1;REQUIRE(Register(other)==WrongResource);
    REQUIRE(FixtureSeedToken(registration,UINT32_MAX-2));
    std::vector<Message> wrapped(MaxQueuedMessages);bool allocation_failed=false;
    Message retry;retry.device12=registration.device12;retry.resource12=registration.resource12;retry.cookie=registration.cookie;
    retry.sequence=1;retry.frame=9000;retry.object=55;FixtureFailNextEnqueue();
    try{Queue(retry);}catch(const std::bad_alloc&){allocation_failed=true;}
    REQUIRE(allocation_failed&&!retry.token);
    for(UINT n=0;n<wrapped.size();++n){wrapped[n]=retry;wrapped[n].sequence=n+1;REQUIRE(Queue(wrapped[n])==Accepted&&wrapped[n].token);}
    REQUIRE(wrapped[0].token==UINT32_MAX-1&&wrapped[1].token==UINT32_MAX&&wrapped[2].token==1&&wrapped.back().token==MaxQueuedMessages-2);
    auto overflow=retry;overflow.sequence=MaxQueuedMessages+1;REQUIRE(Queue(overflow)==Full&&!overflow.token);
    device.ObserveDrawOwner();
    REQUIRE(!device.Receive(reinterpret_cast<void*>(registration.resource12),wrapped[1].token));
    for(const auto& item:wrapped)REQUIRE(device.Receive(reinterpret_cast<void*>(item.resource12),item.token)&&device.ConsumeDraw()==Accepted);
    REQUIRE(Queue(overflow)==Accepted&&overflow.token==MaxQueuedMessages-1);
    REQUIRE(device.Receive(reinterpret_cast<void*>(overflow.resource12),overflow.token)&&device.ConsumeDraw()==Accepted);
    query={};query.device12=registration.device12;query.resource12=registration.resource12;query.cookie=registration.cookie;
    REQUIRE(Snapshot(query)&&query.queued==MaxQueuedMessages+1&&query.consumed==MaxQueuedMessages+1&&!query.dropped);
    disable=registration;disable.flags=1;REQUIRE(Register(disable)==Accepted);
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"ordered_metadata\":true,\"draw_owner_required\":true,\"foreign_producer_rejected\":true,\"rendering_enabled\":false}\n",checks);
}
