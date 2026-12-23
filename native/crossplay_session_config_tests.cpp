#include "crossplay_session_config.h"
#include "crossplay_room_configuration_frame.h"
#include "crossplay_connection.h"
#include <cstdio>
#include <cstdlib>
#include <algorithm>

namespace {
unsigned checks=0;
void Check(bool value,const char* why) {++checks;if(!value){std::fprintf(stderr,"FAIL %s\n",why);std::exit(1);}}
void Word(std::vector<unsigned char>& bytes,uint32_t value) {const auto at=bytes.size();bytes.resize(at+4);CrossplayChat::Put(bytes.data()+at,value);}
void String(std::vector<unsigned char>& bytes,const std::string& value) {
    bytes.insert(bytes.end(),{'S','t','r','_'});Word(bytes,value.empty()?0u:static_cast<uint32_t>(value.size()+1));
    if(!value.empty()){bytes.insert(bytes.end(),value.begin(),value.end());bytes.push_back(0);}
}
std::vector<unsigned char> Config(CrossplaySessionConfig::Connections ids,unsigned flags=0,const std::string& map="Maps/Skirmish/Monhaim") {
    std::vector<unsigned char> bytes;Word(bytes,CrossplaySessionConfig::Class);Word(bytes,CrossplaySessionConfig::Type);Word(bytes,ids.host);bytes.push_back(1);
    String(bytes,map);String(bytes,{});Word(bytes,8);
    for(unsigned i=0;i<8;++i) {
        bytes.push_back(i<2?static_cast<unsigned char>((flags>>i)&1):0);Word(bytes,i<2?i+1:UINT32_MAX);
        bytes.push_back(i<2?static_cast<unsigned char>((flags>>(i+2))&1):0);Word(bytes,i<2?(i?ids.guest:ids.host):0);bytes.push_back(i<2?4u:0u);
    }
    return bytes;
}
Crossplay::Peer Reverse(Crossplay::Peer p) {std::swap(p.local_id,p.remote_id);return p;}
std::vector<unsigned char> NativeOracle(bool zero_station=false) {
    // Original Gold/Ubisoft/Steam writer and reader visitors all produced this
    // synthetic fixtures. The second fixture represents a local snapshot whose
    // two routing Station values have not yet acquired common-backend CIDs.
    const char* hex=zero_station?
        "e9b9ffbc070019002a000000015374725f160000004d6170732f536b69726d6973682f4d6f6e6861696d005374725f0000000008000000"
        "0101000000000000000004000200000000000000000301030000000000000000020104000000000000000002"
        "00ffffffff00000000000500ffffffff00000000000500ffffffff00000000000500ffffffff000000000005":
        "e9b9ffbc070019002a000000015374725f160000004d6170732f536b69726d6973682f4d6f6e6861696d005374725f0000000008000000"
        "0101000000002a000000040002000000000000000004"
        "00ffffffff00000000000000ffffffff00000000000000ffffffff000000000000"
        "00ffffffff00000000000000ffffffff00000000000000ffffffff000000000000";
    auto digit=[](char c){return static_cast<unsigned char>(c<='9'?c-'0':c-'a'+10);};
    std::vector<unsigned char> bytes;
    for(size_t i=0;i+1<std::strlen(hex);i+=2)bytes.push_back(static_cast<unsigned char>((digit(hex[i])<<4)|digit(hex[i+1])));
    return bytes;
}
}
int main() {
    using namespace CrossplaySessionConfig;
    Crossplay::Peer peer;peer.local_id.fill(17);peer.remote_id.fill(34);const auto reverse=Reverse(peer);
    auto native_oracle=NativeOracle();Layout native_layout;
    Check(Inspect(native_oracle,{42,0},native_layout),"canonical native numeric Station fixture matches its bound routing CIDs");
    const auto native_supported=NativeOracle(true);
    std::vector<unsigned char> native_frame,native_target,canonical;
    Check(!Inspect(native_supported,{42,0},native_layout) && BindSource(native_supported,{42,0},canonical),"local snapshot gets explicit admitted numeric routing projection before transport");
    Check(Encode(peer,canonical,{42,0},native_frame) && Decode(reverse,native_frame,{42,0},{1,0},native_target),"independent original native fixture passes scoped namespace transport");
    Check(Inspect(native_target,{1,0},native_layout),"target fixture routing CIDs accepted");
    for(size_t i=12;i<native_supported.size();++i) {
        const bool routing=(i>=native_layout.slots_at+6 && i<native_layout.slots_at+10)
            || (i>=native_layout.slots_at+SlotBytes+6 && i<native_layout.slots_at+SlotBytes+10);
        if(!routing)Check(native_supported[i]==native_target[i],"all native fixture states/readiness/privacy/slots/map retained");
    }
    for(Connections source: {Connections{42,0},Connections{0,42},Connections{1,0x12345678}})for(unsigned flags=0;flags<16;++flags) {
        const auto original=Config(source,flags);Layout layout;Check(Inspect(original,source,layout),"two humans and six empty native slots accepted");
        Check(layout.map=="Maps/Skirmish/Monhaim","native map copied exactly");
        std::vector<unsigned char> frame,translated;Check(Encode(peer,original,source,frame),"source scoped config frame");
        const Connections target{123,0};Check(Decode(reverse,frame,source,target,translated),"reciprocal scoped config decode");
        Check(Inspect(translated,target,layout),"translated numeric routing fields form an owned target config");
        for(size_t i=0;i<original.size();++i) {
            const bool routing=(i>=8 && i<12) || (i>=layout.slots_at+6 && i<layout.slots_at+10)
                || (i>=layout.slots_at+SlotBytes+6 && i<layout.slots_at+SlotBytes+10);
            if(!routing)Check(original[i]==translated[i],"ready/private/state/slot/map bytes never altered");
        }
        std::vector<unsigned char> again,restored;
        Check(Encode(reverse,translated,target,again) && Decode(peer,again,target,source,restored) && restored==original,"roundtrip namespace translation preserves original bytes");
    }
    const Connections source{42,0},target{1,0};const auto wire=Config(source);Layout layout;Check(Inspect(wire,source,layout),"base fixture accepted");
    for(size_t i=0;i<wire.size();++i)Check(!Inspect(std::vector<unsigned char>(wire.begin(),wire.begin()+i),source,layout),"every truncated payload rejected before native reader");
    auto changed=wire;changed.push_back(0);Check(!Inspect(changed,source,layout),"trailing payload rejected");
    for(size_t i=0;i<13;++i) {changed=wire;changed[i]^=0x80;Check(!Inspect(changed,source,layout),"class/type/source/asynchronous guard");}
    Check(Inspect(wire,source,layout),"restore layout");const auto first=layout.slots_at,second=layout.slots_at+SlotBytes;
    for(size_t at:{first+1,first+6,first+10,second+1,second+6,second+10,second+SlotBytes,wire.size()-1}) {
        changed=wire;changed[at]^=0x80;Check(!Inspect(changed,source,layout),"foreign routing/slot/state/inactive records rejected");
    }
    changed=wire;CrossplayChat::Put(changed.data()+first-4,UINT32_MAX);Check(!Inspect(changed,source,layout),"unbounded vector rejected");
    for(const std::string map: {"", "/absolute", "C:/absolute", "../map", "a/../b", "a/./b", "a//b", "a/", "\\absolute", "a\\..\\b"})
        Check(!Inspect(Config(source,0,map),source,layout),"nonrelative/ambiguous map path rejected");
    Check(Inspect(Config(source,0,std::string(MaximumPath,'x')),source,layout),"exact map length boundary");
    Check(!Inspect(Config(source,0,std::string(MaximumPath+1,'x')),source,layout),"oversize map rejected");
    changed=wire;changed[21]=0;Check(!Inspect(changed,source,layout),"embedded map null rejected");
    std::vector<unsigned char> frame,decoded;Check(Encode(peer,wire,source,frame),"base frame");
    for(size_t i=0;i<Header;++i) {
        changed=frame;changed[i]^=0x80;decoded={1,2,3};Check(!Decode(reverse,changed,source,target,decoded) && decoded.empty(),"changed ownership/version/length clears output");
    }
    for(size_t i=0;i<frame.size();++i)Check(!Decode(reverse,std::vector<unsigned char>(frame.begin(),frame.begin()+i),source,target,decoded),"truncated frames rejected");
    Check(!Decode(peer,frame,source,target,decoded),"reflected frame rejected");
    Check(!Decode(reverse,frame,{43,42},target,decoded),"wrong source host CID rejected");
    for(uint32_t state:{3u,4u}) {
        changed=wire;changed[first+10]=static_cast<unsigned char>(state);changed[second+10]=static_cast<unsigned char>(state);
        Check(Inspect(changed,source,layout),"actual intermediate/human slot states retained");
    }
    for(uint32_t state:{0u,1u,5u}) {
        changed=wire;changed[second+SlotBytes+10]=static_cast<unsigned char>(state);
        Check(Inspect(changed,source,layout),"native unused/open/closed states retained");
    }
    changed=wire;changed[second+SlotBytes]=1;CrossplayChat::Put(changed.data()+second+SlotBytes+1,3);changed[second+SlotBytes+10]=2;
    Check(Inspect(changed,source,layout),"native AI network slot and real readiness retained");
    changed[second+SlotBytes+10]=4;
    Check(Inspect(changed,source,layout),"original CPU cache state retained without granting start");
    for(size_t offset:{size_t(0),size_t(1),size_t(5),size_t(6),size_t(10)}){
        auto invalid=changed;invalid[second+SlotBytes+offset]^=0x80;
        Check(!Inspect(invalid,source,layout),"invalid CPU readiness, slot, privacy, routing or state excluded");
    }
    for(Connections invalid:{Connections{0,0},Connections{UINT32_MAX,0},Connections{1,UINT32_MAX}}) {
        Check(!Encode(peer,wire,invalid,decoded) && decoded.empty(),"invalid source IDs excluded");
        Check(!Decode(reverse,frame,source,invalid,decoded) && decoded.empty(),"invalid target IDs excluded");
    }
    Crossplay::Id projection{};CrossplayChat::Put(projection.data(),77);uint32_t projected=0;
    Check(CrossplayNative::ProjectConnection(Crossplay::Edition::Gold,42,projection,projected) && projected==77,"Gold uses independent numeric alias");
    for(auto edition:{Crossplay::Edition::UbisoftHistory,Crossplay::Edition::SteamHistory})for(uint32_t own:{0u,1u,42u})
        Check(CrossplayNative::ProjectConnection(edition,own,projection,projected) && projected==(own?0u:1u),"History numeric CID is independent of GUID bytes");
    projection[4]=1;Check(!CrossplayNative::ProjectConnection(Crossplay::Edition::Gold,42,projection,projected) && projected==UINT32_MAX,"GUID cannot be cast to Gold numeric CID");
    projection.fill(0);Check(!CrossplayNative::ProjectConnection(Crossplay::Edition::Gold,42,projection,projected),"zero Gold alias excluded");
    Check(!CrossplayNative::ProjectConnection(static_cast<Crossplay::Edition>(99),42,projection,projected),"unknown edition excluded");
    Check(!CrossplayNative::ProjectConnection(Crossplay::Edition::SteamHistory,UINT32_MAX,projection,projected),"sentinel receiver CID excluded");
    for(size_t host_slot:{0u,1u,3u}){
        RoomConnections from,to;
        from.capacity=to.capacity=4;
        from.stations={11,0,UINT32_MAX,12,UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX};
        to.stations={71,72,UINT32_MAX,0,UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX};
        from.host=from.stations[host_slot];to.host=to.stations[host_slot];
        auto original=Config({from.host,99});
        Layout room_layout;
        Check(ReadLayout(original,from.host,room_layout),"read original four-position layout");
        for(size_t i=0;i<Slots;++i){
            auto* row=original.data()+room_layout.slots_at+i*SlotBytes;
            row[0]=i<4?1:0;
            CrossplayChat::Put(row+1,i<4?static_cast<uint32_t>(i+1):UINT32_MAX);
            row[5]=i==1?1:0;
            CrossplayChat::Put(row+6,from.stations[i]==UINT32_MAX?0:from.stations[i]);
            row[10]=i<4?4:5;
        }
        std::vector<unsigned char> result;
        Check(InspectRoom(original,from,room_layout),"three humans and an AI with the actual host slot");
        Check(ProjectRoom(original,from,to,result) && InspectRoom(result,to,room_layout),"map original routing to another edition");
        std::vector<unsigned char> offer,receipt,offered;
        RoomConnections authenticated;
        Check(CrossplayRoomConfiguration::Encode(from,original,offer),"encode guarded host group map");
        Check(CrossplayRoomConfiguration::Decode(offer,authenticated,offered) && offered==original
            && authenticated.stations==from.stations && authenticated.host==from.host,"host routing table and original bytes preserved");
        Check(CrossplayRoomConfiguration::Acknowledge(offer,to,result,receipt)
            && CrossplayRoomConfiguration::MatchesReceipt(offer,receipt),"guest readback agrees across all room stations");
        std::vector<unsigned char> committed;
        Check(CrossplayRoomConfiguration::Commit(offer,receipt,committed)
            && CrossplayRoomConfiguration::MatchesCommit(offer,committed)
            && !CrossplayRoomConfiguration::MatchesReceipt(offer,committed)
            && !CrossplayRoomConfiguration::MatchesCommit(offer,receipt),"commit and receipt are separate phases");
        auto bad_receipt=receipt;bad_receipt.back()^=1;
        Check(!CrossplayRoomConfiguration::MatchesReceipt(offer,bad_receipt)
            && !CrossplayRoomConfiguration::Commit(offer,bad_receipt,committed),"changed receipt may not complete setup");
        auto early=result;early[room_layout.slots_at]^=1;
        Check(!CrossplayRoomConfiguration::Acknowledge(offer,to,early,receipt),"unapplied Ready value does not acknowledge the offer");
        auto bad_offer=offer;bad_offer[8]=2;
        Check(!CrossplayRoomConfiguration::Decode(bad_offer,authenticated,offered),"ambiguous room capacity rejected");
        for(size_t at=0;at<original.size();++at){
            bool routing=at>=8 && at<12;
            for(size_t i:{0u,1u,3u}){
                const auto station=room_layout.slots_at+i*SlotBytes+6;
                if(at>=station && at<station+4)routing=true;
            }
            if(!routing)Check(original[at]==result[at],"AI records and nonrouting fields unchanged");
        }
        Check(ProjectRoom(result,to,from,result) && original==result,"in-place projection roundtrip");
        auto bad=to;bad.host=to.stations[(host_slot==0)?1:0];
        Check(!ProjectRoom(original,from,bad,result) && result.empty(),"host position may not change during CID translation");
        bad=to;bad.stations[2]=93;
        Check(!ProjectRoom(original,from,bad,result),"AI position may not turn into a human");
        bad=to;bad.stations[1]=bad.stations[0];
        Check(!ProjectRoom(original,from,bad,result),"one connection may not own two positions");
        auto changed_cpu=original;
        CrossplayChat::Put(changed_cpu.data()+room_layout.slots_at+2*SlotBytes+6,93);
        Check(!ProjectRoom(changed_cpu,from,to,result),"AI may not carry a human station");
    }
    // Start closes open seats inside the capacity, for any human/CPU/open layout.
    for(unsigned layout_bits=0;layout_bits<27;++layout_bits)for(unsigned capacity=2;capacity<=4;++capacity){
        RoomConnections room;room.capacity=static_cast<unsigned char>(capacity);room.stations.fill(UINT32_MAX);
        room.stations[0]=21;room.host=21;
        unsigned kinds[4]{1,0,0,0};unsigned humans=1;  // 0 open, 1 human, 2 CPU, 3 outside
        for(unsigned i=1,v=layout_bits;i<4;++i,v/=3)kinds[i]=v%3;
        for(unsigned i=1;i<4;++i){
            if(i>=capacity){kinds[i]=3;continue;}
            if(kinds[i]==1){room.stations[i]=21+i;++humans;}
        }
        if(humans<2)continue;
        auto seats=Config({21,99});Layout room_layout;
        Check(ReadLayout(seats,21,room_layout),"start closure layout");
        bool open=false;
        for(size_t i=0;i<Slots;++i){
            auto* row=seats.data()+room_layout.slots_at+i*SlotBytes;
            const unsigned kind=i<4?kinds[i]:3;
            const bool seated=kind==1 || kind==2;
            row[0]=seated?1:0;row[5]=0;
            CrossplayChat::Put(row+1,seated?static_cast<uint32_t>(i+1):UINT32_MAX);
            CrossplayChat::Put(row+6,kind==1?room.stations[i]:0);
            row[10]=static_cast<unsigned char>(kind==1?3:kind==2?4:kind==0?1:5);
            if(kind==0)open=true;
        }
        Check(InspectRoom(seats,room,room_layout),"start closure input roster");
        std::vector<unsigned char> closed,again;
        Check(RoomStartClosed(seats,room,closed)==open,"start closure only when an open seat exists");
        if(!open){Check(closed.empty(),"no closure output without open seats");continue;}
        Check(InspectRoom(closed,room,room_layout) && !RoomStartClosed(closed,room,again),"closed roster valid and final");
        for(size_t i=0;i<Slots;++i){
            const auto at=room_layout.slots_at+i*SlotBytes;
            if(seats[at+10]!=1){
                Check(std::equal(seats.begin()+at,seats.begin()+at+SlotBytes,closed.begin()+at),"human, CPU and outside seats keep their bytes");
                continue;
            }
            Check(closed[at]==1 && CrossplayChat::Word(closed.data()+at+1)==i+1 && closed[at+10]==2
                && closed[at+5]==seats[at+5] && CrossplayChat::Word(closed.data()+at+6)==0,"open seat becomes a closed Ready seat");
        }
        Check(std::equal(seats.begin(),seats.begin()+room_layout.slots_at,closed.begin()),"map and header unchanged");
        std::vector<unsigned char> offered;
        Check(RoomOffered(closed,room,true,offered) && offered==seats && RoomOffered(closed,room,false,offered) && offered==closed,
            "closed seats are open for the guests until Start");
        Check(RoomFreeSeatsFrom(seats,closed,room,offered) && offered==closed && RoomFreeSeatsFrom(closed,seats,room,offered)
            && offered==seats,"free seats of the other roster");
        // The room lobby writes the result over its input.
        auto same=closed;
        Check(RoomFreeSeatsFrom(seats,same,room,same) && same==closed && RoomFreeSeatsFrom(same,seats,room,same) && same==seats
            && RoomStartClosed(same,room,same) && same==closed && RoomOffered(same,room,true,same) && same==seats,"output over an input");
        auto unready=closed;unready[room_layout.slots_at]=0;
        auto expected=seats;expected[room_layout.slots_at]=0;
        Check(RoomFreeSeatsFrom(unready,seats,room,offered) && offered==expected,"a human record is never replaced");
        for(size_t i=0;i<room.capacity;++i){
            if(room.stations[i]==UINT32_MAX)continue;
            auto all=closed;unsigned slot=9;
            for(size_t j=0;j<room.capacity;++j)if(room.stations[j]!=UINT32_MAX)all[room_layout.slots_at+j*SlotBytes]=1;
            Check(!RoomHostUnready(all,room,slot) && !slot,"everyone ready");
            all[room_layout.slots_at+i*SlotBytes]=0;
            const bool host=room.stations[i]==room.host;
            Check(RoomHostUnready(all,room,slot)==host && slot==(host?i+1:0),"only the host's own seat counts");
        }
    }
    std::printf("PASS %u bounded session-config framing/namespace checks; no game code executed\n",checks);
}
