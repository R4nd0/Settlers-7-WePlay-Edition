#pragma once
#include "crossplay_ai_preparation_source.h"
#include "crossplay_room_gold_preparation.h"
#include "crossplay_player_option_codec.h"
#include "crossplay_diag.h"

namespace CrossplayRoomTeams {
using Teams=std::array<unsigned char,CrossplaySessionConfig::Slots>;
constexpr unsigned char Offer[]={'S','7','R','T','E','A','M',1};
constexpr unsigned char Applied[]={'S','7','R','T','E','A','M',2};
constexpr unsigned char Committed[]={'S','7','R','T','E','A','M',3};
constexpr size_t Header=sizeof(Offer)+Crossplay::Digest{}.size();

// ai_seats: one bit per CPU seat, 1u<<slot (slots start at 1).
inline bool ValidAISeats(const CrossplaySessionConfig::RoomConnections& routes,uint32_t ai_seats) {
    if(ai_seats&~(((1u<<routes.capacity)-1u)<<1))return false;
    for(uint32_t slot=1;slot<=routes.capacity;++slot)
        if((ai_seats&(1u<<slot)) && routes.stations[slot-1]!=UINT32_MAX)return false;
    return true;
}
// closed_seats: one bit per closed seat, like ai_seats. The host's original lobby gives every seat it closes a team no
// player uses (hostLobby.lua, SetTeamID after the closure); in a LAN game that event reaches the guests. Without it a
// closed seat stays the ally of a player on maps with default teams (Twin Peaks, Throne of Tandria).
inline bool Valid(const CrossplaySessionConfig::RoomConnections& routes,const Teams& teams,uint32_t ai_seats=0,uint32_t closed_seats=0) {
    if(!CrossplaySessionConfig::ValidRoomConnections(routes) || !ValidAISeats(routes,ai_seats)
        || !ValidAISeats(routes,closed_seats) || (ai_seats&closed_seats))return false;
    const uint32_t unmanned=ai_seats|closed_seats;
    for(size_t i=0;i<teams.size();++i) {
        const bool occupied=routes.stations[i]!=UINT32_MAX || (i<31 && (unmanned&(1u<<(i+1))));
        if(occupied ? (!teams[i] || teams[i]>routes.capacity) : teams[i]!=0)return false;
    }
    return true;
}
inline bool Frame(const unsigned char (&kind)[8],const Crossplay::Digest& config,
                  const CrossplaySessionConfig::RoomConnections& routes,const Teams& teams,
                  std::vector<unsigned char>& output,uint32_t ai_seats=0,uint32_t closed_seats=0) {
    output.clear();
    if(!Valid(routes,teams,ai_seats,closed_seats))return false;
    output.assign(kind,kind+8);
    output.insert(output.end(),config.begin(),config.end());
    output.insert(output.end(),teams.begin(),teams.end());
    return true;
}
inline bool Decode(const unsigned char (&kind)[8],const std::vector<unsigned char>& frame,
                   const Crossplay::Digest& config,const CrossplaySessionConfig::RoomConnections& routes,Teams& teams,uint32_t ai_seats=0,uint32_t closed_seats=0) {
    teams={};
    if(frame.size()!=Header+teams.size() || memcmp(frame.data(),kind,8)
        || memcmp(frame.data()+8,config.data(),config.size()))return false;
    Teams candidate;
    std::copy(frame.begin()+Header,frame.end(),candidate.begin());
    if(!Valid(routes,candidate,ai_seats,closed_seats))return false;
    teams=candidate;
    return true;
}

inline bool Capture(Crossplay::Edition edition,const CrossplayNative::ParticipantEvent& binding,
                    const CrossplayNative::RoomLobbyAdmission& admission,const CrossplaySessionConfig::RoomConnections& routes,
                    uintptr_t session,Teams& teams,uint32_t ai_seats=0,uint32_t closed_seats=0) {
    teams={};
    CrossplaySessionConfig::RoomConnections actual;
    CrossplayNative::LobbySnapshot lobby;
    CrossplayAIPreparationSource::View view;
    unsigned stage=0;
    using CrossplayDiag::Teams;
    if(!session || !admission.CaptureConfigurationRoutes(routes.capacity,actual)
        || actual.host!=routes.host || actual.stations!=routes.stations)return Teams(5);
    if(!binding.CaptureLobby(lobby) || lobby.instance!=session)return Teams(6);
    if(!CrossplayAIPreparationSource::CaptureView(edition,routes.capacity,view,stage)
        || view.getrows!=view.rows)return Teams(7,stage);
    CrossplayRoomTeams::Teams observed{};
    for(const auto& member:lobby.members){
        const auto& player=member.player;
        if(!player.slot || player.slot>routes.capacity || routes.stations[player.slot-1]!=player.connection)return Teams(8,player.slot);
        const auto row=CrossplayAIPreparationSource::ReadRow(view,player.slot,true);
        if(row.slot!=player.slot || row.controller!=3 || row.kind!=1
            || row.profile!=(player.principal?player.principal:player.slot) || row.team>routes.capacity)
            return Teams(8,player.slot,row.controller,row.kind,row.team,row.profile==(player.principal?player.principal:player.slot));
        observed[player.slot-1]=static_cast<unsigned char>(row.team);
    }
    if(!ValidAISeats(routes,ai_seats))return Teams(9);
    for(uint32_t ai_slot=1;ai_slot<=routes.capacity;++ai_slot){
        if(!(ai_seats&(1u<<ai_slot)))continue;
        const auto cpu=CrossplayAIPreparationSource::ReadRow(view,ai_slot,true);
        if(cpu.slot!=ai_slot || cpu.controller!=1 || cpu.kind!=2 || cpu.team>routes.capacity)
            return Teams(10,ai_slot,cpu.controller,cpu.kind,cpu.team);
        observed[ai_slot-1]=static_cast<unsigned char>(cpu.team);
    }
    if(!ValidAISeats(routes,closed_seats))return Teams(9);
    for(uint32_t slot=1;slot<=routes.capacity;++slot){
        if(!(closed_seats&(1u<<slot)))continue;
        const auto seat=CrossplayAIPreparationSource::ReadRow(view,slot,true);
        if(seat.slot!=slot || seat.controller!=1 || seat.kind!=4 || seat.team>routes.capacity)
            return Teams(11,slot,seat.controller,seat.kind,seat.team);
        observed[slot-1]=static_cast<unsigned char>(seat.team);
    }
    if(!Valid(routes,observed,ai_seats,closed_seats))return Teams(12);
    if(!view.Stable() || !admission.CaptureConfigurationRoutes(routes.capacity,actual)
        || actual.host!=routes.host || actual.stations!=routes.stations)return Teams(13);
    teams=observed;
    return true;
}

inline bool Deliver(Crossplay::Edition edition,const CrossplayNative::ParticipantEvent& binding,
                    const CrossplayNative::RoomLobbyAdmission& admission,const CrossplaySessionConfig::RoomConnections& routes,
                    uintptr_t session,const Teams& expected,uint32_t ai_seats=0,uint32_t closed_seats=0) {
    namespace Option=CrossplayNativeCodec::PlayerOptionDetail;
    Option::Spec spec{};
    Teams actual;
    if(!Valid(routes,expected,ai_seats,closed_seats) || !Capture(edition,binding,admission,routes,session,actual,ai_seats,closed_seats)
        || !Option::Layout(edition,CrossplayPlayerOption::Team,spec))return false;
    for(size_t i=0;i<expected.size();++i){
        if(expected[i]==actual[i])continue;
        std::vector<unsigned char> wire(18);
        CrossplayChat::Put(wire.data(),spec.klass);
        CrossplayChat::Put(wire.data()+4,spec.type);
        CrossplayChat::Put(wire.data()+8,routes.host);
        wire[12]=1;
        CrossplayChat::Put(wire.data()+13,static_cast<uint32_t>(i+1));
        wire[17]=expected[i];
        if(!Option::DeliverBound(edition,spec,wire,[&]{
            Teams current;
            return Capture(edition,binding,admission,routes,session,current,ai_seats,closed_seats);
        }))return false;
    }
    return true;
}
}
