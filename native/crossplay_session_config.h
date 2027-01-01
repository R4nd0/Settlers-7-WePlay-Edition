#pragma once
#include "crossplay_chat.h"
#include "crossplay_seats.h"
#include <algorithm>
#include <string>

// Experimental two-human fresh lobby configuration only. Original ready,
// private and slot states are preserved. No save transfer, world start, content
// agreement or simulation permission is provided by this frame.
namespace CrossplaySessionConfig {
constexpr uint32_t Class=0xbcffb9e9,Type=7u|(25u<<16);
// The map a room host's game binds with when the host picks any map in the game's own browser (docs/OPEN-ROOMS-PLAN.md):
// the room's map is the host's session map, read when the roster arrives.
inline constexpr char HostChoiceMap[]="Maps\\Skirmish\\weplay_host_choice";
constexpr size_t Header=44,MaximumPath=255,Slots=CrossplaySeats::Maximum,SlotBytes=11,MaximumWire=13+2*(8+MaximumPath+1)+4+Slots*SlotBytes;
struct Connections {uint32_t host=UINT32_MAX,guest=UINT32_MAX;};
struct Layout {size_t slots_at=0;std::string map;};
struct RoomConnections {
    uint32_t host=UINT32_MAX;
    uint8_t capacity=0;
    // Indexed by map slot minus one. UINT32_MAX marks AI or an unused slot.
    std::array<uint32_t,Slots> stations{
        UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX};
};
inline bool Distinct(Connections ids) {return ids.host!=UINT32_MAX && ids.guest!=UINT32_MAX && ids.host!=ids.guest;}
inline bool SlotValid(size_t index,unsigned ready,unsigned privacy,uint32_t slot,uint32_t station,uint32_t state,
                      Connections ids,bool local_snapshot=false) {
    if(index>=Slots || ready>1 || privacy>1)return false;
    // Both original GetSlotByStation implementations compare this exact scalar
    // with a numeric routing CID. It is not a principal ID or a Storm GUID.
    if(index<2)return slot==index+1 && (state==3 || state==4)
        && (station==(index?ids.guest:ids.host) || (local_snapshot && !station));
    if(station)return false;
    // Original CPU cache records have no network station. Parsing this narrow
    // shape grants no AI preparation, Ready or world-start authority.
    if(state==4)return index<4 && ready==1 && !privacy && slot==index+1;
    if(state==2)return index<4 && ready==1 && slot==index+1;
    return (state==0 || state==1 || state==5) && !ready && slot==UINT32_MAX;
}
inline bool String(const std::vector<unsigned char>& bytes,size_t& at,std::string& text) {
    text.clear();
    if(at>bytes.size() || bytes.size()-at<8 || memcmp(bytes.data()+at,"Str_",4))return false;
    const auto count=CrossplayChat::Word(bytes.data()+at+4);at+=8;
    if(count==1 || count>MaximumPath+1 || count>bytes.size()-at)return false;
    if(count) {
        if(bytes[at+count-1])return false;
        for(size_t i=0;i+1<count;++i)if(bytes[at+i]<32 || bytes[at+i]>126)return false;
        text.assign(reinterpret_cast<const char*>(bytes.data()+at),count-1);
    }
    at+=count;return true;
}
inline bool RelativeMap(const std::string& path) {
    if(path.empty() || path.size()>MaximumPath || path[0]=='/' || path[0]=='\\' || path.find(':')!=std::string::npos)return false;
    size_t start=0;
    for(size_t i=0;i<=path.size();++i)if(i==path.size() || path[i]=='/' || path[i]=='\\') {
        if(i==start || (i-start==1 && path[start]=='.') || (i-start==2 && path[start]=='.' && path[start+1]=='.'))return false;
        start=i+1;
    }
    return true;
}
inline bool ReadLayout(const std::vector<unsigned char>& wire,uint32_t host,Layout& result,
                       const std::string& save_token={}) {
    result={};
    if(host==UINT32_MAX || wire.size()<13 || wire.size()>MaximumWire
        || CrossplayChat::Word(wire.data())!=Class || CrossplayChat::Word(wire.data()+4)!=Type
        || CrossplayChat::Word(wire.data()+8)!=host || wire[12]!=1)return false;
    size_t at=13;std::string map,save;
    if(!String(wire,at,map) || !RelativeMap(map) || !String(wire,at,save) || save!=save_token
        || wire.size()-at!=4+Slots*SlotBytes || CrossplayChat::Word(wire.data()+at)!=Slots)return false;
    result={at+4,std::move(map)};
    return true;
}
inline bool Inspect(const std::vector<unsigned char>& wire,Connections ids,Layout& result,bool local_snapshot=false) {
    result={};Layout layout;
    if(!Distinct(ids) || !ReadLayout(wire,ids.host,layout))return false;
    size_t at=layout.slots_at;
    for(size_t i=0;i<Slots;++i,at+=SlotBytes) {
        const auto ready=wire[at],private_slot=wire[at+5],state=wire[at+10];
        const uint32_t slot=CrossplayChat::Word(wire.data()+at+1),station=CrossplayChat::Word(wire.data()+at+6);
        if(!SlotValid(i,ready,private_slot,slot,station,state,ids,local_snapshot))return false;
    }
    result=std::move(layout);return true;
}
inline bool ValidRoomConnections(const RoomConnections& room) {
    if(room.host==UINT32_MAX || room.capacity<2 || room.capacity>Slots)return false;
    size_t humans=0;
    bool found_host=false;
    for(size_t i=0;i<Slots;++i) {
        const auto cid=room.stations[i];
        if(cid==UINT32_MAX)continue;
        if(i>=room.capacity || std::find(room.stations.begin(),room.stations.begin()+i,cid)
            !=room.stations.begin()+i)return false;
        ++humans;
        if(cid==room.host)found_host=true;
    }
    return humans>=2 && found_host;
}
inline bool RoomSlotValid(size_t index,unsigned ready,unsigned privacy,uint32_t slot,uint32_t station,
        uint32_t state,const RoomConnections& room,bool local_snapshot=false) {
    if(index>=Slots || ready>1 || privacy>1)return false;
    const auto cid=room.stations[index];
    if(cid!=UINT32_MAX)return index<room.capacity && slot==index+1 && (state==3 || state==4)
        && (station==cid || (local_snapshot && !station));
    if(station)return false;
    if(state==4)return index<room.capacity && ready==1 && !privacy && slot==index+1;
    if(state==2)return index<room.capacity && ready==1 && slot==index+1;
    return (state==0 || (state==1 && index<room.capacity) || state==5) && !ready && slot==UINT32_MAX;
}
namespace RoomDetail {
inline bool Inspect(const std::vector<unsigned char>& wire,const RoomConnections& room,Layout& result,
                    bool local_snapshot,const std::string& save_token) {
    result={};Layout layout;
    if(!ValidRoomConnections(room) || !ReadLayout(wire,room.host,layout,save_token))return false;
    size_t at=layout.slots_at;
    for(size_t i=0;i<Slots;++i,at+=SlotBytes) {
        if(!RoomSlotValid(i,wire[at],wire[at+5],CrossplayChat::Word(wire.data()+at+1),
                CrossplayChat::Word(wire.data()+at+6),wire[at+10],room,local_snapshot))return false;
    }
    result=std::move(layout);return true;
}
// Translate only the original sender and each human's StationID. Keep a
// zero CID valid and copy AI/open/closed records without touching their bytes.
inline bool Project(const std::vector<unsigned char>& input,const RoomConnections& source,
        const RoomConnections& target,std::vector<unsigned char>& output,bool local_snapshot,const std::string& save_token) {
    Layout layout;
    if(!Inspect(input,source,layout,local_snapshot,save_token) || !ValidRoomConnections(target)
        || source.capacity!=target.capacity){output.clear();return false;}
    auto result=input;
    for(size_t i=0;i<Slots;++i) {
        const bool human=source.stations[i]!=UINT32_MAX;
        if(human!=(target.stations[i]!=UINT32_MAX)
            || (human && (source.stations[i]==source.host)!=(target.stations[i]==target.host))){output.clear();return false;}
        if(human)CrossplayChat::Put(result.data()+layout.slots_at+i*SlotBytes+6,target.stations[i]);
    }
    CrossplayChat::Put(result.data()+8,target.host);
    if(!Inspect(result,target,layout,false,save_token)){output.clear();return false;}
    output=std::move(result);return true;
}
}
inline bool InspectRoom(const std::vector<unsigned char>& wire,const RoomConnections& room,Layout& result,
        bool local_snapshot=false) {
    return RoomDetail::Inspect(wire,room,result,local_snapshot,{});
}
// The original Start closes every open seat inside the room capacity: the
// seat becomes a closed record (Ready, its own slot number, state 2) before the
// world begins. Return the roster that Start produces from a committed roster.
// Human, CPU, closed and out-of-capacity records keep their bytes.
inline bool RoomStartClosed(const std::vector<unsigned char>& wire,const RoomConnections& room,
        std::vector<unsigned char>& output) {
    Layout layout;
    if(!InspectRoom(wire,room,layout,true)){output.clear();return false;}
    auto result=wire;
    bool closed=false;
    for(size_t i=0;i<room.capacity;++i){
        if(room.stations[i]!=UINT32_MAX)continue;
        auto* seat=result.data()+layout.slots_at+i*SlotBytes;
        if(seat[10]!=1)continue;
        seat[0]=1;CrossplayChat::Put(seat+1,static_cast<uint32_t>(i+1));seat[10]=2;
        closed=true;
    }
    if(!closed || !InspectRoom(result,room,layout,true)){output.clear();return false;}
    output=std::move(result);return true;
}
// Closed seats of a roster, one bit per seat: 1u<<slot (slots start at 1).
inline bool RoomClosedSeats(const std::vector<unsigned char>& wire,const RoomConnections& room,uint32_t& seats) {
    seats=0;Layout layout;
    if(!InspectRoom(wire,room,layout,true))return false;
    for(size_t i=0;i<room.capacity;++i)
        if(room.stations[i]==UINT32_MAX && wire[layout.slots_at+i*SlotBytes+10]==2)seats|=1u<<(i+1);
    return true;
}
// The host may change a free seat (open, private, closed, CPU) at any time, as in a LAN lobby. Such an edit never
// touches a human record, so it never invalidates a roster that is being committed: it is the next roster.
// Humans of one roster with the free seats of another.
inline bool RoomFreeSeatsFrom(const std::vector<unsigned char>& humans,const std::vector<unsigned char>& seats,
        const RoomConnections& room,std::vector<unsigned char>& output) {
    // `output` may be one of the inputs: it is written last.
    Layout layout,other;
    if(!InspectRoom(humans,room,layout,true) || !InspectRoom(seats,room,other,true) || humans.size()!=seats.size()
        || layout.slots_at!=other.slots_at){output.clear();return false;}
    auto result=humans;
    for(size_t i=0;i<Slots;++i)if(room.stations[i]==UINT32_MAX)
        std::copy_n(seats.begin()+layout.slots_at+i*SlotBytes,SlotBytes,result.begin()+layout.slots_at+i*SlotBytes);
    output=std::move(result);return true;
}
// The host's own seat (slots start at 1) when it is not Ready in this roster.
inline bool RoomHostUnready(const std::vector<unsigned char>& wire,const RoomConnections& room,unsigned& slot,
        const std::string& save_token={}) {
    slot=0;Layout layout;
    if(!RoomDetail::Inspect(wire,room,layout,true,save_token))return false;
    for(size_t i=0;i<room.capacity;++i)
        if(room.stations[i]!=UINT32_MAX && room.stations[i]==room.host && !wire[layout.slots_at+i*SlotBytes]){
            slot=static_cast<unsigned>(i+1);return true;
        }
    return false;
}
// The roster the guests get. A private seat is the host's own setting. Before the original Start a closed seat is
// either the seat whose CPU chooser is open or one the host closed; both stay free for the guests (open_closed).
inline bool RoomOffered(const std::vector<unsigned char>& wire,const RoomConnections& room,bool open_closed,
        std::vector<unsigned char>& output) {
    Layout layout;
    if(!InspectRoom(wire,room,layout,true)){output.clear();return false;}
    auto result=wire;
    for(size_t i=0;i<room.capacity;++i){
        if(room.stations[i]!=UINT32_MAX)continue;
        auto* seat=result.data()+layout.slots_at+i*SlotBytes;
        if(seat[10]!=1 && seat[10]!=2)continue;
        seat[5]=0;
        if(seat[10]==2 && open_closed){seat[0]=0;CrossplayChat::Put(seat+1,UINT32_MAX);seat[10]=1;}
    }
    if(!InspectRoom(result,room,layout,true)){output.clear();return false;}
    output=std::move(result);return true;
}
inline bool ProjectRoom(const std::vector<unsigned char>& input,const RoomConnections& source,
        const RoomConnections& target,std::vector<unsigned char>& output,bool local_snapshot=false) {
    return RoomDetail::Project(input,source,target,output,local_snapshot,{});
}
inline bool BindSource(const std::vector<unsigned char>& snapshot,Connections ids,std::vector<unsigned char>& wire) {
    wire.clear();Layout layout;
    if(!Inspect(snapshot,ids,layout,true))return false;
    auto projected=snapshot;
    CrossplayChat::Put(projected.data()+layout.slots_at+6,ids.host);
    CrossplayChat::Put(projected.data()+layout.slots_at+SlotBytes+6,ids.guest);
    if(!Inspect(projected,ids,layout))return false;
    wire=std::move(projected);return true;
}
inline bool Encode(const Crossplay::Peer& peer,const std::vector<unsigned char>& wire,Connections source,std::vector<unsigned char>& frame) {
    frame.clear();Layout layout;
    if(!Inspect(wire,source,layout))return false;
    const unsigned char magic[8]={'S','7','S','C','F','G',0,1};frame.assign(magic,magic+8);
    frame.insert(frame.end(),peer.local_id.begin(),peer.local_id.end());
    frame.insert(frame.end(),peer.remote_id.begin(),peer.remote_id.end());
    frame.resize(Header);CrossplayChat::Put(frame.data()+40,static_cast<uint32_t>(wire.size()));
    frame.insert(frame.end(),wire.begin(),wire.end());return true;
}
inline bool Decode(const Crossplay::Peer& peer,const std::vector<unsigned char>& frame,Connections source,Connections target,std::vector<unsigned char>& wire) {
    wire.clear();const unsigned char magic[8]={'S','7','S','C','F','G',0,1};
    if(!Distinct(target) || frame.size()<Header || frame.size()>Header+MaximumWire || memcmp(frame.data(),magic,8)
        || memcmp(frame.data()+8,peer.remote_id.data(),16) || memcmp(frame.data()+24,peer.local_id.data(),16)
        || CrossplayChat::Word(frame.data()+40)!=frame.size()-Header)return false;
    std::vector<unsigned char> decoded(frame.begin()+Header,frame.end());Layout layout;
    if(!Inspect(decoded,source,layout))return false;
    // Only three numeric routing fields change. Ready, privacy, network slots,
    // intermediate/AI/closed states and map bytes retain the original values.
    CrossplayChat::Put(decoded.data()+8,target.host);
    CrossplayChat::Put(decoded.data()+layout.slots_at+6,target.host);
    CrossplayChat::Put(decoded.data()+layout.slots_at+SlotBytes+6,target.guest);
    if(!Inspect(decoded,target,layout))return false;
    wire=std::move(decoded);return true;
}
}
