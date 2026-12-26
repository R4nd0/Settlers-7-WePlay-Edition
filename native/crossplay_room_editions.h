#pragma once
#include "crossplay_channel.h"

// Which rooms the lobby step (Ready, teams, NEO choice, START) serves. Every edition may host and every edition may join,
// also a Gold guest of a Gold host: each game speaks its own edition's rows and events, the room carries one wire form
// for all of them. Until rc4.20 a Gold host with a Gold guest was left out here, and the lobby step then waited for ever
// without a word: the guest's page never got its seats.
namespace CrossplayRoomEditions {
inline bool Known(Crossplay::Edition edition) {
    return edition==Crossplay::Edition::Gold || edition==Crossplay::Edition::UbisoftHistory
        || edition==Crossplay::Edition::SteamHistory;
}
inline bool Supported(const Crossplay::RoomSnapshot& room) {
    if(!room.Has(room.host_slot))return false;
    for(unsigned slot=1;slot<=room.member_count;++slot)
        if(room.Has(slot) && !Known(room.members[slot-1].edition))return false;
    return true;
}
}
