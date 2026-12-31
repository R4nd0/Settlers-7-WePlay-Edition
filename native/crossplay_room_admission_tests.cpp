// Exercise the complete admission protocol over loopback with modeled game
// callbacks. The compile/link against the real original backend is checked
// separately in crossplay_admission_tests.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "crossplay_admission.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <string>

namespace {
using namespace Crossplay;
using namespace CrossplayNative;
void Check(bool value,const char* reason) {
    if(!value){std::fprintf(stderr,"Room admission failed: %s\n",reason);std::exit(1);}
}
template<size_t N> std::array<unsigned char,N> ReadHex(const std::string& key) {
    char buffer[N*2+1]{};
    Check(GetEnvironmentVariableA(key.c_str(),buffer,sizeof(buffer))==N*2,"test launch field is available");
    std::array<unsigned char,N> bytes{};
    for(size_t i=0;i<N;++i) {
        char pair[]={buffer[2*i],buffer[2*i+1],0};
        bytes[i]=static_cast<unsigned char>(std::strtoul(pair,nullptr,16));
    }
    SetEnvironmentVariableA(key.c_str(),nullptr);
    return bytes;
}
struct QueuedMember {
    Participant player;
    uint32_t status=0;
};
struct Model {
    LobbySnapshot lobby;
    std::vector<QueuedMember> queued;
    bool started=false;
};
std::array<Model,RoomSnapshot::MaximumMembers> models;
std::array<Edition,RoomSnapshot::MaximumMembers> editions;
size_t next_binding=0;

void Consume(Model& model) {
    for(const auto& event:model.queued) {
        auto member=std::find_if(model.lobby.members.begin(),model.lobby.members.end(),[&](const auto& current){
            return current.player.connection==event.player.connection;
        });
        if(event.status==1) {
            Check(member==model.lobby.members.end(),"duplicate native add");
            for(const auto& other:model.lobby.members)Check(other.player.slot!=event.player.slot,"added on a seat somebody holds");
            model.lobby.members.push_back({event.player,event.status});
        } else if(event.status==6) {
            Check(member!=model.lobby.members.end() && !member->player.local,"removal of somebody who is not here");
            model.lobby.members.erase(member);
        } else {
            Check(member!=model.lobby.members.end(),"confirmation without added member");
            *member={event.player,event.status};
            if(event.player.local) {
                model.lobby.host=event.player.host;
                model.lobby.local_slot=event.player.slot;
            }
        }
    }
    model.queued.clear();
}
}

namespace CrossplayNative {
struct ParticipantEvent::Impl {
    Model* model=nullptr;
    QueuedMember constructed;
};
ParticipantEvent::ParticipantEvent():impl(new Impl){}
ParticipantEvent::~ParticipantEvent()=default;
bool ParticipantEvent::Bind(Edition edition){
    if(impl->model || next_binding>=models.size() || edition!=editions[next_binding])return false;
    impl->model=&models[next_binding++];
    return true;
}
bool ParticipantEvent::CaptureLobby(LobbySnapshot& result)const{
    if(!impl->model || impl->model->started)return false;
    result=impl->model->lobby;return true;
}
bool ParticipantEvent::CaptureStartedSession(LobbySnapshot& result)const{
    if(!impl->model || !impl->model->started)return false;
    result=impl->model->lobby;return true;
}
bool ParticipantEvent::CaptureCastleSetup(const void* castle,CrossplayCastleSetup::Value& result)const{
    if(!impl->model || !castle)return false;
    result=*static_cast<const CrossplayCastleSetup::Value*>(castle);return true;
}
bool ParticipantEvent::Construct(Change change,const Participant& member,const void*,uint32_t,bool){
    if(!impl->model || impl->constructed.status || (change!=Change::Added && change!=Change::Removed))return false;
    impl->constructed={member,change==Change::Added?1u:6u};return true;
}
bool ParticipantEvent::ConstructConfirmedSetup(const Participant& member,const CrossplayCastleSetup::Value&,uint32_t,bool){
    if(!impl->model || impl->constructed.status)return false;
    impl->constructed={member,2};return true;
}
bool ParticipantEvent::EnqueueLocal(){
    if(!impl->model || !impl->constructed.status)return false;
    impl->model->queued.push_back(impl->constructed);return true;
}
bool ParticipantEvent::Reset(){impl->constructed={};return true;}
}

