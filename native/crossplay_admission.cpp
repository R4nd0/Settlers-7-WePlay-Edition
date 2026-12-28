#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include "crossplay_admission.h"
#include "crossplay_connection.h"
#include <algorithm>
#include <cstring>

namespace CrossplayNative {
namespace {
constexpr unsigned char AdmissionMagic[8]={'S','7','L','O','B','B','Y',3};
constexpr size_t FrameHeader=60,MaximumFrame=FrameHeader+4+4+4+1+64+4+CrossplayCastleSetup::Limit;
enum class Message : unsigned char { Hello=1, Assign=2, Applied=3, Commit=4, Committed=5 };
struct Hello { uint32_t connection=0,extra=0,principal=0;std::string name;castle_wire::Design castle;std::string castle_type; };
uint32_t PreparationPlayer(const Participant& player) {return player.principal?player.principal:player.slot;}
bool DistinctPlayers(const Participant& own,const Participant& remote) {
    const uint32_t local=PreparationPlayer(own),foreign=PreparationPlayer(remote);
    return local && foreign && local!=UINT32_MAX && foreign!=UINT32_MAX && local!=foreign;
}
void Word(std::vector<unsigned char>& bytes,uint32_t value) { castle_wire::Put(bytes,value); }
bool TakeWord(const std::vector<unsigned char>& bytes,size_t& at,uint32_t& value) {
    if(at>bytes.size() || bytes.size()-at<4) return false;
    value=0;for(size_t i=0;i<4;++i)value|=static_cast<uint32_t>(bytes[at++])<<(i*8);return true;
}
bool Name(const std::string& name) {
    return !name.empty() && name.size()<=64 && std::all_of(name.begin(),name.end(),[](unsigned char c){return c>=32 && c<=126;});
}
bool Mixed(Crossplay::Edition local,Crossplay::Edition peer) {
    const auto history=[](Crossplay::Edition edition){return edition==Crossplay::Edition::UbisoftHistory || edition==Crossplay::Edition::SteamHistory;};
    return (local==Crossplay::Edition::Gold && history(peer)) || (peer==Crossplay::Edition::Gold && history(local));
}
std::vector<unsigned char> Frame(Message type,bool host,const Crossplay::Peer& peer) {
    std::vector<unsigned char> bytes(AdmissionMagic,AdmissionMagic+8);
    bytes.push_back(static_cast<unsigned char>(type));bytes.push_back(host?1u:0u);bytes.push_back(0);bytes.push_back(0);
    const auto& leader=host?peer.local_id:peer.remote_id;
    bytes.insert(bytes.end(),leader.begin(),leader.end());
    bytes.insert(bytes.end(),peer.local_id.begin(),peer.local_id.end());
    bytes.insert(bytes.end(),peer.remote_id.begin(),peer.remote_id.end());return bytes;
}
bool Header(const std::vector<unsigned char>& bytes,bool host,const Crossplay::Peer& peer,Message& type) {
    if(bytes.size()<FrameHeader || bytes.size()>MaximumFrame || memcmp(bytes.data(),AdmissionMagic,8)
        || bytes[8]<1 || bytes[8]>5 || bytes[9]!=(host?0u:1u) || bytes[10] || bytes[11]) return false;
    const auto& leader=host?peer.local_id:peer.remote_id;
    if(memcmp(bytes.data()+12,leader.data(),16) || memcmp(bytes.data()+28,peer.remote_id.data(),16)
        || memcmp(bytes.data()+44,peer.local_id.data(),16)) return false;
    type=static_cast<Message>(bytes[8]);return true;
}
bool AppendHello(std::vector<unsigned char>& bytes,const Hello& hello) {
    std::vector<unsigned char> castle;
    if(hello.connection==UINT32_MAX || hello.principal==UINT32_MAX || !Name(hello.name)
        || !CrossplayCastleSetup::Encode({hello.castle,hello.castle_type},castle)) return false;
    Word(bytes,hello.connection);Word(bytes,hello.extra);Word(bytes,hello.principal);bytes.push_back(static_cast<unsigned char>(hello.name.size()));
    bytes.insert(bytes.end(),hello.name.begin(),hello.name.end());Word(bytes,static_cast<uint32_t>(castle.size()));
    bytes.insert(bytes.end(),castle.begin(),castle.end());return bytes.size()<=MaximumFrame;
}
bool ReadHello(const std::vector<unsigned char>& bytes,Crossplay::Edition edition,Hello& result) {
    result={};Hello hello;size_t at=FrameHeader;
    if(!TakeWord(bytes,at,hello.connection) || hello.connection==UINT32_MAX
        || (edition==Crossplay::Edition::Gold && !hello.connection) || !TakeWord(bytes,at,hello.extra)
        || !TakeWord(bytes,at,hello.principal) || hello.principal==UINT32_MAX || at==bytes.size()) return false;
    const auto length=bytes[at++];
    if(!length || length>64 || length>bytes.size()-at) return false;
    hello.name.assign(reinterpret_cast<const char*>(bytes.data()+at),length);at+=length;
    uint32_t castle_length=0;
    if(!Name(hello.name) || !TakeWord(bytes,at,castle_length) || castle_length>CrossplayCastleSetup::Limit || castle_length!=bytes.size()-at) return false;
    const std::vector<unsigned char> castle(bytes.begin()+at,bytes.end());
    CrossplayCastleSetup::Value setup;
    if(!CrossplayCastleSetup::Decode(castle,setup)) return false;
    hello.castle=std::move(setup.design);hello.castle_type=std::move(setup.serialized_type);
    result=std::move(hello);return true;
}
bool SameMember(const Participant& left,const Participant& right) {
    return left.connection==right.connection && left.slot==right.slot && left.principal==right.principal
        && left.station==right.station && left.name==right.name && left.host==right.host && left.local==right.local;
}
bool BoundRoster(const LobbySnapshot& snapshot,const Participant& own,const Participant& remote,bool host) {
    if(snapshot.members.size()!=2 || snapshot.local_slot!=own.slot || snapshot.host!=host) return false;
    unsigned own_count=0,remote_count=0;
    for(const auto& member:snapshot.members) {
        if(member.status!=2) return false;
        own_count+=SameMember(member.player,own)?1u:0u;
        remote_count+=SameMember(member.player,remote)?1u:0u;
    }
    return own_count==1 && remote_count==1;
}
}
struct LobbyAdmission::Impl {
    DWORD owner=GetCurrentThreadId();
    Crossplay::Channel* channel=nullptr;Crossplay::Peer peer{};Crossplay::Edition edition{};
    AdmissionState state=AdmissionState::New;
    bool host=false,received_hello=false,applied=false,peer_applied=false,commit_sent=false;
    ULONGLONG started=0;uintptr_t instance=0;
    Participant own{},remote{};Hello hello{},remote_hello{};
    ParticipantEvent native;
    bool Owned() const {return owner==GetCurrentThreadId();}
    bool Fail() {state=AdmissionState::Failed;if(channel)channel->Close();return false;}
    bool Send(Message type) {return channel->Send(Frame(type,host,peer));}
    bool Apply() {
        if(!host) {
            if(!native.ConstructConfirmedSetup(own,{hello.castle,hello.castle_type},hello.extra) || !native.EnqueueLocal() || !native.Reset()) return Fail();
        }
        if(!native.Construct(Change::Added,remote) || !native.EnqueueLocal() || !native.Reset()
            || !native.ConstructConfirmedSetup(remote,{remote_hello.castle,remote_hello.castle_type},remote_hello.extra)
            || !native.EnqueueLocal() || !native.Reset()) return Fail();
        state=AdmissionState::Applying;return true;
    }
    bool Record(const std::vector<unsigned char>& bytes) {
        Message type{};
        if(!Header(bytes,host,peer,type)) return Fail();
        if(type==Message::Hello) {
            if(state!=AdmissionState::AwaitingPeer || received_hello || !ReadHello(bytes,peer.edition,remote_hello)) return Fail();
            received_hello=true;
            // The peer has finished its original profile and lobby setup.
            // Bound the native roster exchange from this point.
            started=GetTickCount64();
            // Preserve the actual source scalar used by original preparation
            // setters. This is neither a vendor login nor a routing CID. Zero
            // remains zero: original code uses the common assigned slot then.
            remote={0,host?2u:1u,remote_hello.principal,0,remote_hello.name,!host,false};
            if(!DistinctPlayers(own,remote)) return Fail();
            if(!ProjectConnection(edition,own.connection,peer.peer_in_local_namespace,remote.connection))return Fail();
            remote.station=remote.connection;
            if(host) {
                if(!Send(Message::Assign)) return Fail();
                return Apply();
            }
            return true;
        }
        if(bytes.size()!=FrameHeader || !received_hello) return Fail();
        if(type==Message::Assign) {
            if(host || state!=AdmissionState::AwaitingPeer) return Fail();
            return Apply();
        }
        if(type==Message::Applied) {
            if((state!=AdmissionState::Applying && state!=AdmissionState::AwaitingCommit) || peer_applied) return Fail();
            peer_applied=true;return true;
        }
        if(type==Message::Commit) {
            if(host || state!=AdmissionState::AwaitingCommit || !applied || !peer_applied || !Send(Message::Committed)) return Fail();
            state=AdmissionState::RosterBound;return true;
        }
        if(type==Message::Committed) {
            if(!host || state!=AdmissionState::AwaitingCommit || !commit_sent || !applied || !peer_applied) return Fail();
            state=AdmissionState::RosterBound;return true;
        }
        return Fail();
    }
};
LobbyAdmission::LobbyAdmission():impl(new Impl) {}
LobbyAdmission::~LobbyAdmission()=default;
bool LobbyAdmission::Begin(Crossplay::Channel& channel,Crossplay::Edition edition,bool host,const void* castle,uint32_t extra) {
    if(!impl->Owned() || impl->state!=AdmissionState::New) return false;
    const auto* peer=channel.GetPeer();
    if(channel.GetState()!=Crossplay::State::Connected || !peer || !Mixed(edition,peer->edition)) return impl->Fail();
    impl->channel=&channel;impl->peer=*peer;impl->edition=edition;impl->host=host;
    LobbySnapshot snapshot;CrossplayCastleSetup::Value setup;
    if(!impl->native.Bind(edition) || !impl->native.CaptureLobby(snapshot) || snapshot.members.size()!=1
        || snapshot.local_slot!=1 || !snapshot.host || snapshot.members[0].status!=2
        || !snapshot.members[0].player.local || !snapshot.members[0].player.host
        || !Name(snapshot.members[0].player.name) || !impl->native.CaptureCastleSetup(castle,setup)) return impl->Fail();
    impl->hello.castle=std::move(setup.design);impl->hello.castle_type=std::move(setup.serialized_type);
    impl->own=snapshot.members[0].player;impl->instance=snapshot.instance;
    impl->hello.name=impl->own.name;impl->hello.connection=impl->own.connection;impl->hello.extra=extra;
    impl->hello.principal=impl->own.principal;
    impl->own.host=host;impl->own.slot=host?1u:2u;
    auto bytes=Frame(Message::Hello,host,*peer);
    if(!AppendHello(bytes,impl->hello) || !channel.Send(bytes)) return impl->Fail();
    impl->state=AdmissionState::AwaitingPeer;return true;
}
bool LobbyAdmission::Poll() {
    if(!impl->Owned()) return false;
    if(impl->state==AdmissionState::New || impl->state==AdmissionState::Failed) return false;
    if(!impl->channel->Poll() || impl->channel->GetState()!=Crossplay::State::Connected) return impl->Fail();
    const auto* peer=impl->channel->GetPeer();
    if(!peer || peer->local_id!=impl->peer.local_id || peer->remote_id!=impl->peer.remote_id || peer->edition!=impl->peer.edition) return impl->Fail();
    if(impl->state!=AdmissionState::RosterBound && impl->received_hello
        && GetTickCount64()-impl->started>120000) return impl->Fail();
    LobbySnapshot snapshot;
    if(!impl->native.CaptureLobby(snapshot) || snapshot.instance!=impl->instance) return impl->Fail();
    // Once the roster transaction finishes, the session's event dispatcher
    // owns subsequent channel records. Continue checking native ownership
    // without swallowing a gameplay record as an admission message.
    if(impl->state==AdmissionState::RosterBound) return BoundRoster(snapshot,impl->own,impl->remote,impl->host) || impl->Fail();
    std::vector<unsigned char> bytes;
    for(unsigned i=0;i<8 && impl->channel->Receive(bytes);++i) {
        if(!impl->Record(bytes)) return false;
        if(impl->state==AdmissionState::RosterBound) break;
    }
    if(impl->state==AdmissionState::Applying && snapshot.members.size()==2) {
        unsigned own=0,remote=0;
        for(const auto& member:snapshot.members) {
            if(member.status!=2) return true;
            own+=SameMember(member.player,impl->own)?1u:0u;
            remote+=SameMember(member.player,impl->remote)?1u:0u;
        }
        if(own!=1 || remote!=1 || snapshot.local_slot!=impl->own.slot || snapshot.host!=impl->host) return impl->Fail();
        if(!impl->Send(Message::Applied)) return impl->Fail();
        impl->applied=true;impl->state=AdmissionState::AwaitingCommit;
    }
    if(impl->host && impl->state==AdmissionState::AwaitingCommit && impl->peer_applied && !impl->commit_sent) {
        if(!impl->Send(Message::Commit)) return impl->Fail();
        impl->commit_sent=true;
    }
    return true;
}
AdmissionState LobbyAdmission::GetState() const {return impl->Owned()?impl->state:AdmissionState::Failed;}
uint32_t LobbyAdmission::OwnConnection() const {return impl->Owned()?impl->own.connection:UINT32_MAX;}
uint32_t LobbyAdmission::PeerSourceConnection() const {return impl->Owned()?impl->remote_hello.connection:UINT32_MAX;}
uint32_t LobbyAdmission::PeerLocalConnection() const {return impl->Owned()?impl->remote.connection:UINT32_MAX;}
bool LobbyAdmission::CapturePeerSetup(Participant& peer,CrossplayCastleSetup::Value& castle,uint32_t& extra) {
    struct ErrorScope {DWORD value=GetLastError();~ErrorScope(){SetLastError(value);}} error;
    peer={};castle={};extra=0;
    if(!impl->Owned() || impl->state!=AdmissionState::RosterBound || !impl->received_hello || !Poll())return false;
    CrossplayCastleSetup::Value value{impl->remote_hello.castle,impl->remote_hello.castle_type};
    std::vector<unsigned char> checked;
    if(!CrossplayCastleSetup::Encode(value,checked))return false;
    peer=impl->remote;castle=std::move(value);extra=impl->remote_hello.extra;return true;
}

namespace {
using RoomSlots=std::array<unsigned char,CrossplayGroupRoster::Members>;
constexpr unsigned char RoomHelloMagic[8]={'S','7','G','J','O','I','N',2};
constexpr unsigned char RoomAppliedMagic[8]={'S','7','G','B','O','U','N',1};

// The map positions of the members: every member has its own, a seat without a member none.
bool ValidRoomSlots(const Crossplay::RoomSnapshot& room,const RoomSlots& slots) {
    if(room.member_count<2 || room.member_count>slots.size() || !room.Has(room.host_slot))return false;
    unsigned occupied=0;
    for(size_t i=0;i<slots.size();++i) {
        if(!room.Has(static_cast<unsigned>(i+1))) {
            if(slots[i])return false;
            continue;
        }
        if(!slots[i] || slots[i]>slots.size() || (occupied&(1u<<slots[i])))return false;
        occupied|=1u<<slots[i];
    }
    return true;
}
RoomSlots MemberSlots(const Crossplay::RoomSnapshot& room,const RoomSlots& bound) {
    RoomSlots result{};
    for(size_t i=0;i<result.size();++i)if(room.Has(static_cast<unsigned>(i+1)))result[i]=bound[i];
    return result;
}

// The map positions are the host's decision: only its Hello carries them (every other Hello leaves the field empty).
// The bytes after them name the roster the Hello was sent for: its size and its number.
constexpr size_t RoomHelloSlots=44,RoomHelloCount=RoomHelloSlots+CrossplayGroupRoster::Members,RoomHelloSerial=RoomHelloCount+1;
std::vector<unsigned char> RoomHelloHeader(const Crossplay::RoomSnapshot& room,const RoomSlots& slots,unsigned char source_slot) {
    std::vector<unsigned char> frame(RoomHelloMagic,RoomHelloMagic+8);
    Word(frame,room.generation);
    frame.insert(frame.end(),room.session.begin(),room.session.end());
    const auto& sender=room.members[source_slot-1].id;
    frame.insert(frame.end(),sender.begin(),sender.end());
    const bool host=source_slot==room.host_slot;
    for(const auto slot:slots)frame.push_back(host?slot:0);
    frame.push_back(room.member_count);
    frame.push_back(room.serial);
    frame.resize(FrameHeader);
    return frame;
}

bool ReadRoomHello(const Crossplay::RoomSnapshot& room,const Crossplay::RoomEvent& event,RoomSlots& slots,Hello& hello) {
    hello={};slots={};
    if(!room.Has(event.source_slot) || event.bytes.size()<FrameHeader || event.bytes.size()>MaximumFrame)return false;
    std::copy_n(event.bytes.begin()+RoomHelloSlots,slots.size(),slots.begin());
    const auto header=RoomHelloHeader(room,slots,event.source_slot);
    return std::equal(header.begin(),header.end(),event.bytes.begin())
        && (event.source_slot!=room.host_slot || ValidRoomSlots(room,slots))
        && ReadHello(event.bytes,room.members[event.source_slot-1].edition,hello);
}

bool Digest(const std::vector<unsigned char>& bytes,Crossplay::Digest& output) {
    output={};
    BCRYPT_ALG_HANDLE algorithm=nullptr;
    if(bytes.empty() || BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
    const bool okay=BCryptHash(algorithm,nullptr,0,const_cast<PUCHAR>(bytes.data()),
        static_cast<ULONG>(bytes.size()),output.data(),static_cast<ULONG>(output.size()))>=0;
    BCryptCloseAlgorithmProvider(algorithm,0);
    return okay;
}

bool RoomReadbackPending(const LobbySnapshot& snapshot,const Crossplay::RoomSnapshot& room,
    const std::array<Participant,CrossplayGroupRoster::Members>& players) {
    if(snapshot.members.size()>room.Present())return false;
    for(const auto& observed:snapshot.members) {
        const Participant* assigned=nullptr;
        for(size_t i=0;i<players.size();++i)
            if(room.Has(static_cast<unsigned>(i+1)) && players[i].connection==observed.player.connection)assigned=&players[i];
        if(!assigned || (observed.status!=1 && observed.status!=2))return false;
        if(observed.status==2 && !observed.player.local && !SameMember(observed.player,*assigned))return false;
    }
    return true;
}
}

struct RoomLobbyAdmission::Impl {
    // How long the open room waits for a member before it goes on without it, and for its own native lobby.
    static constexpr ULONGLONG HelloPatience=90000,ReceiptPatience=60000,NativePatience=120000,RosterPatience=30000;
    // Restarts this member may ask for within a minute; the broker counts too.
    static constexpr unsigned Repairs=3;
    enum class Frame {Taken,Stale,Bad};
    DWORD owner=GetCurrentThreadId();
    Crossplay::Channel* channel=nullptr;
    Crossplay::RoomSnapshot room{};
    ParticipantEvent native;
    AdmissionState state=AdmissionState::New;
    // `started`: the native lobby works on this roster since; `since`: the roster is known since.
    ULONGLONG started=0,since=0;
    uintptr_t instance=0;
    unsigned char local=0;
    RoomSlots slots{};
    Participant own;
    std::array<Hello,CrossplayGroupRoster::Members> offers{};
    std::array<Participant,CrossplayGroupRoster::Members> players{};
    std::array<std::vector<unsigned char>,CrossplayGroupRoster::Members> receipts{};
    std::array<CrossplayGroupRoster::Binding,CrossplayGroupRoster::Members> bindings{};
    CrossplayGroupRoster::Value roster;
    std::vector<unsigned char> receipt;
    // Members as 1u<<(slot-1). `offered`: its Hello for this roster is here, anything it sent before that belongs to
    // an earlier roster and is dropped. `applied`: its receipt is here. `placed`: it has a map position (`slots`).
    // `resident`: the native lobby has it as `players` says. `expelled`: it broke the protocol, nothing it says counts.
    // `departed`: it left the running match.
    unsigned offered=0,applied=0,placed=0,resident=0,expelled=0,departed=0;
    // The map positions of every seat the room may grow to; an open room's host chooses a free one (seats).
    RoomSlots bound_slots{};
    RoomSeatChooser seats;
    RoomSeatPreparer prepare;
    bool admitted=false;  // The lobby is no longer the bare own host lobby.
    bool hello_sent=false;  // Host: its Hello for this roster is out.
    bool repairing=false;  // Asked for a new roster: nothing of the present one counts any more.
    // Connections whose original "added" or "removed" event is on its way and not visible in the lobby yet.
    std::vector<uint32_t> arriving,leaving;
    unsigned culprit=0;  // Prepare failed because of what this member says.
    std::vector<ULONGLONG> repairs;

