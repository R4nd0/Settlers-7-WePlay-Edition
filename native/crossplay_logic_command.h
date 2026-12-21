#pragma once
#include "crossplay_chat.h"

// Any original player command (CLogicStateEvent) other than the task-priority
// command, which keeps its own frame. Rooms forwarded only priority commands
// before rc4.18-dev.21: a building, road or demolition ran on the sender alone
// and the worlds split (dev.20 field desync, BuildingsCount 17 against 16).
// The nested command stays opaque and bit-exact; the receiver accepts it only
// when its original reader rebuilds the identical bytes.
namespace CrossplayLogicCommand {
inline constexpr uint32_t Class=0xdda00d09,Type=7u|(11u<<16),PriorityClass=0x18904619;
// Outer header (class, type, source, flag) 13 bytes, nested class/type/player
// 9 bytes, outer trailer (player, flag) 5 bytes.
inline constexpr size_t Header=48,MinimumWire=13+9+5,MaximumWire=16384;
inline constexpr unsigned char Magic[8]={'S','7','L','O','G','C',0,1};
inline bool PlayerSlot(uint32_t player){return player>=1 && player<=8;}
inline bool Bounded(size_t frame){return frame>=Header+MinimumWire && frame<=Header+MaximumWire;}
inline bool Inspect(const std::vector<unsigned char>& wire,uint32_t source,uint32_t player){
    if(source==UINT32_MAX || !PlayerSlot(player) || wire.size()<MinimumWire || wire.size()>MaximumWire)return false;
    const auto* p=wire.data();const auto size=wire.size();const auto nested=CrossplayChat::Word(p+13);
    return CrossplayChat::Word(p)==Class && CrossplayChat::Word(p+4)==Type && CrossplayChat::Word(p+8)==source && p[12]<=1
        && nested && nested!=UINT32_MAX && nested!=PriorityClass && p[21]==player
        && CrossplayChat::Word(p+size-5)==player && p[size-1]<=1;
}
inline bool Encode(const Crossplay::Peer& peer,uint32_t sequence,const std::vector<unsigned char>& wire,uint32_t source,uint32_t player,std::vector<unsigned char>& output){
    output.clear();if(!sequence || !Inspect(wire,source,player))return false;
    std::vector<unsigned char> frame(Header,0);memcpy(frame.data(),Magic,8);memcpy(frame.data()+8,peer.local_id.data(),16);memcpy(frame.data()+24,peer.remote_id.data(),16);
    CrossplayChat::Put(frame.data()+40,sequence);CrossplayChat::Put(frame.data()+44,static_cast<uint32_t>(wire.size()));
    frame.insert(frame.end(),wire.begin(),wire.end());output=std::move(frame);return true;
}
inline bool Decode(const Crossplay::Peer& peer,uint32_t previous,const std::vector<unsigned char>& frame,uint32_t source,uint32_t local_source,uint32_t player,std::vector<unsigned char>& output){
    output.clear();
    if(previous==UINT32_MAX || local_source==UINT32_MAX || !Bounded(frame.size()) || memcmp(frame.data(),Magic,8)
        || memcmp(frame.data()+8,peer.remote_id.data(),16) || memcmp(frame.data()+24,peer.local_id.data(),16)
        || CrossplayChat::Word(frame.data()+40)!=previous+1 || CrossplayChat::Word(frame.data()+44)!=frame.size()-Header)return false;
    std::vector<unsigned char> wire(frame.begin()+Header,frame.end());if(!Inspect(wire,source,player))return false;
    CrossplayChat::Put(wire.data()+8,local_source);if(!Inspect(wire,local_source,player))return false;output=std::move(wire);return true;
}
}
