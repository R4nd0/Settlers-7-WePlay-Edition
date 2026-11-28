#ifndef S7_NATIVE_MAILBOX_CPU_FIXTURE
#include "pch.h"
#endif
#include "on12_native_mailbox.h"
#include "water_on12_identity.h"
#include <array>
#include <deque>
#include <mutex>
#include <vector>
#include <algorithm>
#include <atomic>
#include <limits>

namespace On12NativeMailbox {
namespace {
struct Mailbox {Registration registration;DWORD producer=0,next_token=0;std::uint64_t last_queued=0;State* bound=nullptr;std::deque<Message> messages;Query stats;Geometry geometry;};
std::mutex mutex;std::array<State*,16> states{};std::vector<Mailbox> mailboxes;
std::vector<std::array<std::uint64_t,3>> used_registrations;
std::atomic<std::uint64_t> layout_sequence{0};
Mailbox* Find(std::uint64_t device,std::uint64_t resource,std::uint64_t cookie){
    for(auto& mailbox:mailboxes)if(mailbox.registration.device12==device&&mailbox.registration.resource12==resource&&mailbox.registration.cookie==cookie)return &mailbox;return nullptr;
}
}
std::uint64_t NextLayoutIdentity()noexcept {
    auto value=layout_sequence.load(std::memory_order_relaxed);
    while(value!=(std::numeric_limits<std::uint64_t>::max)())if(layout_sequence.compare_exchange_weak(value,value+1,std::memory_order_relaxed))return value+1;
    return 0;
}
State::~State(){std::lock_guard<std::mutex> lock(mutex);for(auto& state:states)if(state==this)state=nullptr;
    const bool last=std::none_of(states.begin(),states.end(),[&](const State* state){return state&&state->key_==key_;});
    mailboxes.erase(std::remove_if(mailboxes.begin(),mailboxes.end(),[&](const Mailbox& mailbox){return mailbox.bound==this||(last&&mailbox.registration.device12==key_);}),mailboxes.end());}
bool State::Register(void* device){if(!device||key_)return false;std::lock_guard<std::mutex> lock(mutex);
    for(auto& state:states)if(!state){key_=reinterpret_cast<std::uintptr_t>(device);state=this;return true;}return false;}
DWORD Register(const Registration& input){
    if(input.size!=sizeof(input)||input.version!=1||!input.device12||!input.resource12||!input.cookie||input.flags>1||input.reserved)return Malformed;
    std::lock_guard<std::mutex> lock(mutex);bool device=false;for(auto* state:states)if(state&&state->key_==input.device12)device=true;if(!device)return NoDevice;
    if(auto* existing=Find(input.device12,input.resource12,input.cookie)){
        if(existing->producer!=GetCurrentThreadId())return WrongProducer;
        if(input.flags){for(auto* state:states)if(state&&state->pending_valid_&&state->pending_.cookie==input.cookie&&state->pending_.device12==input.device12&&state->pending_.resource12==input.resource12)state->pending_valid_=false;
            mailboxes.erase(std::remove_if(mailboxes.begin(),mailboxes.end(),[&](const Mailbox& mailbox){return &mailbox==existing;}),mailboxes.end());}
        return Accepted;
    }
    if(input.flags)return NoMessage;
    const std::array<std::uint64_t,3> key{{input.device12,input.resource12,input.cookie}};
    if(std::find(used_registrations.begin(),used_registrations.end(),key)!=used_registrations.end())return Stale;
    for(const auto& mailbox:mailboxes)if(mailbox.registration.device12==input.device12&&mailbox.registration.resource12==input.resource12)return WrongResource;
    if(mailboxes.size()>=64||used_registrations.size()>=8192)return Full;Mailbox value;value.registration=input;value.producer=GetCurrentThreadId();value.next_token=static_cast<DWORD>(input.cookie);
    value.stats.device12=input.device12;value.stats.resource12=input.resource12;value.stats.cookie=input.cookie;value.stats.producer=value.producer;value.stats.supported=1;
    used_registrations.push_back(key);mailboxes.push_back(std::move(value));return Accepted;
}
DWORD Queue(Message& message){
    if(message.size!=sizeof(message)||message.version!=1||!message.sequence||!message.frame||!message.object||message.token||message.reserved)return Malformed;
    std::lock_guard<std::mutex> lock(mutex);auto* mailbox=Find(message.device12,message.resource12,message.cookie);if(!mailbox)return WrongResource;
    if(mailbox->producer!=GetCurrentThreadId())return WrongProducer;if(message.sequence<=mailbox->last_queued)return Stale;
    if(mailbox->messages.size()>=1024)return Full;
    do{++mailbox->next_token;}while(!mailbox->next_token||std::any_of(mailbox->messages.begin(),mailbox->messages.end(),[&](const Message& queued){return queued.token==mailbox->next_token;}));
    Message accepted=message;accepted.token=mailbox->next_token;mailbox->messages.push_back(accepted);mailbox->last_queued=message.sequence;++mailbox->stats.queued;
    message.token=accepted.token;return Accepted;
}
bool State::Receive(void* resource,DWORD token){
    const auto key=reinterpret_cast<std::uintptr_t>(resource);std::lock_guard<std::mutex> lock(mutex);
    for(auto& mailbox:mailboxes)if(mailbox.registration.device12==key_&&mailbox.registration.resource12==key&&(!mailbox.bound||mailbox.bound==this)){
        if(mailbox.messages.empty()||mailbox.messages.front().token!=token)return false;
        if(pending_valid_){auto* previous=Find(key_,pending_.resource12,pending_.cookie);if(previous)++previous->stats.dropped;}
        mailbox.bound=this;pending_=mailbox.messages.front();pending_valid_=true;mailbox.messages.pop_front();
        ++mailbox.stats.received;mailbox.stats.receiver=GetCurrentThreadId();return true;
    }return false;
}
void State::ObserveDrawOwner(){std::lock_guard<std::mutex> lock(mutex);owner_=GetCurrentThreadId();}
bool State::Pending(){std::lock_guard<std::mutex> lock(mutex);return owner_==GetCurrentThreadId()&&pending_valid_;}
DWORD State::ConsumeDraw(const Geometry* geometry){
    std::lock_guard<std::mutex> lock(mutex);if(!owner_||owner_!=GetCurrentThreadId())return WrongOwner;if(!pending_valid_)return NoMessage;
    auto* mailbox=Find(key_,pending_.resource12,pending_.cookie);if(!mailbox||mailbox->bound!=this){pending_valid_=false;return WrongResource;}
    ++mailbox->stats.consumed;mailbox->stats.consumer=GetCurrentThreadId();mailbox->stats.last_sequence=pending_.sequence;
    mailbox->stats.last_frame=pending_.frame;mailbox->stats.last_object=pending_.object;mailbox->geometry=geometry?*geometry:Geometry{};pending_valid_=false;return Accepted;
}
DWORD State::DiscardDraw(){
    std::lock_guard<std::mutex> lock(mutex);if(!owner_||owner_!=GetCurrentThreadId())return WrongOwner;if(!pending_valid_)return NoMessage;
    auto* mailbox=Find(key_,pending_.resource12,pending_.cookie);pending_valid_=false;
    if(!mailbox||mailbox->bound!=this)return WrongResource;++mailbox->stats.dropped;return Accepted;
}
bool Snapshot(Query& query){
    if(query.size!=sizeof(query)||query.version!=1||query.reserved)return false;std::lock_guard<std::mutex> lock(mutex);
    const auto* mailbox=Find(query.device12,query.resource12,query.cookie);if(!mailbox)return false;query=mailbox->stats;return true;
}
bool SnapshotGeometry(GeometryQuery& query){
    if(query.size!=sizeof(query)||query.version!=2)return false;std::lock_guard<std::mutex> lock(mutex);
    const auto* mailbox=Find(query.device12,query.resource12,query.cookie);
    if(!mailbox||!mailbox->stats.consumed||(query.sequence&&query.sequence!=mailbox->stats.last_sequence))return false;
    query.sequence=mailbox->stats.last_sequence;query.frame=mailbox->stats.last_frame;query.object=mailbox->stats.last_object;query.geometry=mailbox->geometry;return true;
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
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,header,sizeof(header),&bytes)||bytes!=sizeof(header)||header[0]!=sizeof(value)||header[1]!=2)return 0;
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)||bytes!=sizeof(value))return 0;
    try{if(!On12NativeMailbox::SnapshotGeometry(value))return 0;return WriteProcessMemory(GetCurrentProcess(),opaque,&value,sizeof(value),&bytes)&&bytes==sizeof(value)?1u:0u;}catch(...){return 0;}
}
