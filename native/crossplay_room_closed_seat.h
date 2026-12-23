#pragma once
#include "crossplay_ai_preparation_source.h"
#include "crossplay_closed_preparation.h"
#include "crossplay_gold_closed_preparation.h"

// Every client of a room holds the original neutral preparation identity for
// each closed seat: its own slot number, kind 4 and an empty name. On the host
// the original Start (or the lobby's own close action) writes it next to the
// closed-slot cache change, as in a LAN game. Guests receive the closed roster
// through the room configuration, so the same identity is applied there with
// the original leaf setters already used by the two-human closed-slot bridge.
// Rows of humans, CPUs and other seats keep every byte.
namespace CrossplayRoomClosedSeat {
struct Text {const char* data;uint32_t capacity,length,extra;};
constexpr uint32_t Neutral=4;

inline bool Applied(const unsigned char* row,uint32_t slot) {
    const auto& name=*reinterpret_cast<const Text*>(row+0x1c);
    return CrossplayChat::Word(row+0x5c)==slot && CrossplayChat::Word(row+0x60)==1
        && CrossplayChat::Word(row+0x64)==Neutral && !name.length && (!name.data || !name.data[0]);
}
inline bool Eligible(const unsigned char* row,uint32_t slot,size_t row_size) {
    using CrossplayNativeCodec::Detail::Readable;
    using CrossplayNative::HistoryRoleDetail::Writable;
    if(!Readable(row,row_size) || !Writable(const_cast<unsigned char*>(row)+0x1c,16)
        || !Writable(const_cast<unsigned char*>(row)+0x5c,4) || !Writable(const_cast<unsigned char*>(row)+0x64,4))return false;
    const uint32_t current=CrossplayChat::Word(row+0x5c),kind=CrossplayChat::Word(row+0x64);
    const auto& name=*reinterpret_cast<const Text*>(row+0x1c);
    if((current!=UINT32_MAX && current!=slot) || CrossplayChat::Word(row+0x60)!=1 || (kind!=1 && kind!=Neutral)
        || name.length>64 || (name.length && name.capacity<=name.length))return false;
    if(!name.data)return !name.length && !name.capacity;
    return Readable(name.data,name.length+1) && !name.data[name.length];
}
inline bool Preserved(const unsigned char* before,const unsigned char* after,size_t bytes,size_t at) {
    for(size_t i=0;i<bytes;++i) {
        if((i>=at+0x1c && i<at+0x2c) || (i>=at+0x5c && i<at+0x60) || (i>=at+0x64 && i<at+0x68))continue;
        if(before[i]!=after[i])return false;
    }
    return true;
}

// The original consumer's branch for subtype 54 (open). Its jump tables and the
// closed branch are already pinned; the bytes here are equal in both History
// editions except for the relative calls and the two import addresses.
inline bool OpenBranch(Crossplay::Edition edition) {
    const uintptr_t at=edition==Crossplay::Edition::UbisoftHistory?0x841201:edition==Crossplay::Edition::SteamHistory?0x840fd1:0;
    if(!at)return edition==Crossplay::Edition::Gold;
    constexpr size_t length=0xa3;
    const auto* bytes=reinterpret_cast<const unsigned char*>(at);
    if(!CrossplayNativeCodec::Detail::Readable(bytes,length))return false;
    uint64_t hash=14695981039346656037ull;
    for(size_t i=0;i<length;++i){
        const bool relocated=(i>=3 && i<7) || (i>=0x11 && i<0x15) || (i>=0x9a && i<0x9e) || i>=0x9f;
        hash=(hash^(relocated?0:bytes[i]))*1099511628211ull;
    }
    return hash==0x2baa7da123741eb7ull;
}

// History's configuration handler adopts the map but not the seat vector; the
// original CChangePlayerSlotEvent opens (subtype 54) or closes (55) a seat, as
// the host's own lobby does in a LAN game. Build it for any seat and hand it to
// the original factory, reader and local-only queue; it must reserialize identically.
inline bool DeliverSlot(Crossplay::Edition edition,uint32_t host,uint32_t slot,bool open) {
    using namespace CrossplayNativeCodec;
    if(host==UINT32_MAX || !slot || slot>CrossplaySessionConfig::Slots || !CrossplayClosedSlot::Methods(edition)
        || (open && !OpenBranch(edition)))return false;
    std::vector<unsigned char> wire(17);
    CrossplayChat::Put(wire.data(),CrossplayClosedSlot::Class);
    CrossplayChat::Put(wire.data()+4,open?7u|(54u<<16):CrossplayClosedSlot::Type);
    CrossplayChat::Put(wire.data()+8,host);
    wire[12]=1;
    CrossplayChat::Put(wire.data()+13,slot);
    auto p=Detail::Pin(edition);p.event_vt=CrossplayClosedSlot::Vtable(edition);
    Detail::OwnedStream stream(p);if(!stream.initialized)return false;
    stream.value.bytes=wire.data();stream.value.capacity=stream.value.length=static_cast<uint32_t>(wire.size());stream.value.external=1;
    Detail::Visitor reader{p.reader_vt,1,&stream.value,0};
    void* decoded=p.gold?Detail::GoldRead(p.read,&reader,"WePlayEvent"):
        reinterpret_cast<void* (__thiscall*)(void*,const char*,uint32_t)>(p.read)(&reader,"WePlayEvent",0);
    if(!decoded || !Detail::Readable(decoded,20) || *static_cast<const uintptr_t*>(decoded)!=p.event_vt)return false;
    std::vector<unsigned char> repeated;
    bool okay=stream.value.position==wire.size() && Detail::Encode(p,decoded,repeated) && repeated==wire;
    uintptr_t sender=0;void* transport=okay?Detail::Transport(edition,sender):nullptr;
    if(transport)reinterpret_cast<void (__thiscall*)(void*,const void*,uint32_t,uint32_t,uint32_t,uint32_t)>(sender)(transport,decoded,0,0,0,0);
    else okay=false;
    reinterpret_cast<void (__thiscall*)(void*,uint32_t)>(*reinterpret_cast<const uintptr_t*>(p.event_vt))(decoded,1);
    return okay;
}

// The map flag of the setup root (History root+0x58, Gold root+0x64; crossplay_room_root_flag.h). Read and write it on
// the buffer the root capture serializes.
inline unsigned char* RootMapFlag(Crossplay::Edition edition,unsigned capacity,CrossplayAIPreparationSource::View& view) {
    unsigned stage=0;
    if(!CrossplayAIPreparationSource::CaptureView(edition,capacity,view,stage))return nullptr;
    auto* at=const_cast<unsigned char*>(view.buffer)+0x34+(edition==Crossplay::Edition::Gold?0x64:0x58);
    return CrossplayNative::HistoryRoleDetail::Writable(at,4)?at:nullptr;
}
inline bool ReadRootMapFlag(Crossplay::Edition edition,unsigned capacity,uint32_t& value) {
    CrossplayAIPreparationSource::View view;
    const auto* at=RootMapFlag(edition,capacity,view);
    if(!at)return false;
    value=CrossplayChat::Word(at);
    return value<=1 && view.Stable();
}
inline bool SetRootMapFlag(Crossplay::Edition edition,unsigned capacity,uint32_t value) {
    CrossplayAIPreparationSource::View view;
    auto* at=RootMapFlag(edition,capacity,view);
    if(!at || value>1)return false;
    if(CrossplayChat::Word(at)!=value)CrossplayChat::Put(at,value);
    return CrossplayChat::Word(at)==value && view.Stable();
}

// A seat that is open again must look like a fresh open seat (no slot, kind 1): the original claim for a joining human
// and the CPU and closed identities all start from that row. Its other fields are written by whoever takes the seat.
// A player who left still holds the row until the original "removed" event has run; release does what that event does
// with it (Gold 0x9dff50, History 0x586a50), for a seat the native lobby shows open and nobody in the room has.
enum class Row {Open,Edit,Release,Busy};
inline Row Inspect(Crossplay::Edition edition,const unsigned char* row,uint32_t slot,bool release) {
    const uint32_t current=CrossplayChat::Word(row+0x5c),state=CrossplayChat::Word(row+0x60),kind=CrossplayChat::Word(row+0x64);
    if(state==3 && kind==1 && current==slot)return release?Row::Release:Row::Busy;
    if(state!=1 || (current!=UINT32_MAX && current!=slot) || (kind!=1 && kind!=2 && kind!=Neutral))return Row::Busy;
    // Gold may number a seat that was never used; History's claim wants no number.
    return kind==1 && (current==UINT32_MAX || edition==Crossplay::Edition::Gold)?Row::Open:Row::Edit;
}
inline void Free(Crossplay::Edition edition,unsigned char* row,Row found) {
    if(found!=Row::Edit && found!=Row::Release)return;
    if(found==Row::Release){
        CrossplayChat::Put(row+0x18,CrossplayChat::Word(row));
        CrossplayChat::Put(row+0x60,1);
        if(edition!=Crossplay::Edition::Gold)row[0x71]=0;
    }
    CrossplayChat::Put(row+0x5c,UINT32_MAX);
    CrossplayChat::Put(row+0x64,1);
}
// False while the row cannot be opened yet: the original also keeps a change in a second buffer for a moment.
inline bool OpenRow(Crossplay::Edition edition,unsigned capacity,uint32_t slot,bool release=false) {
    CrossplayAIPreparationSource::View view;
    unsigned stage=0;
    if(!slot || slot>capacity || !CrossplayAIPreparationSource::CaptureView(edition,capacity,view,stage)
        || view.rows!=view.getrows)return false;
    auto* row=view.rows+slot*view.row_size;
    using CrossplayNative::HistoryRoleDetail::Writable;
    if(!Writable(row,view.row_size))return false;
    const auto found=Inspect(edition,row,slot,release);
    if(found==Row::Busy)return false;
    Free(edition,row,found);
    return view.Stable();
}

// The values a closed seat keeps from its earlier use on the host (a removed CPU leaves its profile and difficulty).
// The setup root compares them, so every guest takes the host's.
struct Values {uint32_t slot=0,profile=0,home=0,difficulty=0,peaceful=0;};
constexpr unsigned char ValuesMagic[]={'S','7','R','S','E','A','T',1};
constexpr size_t ValuesHeader=sizeof(ValuesMagic)+Crossplay::Digest{}.size();
inline bool Valid(const Values& value) {
    return value.slot && value.slot<=CrossplaySessionConfig::Slots && value.peaceful<=UINT8_MAX;
}
inline bool Frame(const Values& value,const Crossplay::Digest& config,std::vector<unsigned char>& frame) {
    frame.clear();
    if(!Valid(value))return false;
    frame.assign(ValuesMagic,ValuesMagic+sizeof(ValuesMagic));
    frame.insert(frame.end(),config.begin(),config.end());
    frame.resize(ValuesHeader+20);
    const uint32_t words[]={value.slot,value.profile,value.home,value.difficulty,value.peaceful};
    for(size_t i=0;i<5;++i)CrossplayChat::Put(frame.data()+ValuesHeader+i*4,words[i]);
    return true;
}
inline bool Decode(const std::vector<unsigned char>& frame,const Crossplay::Digest& config,uint32_t slot,Values& value) {
    value={};
    if(frame.size()!=ValuesHeader+20 || memcmp(frame.data(),ValuesMagic,sizeof(ValuesMagic))
        || memcmp(frame.data()+sizeof(ValuesMagic),config.data(),config.size()))return false;
    const auto word=[&](size_t i){return CrossplayChat::Word(frame.data()+ValuesHeader+i*4);};
    const Values candidate{word(0),word(1),word(2),word(3),word(4)};
    if(candidate.slot!=slot || !Valid(candidate))return false;
    value=candidate;return true;
}
// Guest: after Apply gave the seat its neutral identity.
inline bool Write(Crossplay::Edition edition,unsigned capacity,const Values& value) {
    CrossplayAIPreparationSource::View view;
    unsigned stage=0;
    if(!Valid(value) || value.slot>capacity || !CrossplayAIPreparationSource::CaptureView(edition,capacity,view,stage)
        || view.rows!=view.getrows)return false;
    auto* row=view.rows+value.slot*view.row_size;
    using CrossplayNative::HistoryRoleDetail::Writable;
    if(!Applied(row,value.slot) || !Writable(row+0x18,4) || !Writable(row+0x30,4) || !Writable(row+0x6c,5))return false;
    CrossplayChat::Put(row+0x18,value.profile);CrossplayChat::Put(row+0x30,value.home);
    CrossplayChat::Put(row+0x6c,value.difficulty);row[0x70]=static_cast<unsigned char>(value.peaceful);
    return Applied(row,value.slot) && view.Stable();
}

// slot is the 1-based room seat. changed reports a native write.
inline bool Apply(Crossplay::Edition edition,unsigned capacity,uint32_t slot,bool& changed) {
    changed=false;
    CrossplayAIPreparationSource::View view;
    unsigned stage=0;
    if(!slot || slot>capacity || !CrossplayAIPreparationSource::CaptureView(edition,capacity,view,stage)
        || view.rows!=view.getrows)return false;
    const size_t at=slot*view.row_size,bytes=25*view.row_size;
    auto* row=view.rows+at;
    if(!Eligible(row,slot,view.row_size))return false;
    if(Applied(row,slot))return view.Stable();
    const bool gold=edition==Crossplay::Edition::Gold;
    CrossplayClosedPreparation::Pin pin{};
    if(gold ? !CrossplayGoldClosedPreparation::Methods()
            : (!CrossplayClosedPreparation::Layout(edition,pin) || !CrossplayClosedPreparation::Methods(edition,pin)))return false;
    const std::vector<unsigned char> before(view.rows,view.rows+bytes);
    const auto& name=*reinterpret_cast<const Text*>(row+0x1c);
    if(name.length){
        if(gold){
            // Original CString assignment frees this row's storage: it must be
            // owned and not shared with another row.
            const auto& old=*reinterpret_cast<const CrossplayNative::GoldGuestIdentityDetail::Text*>(row+0x1c);
            if(!CrossplayNative::GoldGuestIdentityDetail::Storage(old))return false;
            for(unsigned i=0;i<25;++i)
                if(i!=slot && *reinterpret_cast<const char* const*>(view.rows+i*view.row_size+0x1c)==old.data)return false;
            const CrossplayNative::GoldGuestIdentityDetail::Text empty{};
            if(CrossplayNative::GoldGuestIdentityDetail::CopyWith(0x415ef0,row+0x1c,&empty)!=row+0x1c)return false;
        }else{
            const CrossplayClosedPreparation::Detail::Text empty{};
            reinterpret_cast<void (__thiscall*)(void*,const CrossplayClosedPreparation::Detail::Text*)>(pin.name)(row,&empty);
        }
    }
    if(gold){
        CrossplayGoldClosedPreparation::SetWith(0x5a8e00,row,slot);
        CrossplayGoldClosedPreparation::SetWith(0x5b2000,row,Neutral);
    }else{
        reinterpret_cast<void (__thiscall*)(void*,uint32_t)>(pin.slot)(row,slot);
        reinterpret_cast<void (__thiscall*)(void*,uint32_t)>(pin.kind)(row,Neutral);
    }
    changed=true;
    CrossplayAIPreparationSource::View after;
    return Applied(row,slot) && Preserved(before.data(),view.rows,bytes,at)
        && CrossplayAIPreparationSource::CaptureView(edition,capacity,after,stage) && after.rows==view.rows && after.Stable();
}

// The original close (History 0xed8d5f) writes the slot number and kind 4 but not the name, and the seat of a player who
// left keeps that player's name (0x586a50 does not touch it). Such a seat is closed and only lacks the empty name.
inline bool Named(const unsigned char* row,uint32_t slot) {
    return CrossplayChat::Word(row+0x5c)==slot && CrossplayChat::Word(row+0x60)==1
        && CrossplayChat::Word(row+0x64)==Neutral && reinterpret_cast<const Text*>(row+0x1c)->length!=0;
}
// Host: a closed seat's values, once its lobby has written the neutral identity. A name left by an earlier player is
// removed first: the guests apply the empty one, and START waited for it until it was given up (lab run 12).
inline bool Read(Crossplay::Edition edition,unsigned capacity,uint32_t slot,Values& value) {
    value={};
    CrossplayAIPreparationSource::View view;
    unsigned stage=0;
    if(!slot || slot>capacity || !CrossplayAIPreparationSource::CaptureView(edition,capacity,view,stage)
        || view.rows!=view.getrows)return false;
    const auto* row=view.rows+slot*view.row_size;
    bool changed=false;
    if(Named(row,slot) && !Apply(edition,capacity,slot,changed))return false;
    if(!Applied(row,slot))return false;
    value={slot,CrossplayChat::Word(row+0x18),CrossplayChat::Word(row+0x30),CrossplayChat::Word(row+0x6c),row[0x70]};
    return Valid(value) && view.Stable();
}
}
