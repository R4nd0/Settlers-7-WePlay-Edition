#ifndef S7_NATIVE_MAILBOX_CPU_FIXTURE
#include "pch.h"
#endif
#include "on12_native_mailbox.h"
#include "on12_native_motion_packet.h"
#include "on12_native_colour_packet.h"
#include "water_on12_identity.h"
#include <array>
#include <deque>
#include <mutex>
#include <vector>
#include <algorithm>
#include <atomic>
#include <limits>
#include <new>

namespace On12NativeMailbox {
namespace {
struct Queued {Message message;std::shared_ptr<On12NativeMotion::Work> motion;};
struct Mailbox {Registration registration;DWORD producer=0,next_token=0;std::uint64_t last_queued=0;State* bound=nullptr;std::deque<Queued> messages;Query stats;Geometry geometry;
    std::shared_ptr<const On12Graphics::MotionShaderAssets> assets;std::vector<std::pair<std::uint64_t,void*>> outputs;On12NativeMotion::Statistics motion_stats;On12NativeMotion::HistoryStatistics history_stats;};
std::mutex mutex;std::array<State*,16> states{};std::vector<Mailbox> mailboxes;
std::vector<std::array<std::uint64_t,3>> used_registrations;
std::atomic<std::uint64_t> layout_sequence{0};
std::atomic<size_t> channel_count{0};
Mailbox* Find(std::uint64_t device,std::uint64_t resource,std::uint64_t cookie){
    for(auto& mailbox:mailboxes)if(mailbox.registration.device12==device&&mailbox.registration.resource12==resource&&mailbox.registration.cookie==cookie)return &mailbox;return nullptr;
}
}
#ifdef S7_NATIVE_MAILBOX_CPU_FIXTURE
namespace {bool fail_next_enqueue=false;}
bool FixtureSeedToken(const Registration& input,DWORD token){
    std::lock_guard<std::mutex> lock(mutex);auto* mailbox=Find(input.device12,input.resource12,input.cookie);
    if(!mailbox||mailbox->stats.queued||!mailbox->messages.empty())return false;mailbox->next_token=token;return true;
}
void FixtureFailNextEnqueue(){std::lock_guard<std::mutex> lock(mutex);fail_next_enqueue=true;}
#endif
std::uint64_t NextLayoutIdentity()noexcept {
    auto value=layout_sequence.load(std::memory_order_relaxed);
    while(value!=(std::numeric_limits<std::uint64_t>::max)())if(layout_sequence.compare_exchange_weak(value,value+1,std::memory_order_relaxed))return value+1;
    return 0;
}
State::~State(){std::lock_guard<std::mutex> lock(mutex);for(auto& state:states)if(state==this)state=nullptr;
    const bool last=std::none_of(states.begin(),states.end(),[&](const State* state){return state&&state->key_==key_;});
    mailboxes.erase(std::remove_if(mailboxes.begin(),mailboxes.end(),[&](const Mailbox& mailbox){return mailbox.bound==this||(last&&mailbox.registration.device12==key_);}),mailboxes.end());
    channel_count.store(mailboxes.size(),std::memory_order_release);
    for(auto* state:states)if(state)state->enabled_.store(std::any_of(mailboxes.begin(),mailboxes.end(),[&](const Mailbox& mailbox){return mailbox.registration.device12==state->key_;}),std::memory_order_release);}
bool State::Register(void* device){if(!device||key_)return false;std::lock_guard<std::mutex> lock(mutex);
    for(auto& state:states)if(!state){key_=reinterpret_cast<std::uintptr_t>(device);state=this;enabled_.store(std::any_of(mailboxes.begin(),mailboxes.end(),[&](const Mailbox& mailbox){return mailbox.registration.device12==key_;}),std::memory_order_release);return true;}return false;}
DWORD Register(const Registration& input){
    if(input.size!=sizeof(input)||input.version!=1||!input.device12||!input.resource12||!input.cookie||input.flags>1||input.reserved)return Malformed;
    std::lock_guard<std::mutex> lock(mutex);bool device=false;for(auto* state:states)if(state&&state->key_==input.device12)device=true;if(!device)return NoDevice;
    if(auto* existing=Find(input.device12,input.resource12,input.cookie)){
        if(existing->producer!=GetCurrentThreadId())return WrongProducer;
        if(input.flags){for(auto* state:states)if(state&&state->pending_valid_&&state->pending_.cookie==input.cookie&&state->pending_.device12==input.device12&&state->pending_.resource12==input.resource12){state->pending_valid_=false;state->pending_motion_.reset();}
            mailboxes.erase(std::remove_if(mailboxes.begin(),mailboxes.end(),[&](const Mailbox& mailbox){return &mailbox==existing;}),mailboxes.end());
            channel_count.store(mailboxes.size(),std::memory_order_release);
            const bool remaining=std::any_of(mailboxes.begin(),mailboxes.end(),[&](const Mailbox& mailbox){return mailbox.registration.device12==input.device12;});
            for(auto* state:states)if(state&&state->key_==input.device12)state->enabled_.store(remaining,std::memory_order_release);}
        return Accepted;
    }
    if(input.flags)return NoMessage;
    const std::array<std::uint64_t,3> key{{input.device12,input.resource12,input.cookie}};
    if(std::find(used_registrations.begin(),used_registrations.end(),key)!=used_registrations.end())return Stale;
    for(const auto& mailbox:mailboxes)if(mailbox.registration.device12==input.device12&&mailbox.registration.resource12==input.resource12)return WrongResource;
    if(mailboxes.size()>=64||used_registrations.size()>=8192)return Full;Mailbox value;value.registration=input;value.producer=GetCurrentThreadId();value.next_token=static_cast<DWORD>(input.cookie);
    value.stats.device12=input.device12;value.stats.resource12=input.resource12;value.stats.cookie=input.cookie;value.stats.producer=value.producer;value.stats.supported=1;
    used_registrations.push_back(key);mailboxes.push_back(std::move(value));channel_count.store(mailboxes.size(),std::memory_order_release);
    for(auto* state:states)if(state&&state->key_==input.device12)state->enabled_.store(true,std::memory_order_release);return Accepted;
}
DWORD Enqueue(Message& message,std::shared_ptr<On12NativeMotion::Work> motion,bool no_object=false){
    if(message.size!=sizeof(message)||message.version!=1||!message.sequence||!message.frame||(!message.object&&!no_object)||message.token||message.reserved)return Malformed;
    std::lock_guard<std::mutex> lock(mutex);auto* mailbox=Find(message.device12,message.resource12,message.cookie);if(!mailbox)return WrongResource;
    if(mailbox->producer!=GetCurrentThreadId())return WrongProducer;if(message.sequence<=mailbox->last_queued)return Stale;
    if(mailbox->messages.size()>=MaxQueuedMessages)return Full;
    // Successful tokens form a consecutive nonzero DWORD cycle. Receipt only
    // removes the FIFO head. The capacity is below the nonzero DWORD cycle,
    // so the next token cannot collide even across wrap. Commit it only after allocation
    // succeeds: failed submissions must not introduce gaps in that invariant.
    DWORD next=mailbox->next_token+1;if(!next)next=1;
    Message accepted=message;accepted.token=next;if(motion)motion->packet.marker=accepted;
#ifdef S7_NATIVE_MAILBOX_CPU_FIXTURE
    if(fail_next_enqueue){fail_next_enqueue=false;throw std::bad_alloc();}
#endif
    mailbox->messages.push_back({accepted,std::move(motion)});mailbox->next_token=next;mailbox->last_queued=message.sequence;++mailbox->stats.queued;
    message.token=accepted.token;return Accepted;
}
DWORD Queue(Message& message){return Enqueue(message,nullptr);}
void State::OfferOutput(void* resource12,void* resource9){
    if(!resource12||!resource9||!enabled_.load(std::memory_order_acquire))return;const auto key=reinterpret_cast<std::uintptr_t>(resource12);std::lock_guard<std::mutex> lock(mutex);
    for(auto& mailbox:mailboxes)if(mailbox.registration.device12==key_&&mailbox.assets){
        const bool requested=std::any_of(mailbox.messages.begin(),mailbox.messages.end(),[&](const Queued& value){return value.motion&&(value.motion->packet.output12==key||(value.motion->colour&&value.motion->colour->reactive_output12==key));});
        if(!requested)continue;
        auto found=std::find_if(mailbox.outputs.begin(),mailbox.outputs.end(),[&](const auto& value){return value.first==key;});
        if(found!=mailbox.outputs.end())found->second=resource9;else if(mailbox.outputs.size()<8)mailbox.outputs.emplace_back(key,resource9);
    }
}
void ForgetOutput(void* resource9){if(!channel_count.load(std::memory_order_acquire))return;std::lock_guard<std::mutex> lock(mutex);for(auto& mailbox:mailboxes)
    mailbox.outputs.erase(std::remove_if(mailbox.outputs.begin(),mailbox.outputs.end(),[&](const auto& value){return value.second==resource9;}),mailbox.outputs.end());}
bool State::Receive(void* resource,DWORD token,bool* control){
    if(control)*control=false;
    const auto key=reinterpret_cast<std::uintptr_t>(resource);std::lock_guard<std::mutex> lock(mutex);
    for(auto& mailbox:mailboxes)if(mailbox.registration.device12==key_&&mailbox.registration.resource12==key&&(!mailbox.bound||mailbox.bound==this)){
        if(mailbox.messages.empty()||mailbox.messages.front().message.token!=token)return false;
        if(pending_valid_){auto* previous=Find(key_,pending_.resource12,pending_.cookie);if(previous)++previous->stats.dropped;}
        mailbox.bound=this;pending_=mailbox.messages.front().message;pending_motion_=mailbox.messages.front().motion;pending_valid_=true;pending_receiver_=GetCurrentThreadId();mailbox.messages.pop_front();
        if(control)*control=pending_motion_&&pending_motion_->automatic&&pending_motion_->automatic->kind==On12NativeMotion::AutomaticEnd;
        ++mailbox.stats.received;mailbox.stats.receiver=GetCurrentThreadId();return true;
    }return false;
}
void State::ObserveDrawOwner(){owner_.store(GetCurrentThreadId(),std::memory_order_release);}
bool State::Pending(){if(!enabled_.load(std::memory_order_acquire)||!pending_valid_.load(std::memory_order_acquire))return false;std::lock_guard<std::mutex> lock(mutex);return owner_==GetCurrentThreadId()&&pending_valid_;}
DWORD State::ConsumeDraw(const Geometry* geometry,Message* message,std::shared_ptr<On12NativeMotion::Work>* motion){
    std::lock_guard<std::mutex> lock(mutex);if(!owner_||owner_!=GetCurrentThreadId())return WrongOwner;if(!pending_valid_)return NoMessage;
    if(pending_motion_&&pending_motion_->automatic&&pending_motion_->automatic->kind==On12NativeMotion::AutomaticEnd)return Malformed;
    return ConsumeLocked(geometry,message,motion);
}
DWORD State::ConsumeControl(std::shared_ptr<On12NativeMotion::Work>* motion){
    std::lock_guard<std::mutex> lock(mutex);if(!pending_valid_)return NoMessage;if(pending_receiver_!=GetCurrentThreadId())return WrongOwner;
    if(!pending_motion_||!pending_motion_->automatic||pending_motion_->automatic->kind!=On12NativeMotion::AutomaticEnd)return Malformed;
    return ConsumeLocked(nullptr,nullptr,motion);
}
DWORD State::ConsumeLocked(const Geometry* geometry,Message* message,std::shared_ptr<On12NativeMotion::Work>* motion){
    auto* mailbox=Find(key_,pending_.resource12,pending_.cookie);if(!mailbox||mailbox->bound!=this){pending_valid_=false;pending_motion_.reset();return WrongResource;}
    ++mailbox->stats.consumed;mailbox->stats.consumer=GetCurrentThreadId();mailbox->stats.last_sequence=pending_.sequence;
    mailbox->stats.last_frame=pending_.frame;mailbox->stats.last_object=pending_.object;mailbox->geometry=geometry?*geometry:Geometry{};
    if(message)*message=pending_;if(motion){*motion=pending_motion_;if(*motion){const auto found=std::find_if(mailbox->outputs.begin(),mailbox->outputs.end(),[&](const auto& value){return value.first==(*motion)->packet.output12;});
        (*motion)->output=found==mailbox->outputs.end()?nullptr:found->second;
        if((*motion)->colour){const auto coverage=std::find_if(mailbox->outputs.begin(),mailbox->outputs.end(),[&](const auto& value){return value.first==(*motion)->colour->reactive_output12;});
            (*motion)->colour_reactive_output=coverage==mailbox->outputs.end()?nullptr:coverage->second;}}}
    pending_motion_.reset();pending_valid_=false;return Accepted;
}
DWORD State::DiscardDraw(){
    std::lock_guard<std::mutex> lock(mutex);if(!owner_||owner_!=GetCurrentThreadId())return WrongOwner;if(!pending_valid_)return NoMessage;
    auto* mailbox=Find(key_,pending_.resource12,pending_.cookie);pending_valid_=false;pending_motion_.reset();
    if(!mailbox||mailbox->bound!=this)return WrongResource;++mailbox->stats.dropped;return Accepted;
}
bool Snapshot(Query& query){
    if(query.size!=sizeof(query)||query.version!=1||query.reserved)return false;std::lock_guard<std::mutex> lock(mutex);
    const auto* mailbox=Find(query.device12,query.resource12,query.cookie);if(!mailbox)return false;query=mailbox->stats;return true;
}
bool SnapshotGeometry(GeometryQuery& query){
    if(!GeometryLayout(query.size,query.version))return false;std::lock_guard<std::mutex> lock(mutex);
    const auto* mailbox=Find(query.device12,query.resource12,query.cookie);
    if(!mailbox||!mailbox->stats.consumed||(query.sequence&&query.sequence!=mailbox->stats.last_sequence))return false;
    query.sequence=mailbox->stats.last_sequence;query.frame=mailbox->stats.last_frame;query.object=mailbox->stats.last_object;query.geometry=mailbox->geometry;
    if(query.version==2&&(query.geometry.instance_mask||query.geometry.draw.instances!=1))query.geometry.unsupported=1;return true;
}
}
namespace On12NativeMotion {
DWORD Configure(const Configuration& input,std::shared_ptr<const On12Graphics::MotionShaderAssets> assets){
    using namespace On12NativeMailbox;
    if(input.size!=sizeof(input)||input.version!=1||input.flags>1||input.reserved||(!input.flags&&(!assets||!assets->Size())))return Malformed;
    std::lock_guard<std::mutex> lock(mutex);auto* channel=Find(input.device12,input.resource12,input.cookie);if(!channel)return WrongResource;
    if(channel->producer!=GetCurrentThreadId())return WrongProducer;if(!channel->messages.empty())return Full;
    channel->assets=input.flags?nullptr:std::move(assets);return Accepted;
}
DWORD Queue(Packet& packet){
    using namespace On12NativeMailbox;if(!Valid(packet))return Malformed;auto work=std::make_shared<Work>();work->packet=packet;
    {std::lock_guard<std::mutex> lock(mutex);auto* channel=Find(packet.marker.device12,packet.marker.resource12,packet.marker.cookie);
        if(!channel||!channel->assets)return WrongResource;if(channel->producer!=GetCurrentThreadId())return WrongProducer;work->assets=channel->assets;}
    return Enqueue(packet.marker,std::move(work),packet.flags==1);
}
DWORD Queue(Automatic& input){
    using namespace On12NativeMailbox;if(!Valid(input))return Malformed;auto work=std::make_shared<Work>();work->automatic=std::make_shared<Automatic>(input);
    work->packet.marker=input.marker;work->packet.output12=input.output12;work->packet.width=input.width;work->packet.height=input.height;
    {std::lock_guard<std::mutex> lock(mutex);auto* channel=Find(input.marker.device12,input.marker.resource12,input.marker.cookie);
        if(!channel||!channel->assets)return WrongResource;if(channel->producer!=GetCurrentThreadId())return WrongProducer;work->assets=channel->assets;}
    return Enqueue(input.marker,std::move(work),true);
}
DWORD Queue(Reactive& input){
    using namespace On12NativeMailbox;if(!Valid(input))return Malformed;auto work=std::make_shared<Work>();work->reactive=std::make_shared<Reactive>(input);
    work->packet.marker=input.marker;work->packet.output12=input.output12;work->packet.width=input.width;work->packet.height=input.height;
    {std::lock_guard<std::mutex> lock(mutex);auto* channel=Find(input.marker.device12,input.marker.resource12,input.marker.cookie);
        if(!channel||!channel->assets)return WrongResource;if(channel->producer!=GetCurrentThreadId())return WrongProducer;work->assets=channel->assets;}
    return Enqueue(input.marker,std::move(work),true);
}
DWORD Queue(ColourAutomatic& input){
    using namespace On12NativeMailbox;if(!Valid(input))return Malformed;
    auto work=std::make_shared<Work>();auto colour=std::make_shared<ColourAutomatic>(input);
    work->colour=colour;work->automatic=std::shared_ptr<const Automatic>(colour,&colour->automatic);
    work->packet.marker=input.automatic.marker;work->packet.output12=input.automatic.output12;work->packet.width=input.automatic.width;work->packet.height=input.automatic.height;
    {std::lock_guard<std::mutex> lock(mutex);auto* channel=Find(input.automatic.marker.device12,input.automatic.marker.resource12,input.automatic.marker.cookie);
        if(!channel||!channel->assets)return WrongResource;if(channel->producer!=GetCurrentThreadId())return WrongProducer;
        const auto* asset=channel->assets->Find(input.vertex_key,input.pixel_key,true);if(!asset||!asset->colour_motion||asset->target!=1||asset->reactive_target!=2)return Malformed;
        work->assets=channel->assets;}
    return Enqueue(input.automatic.marker,std::move(work),true);
}
bool Snapshot(Statistics& query){using namespace On12NativeMailbox;if(query.size!=sizeof(query)||query.version!=1)return false;
    std::lock_guard<std::mutex> lock(mutex);const auto* channel=Find(query.device12,query.resource12,query.cookie);if(!channel)return false;
    const auto keys=query;query=channel->motion_stats;query.device12=keys.device12;query.resource12=keys.resource12;query.cookie=keys.cookie;return true;}
bool Snapshot(HistoryStatistics& query){using namespace On12NativeMailbox;if(!HistoryLayout(query.size,query.version)||query.reserved)return false;
    std::lock_guard<std::mutex> lock(mutex);const auto* channel=Find(query.device12,query.resource12,query.cookie);if(!channel)return false;
    const auto keys=query;query=channel->history_stats;query.size=keys.size;query.version=keys.version;query.device12=keys.device12;query.resource12=keys.resource12;query.cookie=keys.cookie;return true;}
void ReportHistory(const On12NativeMailbox::Message& marker,const HistoryStatistics& stats){using namespace On12NativeMailbox;
    std::lock_guard<std::mutex> lock(mutex);if(auto* channel=Find(marker.device12,marker.resource12,marker.cookie))channel->history_stats=stats;}
void Report(const On12NativeMailbox::Message& marker,HRESULT result,bool applied,bool restored){using namespace On12NativeMailbox;
    std::lock_guard<std::mutex> lock(mutex);auto* channel=Find(marker.device12,marker.resource12,marker.cookie);if(!channel)return;
    auto& stats=channel->motion_stats;stats.result=result;stats.owner=GetCurrentThreadId();stats.last_frame=marker.frame;
    if(applied){++stats.applied;channel->stats.rendering_enabled=1;}if(restored)++stats.restored;
    if(FAILED(result))++stats.failures;else if(!applied&&!restored)++stats.rejected;
}
}
extern "C" DWORD WINAPI WePlayOn12MailboxRegister(void* opaque){
    WaterOn12Identity::Guard guard;On12NativeMailbox::Registration value;SIZE_T bytes=0;
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)||bytes!=sizeof(value))return On12NativeMailbox::Malformed;
    try{return On12NativeMailbox::Register(value);}catch(...){return On12NativeMailbox::Full;}
}
extern "C" DWORD WINAPI WePlayOn12MailboxQueue(void* opaque){
    WaterOn12Identity::Guard guard;On12NativeMailbox::Message value;SIZE_T bytes=0;
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)||bytes!=sizeof(value))return On12NativeMailbox::Malformed;
    try{const auto status=On12NativeMailbox::Queue(value);if(status!=On12NativeMailbox::Accepted)return status;
        return WriteProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)&&bytes==sizeof(value)?status:On12NativeMailbox::Malformed;
    }catch(...){return On12NativeMailbox::Full;}
}
extern "C" DWORD WINAPI WePlayOn12MailboxQuery(void* opaque){
    WaterOn12Identity::Guard guard;On12NativeMailbox::Query value;SIZE_T bytes=0;
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)||bytes!=sizeof(value))return 0;
    try{if(!On12NativeMailbox::Snapshot(value))return 0;return WriteProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)&&bytes==sizeof(value)?1u:0u;}catch(...){return 0;}
}
extern "C" DWORD WINAPI WePlayOn12MailboxGeometry(void* opaque){
    WaterOn12Identity::Guard guard;On12NativeMailbox::GeometryQuery value;SIZE_T bytes=0;
    DWORD header[2]{};
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,header,sizeof(header),&bytes)||bytes!=sizeof(header)||!On12NativeMailbox::GeometryLayout(header[0],header[1]))return 0;
    if(!ReadProcessMemory(GetCurrentProcess(),opaque,&value,header[0],&bytes)||bytes!=header[0])return 0;
    try{if(!On12NativeMailbox::SnapshotGeometry(value))return 0;return WriteProcessMemory(GetCurrentProcess(),opaque,&value,header[0],&bytes)&&bytes==header[0]?1u:0u;}catch(...){return 0;}
}
extern "C" DWORD WINAPI WePlayOn12MotionConfigure(void* opaque){
    WaterOn12Identity::Guard guard;On12NativeMotion::Configuration value;SIZE_T bytes=0;
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)||bytes!=sizeof(value)
        ||value.size!=sizeof(value)||value.version!=1||value.flags>1||value.reserved)return On12NativeMailbox::Malformed;
    try{std::shared_ptr<On12Graphics::MotionShaderAssets> assets;
        if(!value.flags){if(!value.assets||value.assets>UINTPTR_MAX||value.asset_bytes<52||value.asset_bytes>16*1024*1024)return On12NativeMailbox::Malformed;
            std::vector<unsigned char> raw(static_cast<size_t>(value.asset_bytes));
            if(!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(static_cast<std::uintptr_t>(value.assets)),raw.data(),raw.size(),&bytes)||bytes!=raw.size())return On12NativeMailbox::Malformed;
            assets=std::make_shared<On12Graphics::MotionShaderAssets>();if(!assets->Load(raw.data(),raw.size()))return On12NativeMailbox::Malformed;}
        return On12NativeMotion::Configure(value,std::move(assets));
    }catch(...){return On12NativeMailbox::Full;}
}
extern "C" DWORD WINAPI WePlayOn12MotionQueue(void* opaque){
    WaterOn12Identity::Guard guard;On12NativeMotion::Packet value;SIZE_T bytes=0;DWORD header[2]{};
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,header,sizeof(header),&bytes)||bytes!=sizeof(header))return On12NativeMailbox::Malformed;
    On12NativeMotion::LegacyPacket legacy;On12NativeMotion::LegacyPacketV2 legacy2;const bool old=header[0]==sizeof(legacy)&&header[1]==1;
    const bool old2=header[0]==sizeof(legacy2)&&header[1]==2;
    if(old){if(!ReadProcessMemory(GetCurrentProcess(),opaque,&legacy,sizeof(legacy),&bytes)||bytes!=sizeof(legacy)||!On12NativeMotion::Expand(legacy,value))return On12NativeMailbox::Malformed;}
    else if(old2){if(!ReadProcessMemory(GetCurrentProcess(),opaque,&legacy2,sizeof(legacy2),&bytes)||bytes!=sizeof(legacy2)||!On12NativeMotion::Expand(legacy2,value))return On12NativeMailbox::Malformed;}
    else if(header[0]!=sizeof(value)||header[1]!=3||!ReadProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)||bytes!=sizeof(value))return On12NativeMailbox::Malformed;
    try{const auto status=On12NativeMotion::Queue(value);if(status!=On12NativeMailbox::Accepted)return status;
        if(old){legacy.marker=value.marker;return WriteProcessMemory(GetCurrentProcess(),opaque,&legacy,sizeof(legacy),&bytes)&&bytes==sizeof(legacy)?status:On12NativeMailbox::Malformed;}
        if(old2){legacy2.marker=value.marker;return WriteProcessMemory(GetCurrentProcess(),opaque,&legacy2,sizeof(legacy2),&bytes)&&bytes==sizeof(legacy2)?status:On12NativeMailbox::Malformed;}
        return WriteProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)&&bytes==sizeof(value)?status:On12NativeMailbox::Malformed;
    }catch(...){return On12NativeMailbox::Full;}
}
extern "C" DWORD WINAPI WePlayOn12MotionQuery(void* opaque){
    WaterOn12Identity::Guard guard;On12NativeMotion::Statistics value;SIZE_T bytes=0;
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)||bytes!=sizeof(value))return 0;
    try{if(!On12NativeMotion::Snapshot(value))return 0;return WriteProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)&&bytes==sizeof(value)?1u:0u;}catch(...){return 0;}
}
extern "C" DWORD WINAPI WePlayOn12MotionAutomatic(void* opaque){
    WaterOn12Identity::Guard guard;On12NativeMotion::Automatic value;SIZE_T bytes=0;
    // This ABI has one fixed extent. Read its bounded snapshot once, then
    // validate that same snapshot instead of reading its header separately.
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)||bytes!=sizeof(value)
        ||value.size!=sizeof(value)||value.version!=1)return On12NativeMailbox::Malformed;
    try{const auto status=On12NativeMotion::Queue(value);if(status!=On12NativeMailbox::Accepted)return status;
        return WriteProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)&&bytes==sizeof(value)?status:On12NativeMailbox::Malformed;
    }catch(...){return On12NativeMailbox::Full;}
}
extern "C" DWORD WINAPI WePlayOn12MotionColour(void* opaque){
    WaterOn12Identity::Guard guard;On12NativeMotion::ColourAutomatic value;SIZE_T bytes=0;
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)||bytes!=sizeof(value)||!On12NativeMotion::Valid(value))return On12NativeMailbox::Malformed;
    try{const auto status=On12NativeMotion::Queue(value);if(status!=On12NativeMailbox::Accepted)return status;
        return WriteProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)&&bytes==sizeof(value)?status:On12NativeMailbox::Malformed;
    }catch(...){return On12NativeMailbox::Full;}
}
extern "C" DWORD WINAPI WePlayOn12MotionHistory(void* opaque){
    WaterOn12Identity::Guard guard;On12NativeMotion::HistoryStatistics value;SIZE_T bytes=0;DWORD header[2]{};
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,header,sizeof(header),&bytes)||bytes!=sizeof(header)
        ||!On12NativeMotion::HistoryLayout(header[0],header[1])
        ||!ReadProcessMemory(GetCurrentProcess(),opaque,&value,header[0],&bytes)||bytes!=header[0])return 0;
    try{if(!On12NativeMotion::Snapshot(value))return 0;return WriteProcessMemory(GetCurrentProcess(),opaque,&value,header[0],&bytes)&&bytes==header[0]?1u:0u;}catch(...){return 0;}
}
extern "C" DWORD WINAPI WePlayOn12MotionReactive(void* opaque){
    WaterOn12Identity::Guard guard;On12NativeMotion::Reactive value;SIZE_T bytes=0;
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)||bytes!=sizeof(value)
        ||value.size!=sizeof(value)||value.version!=1)return On12NativeMailbox::Malformed;
    try{const auto status=On12NativeMotion::Queue(value);if(status!=On12NativeMailbox::Accepted)return status;
        return WriteProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)&&bytes==sizeof(value)?status:On12NativeMailbox::Malformed;
    }catch(...){return On12NativeMailbox::Full;}
}
