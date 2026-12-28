#pragma once
#include "crossplay_chat.h"

// The original CLastKnownTurnInfoOnPlayerLeaveEvent: "of the player on this map position I know the turns up to this
// one". Every remaining game sends it to every other when a player is gone; once all name the same turn, each game
// takes the player out at that turn (docs/AI-NATIVE-REFERENCE.md, section 13).
namespace CrossplayLeaveTurn {
constexpr uint32_t Class=0x073a06f9,Type=7u|(16u<<16),MaxSequence=64,MaxPosition=24;
constexpr size_t WireSize=21,Header=48,FrameSize=Header+WireSize;
inline constexpr unsigned char Magic[8]={'S','7','L','T','U','R',0,1};
// Map positions are the same in all games of a room; only the source connection is local to one game.
inline uint32_t Leaver(const std::vector<unsigned char>& wire) {
    return wire.size()==WireSize?CrossplayChat::Word(wire.data()+13):0;
}
inline bool Inspect(const std::vector<unsigned char>& wire,uint32_t source) {
    return source!=UINT32_MAX && wire.size()==WireSize && CrossplayChat::Word(wire.data())==Class
        && CrossplayChat::Word(wire.data()+4)==Type && CrossplayChat::Word(wire.data()+8)==source
        && wire[12]<=1 && Leaver(wire)>=1 && Leaver(wire)<=MaxPosition;
}
inline bool Encode(const Crossplay::Peer& peer,uint32_t sequence,const std::vector<unsigned char>& wire,
                   uint32_t source,std::vector<unsigned char>& frame) {
    frame.clear();if(!sequence || sequence>MaxSequence || !Inspect(wire,source))return false;
    frame.assign(FrameSize,0);memcpy(frame.data(),Magic,8);
    memcpy(frame.data()+8,peer.local_id.data(),16);memcpy(frame.data()+24,peer.remote_id.data(),16);
    CrossplayChat::Put(frame.data()+40,sequence);CrossplayChat::Put(frame.data()+44,WireSize);
    memcpy(frame.data()+Header,wire.data(),wire.size());return true;
}
inline bool Decode(const Crossplay::Peer& peer,uint32_t previous,const std::vector<unsigned char>& frame,
                   uint32_t source,uint32_t local_source,std::vector<unsigned char>& wire) {
    wire.clear();
    if(previous>=MaxSequence || local_source==UINT32_MAX || frame.size()!=FrameSize || memcmp(frame.data(),Magic,8)
        || memcmp(frame.data()+8,peer.remote_id.data(),16) || memcmp(frame.data()+24,peer.local_id.data(),16)
        || CrossplayChat::Word(frame.data()+40)!=previous+1 || CrossplayChat::Word(frame.data()+44)!=WireSize)return false;
    std::vector<unsigned char> candidate(frame.begin()+Header,frame.end());
    if(!Inspect(candidate,source))return false;
    CrossplayChat::Put(candidate.data()+8,local_source);
    wire=std::move(candidate);return true;
}
}