void Consume(size_t count) {for(size_t i=0;i<count;++i)Consume(models[i]);}

// Roster growth: the room is open for `count` seats, the members join one after another and each one is bound
// into the lobbies of those already admitted (no duplicate native add, routes for everyone).
int Grow(std::array<Channel,RoomSnapshot::MaximumMembers>& channels,std::array<RoomLobbyAdmission,RoomSnapshot::MaximumMembers>& admissions,
        const std::array<RoomConfig,RoomSnapshot::MaximumMembers>& configs,const std::array<unsigned char,RoomSnapshot::MaximumMembers>& slots,
        size_t count,unsigned long host) {
    const CrossplayCastleSetup::Value castle{{"woodland",{{"Keep",UINT32_MAX,0}}},"Default"};
    const size_t first=std::max<size_t>(2,host);
    const auto deadline=GetTickCount64()+12000;
    std::array<bool,RoomSnapshot::MaximumMembers> begun{};
    // A CPU sits on this position of the host's map (0: none): the newcomers are placed around it. The host's lobby has
    // no open seat at first, and a guest that already shows the room needs a moment to open the position.
    char cpu_text[4]{};
    const unsigned cpu=GetEnvironmentVariableA("WEPLAY_CROSSPLAY_TEST_CPU_SEAT",cpu_text,sizeof(cpu_text))>0?cpu_text[0]-'0':0;
    std::array<unsigned,RoomSnapshot::MaximumMembers> refused{};
    std::array<std::array<unsigned,9>,RoomSnapshot::MaximumMembers> prepared{};
    auto places=slots;
    if(cpu){
        unsigned char position=2;
        for(size_t i=0;i<count;++i){
            if(i+1==host)continue;
            if(position==cpu)++position;
            places[i]=position++;
        }
    }
    const auto begin=[&](size_t i){
        if(!cpu)return admissions[i].Begin(channels[i],static_cast<unsigned char>(i+1),slots,&castle,0);
        return admissions[i].Begin(channels[i],static_cast<unsigned char>(i+1),slots,&castle,0,
            [&,i](uint32_t taken,const std::string& name)->unsigned char{
                Check(i+1==host,"only the host places a newcomer");Check(!name.empty(),"the host knows who the seat is for");
                if(refused[i]++%16<5)return 0;
                for(unsigned char position=2;position<=8;++position)
                    if(position!=cpu && !(taken&(1u<<position)))return position;
                return 0;
            },
            [&,i](unsigned char position,uint32_t){
                Check(i+1!=host && position>1 && position!=cpu && models[i].lobby.members.size()>1,"a bound guest opens the position");
                return ++prepared[i][position]>3;
            });
    };
    // Burst: every late member joins at once, so rosters grow while the earlier admission is still running.
    char burst_text[4]{};
    const bool burst=GetEnvironmentVariableA("WEPLAY_CROSSPLAY_TEST_GROW_BURST",burst_text,sizeof(burst_text))>0;
    for(size_t present=first;present<=count;++present) {
        if(present==first) {for(size_t i=0;i<first;++i)Check(channels[i].StartRoom(configs[i]),"native channel starts");}
        else if(burst) {
            for(size_t i=present-1;i<count;++i)Check(channels[i].StartRoom(configs[i]),"late members' channels start together");
            present=count;
        } else Check(channels[present-1].StartRoom(configs[present-1]),"late member's channel starts");
        bool done=false;
        while(GetTickCount64()<deadline && !done) {
            Consume(present);
            size_t bound=0;
            for(size_t i=0;i<present;++i) {
                if(!begun[i]) {
                    Check(channels[i].Poll(),"room handshake");
                    const auto* room=channels[i].GetRoom();
                    if(!room)continue;
                    Check(begin(i),"begin in local lobby");
                    begun[i]=true;
                }
                Check(admissions[i].Poll(),"admission poll while the roster grows");
                const auto* room=channels[i].GetRoom();
                if(admissions[i].GetState()==AdmissionState::RosterBound && room && room->member_count==present
                    && models[i].lobby.members.size()==present && models[i].queued.empty())++bound;
            }
            done=bound==present;
            Sleep(1);
        }
        Check(done,"every member bound into the grown roster");
        for(size_t i=0;i<present;++i) {
            for(unsigned char j=1;j<=present;++j) {
                RoomRoute route;
                Check(admissions[i].Resolve(j,false,route),"route for every member of the grown roster");
                Check(route.host==(j==host) && route.local==(j==i+1) && route.player_slot==places[j-1]
                    && admissions[i].MapSlot(j)==places[j-1],"roles and map slots after growth");
            }
            RoomRoute beyond;
            Check(!admissions[i].Resolve(static_cast<unsigned char>(present+1),false,beyond)
                && !admissions[i].MapSlot(static_cast<unsigned char>(present+1)),"no route beyond the roster");
        }
    }
    // The match runs and the guests leave one after another: the room of the others goes on.
    Check(channels[host-1].ControlRoom(RoomControl::Started),"the host's game enters the world");
    for(size_t i=0;i<count;++i)models[i].started=true;
    std::array<bool,RoomSnapshot::MaximumMembers> gone{};
    for(size_t leaver=count;leaver-- >0;) {
        if(leaver+1==host)continue;
        const auto slot=static_cast<unsigned char>(leaver+1);
        Check(channels[leaver].BroadcastRoom({slot}),"the leaver's last event");
        channels[leaver].Flush();
        // The host has written its Started before this guest goes.
        for(unsigned i=0;i<20;++i){Check(channels[host-1].Poll(),"the host's channel");Sleep(1);}
        channels[leaver].Close();gone[leaver]=true;
        for(size_t i=0;i<count;++i) {
            if(gone[i])continue;
            std::vector<unsigned char> last;RoomEvent event;bool left=false;
            while(GetTickCount64()<deadline && !left) {
                Check(channels[i].Poll(),"the others stay connected");
                while(!left && channels[i].ReceiveRoom(event)) {
                    Check(event.source_slot==slot,"only the leaver says something");
                    if(event.bytes.empty())left=true;else last=event.bytes;
                }
                Sleep(1);
            }
            Check(left && last==std::vector<unsigned char>{slot},"the departure comes after everything the leaver sent");
            auto& admission=admissions[i];
            RoomRoute route;
            Check(admission.Resolve(slot,true,route) && !admission.Departed(slot) && !admission.DepartedPosition(route.player_slot),
                "a member until the game takes it out");
            const auto position=route.player_slot;
            Check(!admission.Depart(static_cast<unsigned char>(i+1)) && !admission.Depart(static_cast<unsigned char>(host)),
                "neither the own player nor the host departs");
            Check(admission.Depart(slot) && !admission.Depart(slot) && models[i].queued.size()==1 && models[i].queued[0].status==6,
                "one original removal");
            Check(admission.Departed(slot) && admission.DepartedPosition(position) && !admission.Resolve(slot,true,route),
                "no route to the leaver, also while its row is still there");
            for(unsigned pass=0;pass<2;++pass) {
                for(unsigned char j=1;j<=count;++j)
                    if(!gone[j-1])Check(admission.Resolve(j,true,route) && route.player_slot==places[j-1],"the others keep their routes");
                Consume(models[i]);
            }
            auto rows=models[i].lobby.members;
            models[i].lobby.members.pop_back();
            Check(models[i].lobby.members.empty() || !admission.Resolve(static_cast<unsigned char>(i+1),true,route),
                "a missing row of somebody who stays is no match");
            models[i].lobby.members=std::move(rows);
        }
    }
    puts("PASS WPX2 room admission grows with every member and outlives every guest through modeled game callbacks.");
    return 0;
}

