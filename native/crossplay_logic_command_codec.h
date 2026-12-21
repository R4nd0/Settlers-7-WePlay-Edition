#pragma once
#include "crossplay_priority_command_codec.h"
#include "crossplay_logic_command.h"

// Room relay for every original player command except task priority (its own
// codec). Same verified serializer, factory, reader and transport guards as the
// priority command; the receiver re-serializes the decoded event and accepts it
// only when the bytes are identical. Rooms of one edition only, like priority.
namespace CrossplayNativeCodec::LogicCommandDetail {
inline Detail::Profile Pin(Crossplay::Edition edition){return BuildCommandDetail::Pin(edition);}
inline bool Methods(Crossplay::Edition edition){return PriorityCommandDetail::Methods(edition);}
inline bool Source(Crossplay::Edition edition,const void* event,uint32_t source,uint32_t player){
 const auto p=Pin(edition);const auto* b=static_cast<const unsigned char*>(event);
 if(!p.event_vt || !PriorityCommandDetail::Table(edition) || !CrossplayLogicCommand::PlayerSlot(player) || source==UINT32_MAX || !Detail::Readable(b,0x1c)
  || CrossplayChat::Word(b)!=p.event_vt || CrossplayChat::Word(b+4)!=CrossplayLogicCommand::Type || CrossplayChat::Word(b+8)!=source || b[12]>1 || CrossplayChat::Word(b+20)!=player || b[24]>1)return false;
 const auto* nested=reinterpret_cast<const unsigned char*>(CrossplayChat::Word(b+16));
 return Detail::Readable(nested,0xc) && CrossplayChat::Word(nested) && CrossplayChat::Word(nested)!=PriorityCommandDetail::Table(edition) && nested[8]==player;
}
template<class WorldCheck>
inline bool EnqueueBound(Crossplay::Edition edition,uint32_t other,uint32_t player,
                         const std::vector<unsigned char>& wire,WorldCheck current_world) {
    SharedEngineMode::ErrorScope error;LoadProgressDetail::FpScope fp;
    if(!current_world() || !CrossplayLogicCommand::Inspect(wire,other,player) || !Methods(edition))return false;
    const auto p=Pin(edition);Detail::OwnedStream stream(p);if(!stream.initialized)return false;
    stream.value.bytes=const_cast<unsigned char*>(wire.data());stream.value.capacity=stream.value.length=static_cast<uint32_t>(wire.size());stream.value.external=1;
    Detail::Visitor reader{p.reader_vt,1,&stream.value,0};const char* name="WePlayEvent";
    void* decoded=p.gold?Detail::GoldRead(p.read,&reader,name):reinterpret_cast<void* (__thiscall*)(void*,const char*,uint32_t)>(p.read)(&reader,name,0);
    if(!decoded || !Detail::Readable(decoded,0x1c) || *static_cast<const uintptr_t*>(decoded)!=p.event_vt)return false;
    std::vector<unsigned char> repeated;
    bool okay=stream.value.position==wire.size() && Source(edition,decoded,other,player) && Detail::Encode(p,decoded,repeated)
        && repeated==wire && current_world();
    uintptr_t send=0;void* transport=okay?Detail::Transport(edition,send):nullptr;
    if(transport)reinterpret_cast<void (__thiscall*)(void*,const void*,uint32_t,uint32_t,uint32_t,uint32_t)>(send)(transport,decoded,0,0,0,0);else okay=false;
    reinterpret_cast<void (__thiscall*)(void*,uint32_t)>(*reinterpret_cast<const uintptr_t*>(p.event_vt))(decoded,1);return okay;
}
inline bool EnqueueRoom(Crossplay::Edition edition,const CrossplayNative::RoomLobbyAdmission& admission,
                        unsigned char source_slot,const std::vector<unsigned char>& wire) {
    CrossplayNative::RoomRoute source;
    if(!admission.Resolve(source_slot,true,source) || source.local || source.receiver!=edition)return false;
    return EnqueueBound(edition,source.receiver_cid,source.player_slot,wire,[&]{
        CrossplayNative::RoomRoute fresh;
        return admission.Resolve(source_slot,true,fresh) && fresh.receiver_cid==source.receiver_cid
            && fresh.player_slot==source.player_slot;
    });
}
inline bool EncodeRoom(Crossplay::Edition edition,const CrossplayNative::RoomRoute& own,
                       const CrossplayNative::RoomRoute& target,uint32_t sequence,const void* event,
                       std::vector<unsigned char>& frame) {
    SharedEngineMode::ErrorScope error;LoadProgressDetail::FpScope fp;frame.clear();
    std::vector<unsigned char> wire;
    return own.local && !target.local && own.receiver==edition && target.receiver==edition
        && Methods(edition) && Source(edition,event,own.receiver_cid,own.player_slot)
        && Detail::Encode(Pin(edition),event,wire)
        && CrossplayLogicCommand::Encode(target.peer,sequence,wire,own.receiver_cid,own.player_slot,frame);
}
}
