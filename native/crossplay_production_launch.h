#pragma once
#include "crossplay_channel.h"
#include "crossplay_session_config.h"
#include <string>
#include <cwchar>

// Launcher input is configuration, never native session/start authority.
// Keep this parser independent of the native initialization and hook code.
namespace CrossplayProduction {
struct LaunchInput {
    std::wstring activation,role,peer,port,session,key,identity,content,name,profile,gold_auth_port,gold_config_port;
};
struct RoomLaunchInput {
    std::wstring activation,slot,host_slot,generation,map_slots,map,capacity;
    LaunchInput common;
};
struct RoomLaunch {
    Crossplay::RoomConfig channel;
    std::array<unsigned char,Crossplay::RoomSnapshot::MaximumMembers> map_slots{};
    std::string map;
    unsigned char capacity=0;
};
struct Launch {
    bool mixed=false,host=false;
    Crossplay::Config channel{};
    std::string name;
    std::wstring profile;
    uint16_t gold_auth_port=0,gold_config_port=0;
    RoomLaunch room;
    bool IsRoom() const {return room.channel.member_count!=0;}
};
inline bool Nonzero(const unsigned char* bytes,size_t size){
    unsigned value=0;for(size_t i=0;i<size;++i)value|=bytes[i];return value!=0;
}
template<size_t N> inline bool Hex(const std::wstring& text,std::array<unsigned char,N>& output){
    output={};if(text.size()!=2*N)return false;
    for(size_t i=0;i<N;++i){
        unsigned value=0;
        for(size_t j=0;j<2;++j){
            const wchar_t c=text[2*i+j];
            if(!((c>=L'0' && c<=L'9') || (c>=L'a' && c<=L'f'))){output={};return false;}
            value=value*16+static_cast<unsigned>(c<=L'9'?c-L'0':c-L'a'+10);
        }
        output[i]=static_cast<unsigned char>(value);
    }
    return Nonzero(output.data(),N);
}
inline bool Port(const std::wstring& text,uint16_t& output){
    output=0;if(text.empty() || text.size()>5 || text[0]==L'0')return false;
    uint32_t value=0;
    for(wchar_t c:text){if(c<L'0' || c>L'9')return false;value=value*10+static_cast<uint32_t>(c-L'0');}
    if(!value || value>65535)return false;output=static_cast<uint16_t>(value);return true;
}
inline bool AbsoluteProfile(const std::wstring& text){
    if(text.size()<4 || text.size()>=260 || text[1]!=L':' || text[2]!=L'\\'
        || !((text[0]>=L'A' && text[0]<=L'Z') || (text[0]>=L'a' && text[0]<=L'z')))return false;
    size_t begin=3;
    for(size_t i=0;i<=text.size();++i){
        if(i<text.size() && (text[i]<32 || text[i]==L'/' || (i!=1 && text[i]==L':')
            || text[i]==L'*' || text[i]==L'?' || text[i]==L'"' || text[i]==L'<' || text[i]==L'>' || text[i]==L'|'))return false;
        if(i<3 || (i<text.size() && text[i]!=L'\\'))continue;
        if(i==begin || (i-begin==1 && text[begin]==L'.') || (i-begin==2 && text[begin]==L'.' && text[begin+1]==L'.')
            || text[i-1]==L'.' || text[i-1]==L' ')return false;
        begin=i+1;
    }
    return true;
}
inline bool Identity(Crossplay::Edition edition,const Crossplay::Id& value){
    if(!Nonzero(value.data(),value.size()))return false;
    if(edition!=Crossplay::Edition::Gold)return edition==Crossplay::Edition::UbisoftHistory || edition==Crossplay::Edition::SteamHistory;
    uint32_t principal=0;for(unsigned i=0;i<4;++i)principal|=uint32_t(value[i])<<(8*i);
    if(!principal || principal>INT32_MAX)return false;
    for(size_t i=4;i<value.size();++i)if(value[i])return false;
    return true;
}
inline bool SharedLaunchFields(const LaunchInput& input,Crossplay::Edition edition,const Crossplay::Digest& executable,
        const std::wstring& actual_profile,Launch& next){
    if(!Nonzero(executable.data(),executable.size()))return false;
    auto& config=next.channel;
    config.edition=edition;config.executable=executable;
    if(edition==Crossplay::Edition::Gold){
        if(!Port(input.gold_auth_port,next.gold_auth_port) || !Port(input.gold_config_port,next.gold_config_port)
            || next.gold_auth_port<1024 || next.gold_config_port<1024)return false;
    }else if(!input.gold_auth_port.empty() || !input.gold_config_port.empty())return false;
    if(!Port(input.port,config.port) || !Hex(input.session,config.session) || !Hex(input.key,config.key)
        || !Hex(input.identity,config.native_identity) || !Identity(edition,config.native_identity) || !Hex(input.content,config.content)
        || input.name.empty() || input.name.size()>64 || !AbsoluteProfile(input.profile)
        || !AbsoluteProfile(actual_profile) || _wcsicmp(input.profile.c_str(),actual_profile.c_str()))return false;
    for(wchar_t c:input.name){if(c<32 || c>126)return false;next.name.push_back(static_cast<char>(c));}
    next.profile=actual_profile;return true;
}
inline bool Parse(const LaunchInput& input,Crossplay::Edition edition,const Crossplay::Digest& executable,
                  const std::wstring& actual_profile,Launch& output){
    output={};if(input.activation.empty())return true;
    if(input.activation!=L"1" || (input.role!=L"host" && input.role!=L"guest"))return false;
    Launch next;next.mixed=true;next.host=input.role==L"host";
    if(input.peer!=L"1" && input.peer!=L"2" && input.peer!=L"3")return false;
    const auto peer=static_cast<Crossplay::Edition>(input.peer[0]-L'0');
    if(next.host?(edition!=Crossplay::Edition::Gold || peer==Crossplay::Edition::Gold)
        :(peer!=Crossplay::Edition::Gold || (edition!=Crossplay::Edition::UbisoftHistory && edition!=Crossplay::Edition::SteamHistory)))return false;
    next.channel.expected_peer=peer;
    next.channel.slot=next.host?1:2;
    if(!SharedLaunchFields(input,edition,executable,actual_profile,next))return false;
    output=std::move(next);return true;
}
inline bool ParseRoom(const RoomLaunchInput& input,Crossplay::Edition edition,const Crossplay::Digest& executable,
        const std::wstring& profile,Launch& output) {
    output={};
    if(input.activation!=L"1" || !input.common.activation.empty() || !input.common.role.empty() || !input.common.peer.empty()
        || input.slot.size()!=1 || input.host_slot.size()!=1 || input.generation.empty()
        || input.generation.size()>10 || input.generation[0]==L'0' || input.map_slots.size()<2
        || input.capacity.size()!=1 || input.capacity[0]<L'2' || input.capacity[0]>L'8'
        || input.map_slots.size()>Crossplay::RoomSnapshot::MaximumMembers)return false;
    const auto count=input.map_slots.size();
    if(input.slot[0]<L'1' || input.slot[0]>=L'1'+count
        || input.host_slot[0]<L'1' || input.host_slot[0]>=L'1'+count)return false;
    uint64_t generation=0;
    for(const auto digit:input.generation){
        if(digit<L'0' || digit>L'9')return false;
        generation=generation*10+static_cast<unsigned>(digit-L'0');
    }
    if(generation>UINT32_MAX)return false;
    Launch next;
    next.mixed=true;
    next.host=input.slot==input.host_slot;
    if(!SharedLaunchFields(input.common,edition,executable,profile,next))return false;
    auto& room=next.room;
    room.capacity=static_cast<unsigned char>(input.capacity[0]-L'0');
    if(count>room.capacity)return false;
    unsigned occupied=0;
    for(size_t i=0;i<count;++i){
        const auto digit=input.map_slots[i];
        if(digit<L'1' || digit>input.capacity[0])return false;
        const auto slot=static_cast<unsigned char>(digit-L'0');
        if(occupied&(1u<<slot))return false;
        occupied|=1u<<slot;
        room.map_slots[i]=slot;
    }
    if(input.map.size()>CrossplaySessionConfig::MaximumPath)return false;
    for(const auto ch:input.map){
        if(ch<32 || ch>126)return false;
        room.map.push_back(static_cast<char>(ch));
    }
    if(!CrossplaySessionConfig::RelativeMap(room.map))return false;
    const auto& base=next.channel;
    room.channel={base.port,edition,static_cast<unsigned char>(input.slot[0]-L'0'),
        static_cast<unsigned char>(input.host_slot[0]-L'0'),static_cast<unsigned char>(count),static_cast<uint32_t>(generation),
        base.session,base.native_identity,base.key,base.executable,base.content};
    output=std::move(next);
    return true;
}
// Late binding: the launcher hands the same room fields over as text (one
// KEY=value line per field) instead of the process environment. The keys,
// limits and validation are those of the environment handoff; only the Gold
// ports are optional, and exactly for the Gold edition.
inline bool ParseRoomHandoffText(const std::string& text,Crossplay::Edition edition,const Crossplay::Digest& executable,
        const std::wstring& actual_profile,Launch& output){
    output={};
    if(text.empty() || text.size()>4096)return false;
    RoomLaunchInput input;input.activation=L"1";
    auto& common=input.common;
    struct Field {const char* key;size_t maximum;std::wstring* target;bool gold_only;bool seen;};
    Field fields[]={
        {"SLOT",1,&input.slot,false,false},{"HOST_SLOT",1,&input.host_slot,false,false},
        {"GENERATION",10,&input.generation,false,false},
        {"MAP_SLOTS",Crossplay::RoomSnapshot::MaximumMembers,&input.map_slots,false,false},
        {"MAP",CrossplaySessionConfig::MaximumPath,&input.map,false,false},{"CAPACITY",1,&input.capacity,false,false},
        {"PORT",5,&common.port,false,false},{"SESSION",32,&common.session,false,false},{"KEY",64,&common.key,false,false},
        {"IDENTITY",32,&common.identity,false,false},{"CONTENT",64,&common.content,false,false},
        {"NAME",64,&common.name,false,false},{"PROFILE",259,&common.profile,false,false},
        {"GOLD_AUTH_PORT",5,&common.gold_auth_port,true,false},{"GOLD_CONFIG_PORT",5,&common.gold_config_port,true,false}};
    size_t at=0;
    while(at<text.size()){
        const auto end=text.find('\n',at);
        if(end==std::string::npos)return false;
        std::string line=text.substr(at,end-at);
        if(!line.empty() && line.back()=='\r')line.pop_back();
        at=end+1;
        const auto equals=line.find('=');
        if(equals==std::string::npos || !equals)return false;
        const auto key=line.substr(0,equals),value=line.substr(equals+1);
        Field* field=nullptr;
        for(auto& candidate:fields)if(key==candidate.key)field=&candidate;
        if(!field || field->seen || value.empty() || value.size()>field->maximum)return false;
        for(const char c:value)if(c<32 || c>126)return false;
        field->seen=true;field->target->assign(value.begin(),value.end());
    }
    for(const auto& field:fields)
        if(field.seen!=(!field.gold_only || edition==Crossplay::Edition::Gold))return false;
    return ParseRoom(input,edition,executable,actual_profile,output);
}
// Reads only this process's explicit launcher handoff. Empty-but-present
// activation is invalid; an absent activation retains the existing mode.
bool ReadLaunch(Crossplay::Edition edition,const Crossplay::Digest& executable,
                const std::wstring& actual_profile,Launch& output);
bool GoldLocalSecret(const Launch& launch,std::string& output);
}
