#include "crossplay_room_options.h"
#include <cstdio>
#include <cstdlib>
#include <random>

// Synthetic rows only. No original game code is executed.
using namespace CrossplayRoomOptions;
namespace {
unsigned checks=0;
void Check(bool value,const char* name){++checks;if(!value){std::printf("FAIL %s\n",name);std::exit(1);}}
struct Lobby {
    size_t size;unsigned capacity;std::vector<unsigned char> rows;
    Lobby(size_t row,unsigned seats):size(row),capacity(seats),rows(25*row,0xcd){
        for(uint32_t slot=1;slot<=seats;++slot){
            Seat(slot,3,1);
            CrossplayChat::Put(Row(slot)+ColorAt,slot+1);Row(slot)[TeamAt]=static_cast<unsigned char>(slot);
            Row(slot)[PositionAt]=static_cast<unsigned char>(slot);
        }
    }
    unsigned char* Row(uint32_t slot){return rows.data()+slot*size;}
    void Seat(uint32_t slot,uint32_t state,uint32_t kind){
        CrossplayChat::Put(Row(slot)+0x5c,slot);CrossplayChat::Put(Row(slot)+0x60,state);CrossplayChat::Put(Row(slot)+0x64,kind);
    }
    State Get(){return Read(rows.data(),size,capacity);}
};
std::vector<unsigned char> Event(uint32_t subtype,uint32_t slot,uint32_t value){
    std::vector<unsigned char> event(0x18,0xee);
    CrossplayChat::Put(event.data()+4,7u|(subtype<<16));CrossplayChat::Put(event.data()+8,9);
    event[12]=1;CrossplayChat::Put(event.data()+0x10,slot);
    if(subtype==0x32)CrossplayChat::Put(event.data()+0x14,value);else event[0x14]=static_cast<unsigned char>(value);
    return event;
}
}
int main(){
    for(const size_t row:{size_t{0x5a8},size_t{0x5c4}})for(unsigned capacity=2;capacity<=Seats;++capacity){
        Lobby host(row,capacity),guest(row,capacity);
        uint32_t teams=0;
        std::vector<unsigned char> frame;State state;
        Check(host.Get()==guest.Get() && Valid(host.Get(),capacity),"fresh lobbies agree");
        const auto untouched=guest.rows;
        Check(!Apply(guest.rows.data(),row,capacity,host.Get(),teams) && !teams && guest.rows==untouched,"nothing to do writes nothing");
        Check(Swap(host.rows.data(),row,capacity,1,2) && host.Row(1)[PositionAt]==2 && host.Row(2)[PositionAt]==1,"the holder of a position gets the old one");
        Check(Swap(host.rows.data(),row,capacity,1,2) && host.Row(1)[PositionAt]==2,"own position stays");
        Check(!Swap(host.rows.data(),row,capacity,1,static_cast<unsigned char>(capacity+1)) && !Swap(host.rows.data(),row,capacity,0,1)
            && !Swap(host.rows.data(),row,capacity,capacity+1,1),"no place or seat beyond the map");
        CrossplayChat::Put(host.Row(2)+ColorAt,7);host.Row(2)[TeamAt]=1;
        Check(Encode(host.Get(),capacity,frame) && frame.size()==StateSize && Decode(frame,capacity,state) && state==host.Get(),"the state travels");
        Check(Apply(guest.rows.data(),row,capacity,state,teams) && teams==4,"colour and position are taken over, the team is named");
        guest.Row(2)[TeamAt]=1;
        Check(guest.rows==host.rows,"no other byte of any row changed");
        Check(!Apply(guest.rows.data(),row,capacity,state,teams) && !teams,"then both agree");
        for(size_t n=0;n<frame.size();++n){auto cut=frame;cut.resize(n);State kept=state;Check(!Decode(cut,capacity,kept) && kept==state,"a cut frame changes nothing");}
        Check(!Decode(frame,capacity==Seats?capacity-1:capacity+1,state),"a state of another map size is refused");
        auto bad=host.Get();bad[0].position=bad[1].position;
        Check(!Encode(bad,capacity,frame) && !Apply(guest.rows.data(),row,capacity,bad,teams) && !teams,"no position twice");
        bad=host.Get();bad[1].team=9;Check(!Encode(bad,capacity,frame),"no such team");
        bad=host.Get();bad[0].position=None;Check(!Encode(bad,capacity,frame),"all positions or none");
        // Another set of places (another map): colours only.
        auto other=host.Get();other[0].position=9;CrossplayChat::Put(guest.Row(1)+ColorAt,40);
        const auto place=guest.Row(1)[PositionAt];
        Check(Apply(guest.rows.data(),row,capacity,other,teams) && guest.Row(1)[PositionAt]==place,"places of another map are not taken over");
        // An open seat has no team here; a CPU has one.
        host.Seat(2,1,1);Check(host.Get()[1].team==None && host.Get()[1].position!=None,"an open seat keeps its place and has no team");
        host.Seat(2,1,4);Check(host.Get()[1].team==None,"the team of a closed seat belongs to the team exchange");
        host.Seat(2,1,2);Check(host.Get()[1].team==1,"a CPU has a team");
        guest.Seat(2,1,1);guest.Row(2)[TeamAt]=3;
        Apply(guest.rows.data(),row,capacity,host.Get(),teams);Check(!teams,"no team for a seat that is still open here");
        host.Row(1)[PositionAt]=0;Check(host.Get()[0].position==None && host.Get()[1].position==None && Encode(host.Get(),capacity,frame),"unset places are left out");
        CrossplayChat::Put(host.Row(1)+ColorAt,0xffffffff);Check(host.Get()[0].color==None,"no colour");
    }
    {
        Seat wish,read;std::vector<unsigned char> frame;
        Check(!EncodeWish(wish,frame) && !ValidWish(wish),"an empty wish is not sent");
        Check(Choice(Event(0x32,2,5).data(),2,wish) && wish==(Seat{5,None,None}),"colour choice");
        Check(Choice(Event(0x1e,2,3).data(),2,read) && read==(Seat{None,3,None}),"team choice");Merge(wish,read);
        Check(Choice(Event(0x31,2,4).data(),2,read) && read==(Seat{None,None,4}),"position choice");Merge(wish,read);
        Check(wish==(Seat{5,3,4}) && EncodeWish(wish,frame) && frame.size()==WishSize && DecodeWish(frame,read) && read==wish,"wishes add up and travel");
        Check(!Choice(Event(0x32,1,5).data(),2,read) && !Choice(Event(0x2c,2,5).data(),2,read) && !Choice(Event(0x32,2,300).data(),2,read)
            && !Choice(Event(0x1e,2,0).data(),2,read) && !Choice(Event(0x31,2,25).data(),2,read),"another seat, event or value is no choice");
        Check(Open(wish,{5,1,4})==(Seat{None,3,None}) && Open(wish,wish)==Seat{},"what the host granted is done");
        for(size_t at=0;at<=frame.size();++at){auto cut=frame;cut.resize(at==frame.size()?at+1:at);Check(!DecodeWish(cut,read),"exact size only");}
        frame[WishSize-2]=9;Check(!DecodeWish(frame,read),"no such team");
        State state;Check(!Decode(frame,2,state),"a wish is no state");
    }
    // Any order of changes: a guest that saw only the last state holds the host's rows.
    std::mt19937 random(20261222);
    auto roll=[&](unsigned n){return static_cast<uint32_t>(random()%n);};
    for(unsigned round=0;round<2000;++round){
        const unsigned capacity=2+roll(7);const size_t row=roll(2)?0x5a8:0x5c4;
        Lobby host(row,capacity),guest(row,capacity);
        for(unsigned step=0;step<20;++step){
            const uint32_t slot=1+roll(capacity);
            switch(roll(4)){
            case 0:CrossplayChat::Put(host.Row(slot)+ColorAt,2+roll(8));break;
            case 1:host.Row(slot)[TeamAt]=static_cast<unsigned char>(1+roll(capacity));break;
            case 2:Check(Swap(host.rows.data(),row,capacity,slot,static_cast<unsigned char>(1+roll(capacity))),"swap");break;
            default:{
                std::vector<unsigned char> frame;State state;uint32_t teams=0;
                Check(Encode(host.Get(),capacity,frame) && Decode(frame,capacity,state),"state");
                Apply(guest.rows.data(),row,capacity,state,teams);
                for(uint32_t seat=1;seat<=capacity;++seat)if(teams&(1u<<seat))guest.Row(seat)[TeamAt]=state[seat-1].team;
                Check(guest.rows==host.rows,"guest holds the host's rows");
            }}
        }
    }
    std::printf("PASS %u room option checks: colour, team and position of every seat, wishes, swaps. Synthetic rows only.\n",checks);
}
