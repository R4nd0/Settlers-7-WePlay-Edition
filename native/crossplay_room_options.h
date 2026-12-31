#pragma once
#include "crossplay_chat.h"
#include "crossplay_seats.h"
#include <algorithm>
#include <array>
#include <stdint.h>
#include <string.h>
#include <vector>

// Colour, team and start position of the seats of an open room. In a LAN game a guest sends its choice to the host, the
// host's original handler applies it (a taken colour is refused, a taken position is swapped) and tells everybody. In a
// room the host's native lobby is the only truth as well: it sends all seats whenever one of them changed, a guest
// shows what it received, and a guest's own choice goes to the host as a wish.
// The rows are the original preparation rows; these three fields have the same place in all editions.
namespace CrossplayRoomOptions {
constexpr unsigned Seats=CrossplaySeats::Maximum;
constexpr uint32_t ColorAt=0x2c,PositionAt=0x58,TeamAt=0x68;
constexpr unsigned char None=0xff;
enum class Kind:unsigned char {Color=1,Team=2,Position=3};
struct Seat {unsigned char color=None,team=None,position=None;};
using State=std::array<Seat,Seats>;
inline bool operator==(const Seat& a,const Seat& b){return a.color==b.color && a.team==b.team && a.position==b.position;}
inline bool operator!=(const Seat& a,const Seat& b){return !(a==b);}

constexpr unsigned char StateMagic[]={'S','7','R','O','P','T','N',1};
constexpr unsigned char WishMagic[]={'S','7','R','O','P','T','N',2};
constexpr size_t StateSize=sizeof(StateMagic)+1+Seats*3,WishSize=sizeof(WishMagic)+3;

// Positions are sent for the whole map or not at all, each once.
inline bool Positions(const State& state,unsigned capacity) {
    for(unsigned a=0;a<capacity;++a) {
        if(!state[a].position || state[a].position>=25)return false;
        for(unsigned b=0;b<a;++b)if(state[a].position==state[b].position)return false;
    }
    return capacity!=0;
}
inline bool Valid(const State& state,unsigned capacity) {
    if(capacity<2 || capacity>Seats)return false;
    bool none=true;
    for(unsigned i=0;i<Seats;++i) {
        if(i>=capacity && state[i]!=Seat{})return false;
        if(state[i].team!=None && (!state[i].team || state[i].team>Seats))return false;
        none&=state[i].position==None;
    }
    return none || Positions(state,capacity);
}
inline bool Encode(const State& state,unsigned capacity,std::vector<unsigned char>& frame) {
    frame.clear();
    if(!Valid(state,capacity))return false;
    frame.assign(StateMagic,StateMagic+sizeof(StateMagic));
    frame.push_back(static_cast<unsigned char>(capacity));
    for(const auto& seat:state){frame.push_back(seat.color);frame.push_back(seat.team);frame.push_back(seat.position);}
    return true;
}
inline bool Decode(const std::vector<unsigned char>& frame,unsigned capacity,State& state) {
    if(frame.size()!=StateSize || memcmp(frame.data(),StateMagic,sizeof(StateMagic)) || frame[sizeof(StateMagic)]!=capacity)return false;
    State read;
    const auto* at=frame.data()+sizeof(StateMagic)+1;
    for(auto& seat:read){seat={at[0],at[1],at[2]};at+=3;}
    if(!Valid(read,capacity))return false;
    state=read;return true;
}
// A guest's wish for its own seat: only what it changed, the rest is None. The seat is the sender's, not a value.
inline bool ValidWish(const Seat& wish) {
    return wish!=Seat{} && (wish.team==None || (wish.team && wish.team<=Seats))
        && (wish.position==None || (wish.position && wish.position<25));
}
inline bool EncodeWish(const Seat& wish,std::vector<unsigned char>& frame) {
    frame.clear();
    if(!ValidWish(wish))return false;
    frame.assign(WishMagic,WishMagic+sizeof(WishMagic));
    frame.push_back(wish.color);frame.push_back(wish.team);frame.push_back(wish.position);
    return true;
}
inline bool DecodeWish(const std::vector<unsigned char>& frame,Seat& wish) {
    if(frame.size()!=WishSize || memcmp(frame.data(),WishMagic,sizeof(WishMagic)))return false;
    const auto* at=frame.data()+sizeof(WishMagic);
    const Seat read{at[0],at[1],at[2]};
    if(!ValidWish(read))return false;
    wish=read;return true;
}
inline void Merge(Seat& wish,const Seat& later) {
    if(later.color!=None)wish.color=later.color;
    if(later.team!=None)wish.team=later.team;
    if(later.position!=None)wish.position=later.position;
}
// What is left of a wish once the seat looks like this.
inline Seat Open(Seat wish,const Seat& seat) {
    if(wish.color==seat.color)wish.color=None;
    if(wish.team==seat.team)wish.team=None;
    if(wish.position==seat.position)wish.position=None;
    return wish;
}

// The choice in an original option event a lobby script hands to the transport: type, own connection, asynchronous
// flag, seat and value, at the same place in all editions.
inline bool Choice(const unsigned char* event,uint32_t slot,Seat& wish) {
    wish={};
    const uint32_t type=CrossplayChat::Word(event+4),value=CrossplayChat::Word(event+0x14);
    if(event[12]!=1 || CrossplayChat::Word(event+0x10)!=slot)return false;
    if(type==(7u|(0x32u<<16)) && value<None)wish.color=static_cast<unsigned char>(value);
    else if(type==(7u|(0x1eu<<16)))wish.team=event[0x14];
    else if(type==(7u|(0x31u<<16)))wish.position=event[0x14];
    else return false;
    return ValidWish(wish);
}
inline bool IsChoice(uint32_t type) {
    return type==(7u|(0x32u<<16)) || type==(7u|(0x1eu<<16)) || type==(7u|(0x31u<<16));
}

// slot starts at 1, as in the rows. A human or a CPU holds the seat.
inline bool Taken(const unsigned char* row,uint32_t slot) {
    const uint32_t state=CrossplayChat::Word(row+0x60),kind=CrossplayChat::Word(row+0x64);
    return CrossplayChat::Word(row+0x5c)==slot && ((state==3 && kind==1) || (state==1 && kind==2));
}
inline State Read(const unsigned char* rows,size_t row_size,unsigned capacity) {
    State state;
    for(uint32_t slot=1;slot<=capacity && slot<=Seats;++slot) {
        const auto* row=rows+slot*row_size;
        auto& seat=state[slot-1];
        const uint32_t color=CrossplayChat::Word(row+ColorAt);
        if(color<None)seat.color=static_cast<unsigned char>(color);
        // The team of a closed seat belongs to the team exchange (crossplay_room_teams.h).
        if(Taken(row,slot) && row[TeamAt] && row[TeamAt]<=Seats)seat.team=row[TeamAt];
        seat.position=row[PositionAt];
    }
    if(!Positions(state,capacity))for(auto& seat:state)seat.position=None;
    return state;
}
// Host: the original position handler. Who holds the wanted position gets the seat's old one.
inline bool Swap(unsigned char* rows,size_t row_size,unsigned capacity,uint32_t slot,unsigned char position) {
    if(!slot || slot>capacity || capacity>Seats || !Positions(Read(rows,row_size,capacity),capacity))return false;
    for(uint32_t other=1;other<=capacity;++other) {
        if(rows[other*row_size+PositionAt]!=position)continue;
        std::swap(rows[other*row_size+PositionAt],rows[slot*row_size+PositionAt]);
        return true;
    }
    return false;  // No such place on this map.
}
// Guest: take over the host's colours and positions. A team goes through the original event, which also updates the
// alliances: `teams` names those seats. Returns whether a row changed.
inline bool Apply(unsigned char* rows,size_t row_size,unsigned capacity,const State& wanted,uint32_t& teams) {
    teams=0;
    if(!Valid(wanted,capacity))return false;
    const State now=Read(rows,row_size,capacity);
    bool changed=false;
    std::array<bool,25> mine{},theirs{};
    for(unsigned i=0;i<capacity;++i) {
        if(now[i].position!=None)mine[now[i].position]=true;
        if(wanted[i].position!=None)theirs[wanted[i].position]=true;
    }
    // Both games have the same map, so the places are the same and only their owners differ.
    const bool places=wanted[0].position!=None && now[0].position!=None && mine==theirs;
    for(uint32_t slot=1;slot<=capacity;++slot) {
        auto* row=rows+slot*row_size;
        const auto& seat=wanted[slot-1];
        if(seat.color!=None && seat.color!=now[slot-1].color){CrossplayChat::Put(row+ColorAt,seat.color);changed=true;}
        if(places && seat.position!=now[slot-1].position){row[PositionAt]=seat.position;changed=true;}
        if(seat.team!=None && Taken(row,slot) && row[TeamAt]!=seat.team)teams|=1u<<slot;
    }
    return changed;
}
}
