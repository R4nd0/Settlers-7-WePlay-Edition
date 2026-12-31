#pragma once
#include "crossplay_ai_preparation_source.h"
#include "crossplay_saved_session_config.h"
#include "crossplay_saved_players.h"
#include "crossplay_seats.h"

// Original saved preparation rows, bound by the caller to its retained source.
// Fresh chooser/catalog permissions are deliberately not reused for a load.
namespace CrossplaySavedAI {
// A person sat here and left the running match, and the game itself put an AI on the seat. The row then depends on the
// host whose file it is (both read from saves of real rooms, 2026-12-28):
// taken (Steam): the controller of a person (3) and the account of the one who left in place of an AI profile;
// unnamed (Gold): the controller of an AI (1), but no player number.
struct Row {uint32_t slot=0,profile=0,difficulty=0,peaceful=0;bool taken=false,unnamed=false;};
inline bool Same(const Row& a,const Row& b){
    return a.slot==b.slot && a.profile==b.profile && a.difficulty==b.difficulty && a.peaceful==b.peaceful && a.taken==b.taken && a.unnamed==b.unnamed;
}
using Rows=std::array<Row,CrossplaySessionConfig::Slots>;  // indexed by seat-1
inline bool Valid(const Row& row){return row.slot>=1 && row.slot<=CrossplaySessionConfig::Slots && row.profile>=1 && !(row.taken && row.unnamed) && (row.taken?row.profile!=UINT32_MAX:row.profile<=255) && row.difficulty<=2 && row.peaceful<=1;}
// AI authority comes from the retained file's actual saved players. A newly
// created lobby has closed slots and unrelated default preparation profiles.
// seats: the room's seat bits (bit n = seat n). A CPU may sit in any seat that
// is not human; a seat closed in the lobby or by the original Start keeps its
// own index with the neutral kind; all other rows stay unassigned neutrals.
// The table ends with one row of kind 8 per seat of the map: 21 to 24 for four seats, 17 to 24 for eight.
inline bool FromArchive(const CrossplaySavedPlayers::Snapshot& source,unsigned& mask,Rows& rows,
                        unsigned human_mask=6,unsigned seats=0x1e){
    mask=0;rows={};if(!source.bytes)return false;unsigned observed=0;Rows result{};
    if(!human_mask || (human_mask&~0x1feu) || (human_mask&~seats) || (seats&~0x1feu))return false;
    for(unsigned slot=0;slot<25;++slot){
        const auto& value=source.rows[slot];
        const bool seat=slot<32 && (seats&(1u<<slot));
        if(human_mask&(1u<<slot)){if(value.kind!=1 || value.controller!=3 || value.index!=slot)return false;continue;}
        if(value.kind==2){
            Row row{slot,value.profile,value.difficulty,value.peaceful,value.controller==3,value.controller==1 && value.index==UINT32_MAX};
            if(!seat || !Valid(row) || (value.controller!=1 && !row.taken) || (value.index!=slot && !row.unnamed))return false;
            result[slot-1]=row;observed|=1u<<slot;
        }else if(seat && value.kind==4 && value.controller==1 && value.index==slot){
            continue;
        }else if((value.kind!=4 && !(slot>=25-CrossplaySeats::Maximum && value.kind==8)) || value.controller || value.index!=UINT32_MAX)return false;
    }
    mask=observed;rows=result;return true;
}
// Preparation-only diagnostic view; never used as saved-file AI authority.
inline bool Describe(const std::vector<unsigned char>& wire,CrossplaySessionConfig::Connections ids,
                     const std::string& map,const std::string& token,
                     const CrossplayAIPreparationSource::Snapshot& source,unsigned& mask,Rows& rows){
    mask=0;rows={};CrossplaySessionConfig::Layout layout;
    if(!source.same || !CrossplaySavedSessionConfig::Inspect(wire,ids,map,token,layout))return false;
    for(unsigned slot=3;slot<=4;++slot){
        const auto at=layout.slots_at+(slot-1)*CrossplaySessionConfig::SlotBytes;
        if(wire[at+10]!=4 && wire[at+10]!=2)continue;
        const auto& getter=source.getter[slot];const auto& writer=source.writer[slot];
        Row row{getter.slot,getter.profile,getter.difficulty,getter.peaceful};
        if(!Valid(row) || row.slot!=slot || getter.controller!=1 || getter.kind!=2
            || writer.slot!=getter.slot || writer.profile!=getter.profile || writer.difficulty!=getter.difficulty
            || writer.peaceful!=getter.peaceful || writer.controller!=1 || writer.kind!=2)return false;
        rows[slot-1]=row;mask|=1u<<slot;
    }
    return true;
}
inline bool Playing(const unsigned char* player,size_t size,const Row& row){
    return player && size==0x5c4 && Valid(row) && CrossplayChat::Word(player+0x18)==row.profile
        && CrossplayChat::Word(player+0x5c)==(row.unnamed?UINT32_MAX:row.slot) && CrossplayChat::Word(player+0x60)==(row.taken?3u:1u)
        && CrossplayChat::Word(player+0x64)==2 && CrossplayChat::Word(player+0x6c)==row.difficulty && player[0x70]==row.peaceful;
}
}
