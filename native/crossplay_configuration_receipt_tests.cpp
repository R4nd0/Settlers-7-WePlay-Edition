#include "crossplay_configuration_receipt.h"
#include "crossplay_configuration_readiness.h"
#include "crossplay_room_teams.h"
#include "crossplay_room_ai.h"
#include "crossplay_room_closed_seat.h"
#include <cstdio>
#include <cstdlib>
namespace {
unsigned checks=0;
void Check(bool value){++checks;if(!value){printf("FAIL configuration receipt check %u\n",checks);std::exit(1);}}
void Word(std::vector<unsigned char>& bytes,uint32_t value){const auto at=bytes.size();bytes.resize(at+4);CrossplayChat::Put(bytes.data()+at,value);}
void Text(std::vector<unsigned char>& bytes,const std::string& value){
    bytes.insert(bytes.end(),{'S','t','r','_'});Word(bytes,value.empty()?0u:static_cast<uint32_t>(value.size()+1));
    if(!value.empty()){bytes.insert(bytes.end(),value.begin(),value.end());bytes.push_back(0);}
}
std::vector<unsigned char> Wire(unsigned flags=0){
    std::vector<unsigned char> result;Word(result,CrossplaySessionConfig::Class);Word(result,CrossplaySessionConfig::Type);Word(result,1);result.push_back(1);
    Text(result,"Maps/ActualSelection");Text(result,"");Word(result,8);
    for(unsigned i=0;i<8;++i){
        result.push_back(i<2?static_cast<unsigned char>((flags>>i)&1):0);Word(result,i<2?i+1:UINT32_MAX);
        result.push_back(0);Word(result,i<2?(i?0u:1u):0u);result.push_back(i<2?3u:5u);
    }
    return result;
}
std::vector<unsigned char> RoomWire(const CrossplaySessionConfig::RoomConnections& ids,unsigned ready_flag){
    auto result=Wire();
    CrossplaySessionConfig::Layout layout;
    Check(CrossplaySessionConfig::ReadLayout(result,1,layout));
    CrossplayChat::Put(result.data()+8,ids.host);
    for(size_t i=0;i<CrossplaySessionConfig::Slots;++i){
        auto* row=result.data()+layout.slots_at+i*CrossplaySessionConfig::SlotBytes;
        const auto cid=ids.stations[i];
        const bool human=cid!=UINT32_MAX;
        const bool computer=!human && i<ids.capacity;
        row[0]=static_cast<unsigned char>(computer || (human && cid==ids.host && ready_flag));
        CrossplayChat::Put(row+1,human || computer?static_cast<uint32_t>(i+1):UINT32_MAX);
        CrossplayChat::Put(row+6,human?cid:0);
        row[10]=static_cast<unsigned char>(human?3:computer?4:5);
    }
    return result;
}
}
int main(){
    using namespace CrossplayConfigurationReceipt;
    const Interval own{7,0x10000,0x20000};const CrossplaySessionConfig::Connections ids{1,0};const auto wire=Wire();
    {
        CrossplaySessionConfig::RoomConnections routes;
        routes.capacity=4;
        routes.host=0;
        routes.stations[0]=0;
        routes.stations[1]=25;
        routes.stations[2]=31;
        Crossplay::Digest config{};config[0]=1;
        CrossplayRoomTeams::Teams teams{1,2,2},decoded{};
        std::vector<unsigned char> frame;
        Check(CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,routes,teams,frame));
        Check(CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,config,routes,decoded) && decoded==teams);
        Check(!CrossplayRoomTeams::Decode(CrossplayRoomTeams::Applied,frame,config,routes,decoded));
        auto other=config;other[0]=2;
        Check(!CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,other,routes,decoded));
        frame.back()=1;
        Check(!CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,config,routes,decoded));
        teams[2]=0;
        Check(!CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,routes,teams,frame));
        teams={1,2,2,2};
        Check(CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,routes,teams,frame,1u<<4));
        Check(!CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,config,routes,decoded));
        Check(CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,config,routes,decoded,1u<<4) && decoded==teams);
        const auto cpu_config=RoomWire(routes,1);
        uint32_t ai_seats=0;
        Check(CrossplayRoomAI::Seats(cpu_config,routes,ai_seats) && ai_seats==(1u<<4));
        CrossplaySessionConfig::Layout layout;
        Check(CrossplaySessionConfig::InspectRoom(cpu_config,routes,layout));
        const auto seat=layout.slots_at+3*CrossplaySessionConfig::SlotBytes;
        auto open=cpu_config;
        open[seat]=0;open[seat+10]=1;CrossplayChat::Put(open.data()+seat+1,UINT32_MAX);
        // The host's edits of a free seat. An open chooser (closed seat) or a private seat is no other roster for the
        // guests, a CPU is; the humans, with their Ready, always stay those of the native lobby.
        auto choosing=cpu_config;choosing[seat+10]=2;
        auto private_open=open;private_open[seat+5]=1;
        std::vector<unsigned char> offered,merged;
        for(const auto& edit:{open,choosing,private_open})
            Check(CrossplaySessionConfig::RoomOffered(edit,routes,true,offered) && offered==open);
        Check(CrossplaySessionConfig::RoomOffered(cpu_config,routes,true,offered) && offered==cpu_config);
        Check(CrossplaySessionConfig::RoomOffered(choosing,routes,false,offered) && offered==choosing);
        auto private_closed=choosing;private_closed[seat+5]=1;
        Check(CrossplaySessionConfig::RoomOffered(private_closed,routes,false,offered) && offered==choosing);
        auto cpu_ready=cpu_config,open_ready=open;
        for(size_t guest=1;guest<=2;++guest){
            open_ready[layout.slots_at+guest*CrossplaySessionConfig::SlotBytes]=1;
            cpu_ready[layout.slots_at+guest*CrossplaySessionConfig::SlotBytes]=1;
        }
        // While the first roster is on its way the host picks a CPU, removes one, or opens the chooser.
        for(const auto& edit:{open,choosing,private_open,cpu_config})for(const auto& base:{open,cpu_config})
            Check(CrossplaySessionConfig::RoomFreeSeatsFrom(edit,base,routes,merged) && merged==base);
        Check(CrossplaySessionConfig::RoomFreeSeatsFrom(cpu_ready,open,routes,merged) && merged==open_ready && merged!=open);
        auto other_map=open;other_map.pop_back();
        Check(!CrossplaySessionConfig::RoomFreeSeatsFrom(open,other_map,routes,merged) && merged.empty());
        {
            CrossplayRoomClosedSeat::Values values{4,37,2,1,1},read;
            std::vector<unsigned char> record;
            Check(CrossplayRoomClosedSeat::Frame(values,config,record) && CrossplayRoomClosedSeat::Decode(record,config,4,read)
                && read.profile==37 && read.home==2 && read.difficulty==1 && read.peaceful==1);
            Check(!CrossplayRoomClosedSeat::Decode(record,config,3,read) && !read.slot);
            auto foreign=config;foreign[0]^=1;
            Check(!CrossplayRoomClosedSeat::Decode(record,foreign,4,read));
            record.pop_back();
            Check(!CrossplayRoomClosedSeat::Decode(record,config,4,read));
            Check(!CrossplayRoomClosedSeat::Frame({},config,record));
        }
        for(const auto edition:{Crossplay::Edition::Gold,Crossplay::Edition::UbisoftHistory}){
            // The row of a player who left, of a removed CPU and of a player who is just coming in.
            using namespace CrossplayRoomClosedSeat;
            std::array<unsigned char,0x80> row{};
            const auto set=[&](uint32_t slot,uint32_t state,uint32_t kind){
                CrossplayChat::Put(row.data(),77);CrossplayChat::Put(row.data()+0x18,12);row[0x71]=1;
                CrossplayChat::Put(row.data()+0x5c,slot);CrossplayChat::Put(row.data()+0x60,state);CrossplayChat::Put(row.data()+0x64,kind);
            };
            {
                // A closed seat that still carries the name of the player who left (lab run 12: START was given up).
                std::array<char,9> old{'L','a','b','G','u','e','s','t',0};
                CrossplayRoomClosedSeat::Text name{old.data(),16,8,0};
                set(2,1,Neutral);std::memcpy(row.data()+0x1c,&name,sizeof(name));
                Check(Named(row.data(),2) && !Applied(row.data(),2) && !Named(row.data(),3));
                set(2,3,Neutral);Check(!Named(row.data(),2));
                set(2,1,1);Check(!Named(row.data(),2));
                name={};std::memcpy(row.data()+0x1c,&name,sizeof(name));
                set(2,1,Neutral);Check(!Named(row.data(),2) && Applied(row.data(),2));
            }
            set(2,3,1);
            Check(Inspect(edition,row.data(),2,false)==Row::Busy && Inspect(edition,row.data(),3,true)==Row::Busy);
            Check(Inspect(edition,row.data(),2,true)==Row::Release);
            Free(edition,row.data(),Row::Release);
            Check(Inspect(edition,row.data(),2,false)==Row::Open && CrossplayChat::Word(row.data()+0x5c)==UINT32_MAX
                && CrossplayChat::Word(row.data()+0x18)==77 && row[0x71]==(edition==Crossplay::Edition::Gold?1:0));
            set(2,2,1);
            Check(Inspect(edition,row.data(),2,true)==Row::Busy);
            set(2,1,2);
            Check(Inspect(edition,row.data(),2,false)==Row::Edit);
            Free(edition,row.data(),Row::Edit);
            Check(Inspect(edition,row.data(),2,false)==Row::Open && CrossplayChat::Word(row.data()+0x18)==12);
        }
        {
            // A CPU between two humans: seat 2, with the guest on seat 3.
            auto gap=routes;gap.stations[1]=UINT32_MAX;
            const auto roster=RoomWire(gap,1);
            Check(CrossplayRoomAI::Seats(roster,gap,ai_seats) && ai_seats==((1u<<2)|(1u<<4)));
        }
        {
            // Two humans: CPUs in seats 3 and 4.
            auto two_routes=routes;two_routes.stations[2]=UINT32_MAX;
            const auto both=RoomWire(two_routes,1);
            Check(CrossplayRoomAI::Seats(both,two_routes,ai_seats) && ai_seats==((1u<<3)|(1u<<4)));
            CrossplaySessionConfig::Layout two_layout;
            Check(CrossplaySessionConfig::InspectRoom(both,two_routes,two_layout));
            const auto third=two_layout.slots_at+2*CrossplaySessionConfig::SlotBytes;
            const auto fourth=two_layout.slots_at+3*CrossplaySessionConfig::SlotBytes;
            auto only_fourth=both;
            only_fourth[third]=0;only_fourth[third+10]=1;CrossplayChat::Put(only_fourth.data()+third+1,UINT32_MAX);
            auto none=only_fourth;
            none[fourth]=0;none[fourth+10]=1;CrossplayChat::Put(none.data()+fourth+1,UINT32_MAX);
            Check(CrossplayRoomAI::Seats(only_fourth,two_routes,ai_seats) && ai_seats==(1u<<4));
            teams={1,2,1,2};
            Check(CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,two_routes,teams,frame,(1u<<3)|(1u<<4)));
            Check(!CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,config,two_routes,decoded,1u<<4));
            Check(CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,config,two_routes,decoded,(1u<<3)|(1u<<4))
                && decoded==teams);
            Check(!CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,routes,teams,frame,1u<<3));
            // Seats the host's START closed carry the free team its lobby gave them (Twin Peaks: 1,2,3,3).
            auto closed_roster=none;uint32_t closed_seats=0;
            Check(CrossplaySessionConfig::RoomClosedSeats(none,two_routes,closed_seats) && !closed_seats);
            Check(CrossplaySessionConfig::RoomClosedSeats(both,two_routes,closed_seats) && !closed_seats);
            Check(CrossplaySessionConfig::RoomStartClosed(none,two_routes,closed_roster));
            Check(CrossplaySessionConfig::RoomClosedSeats(closed_roster,two_routes,closed_seats) && closed_seats==((1u<<3)|(1u<<4)));
            teams={1,2,3,3};
            Check(CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,two_routes,teams,frame,0,closed_seats));
            Check(CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,config,two_routes,decoded,0,closed_seats) && decoded==teams);
            Check(!CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,config,two_routes,decoded));
            Check(!CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,config,two_routes,decoded,0,1u<<3));
            Check(!CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,two_routes,teams,frame,1u<<3,closed_seats));
            Check(CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,two_routes,teams,frame,1u<<3,1u<<4));
            Check(!CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,routes,teams,frame,0,closed_seats));
            teams={1,2,0,0};
            Check(!CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,two_routes,teams,frame,0,closed_seats));
        }
        CrossplayRoomAI::Value selected{4,9,2,0,{}},native{};
        selected.catalog[0]=3;
        Check(CrossplayRoomAI::Frame(selected,config,frame));
        Check(CrossplayRoomAI::Decode(frame,config,4,native) && CrossplayRoomAI::Same(native,selected));
        Check(!CrossplayRoomAI::Decode(frame,config,3,native));
        Check(!CrossplayRoomAI::Decode(frame,other,4,native));
    }
    // Rooms on maps with two to eight castles: every mix of people, computer players and seats the START closed.
    for(unsigned char capacity=2;capacity<=CrossplaySessionConfig::Slots;++capacity){
        unsigned mixes=1;for(unsigned i=1;i<capacity;++i)mixes*=3;
        for(unsigned mix=0;mix<mixes;++mix){
            CrossplaySessionConfig::RoomConnections room;
            room.capacity=capacity;room.host=11;room.stations[0]=11;
            uint32_t computers=0,closed=0;CrossplayRoomTeams::Teams teams{},decoded{};teams[0]=1;
            for(unsigned slot=2,rest=mix;slot<=capacity;++slot,rest/=3){
                teams[slot-1]=static_cast<unsigned char>(1+(slot*5+mix)%capacity);
                if(rest%3==0)room.stations[slot-1]=100+slot;
                else (rest%3==1?computers:closed)|=1u<<slot;
            }
            if(!(~(computers|closed)&((2u<<capacity)-4)))continue;  // the host alone is no room
            auto roster=RoomWire(room,1);
            CrossplaySessionConfig::Layout layout;
            Check(CrossplaySessionConfig::InspectRoom(roster,room,layout));
            for(unsigned slot=2;slot<=capacity;++slot)if(closed&(1u<<slot)){
                auto* seat=roster.data()+layout.slots_at+(slot-1)*CrossplaySessionConfig::SlotBytes;
                seat[0]=0;seat[10]=1;CrossplayChat::Put(seat+1,UINT32_MAX);
            }
            uint32_t seats=0,shut=0;std::vector<unsigned char> started,frame;
            Check(CrossplayRoomAI::Seats(roster,room,seats) && seats==computers);
            Check(CrossplaySessionConfig::RoomStartClosed(roster,room,started)==(closed!=0));
            if(!closed)started=roster;
            Check(CrossplaySessionConfig::RoomClosedSeats(started,room,shut) && shut==closed);
            Check(CrossplayRoomAI::Seats(started,room,seats) && seats==computers);
            Crossplay::Digest config{};config[0]=capacity;
            Check(CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,room,teams,frame,computers,closed)
                && CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,config,room,decoded,computers,closed) && decoded==teams);
            Check(CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,frame,config,room,decoded)==!(computers|closed));
            auto beyond=teams;beyond[0]=static_cast<unsigned char>(capacity+1);
            Check(!CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,room,beyond,frame,computers,closed));
            if(capacity<teams.size()){
                beyond=teams;beyond[capacity]=1;
                Check(!CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,config,room,beyond,frame,computers,closed));
            }
            // One connection on two seats, or a player beyond the map.
            auto twice=room;twice.stations[capacity-1]=11;
            Check(!CrossplayRoomAI::Seats(roster,twice,seats) && !seats);
            if(capacity<CrossplaySessionConfig::Slots){
                auto outside=room;outside.stations[capacity]=500;
                Check(!CrossplayRoomAI::Seats(roster,outside,seats) && !seats);
            }
            auto many=room;many.capacity=9;
            Check(!CrossplayRoomAI::Seats(roster,many,seats) && !seats);
        }
    }
    for(uint32_t slot=0;slot<=9;++slot){
        Crossplay::Digest config{};config[0]=1;
        CrossplayRoomAI::Value computer{slot,9,2,0,{}},read{};computer.catalog[0]=3;
        std::vector<unsigned char> frame;
        const bool valid=slot>=2 && slot<=8;
        Check(CrossplayRoomAI::Frame(computer,config,frame)==valid);
        Check(!valid || (CrossplayRoomAI::Decode(frame,config,slot,read) && CrossplayRoomAI::Same(read,computer)
            && !CrossplayRoomAI::Decode(frame,config,slot==8?2:slot+1,read)));
        CrossplayRoomClosedSeat::Values shut{slot,37,2,1,1},values;
        const bool seat=slot>=1 && slot<=8;
        Check(CrossplayRoomClosedSeat::Frame(shut,config,frame)==seat);
        Check(!seat || (CrossplayRoomClosedSeat::Decode(frame,config,slot,values) && values.slot==slot));
    }
    Receipt initial;Check(initial.Observe(own,wire,0)==Observation::Invalid);
    for(unsigned flags=0;flags<4;++flags){
        const auto selected=Wire(flags);Receipt receipt;
        Check(receipt.Arm(own,ids,"Maps/ActualSelection",selected,100));
        Check(!receipt.ConsumedIn(own,101));
        Check(receipt.Observe(own,selected,101)==Observation::Pending); // Cache already matches, but no consumption.
        Check(receipt.Consumed(own,selected,102));
        Check(receipt.ConsumedIn(own,102)&&receipt.ConsumedIn(own,10100));
        Check(!receipt.ConsumedIn(own,99)&&!receipt.ConsumedIn(own,10101));
        for(unsigned which=0;which<3;++which){
            auto stale=own;if(which==0)++stale.owner;if(which==1)++stale.session;if(which==2)++stale.cache;
            Check(!receipt.ConsumedIn(stale,103));
        }
        Check(receipt.Observe(own,selected,103)==Observation::Applied);
        Check(receipt.Observe(own,Wire(flags^1),104)==Observation::Pending); // Real readiness changed; do not mask it.
        Check(receipt.Observe(own,selected,105)==Observation::Applied);
        Check(!receipt.Consumed(own,selected,106)); // A repeated notification cannot advance an old transaction.
        Check(receipt.Observe(own,selected,107)==Observation::Invalid);
    }
    for(unsigned which=0;which<3;++which){
        auto stale=own;if(which==0)++stale.owner;if(which==1)++stale.session;if(which==2)++stale.cache;
        Receipt receipt;Check(receipt.Arm(own,ids,"Maps/ActualSelection",wire,100));
        Check(!receipt.Consumed(stale,wire,101));Check(!receipt.Active());
        Receipt other;Check(other.Arm(own,ids,"Maps/ActualSelection",wire,100));
        Check(other.Observe(stale,wire,101)==Observation::Invalid);
    }
    for(uint64_t now:{uint64_t(99),uint64_t(10101)}){
        Receipt receipt;Check(receipt.Arm(own,ids,"Maps/ActualSelection",wire,100));
        Check(!receipt.Consumed(own,wire,now));
        Receipt other;Check(other.Arm(own,ids,"Maps/ActualSelection",wire,100));
        Check(other.Observe(own,wire,now)==Observation::Invalid);
    }
    Receipt exact;Check(exact.Arm(own,ids,"Maps/ActualSelection",wire,100));
    Check(exact.Consumed(own,wire,10100)&&exact.Observe(own,wire,10100)==Observation::Applied);
    for(auto invalid:std::vector<Interval>{{0,own.session,own.cache},{own.owner,0,own.cache},{own.owner,own.session,0}}){
        Receipt receipt;Check(!receipt.Arm(invalid,ids,"Maps/ActualSelection",wire,100));
    }
    Receipt wrong_map;Check(!wrong_map.Arm(own,ids,"Maps/OtherSelection",wire,100));
    Receipt wrong_ids;Check(!wrong_ids.Arm(own,{0,1},"Maps/ActualSelection",wire,100));
    Receipt repeated;Check(repeated.Arm(own,ids,"Maps/ActualSelection",wire,100));Check(!repeated.Arm(own,ids,"Maps/ActualSelection",wire,100));
    for(unsigned flags=0;flags<4;++flags){
        using CrossplayConfigurationReadiness::Difference;
        const auto selected=Wire(flags);CrossplayReadyState::Snapshot ready;
        CrossplaySessionConfig::Layout layout;Check(CrossplaySessionConfig::Inspect(selected,ids,layout));
        Check(CrossplayConfigurationReadiness::Compare(selected,selected,ids,ready)==Difference::Equal&&!ready.revision);
        auto other=selected;other[layout.slots_at]^=1;
        Check(CrossplayConfigurationReadiness::Compare(selected,other,ids,ready)==Difference::HostOnly
            &&ready.revision==1&&ready.host==(flags&1)&&ready.guest==((flags>>1)&1));
        for(size_t at=0;at<selected.size();++at){
            if(at==layout.slots_at)continue;
            other=selected;other[at]^=1;
            Check(CrossplayConfigurationReadiness::Compare(selected,other,ids,ready)==Difference::Invalid&&!ready.revision);
        }
        Check(CrossplayConfigurationReadiness::Compare(selected,selected,{0,1},ready)==Difference::Invalid);
        other=selected;other[layout.slots_at]=2;
        Check(CrossplayConfigurationReadiness::Compare(selected,other,ids,ready)==Difference::Invalid);
    }
    for(unsigned char capacity=2;capacity<=CrossplaySessionConfig::Slots;++capacity){
        for(size_t host=0;host<capacity;++host){
            CrossplaySessionConfig::RoomConnections room;
            room.capacity=capacity;
            room.host=0;
            room.stations[host]=room.host;
            room.stations[(host+1)%capacity]=101;
            if(capacity>=3)room.stations[(host+2)%capacity]=303;
            using CrossplayConfigurationReadiness::CompareRoom;
            using CrossplayConfigurationReadiness::Difference;
            CrossplayConfigurationReadiness::RoomSeatReady ready;
            for(unsigned flag:{0u,1u}){
                const auto original=RoomWire(room,flag);
                CrossplaySessionConfig::Layout layout;
                Check(CrossplaySessionConfig::InspectRoom(original,room,layout));
                const size_t ready_at=layout.slots_at+host*CrossplaySessionConfig::SlotBytes;
                Check(CompareRoom(original,original,room,ready)==Difference::Equal && !ready.player_slot);
                for(size_t at=0;at<original.size();++at){
                    auto readback=original;readback[at]^=1;
                    const auto difference=CompareRoom(original,readback,room,ready);
                    if(at==ready_at)Check(difference==Difference::HostOnly && ready.player_slot==host+1 && ready.value==flag);
                    else Check(difference==Difference::Invalid && !ready.player_slot);
                }
                for(size_t slot=0;slot<capacity;++slot) {
                    auto changed=original;
                    const auto at=layout.slots_at+slot*CrossplaySessionConfig::SlotBytes;
                    changed[at]^=1;
                    const bool human=room.stations[slot]!=UINT32_MAX;
                    Check(CrossplayConfigurationReadiness::RoomReadyChange(original,changed,room,ready)==human);
                    if(human)Check(ready.player_slot==slot+1 && ready.value==changed[at]);
                    changed[layout.slots_at+(slot+1)%capacity*CrossplaySessionConfig::SlotBytes]^=1;
                    Check(!CrossplayConfigurationReadiness::RoomReadyChange(original,changed,room,ready));
                }
            }
        }
    }
    // The original History cache retains zero station placeholders. Canonical
    // routing comparison still needs the exact consumed event and must retain
    // every non-routing field, including actual Ready/privacy and slot states.
    for(auto connections:std::vector<CrossplaySessionConfig::Connections>{{1,0},{0,1},{101,102}}){
        for(unsigned flags=0;flags<4;++flags){
            auto cache=Wire(flags);CrossplaySessionConfig::Layout layout;
            Check(CrossplaySessionConfig::Inspect(cache,ids,layout));
            CrossplayChat::Put(cache.data()+8,connections.host);
            CrossplayChat::Put(cache.data()+layout.slots_at+6,0);
            CrossplayChat::Put(cache.data()+layout.slots_at+CrossplaySessionConfig::SlotBytes+6,0);
            auto expected=cache;
            CrossplayChat::Put(expected.data()+layout.slots_at+6,connections.host);
            CrossplayChat::Put(expected.data()+layout.slots_at+CrossplaySessionConfig::SlotBytes+6,connections.guest);
            std::vector<unsigned char> bound;
            Check(CrossplaySessionConfig::BindSource(cache,connections,bound)&&bound==expected);
            Receipt receipt;Check(receipt.Arm(own,connections,"Maps/ActualSelection",expected,100));
            Check(receipt.Observe(own,bound,101)==Observation::Pending);
            Check(receipt.Consumed(own,expected,102));
            Check(receipt.Observe(own,bound,103)==Observation::Applied);
            auto changed=cache;changed[layout.slots_at]^=1;
            Check(CrossplaySessionConfig::BindSource(changed,connections,bound));
            Check(receipt.Observe(own,bound,104)==Observation::Pending);
            changed=cache;changed[layout.slots_at+5]=1;
            Check(CrossplaySessionConfig::BindSource(changed,connections,bound));
            Check(receipt.Observe(own,bound,105)==Observation::Pending);
            changed=cache;CrossplayChat::Put(changed.data()+layout.slots_at+6,UINT32_MAX);
            Check(!CrossplaySessionConfig::BindSource(changed,connections,bound)&&bound.empty());
            changed=cache;CrossplayChat::Put(changed.data()+layout.slots_at+1,2);
            Check(!CrossplaySessionConfig::BindSource(changed,connections,bound)&&bound.empty());
        }
    }
    for(size_t at=0;at<wire.size();++at){
        auto altered=wire;altered[at]^=0x80;Receipt receipt;
        Check(receipt.Arm(own,ids,"Maps/ActualSelection",wire,100));Check(!receipt.Consumed(own,altered,101));
    }
    printf("PASS %u configuration consumption receipt checks; matching cache without original consumption remains pending; owner/session/cache/bytes/deadline bound.\n",checks);
}