    bool Owned() const {return owner==GetCurrentThreadId();}
    unsigned AllMembers() const {return room.Mask();}
    static unsigned Bit(unsigned slot) {return 1u<<(slot-1);}
    bool Same(const Crossplay::RoomSnapshot& current) const {
        return current.session==room.session && current.generation==room.generation && current.host_slot==room.host_slot
            && current.local_slot==room.local_slot;
    }
    bool Connected() const {
        if(!channel || channel->GetState()!=Crossplay::State::Connected)return false;
        const auto* current=channel->GetRoom();
        return current && Same(*current) && current->rosters==room.rosters && current->member_count==room.member_count;
    }
    // Another roster of the same room is waiting in the channel.
    bool ChangePending() const {
        if(!channel || channel->GetState()!=Crossplay::State::Connected)return false;
        const auto* current=channel->GetRoom();
        return current && Same(*current) && current->rosters>room.rosters && current->member_count>=room.member_count;
    }
    bool Fail() {
        state=AdmissionState::Failed;
        if(channel)channel->Close();
        return false;
    }
    bool Matches(const LobbySnapshot& snapshot) const {
        return snapshot.instance==instance
            && CrossplayGroupRoster::MatchesNative(roster,room.members[local-1].id,bindings,snapshot,DepartedRows());
    }
    // The roster has its own order (the host first, no empty seats).
    unsigned DepartedRows() const {
        unsigned rows=0;
        for(size_t row=0;departed && row<roster.members.size();++row)
            for(unsigned slot=1;slot<=room.member_count;++slot)
                if((departed&Bit(slot)) && roster.members[row].peer==room.members[slot-1].id)rows|=1u<<row;
        return rows;
    }
    bool IsHost() const {return local==room.host_slot;}
    void Forget();
    bool Restart(ULONGLONG now);
    bool Repair(ULONGLONG now);
    bool Blame(unsigned slot,ULONGLONG now);
    bool SendHello();
    bool PlaceMembers();
    void Watch(const LobbySnapshot& snapshot);
    bool Settle(const LobbySnapshot& snapshot,bool& settled);
    bool Prepare();
    bool Apply();
    Frame Record(const Crossplay::RoomEvent& event);
};

bool RoomLobbyAdmission::Impl::SendHello() {
    auto frame=RoomHelloHeader(room,slots,local);
    return AppendHello(frame,offers[local-1]) && channel->BroadcastRoom(frame);
}

// Nothing a member sent for the roster so far counts any more.
void RoomLobbyAdmission::Impl::Forget() {
    applied=0;receipt.clear();
    for(auto& value:receipts)value.clear();
    for(size_t i=0;i<offers.size();++i)if(i+1!=local)offers[i]={};
    offered=Bit(local);
    started=0;hello_sent=false;
    state=AdmissionState::AwaitingPeer;
}

// A new roster: admit it from the start, in whatever state the earlier one was. Every member restarts the same way
// and says Hello for it, so no one waits for a frame of the earlier roster. Who is still here keeps its map position
// and its place in the native lobby; the others are removed from it (Settle).
bool RoomLobbyAdmission::Impl::Restart(ULONGLONG now) {
    const auto* current=channel->GetRoom();
    if(!current || current->members[local-1].id!=room.members[local-1].id)return false;
    for(unsigned slot=1;slot<=current->MaximumMembers;++slot) {
        if(room.Has(slot) && current->Has(slot) && current->members[slot-1].id==room.members[slot-1].id)continue;
        resident&=~Bit(slot);placed&=~Bit(slot);slots[slot-1]=0;
    }
    room=*current;
    expelled=0;repairing=false;since=now;
    Forget();
    // The host answers with its Hello once it knows every member and has placed it.
    return IsHost() || SendHello();
}

// This member lost the thread. In an open room everybody starts again with a new roster.
bool RoomLobbyAdmission::Impl::Repair(ULONGLONG now) {
    repairs.erase(std::remove_if(repairs.begin(),repairs.end(),[now](ULONGLONG at){return now-at>=60000;}),repairs.end());
    if(repairs.size()>=Repairs || !channel->ControlRoom(Crossplay::RoomControl::Repair))return Fail();
    repairs.push_back(now);
    Forget();
    repairing=true;since=now;
    return true;
}

// This member broke the protocol or does not answer. The host removes it from the room; a guest only stops listening
// to it, unless it is the host.
bool RoomLobbyAdmission::Impl::Blame(unsigned slot,ULONGLONG now) {
    if(!room.serial || !room.Has(slot) || slot==local)return Fail();
    if(expelled&Bit(slot))return true;
    if(!IsHost() && slot==room.host_slot)return Repair(now);
    expelled|=Bit(slot);
    return !IsHost() || channel->ControlRoom(Crossplay::RoomControl::Remove,static_cast<unsigned char>(slot)) || Fail();
}

// Host: give every member without a position one, then tell all members. False while no position is free.
bool RoomLobbyAdmission::Impl::PlaceMembers() {
    if(placed==AllMembers())return true;
    auto next=slots;
    uint32_t taken=0;
    const auto waits=[&](size_t i){return room.Has(static_cast<unsigned>(i+1)) && !(placed&(1u<<i));};
    for(size_t i=0;i<next.size();++i)if(placed&(1u<<i))taken|=1u<<next[i];
    for(size_t i=0;i<next.size();++i)if(waits(i) && (!seats || i+1==room.host_slot)) {
        if(!bound_slots[i] || (taken&(1u<<bound_slots[i])))return false;
        next[i]=bound_slots[i];taken|=1u<<next[i];
    }
    for(size_t i=0;i<next.size();++i) {
        if(!waits(i) || !seats || i+1==room.host_slot)continue;
        const auto position=seats(taken,offers[i].name);
        if(!position || position>next.size() || (taken&(1u<<position)))return false;
        next[i]=position;taken|=1u<<position;
    }
    slots=next;placed=AllMembers();
    return true;
}

// Bring the native lobby back to the members that stay: whoever else is in it leaves through the original "removed"
// event, one at a time as the original does it. settled once only they are left and none is on its way.
bool RoomLobbyAdmission::Impl::Settle(const LobbySnapshot& snapshot,bool& settled) {
    Watch(snapshot);
    settled=arriving.empty();
    unsigned seen=Bit(local);
    for(const auto& member:snapshot.members) {
        if(member.player.local)continue;
        if(member.status!=1 && member.status!=2) {settled=false;continue;}
        bool stays=false;
        for(size_t i=0;i<players.size();++i)
            if((resident&(1u<<i)) && players[i].connection==member.player.connection){stays=true;seen|=1u<<i;}
        if(stays) {settled=settled && member.status==2;continue;}
        settled=false;
        if(std::find(leaving.begin(),leaving.end(),member.player.connection)!=leaving.end())continue;
        if(!native.Construct(Change::Removed,member.player) || !native.EnqueueLocal() || !native.Reset())return false;
        leaving.push_back(member.player.connection);
    }
    if(settled)resident&=seen;
    return true;
}
void RoomLobbyAdmission::Impl::Watch(const LobbySnapshot& snapshot) {
    const auto here=[&](uint32_t connection,bool confirmed){
        return std::any_of(snapshot.members.begin(),snapshot.members.end(),[&](const auto& member){
            return member.player.connection==connection && (!confirmed || member.status==2);});
    };
    arriving.erase(std::remove_if(arriving.begin(),arriving.end(),[&](uint32_t c){return here(c,true);}),arriving.end());
    leaving.erase(std::remove_if(leaving.begin(),leaving.end(),[&](uint32_t c){return !here(c,false);}),leaving.end());
}

bool RoomLobbyAdmission::Impl::Prepare() {
    std::array<uint32_t,CrossplayGroupRoster::Members> cids;
    if(!PlanRoomConnections(room,local,own.connection,cids))return false;
    roster={room.session,room.generation,room.content,{}};
    bindings={};culprit=0;
    std::vector<unsigned char> transcript;
    for(size_t i=0;i<room.member_count;++i) {
        if(!room.Has(static_cast<unsigned>(i+1)))continue;
        const auto& source=offers[i];
        const bool is_local=i+1==local;
        const bool host=i+1==room.host_slot;
        const Participant player{cids[i],slots[i],source.principal,is_local?own.station:cids[i],source.name,host,is_local};
        if((resident&(1u<<i)) && !is_local && !SameMember(player,players[i]))return false;
        players[i]=player;
        for(size_t j=0;j<i;++j)
            if(room.Has(static_cast<unsigned>(j+1)) && !DistinctPlayers(player,players[j])){
                culprit=static_cast<unsigned>((host?j:i)+1);
                return false;
            }
        Crossplay::Digest castle_hash{};
        std::vector<unsigned char> castle;
        if(!CrossplayCastleSetup::Encode({source.castle,source.castle_type},castle) || !Digest(castle,castle_hash))return false;
        roster.members.push_back({room.members[i].id,room.members[i].edition,player.slot,source.name,castle_hash});
        auto hello=RoomHelloHeader(room,slots,static_cast<unsigned char>(i+1));
        if(!AppendHello(hello,source))return false;
        Word(transcript,static_cast<uint32_t>(hello.size()));
        transcript.insert(transcript.end(),hello.begin(),hello.end());
    }
    std::sort(roster.members.begin(),roster.members.end(),[&](const auto& a,const auto& b){
        const auto& host=room.members[room.host_slot-1].id;
        return (a.peer==host)!=(b.peer==host)?a.peer==host:a.slot<b.slot;
    });
    if(!CrossplayGroupRoster::MatchesRoom(roster,room))return false;
    for(size_t i=0;i<roster.members.size();++i)
        for(size_t member=0;member<room.member_count;++member)
            if(room.Has(static_cast<unsigned>(member+1)) && players[member].slot==roster.members[i].slot)
                bindings[i]={roster.members[i].peer,players[member].connection,players[member].principal,players[member].station};
    std::vector<unsigned char> encoded;
    Crossplay::Digest digest{};
    if(!CrossplayGroupRoster::Encode(roster,encoded) || !Digest(transcript,digest))return false;
    receipt.assign(RoomAppliedMagic,RoomAppliedMagic+8);
    receipt.insert(receipt.end(),digest.begin(),digest.end());
    receipt.insert(receipt.end(),encoded.begin(),encoded.end());
    return true;
}

bool RoomLobbyAdmission::Impl::Apply() {
    // Verify the original owner and sole local participant again before
    // queuing the externally observed members into this lobby.
    LobbySnapshot current;
    // Until its first roster is applied every member's lobby is its own host lobby; a guest's lobby leaves that role
    // with its own confirmation, which the readback (Matches) checks.
    if(!native.CaptureLobby(current) || current.instance!=instance || (!admitted && !current.host))return false;
    const auto confirm=[this](size_t i) {
        const auto& source=offers[i];
        return native.ConstructConfirmedSetup(players[i],{source.castle,source.castle_type},source.extra)
            && native.EnqueueLocal() && native.Reset();
    };
    // Members admitted for an earlier roster are already in this lobby (confirmed, same connection and seat); only the
    // missing ones are added. Poll waits until no member is pending or leaving in the native lobby.
    unsigned present=0;
    bool own_seen=false,own_confirmed=false;
    if(!admitted && current.members.size()!=1)return false;
    for(const auto& observed:current.members) {
        if(observed.status!=2)return false;
        if(observed.player.local) {
            own_confirmed=SameMember(observed.player,players[local-1]);
            if(own_seen || (!own_confirmed && !SameMember(observed.player,own)))return false;
            own_seen=true;
            continue;
        }
        size_t match=players.size();
        for(size_t i=0;i<players.size();++i)
            if((resident&(1u<<i)) && SameMember(observed.player,players[i]))match=i;
        if(match==players.size())return false;
        present|=1u<<match;
    }
    if(!own_seen || present!=(resident&~Bit(local)) || (!own_confirmed && !confirm(local-1)))return false;
    present|=Bit(local);
    // From here on the lobby holds the whole roster, also when a native call below fails: Settle takes it from there.
    admitted=true;resident=AllMembers();
    state=AdmissionState::Applying;
    for(size_t i=0;i<room.member_count;++i) {
        if(!room.Has(static_cast<unsigned>(i+1)) || (present&(1u<<i)))continue;
        arriving.push_back(players[i].connection);
        if(!native.Construct(Change::Added,players[i]) || !native.EnqueueLocal() || !native.Reset() || !confirm(i))return false;
    }
    return true;
}

RoomLobbyAdmission::Impl::Frame RoomLobbyAdmission::Impl::Record(const Crossplay::RoomEvent& event) {
    if(!room.Has(event.source_slot) || event.source_slot==local || event.bytes.size()<8)return Frame::Bad;
    const size_t i=event.source_slot-1;
    const auto bit=1u<<i;
    if(!memcmp(event.bytes.data(),RoomHelloMagic,8)) {
        if(event.bytes.size()<FrameHeader)return Frame::Bad;
        // Sent for another roster: this member's Hello for the present one follows.
        if(event.bytes[RoomHelloSerial]!=room.serial)return Frame::Stale;
        RoomSlots positions;
        Hello hello;
        if(!ReadRoomHello(room,event,positions,hello) || (offered&bit))return Frame::Bad;
        if(event.source_slot==room.host_slot) {
            // Members keep the position they were given.
            for(size_t member=0;member<slots.size();++member)
                if((placed&(1u<<member)) && positions[member]!=slots[member])return Frame::Bad;
            slots=positions;placed=AllMembers();
        }
        offers[i]=std::move(hello);
        offered|=bit;
        return Frame::Taken;
    }
    if(!(offered&bit))return Frame::Stale;
    if(memcmp(event.bytes.data(),RoomAppliedMagic,8) || (applied&bit)
        || event.bytes.size()>40+CrossplayGroupRoster::Maximum || (!receipt.empty() && receipt!=event.bytes))return Frame::Bad;
    receipts[i]=event.bytes;
    applied|=bit;
    return Frame::Taken;
}

RoomLobbyAdmission::RoomLobbyAdmission():impl(new Impl) {}
RoomLobbyAdmission::~RoomLobbyAdmission()=default;

bool RoomLobbyAdmission::Begin(Crossplay::Channel& channel,unsigned char local,
    const RoomSlots& slots,const void* castle,uint32_t extra,RoomSeatChooser seats,RoomSeatPreparer prepare) {
    auto& s=*impl;
    if(!s.Owned() || s.state!=AdmissionState::New)return false;
    const auto* room=channel.GetRoom();
    // `slots` are the map positions of every seat the room may grow to; the members take theirs.
    if(!room || channel.GetState()!=Crossplay::State::Connected || !local || local!=room->local_slot
        || !ValidRoomSlots(*room,MemberSlots(*room,slots)))return s.Fail();
    s.channel=&channel;
    s.room=*room;
    s.bound_slots=slots;
    s.seats=std::move(seats);s.prepare=std::move(prepare);
    s.local=local;
    LobbySnapshot lobby;
    CrossplayCastleSetup::Value setup;
    if(!s.native.Bind(room->members[local-1].edition) || !s.native.CaptureLobby(lobby)
        || !lobby.host || lobby.members.size()!=1 || lobby.members[0].status!=2
        || !lobby.members[0].player.local || !lobby.members[0].player.host
        || !s.native.CaptureCastleSetup(castle,setup))return s.Fail();
    s.own=lobby.members[0].player;
    s.instance=lobby.instance;
    s.offers[local-1]={s.own.connection,extra,s.own.principal,s.own.name,std::move(setup.design),std::move(setup.serialized_type)};
    if(!s.IsHost() && !s.SendHello())return s.Fail();
    s.offered=Impl::Bit(local);
    s.state=AdmissionState::AwaitingPeer;
    return true;
}

bool RoomLobbyAdmission::Poll() {
    return Poll(GetTickCount64());
}

bool RoomLobbyAdmission::Poll(uint64_t now) {
    auto& s=*impl;
    if(!s.Owned() || s.state==AdmissionState::New || s.state==AdmissionState::Failed)return false;
    if(!s.channel->Poll())return s.Fail();
    if(!s.since)s.since=now;
    // Another roster of the same room (somebody joined, left, or asked to start again).
    if(!s.Connected() && (!s.ChangePending() || !s.Restart(now)))return s.Fail();
    LobbySnapshot snapshot;
    if(!s.native.CaptureLobby(snapshot) || snapshot.instance!=s.instance)return s.Fail();
    s.Watch(snapshot);
    if(s.repairing)return now-s.since<=s.RosterPatience || s.Fail();
    if(s.state==AdmissionState::RosterBound)return s.Matches(snapshot) || s.Repair(now);
    if(s.state!=AdmissionState::AwaitingPeer) {
        if(now-s.started>s.NativePatience)return s.Repair(now);
        // The host lets a guest go that never confirms the roster.
        if(s.room.serial && s.IsHost() && s.state==AdmissionState::AwaitingCommit && now-s.started>s.ReceiptPatience) {
            for(unsigned slot=1;slot<=s.room.member_count;++slot)
                if(s.room.Has(slot) && !(s.applied&s.Bit(slot)) && !s.Blame(slot,now))return false;
        }
    }
    if(s.state==AdmissionState::Applying) {
        if(!RoomReadbackPending(snapshot,s.room,s.players))return s.Repair(now);
        if(s.Matches(snapshot)) {
            if(!s.channel->BroadcastRoom(s.receipt))return s.Fail();
            s.applied|=s.Bit(s.local);
            s.state=AdmissionState::AwaitingCommit;
        }
    } else if(s.state==AdmissionState::AwaitingCommit && !s.Matches(snapshot))return s.Repair(now);
    Crossplay::RoomEvent event;
    for(unsigned i=0;i<64 && s.state!=AdmissionState::RosterBound;++i) {
        if(s.state==AdmissionState::AwaitingCommit && s.applied==s.AllMembers()) {
            s.state=AdmissionState::RosterBound;
            break;
        }
        if(!s.channel->ReceiveRoom(event))break;
        if(s.repairing || (event.source_slot && event.source_slot<=s.room.MaximumMembers && (s.expelled&s.Bit(event.source_slot))))continue;
        if(s.Record(event)==Impl::Frame::Bad && !s.Blame(event.source_slot,now))return false;
    }
    if(s.state!=AdmissionState::AwaitingPeer || s.repairing)return true;
    // Whoever left goes at once, also while the others still say Hello.
    bool settled=false;
    if(!s.Settle(snapshot,settled))return s.Repair(now);
    if(!settled) {
        if(!s.started)s.started=now;
        return now-s.started<=s.NativePatience || s.Repair(now);
    }
    if(s.offered!=s.AllMembers()) {
        s.started=0;
        // A guest can create its local lobby while the host still chooses a map or save; only the open room, which can
        // go on without it, gives up on a guest that says nothing.
        if(s.room.serial && s.IsHost() && now-s.since>s.HelloPatience)
            for(unsigned slot=1;slot<=s.room.member_count;++slot)
                if(s.room.Has(slot) && !(s.offered&s.Bit(slot)) && !s.Blame(slot,now))return false;
        return true;
    }
    // Everybody left: the host waits for the next guest in its own lobby.
    if(s.room.Present()<2)return true;
    if(s.IsHost() && s.expelled)return true;  // The roster without it is on its way.
    if(s.IsHost() && s.placed!=s.AllMembers()) {
        if(!s.PlaceMembers())return true;  // No free position yet: the host's lobby makes one.
        if(!s.SendHello())return s.Fail();
        s.hello_sent=true;
    } else if(s.IsHost() && !s.hello_sent) {
        if(!s.SendHello())return s.Fail();
        s.hello_sent=true;
    }
    if(!s.IsHost() && s.admitted && s.prepare)
        for(unsigned slot=1;slot<=s.room.member_count;++slot)
            if(s.room.Has(slot) && !(s.resident&s.Bit(slot)) && slot!=s.local
                && !s.prepare(s.slots[slot-1],s.players[s.room.host_slot-1].connection))return true;
    s.started=now;
    // A member whose receipt does not say the same as ours is the one that is wrong.
    if(!s.Prepare())return s.culprit && s.room.serial?s.Blame(s.culprit,now):s.Repair(now);
    if(!s.Apply())return s.Repair(now);
    for(unsigned slot=1;slot<=s.room.member_count;++slot)
        if((s.applied&s.Bit(slot)) && s.receipts[slot-1]!=s.receipt && !s.Blame(slot,now))return false;
    return true;
}

bool RoomLobbyAdmission::Blame(unsigned char source_slot) {
    auto& s=*impl;
    return s.Owned() && s.state!=AdmissionState::New && s.state!=AdmissionState::Failed && s.Blame(source_slot,GetTickCount64());
}
bool RoomLobbyAdmission::Repair() {
    auto& s=*impl;
    return s.Owned() && s.state!=AdmissionState::New && s.state!=AdmissionState::Failed && s.Repair(GetTickCount64());
}
bool RoomLobbyAdmission::Expelled(unsigned char source_slot) const {
    const auto& s=*impl;
    return s.Owned() && source_slot && source_slot<=s.room.MaximumMembers && (s.expelled&s.Bit(source_slot));
}

AdmissionState RoomLobbyAdmission::GetState() const {return impl->Owned()?impl->state:AdmissionState::Failed;}

bool RoomLobbyAdmission::Resolve(unsigned char source_slot,bool started,RoomRoute& route) const {
    route={};
    const auto& s=*impl;
    if(!s.Owned() || s.state!=AdmissionState::RosterBound || !s.Connected()
        || !s.room.Has(source_slot) || (s.departed&s.Bit(source_slot)))return false;
    LobbySnapshot snapshot;
    if(!(started?s.native.CaptureStartedSession(snapshot):s.native.CaptureLobby(snapshot))
        || !s.Matches(snapshot))return false;
    const size_t i=source_slot-1;
    const auto& sender=s.room.members[i];
    route={s.offers[i].connection,s.players[i].connection,s.players[i].slot,s.players[i].host,
        source_slot==s.local,s.room.members[s.local-1].edition,
        {sender.edition,s.room.members[s.local-1].id,sender.id,sender.native_identity,
         sender.in_local_namespace,{}}};
    return true;
}

bool RoomLobbyAdmission::Depart(unsigned char source_slot) {
    auto& s=*impl;
    if(!s.Owned() || s.state!=AdmissionState::RosterBound || !s.Connected() || !s.room.Has(source_slot)
        || source_slot==s.local || source_slot==s.room.host_slot || (s.departed&s.Bit(source_slot)))return false;
    LobbySnapshot snapshot;
    if(!s.native.CaptureStartedSession(snapshot) || !s.Matches(snapshot))return false;
    const auto connection=s.players[source_slot-1].connection;
    const auto row=std::find_if(snapshot.members.begin(),snapshot.members.end(),
        [&](const auto& member){return member.player.connection==connection;});
    if(row==snapshot.members.end() || !s.native.Construct(Change::Removed,row->player) || !s.native.EnqueueLocal()
        || !s.native.Reset())return false;
    s.departed|=s.Bit(source_slot);
    return true;
}
bool RoomLobbyAdmission::Departed(unsigned char source_slot) const {
    const auto& s=*impl;
    return s.Owned() && source_slot && source_slot<=s.room.MaximumMembers && (s.departed&s.Bit(source_slot));
}
bool RoomLobbyAdmission::DepartedPosition(uint32_t player_slot) const {
    const auto& s=*impl;
    if(!s.Owned())return false;
    for(unsigned slot=1;slot<=s.room.member_count;++slot)
        if((s.departed&s.Bit(slot)) && s.players[slot-1].slot==player_slot)return true;
    return false;
}

unsigned char RoomLobbyAdmission::MapSlot(unsigned char source_slot) const {
    const auto& s=*impl;
    return s.Owned() && s.channel && s.room.Has(source_slot) && (s.placed&s.Bit(source_slot))?s.slots[source_slot-1]:0;
}

bool RoomLobbyAdmission::CaptureConfigurationRoutes(unsigned char capacity,CrossplaySessionConfig::RoomConnections& routes) const {
    routes={};
    const auto& s=*impl;
    if(!s.Owned() || s.state!=AdmissionState::RosterBound || !s.Connected())return false;
    LobbySnapshot snapshot;
    if(!s.native.CaptureLobby(snapshot) || !s.Matches(snapshot))return false;
    CrossplaySessionConfig::RoomConnections candidate;
    candidate.capacity=capacity;
    candidate.host=s.players[s.room.host_slot-1].connection;
    for(size_t i=0;i<s.room.member_count;++i)
        if(s.room.Has(static_cast<unsigned>(i+1)))candidate.stations[s.players[i].slot-1]=s.players[i].connection;
    if(!CrossplaySessionConfig::ValidRoomConnections(candidate))return false;
    routes=candidate;
    return true;
}
bool RoomLobbyAdmission::CaptureMemberSetup(uint32_t map_slot,Participant& player,
        CrossplayCastleSetup::Value& castle,uint32_t& extra) const {
    player={};castle={};extra=0;
    const auto& s=*impl;
    if(!s.Owned() || s.state!=AdmissionState::RosterBound)return false;
    for(size_t i=0;i<s.room.member_count;++i) {
        if(!s.room.Has(static_cast<unsigned>(i+1)) || s.players[i].slot!=map_slot)continue;
        RoomRoute route;
        if(!Resolve(static_cast<unsigned char>(i+1),false,route) || route.player_slot!=map_slot)return false;
        const auto& offer=s.offers[i];
        player=s.players[i];castle={offer.castle,offer.castle_type};extra=offer.extra;
        return true;
    }
    return false;
}
}