// An open room with guests that come, go, stall, talk nonsense and ask for restarts at random. The host's room must
// survive all of it, and whenever it is left alone for a moment everybody in it must agree again. The clock runs a
// hundred times faster than the real one, so the patience for a silent guest is reached.
int Churn(const std::array<RoomConfig,RoomSnapshot::MaximumMembers>& configs,const std::array<unsigned char,RoomSnapshot::MaximumMembers>& slots,
        size_t count,size_t host,unsigned seed,bool fixed_places) {
    struct Client {
        std::unique_ptr<Channel> channel;
        std::unique_ptr<RoomLobbyAdmission> admission;
        bool begun=false;
        ULONGLONG silent_until=0,back_at=0;
    };
    std::array<Client,RoomSnapshot::MaximumMembers> clients;
    std::array<LobbySnapshot,RoomSnapshot::MaximumMembers> bare;
    for(size_t i=0;i<count;++i)bare[i]=models[i].lobby;
    const CrossplayCastleSetup::Value castle{{"woodland",{{"Keep",UINT32_MAX,0}}},"Default"};
    std::mt19937 random(seed);
    const auto roll=[&](unsigned bound){return random()%bound;};
    unsigned left=0,refused=0,silent=0,repairs=0,kicked=0,agreed=0,most=0;
    const auto start=GetTickCount64();
    const auto leave=[&](size_t i,unsigned wait){
        clients[i]={};models[i].lobby=bare[i];models[i].queued.clear();
        clients[i].back_at=GetTickCount64()+wait;
    };
    const auto join=[&](size_t i){
        clients[i].channel=std::make_unique<Channel>();clients[i].admission=std::make_unique<RoomLobbyAdmission>();
        if(!clients[i].channel->StartRoom(configs[i])) {
            Check(i+1!=host,"the host opens its room");
            leave(i,20);
        }
    };
    join(host-1);
    bool quiet=false;
    ULONGLONG phase=start,settled=0;
    while(GetTickCount64()-start<9000 || !quiet) {
        const auto now=GetTickCount64();
        if(!quiet && now-phase>200+roll(700)) {quiet=true;phase=now;settled=0;}
        for(size_t i=0;i<count;++i) {
            auto& client=clients[i];
            if(!client.channel) {
                if(now>=client.back_at)join(i);
                continue;
            }
            if(client.silent_until>now && !quiet)continue;
            if(roll(3))Consume(models[i]);
            const uint64_t clock=1000000+(now-start)*100;
            bool alive=client.channel->Poll();
            if(alive && !client.begun && client.channel->GetRoom()) {
                next_binding=i;
                const RoomSeatChooser chooser=fixed_places?RoomSeatChooser{}:[&](uint32_t taken,const std::string& name)->unsigned char{
                    if(!roll(3) || name.empty())return 0;
                    for(unsigned char position=2;position<=8;++position)if(!(taken&(1u<<position)))return position;
                    return 0;
                };
                Check(client.admission->Begin(*client.channel,static_cast<unsigned char>(i+1),slots,&castle,0,chooser,
                    [&](unsigned char,uint32_t){return roll(2)!=0;}),"begin in local lobby");
                client.begun=true;
            }
            if(alive && client.begun)alive=client.admission->Poll(clock);
            if(!alive) {
                Check(i+1!=host,"the host's room survives its guests");
                ++refused;leave(i,roll(60));
                continue;
            }
            if(quiet || i+1==host || !client.begun || roll(30))continue;
            switch(roll(6)) {
                case 0: case 1: ++left;leave(i,roll(80));break;
                case 2: ++silent;client.silent_until=now+300+roll(900);break;
                case 3: {
                    std::vector<unsigned char> noise(1+roll(200));
                    for(auto& byte:noise)byte=static_cast<unsigned char>(roll(256));
                    if(roll(2))memcpy(noise.data(),"S7GJOIN",std::min<size_t>(7,noise.size()));
                    client.channel->BroadcastRoom(noise);
                    break;
                }
                case 4: if(client.admission->GetState()!=AdmissionState::Failed && client.admission->Repair())++repairs;break;
                default: {
                    auto& own=clients[host-1];
                    if(own.begun && own.channel->GetRoom()->Has(static_cast<unsigned>(i+1)) && own.admission->Blame(static_cast<unsigned char>(i+1)))++kicked;
                }
            }
        }
        if(quiet) {
            size_t bound=0,present=0;
            const auto* reference=clients[host-1].channel->GetRoom();
            for(size_t i=0;i<count;++i) {
                if(!clients[i].channel)continue;
                ++present;
                const auto* room=clients[i].channel->GetRoom();
                if(clients[i].begun && room && reference && room->serial==reference->serial
                    && clients[i].admission->GetState()==AdmissionState::RosterBound && models[i].queued.empty()
                    && models[i].lobby.members.size()==reference->Present())++bound;
            }
            const bool done=present==count && bound==count;
            if(done && !settled)settled=now;
            if(done && now-settled>30) {
                unsigned taken=0;
                for(unsigned char slot=1;slot<=count;++slot) {
                    const auto position=clients[host-1].admission->MapSlot(slot);
                    Check(position && !(taken&(1u<<position)),"every member has its own map position");
                    taken|=1u<<position;
                    for(size_t i=0;i<count;++i) {
                        RoomRoute route;
                        Check(clients[i].admission->Resolve(slot,false,route) && route.player_slot==position
                            && route.host==(slot==host) && route.local==(slot==i+1),"everybody sees the same room");
                    }
                }
                ++agreed;quiet=false;phase=now;
                if(now-start>=9000)break;
                continue;
            }
            Check(now-phase<8000,"a room left alone agrees again");
            most=std::max(most,static_cast<unsigned>(now-phase));
        }
        Sleep(1);
    }
    Check(agreed>=3,"the room settled several times");
    std::printf("PASS open room survived: %u left, %u refused, %u silent, %u repairs, %u removed; agreed %u times, slowest %u ms.\n",
        left,refused,silent,repairs,kicked,agreed,most);
    return 0;
}

