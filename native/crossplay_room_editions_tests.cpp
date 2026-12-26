#include "crossplay_room_editions.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
namespace {
unsigned checks=0;
void Check(bool value,const char* what){++checks;if(!value){std::printf("FAIL room editions: %s\n",what);std::exit(1);}}
// '1' Gold, '2' Ubisoft History, '3' Steam History, '.' a seat nobody holds.
Crossplay::RoomSnapshot Room(const char* editions,unsigned host){
    Crossplay::RoomSnapshot room;
    room.member_count=static_cast<unsigned char>(std::strlen(editions));
    room.host_slot=static_cast<unsigned char>(host);room.local_slot=1;
    for(unsigned i=0;i<room.member_count;++i)
        if(editions[i]!='.')room.members[i].edition=static_cast<Crossplay::Edition>(editions[i]-'0');
    return room;
}
}
int main(){
    using CrossplayRoomEditions::Supported;
    Check(Supported(Room("11",1)),"Gold host, Gold guest");
    // Every room of two to four people, every host: all three editions in every place.
    for(unsigned count=2;count<=4;++count){
        unsigned rooms=1;
        for(unsigned i=0;i<count;++i)rooms*=3;
        for(unsigned number=0;number<rooms;++number){
            char editions[5]{};
            for(unsigned i=0,rest=number;i<count;++i,rest/=3)editions[i]=static_cast<char>('1'+rest%3);
            for(unsigned host=1;host<=count;++host)Check(Supported(Room(editions,host)),editions);
        }
    }
    Check(Supported(Room("1.1",1)),"a Gold guest left, another one stays");
    Check(Supported(Room("1..2",1)),"free seats between");
    Check(!Supported(Room(".1",1)),"the host is gone");
    Check(!Supported(Room("11",0)) && !Supported(Room("11",3)),"no such host");
    Check(!Supported(Room("14",1)) && !Supported(Room("41",1)),"unknown edition");
    std::printf("PASS room editions, %u checks\n",checks);
}