int main(int argc,char** argv) {
    const bool churn=argc==5 && !std::strcmp(argv[4],"room-churn");
    Check(argc==5 && (churn || !std::strcmp(argv[4],"room") || !std::strcmp(argv[4],"room-timeout") || !std::strcmp(argv[4],"room-grow")),
        "fixture command line");
    const bool stall_readback=!std::strcmp(argv[4],"room-timeout");
    const bool grow=!std::strcmp(argv[4],"room-grow");
    const size_t count=std::strlen(argv[2]);
    const auto port=std::strtoul(argv[1],nullptr,10);
    const auto host=std::strtoul(argv[3],nullptr,10);
    Check(count>=2 && count<=models.size() && host>=1 && host<=count && port>0 && port<=65535,"room launch bounds");
    const auto session=ReadHex<16>("WEPLAY_CROSSPLAY_TEST_SESSION");
    std::array<Channel,RoomSnapshot::MaximumMembers> channels;
    std::array<RoomLobbyAdmission,RoomSnapshot::MaximumMembers> admissions;
    std::array<unsigned char,RoomSnapshot::MaximumMembers> slots{};
    std::array<RoomConfig,RoomSnapshot::MaximumMembers> configs{};
    unsigned char next_slot=2;
    for(size_t i=0;i<count;++i) {
        const auto number=std::to_string(i+1);
        auto& config=configs[i];
        config.edition=editions[i]=static_cast<Edition>(argv[2][i]-'0');
        config.port=static_cast<uint16_t>(port);
        config.slot=static_cast<unsigned char>(i+1);
        config.host_slot=static_cast<unsigned char>(host);
        config.member_count=static_cast<unsigned char>(count);
        config.generation=7;
        config.session=session;
        config.key=ReadHex<32>("WEPLAY_CROSSPLAY_ROOM_KEY_"+number);
        config.executable=ReadHex<32>("WEPLAY_CROSSPLAY_ROOM_EXE_"+number);
        config.content.fill(0x51);
        config.native_identity.fill(config.edition==Edition::Gold?0:static_cast<unsigned char>(42+i));
        config.native_identity[0]=static_cast<unsigned char>(42+i);
        const uint32_t cid=config.edition==Edition::Gold?static_cast<uint32_t>(42+i):0;
        models[i].lobby={1+i,1,true,{{{cid,1,100u+static_cast<uint32_t>(i),cid,"Member"+number,true,true},2}}};
        slots[i]=i+1==host?1:next_slot++;
        if(!grow && !churn)Check(channels[i].StartRoom(config),"native channel starts");
    }
    if(churn){
        char seed[16]{};
        GetEnvironmentVariableA("WEPLAY_CROSSPLAY_TEST_SEED",seed,sizeof(seed));
        return Churn(configs,slots,count,host,static_cast<unsigned>(std::strtoul(seed,nullptr,10)),std::strchr(seed,'f')!=nullptr);
    }
    if(grow)return Grow(channels,admissions,configs,slots,count,host);
    const auto deadline=GetTickCount64()+10000;
    while(GetTickCount64()<deadline) {
        size_t connected=0;
        for(size_t i=0;i<count;++i){
            Check(channels[i].Poll(),"room handshake");
            if(channels[i].GetRoom())++connected;
        }
        if(connected==count)break;
        Sleep(1);
    }
    const CrossplayCastleSetup::Value castle{{"woodland",{{"Keep",UINT32_MAX,0}}},"Default"};
    for(size_t i=0;i<count-1;++i)
        Check(admissions[i].Begin(channels[i],static_cast<unsigned char>(i+1),slots,&castle,0),"begin in local lobby");
    const auto after_selection=GetTickCount64()+120001;
    for(size_t i=0;i<count-1;++i){
        Check(admissions[i].Poll(after_selection),"late profile or map selection does not expire the room");
        Check(admissions[i].GetState()==AdmissionState::AwaitingPeer && models[i].queued.empty(),
            "waiting never queues unconfirmed native participants");
    }
    Check(admissions[count-1].Begin(channels[count-1],static_cast<unsigned char>(count),slots,&castle,0),
        "last member finishes selecting the profile or map");
    if(stall_readback){
        while(GetTickCount64()<deadline){
            size_t applying=0;
            for(size_t i=0;i<count;++i){
                Check(admissions[i].Poll(after_selection),"rest of the peers offer their native lobby");
                if(admissions[i].GetState()==AdmissionState::Applying)++applying;
            }
            if(applying==count)break;
            Sleep(1);
        }
        Check(admissions[0].GetState()==AdmissionState::Applying,"complete roster has started the readback deadline");
        Check(admissions[0].Poll(after_selection+120000),"readback may use the full deadline");
        Check(!admissions[0].Poll(after_selection+120001)
            && admissions[0].GetState()==AdmissionState::Failed,"stalled native readback retires the room");
        Check(channels[0].GetState()!=State::Connected,"stalled readback closes its authenticated channel");
        return 0;
    }
    unsigned ticks=0;
    while(GetTickCount64()<deadline) {
        size_t bound=0;
        for(size_t i=0;i<count;++i) {
            // Leave one client's native roster pending for several pumps.
            if(i!=count-1 || ticks>30)Consume(models[i]);
            Check(admissions[i].Poll(after_selection+ticks),"admission poll");
            if(admissions[i].GetState()==AdmissionState::RosterBound)++bound;
        }
        if(ticks<=30)Check(!bound,"cannot complete before last native readback");
        if(bound==count)break;
        ++ticks;
        Sleep(1);
    }
    for(size_t i=0;i<count;++i) {
        Check(admissions[i].GetState()==AdmissionState::RosterBound,"all readbacks acknowledged");
        unsigned known=0;
        for(unsigned char j=1;j<=count;++j) {
            RoomRoute route;
            Check(admissions[i].Resolve(j,false,route),"resolve route from original-shaped roster");
            Check(route.host==(j==host) && route.local==(j==i+1) && route.player_slot==slots[j-1],"roles and map slots");
            Check(!admissions[i].Resolve(j,true,route),"lobby not a started world");
            ++known;
        }
        Check(known==count,"every player has a route");
        CrossplaySessionConfig::RoomConnections config;
        Check(admissions[i].CaptureConfigurationRoutes(static_cast<unsigned char>(count),config),
            "capture map routing from the complete original-shaped roster");
        RoomRoute host_route;
        Check(admissions[i].Resolve(static_cast<unsigned char>(host),false,host_route)
            && config.host==host_route.receiver_cid && config.stations[0]==config.host,"configuration follows the chosen host");
        Check(!admissions[i].CaptureConfigurationRoutes(static_cast<unsigned char>(count-1),config),
            "human outside the map limit rejects the configuration");
        models[i].started=true;
        RoomRoute route;
        Check(admissions[i].Resolve(static_cast<unsigned char>(host),true,route),"separate started phase requires native readback");
        models[i].lobby.members.pop_back();
        Check(!admissions[i].Resolve(static_cast<unsigned char>(host),true,route),"departed player invalidates every world route");
    }
    puts("PASS complete WPX2 room admission protocol with modeled game callbacks.");
}
