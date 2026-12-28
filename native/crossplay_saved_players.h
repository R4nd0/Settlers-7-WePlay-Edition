#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// Bounded metadata view of the original version-8 saved player prefix. This is
// the regular binary serializer (node versions and Coll/coll), not the network
// NoOverhead serializer. Never constructs objects or executes save-supplied Lua.
// The caller separately binds the complete archive/file hash and native loader.
namespace CrossplaySavedPlayers {
// name and team are only shown (the lobby of a loaded save); nothing is decided by them.
struct Row {uint32_t profile=0,index=0,controller=0,kind=0,difficulty=0;unsigned peaceful=0,team=0;std::string name;};
struct Snapshot {std::array<Row,25> rows{};size_t bytes=0;uint32_t seed=0;};
namespace Detail {
constexpr size_t MaximumPrefix=1024*1024;
struct Reader {
    const std::vector<unsigned char>& input;size_t at=0;bool okay=true;
    const unsigned char* Take(size_t n){
        if(!okay || at>input.size() || n>input.size()-at || at>MaximumPrefix || n>MaximumPrefix-at){okay=false;return nullptr;}
        const auto* p=input.data()+at;at+=n;return p;
    }
    void Check(bool value){okay=okay&&value;}
    uint32_t Number(){const auto* p=Take(4);return p?uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24:0;}
    unsigned Byte(){const auto* p=Take(1);return p?*p:0;}
    unsigned Boolean(){const auto value=Byte();Check(value<=1);return value;}
    void Tag(const char* text){const auto* p=Take(4);Check(p && !memcmp(p,text,4));}
    std::string String(){
        Tag("Str_");const auto n=Number();Check(n<=65536);const auto* p=Take(n);
        if(p && n)Check(p[n-1]==0 && !memchr(p,0,n-1));
        return okay && n?std::string(reinterpret_cast<const char*>(p),n-1):std::string();
    }
    void Symbol(){const auto n=Byte();Check(n!=0);const auto* p=Take(n);if(p)for(unsigned i=0;i<n;++i)Check(p[i]>=32 && p[i]<127);}
    void Node(){Check(Number()==1);}
    void PairNode(){Node();Take(8);}
    uint32_t Collection(uint32_t maximum=65536){
        Tag("Coll");Check(Number()==0);const auto n=Number();Check(n<=maximum);return okay?n:0;
    }
    void End(){Tag("coll");}
    uint32_t Scalars(unsigned width,uint32_t maximum=65536){const auto n=Collection(maximum);Take(size_t(n)*width);End();return n;}
    void Bits(size_t n){const auto* p=Take(n);if(p)for(size_t i=0;i<n;++i)Check(p[i]<=1);}
    Row Player(unsigned index){
        Row row;Check(Number()==8);Take(4);row.profile=Number();row.name=String();Symbol();Boolean();
        Take(7*4);Boolean();const auto slot=Byte();row.index=Number();
        const bool named=(slot==index && row.index==index) || (slot==255 && row.index==UINT32_MAX);
        Take(4);PairNode();
        const auto trades=Collection(4096);for(uint32_t i=0;i<trades;++i){Node();PairNode();Take(4);}End();
        PairNode();Take(4);PairNode();Take(8);row.controller=Number();row.kind=Number();
        // Without a player number on his seat: the host's row of somebody who left the match (Gold), an AI plays on there.
        Check(row.controller<=3 && row.kind<=8 && (named || (slot==index && row.index==UINT32_MAX && row.kind==2 && row.controller==1)));Scalars(4);Bits(512);Bits(256);Scalars(4);Scalars(4);
        Take(6*4);Boolean();Boolean();
        const auto flags=Collection(25);for(uint32_t i=0;i<flags;++i)Boolean();End();Boolean();
        const auto allies=Collection(4096);for(uint32_t i=0;i<allies;++i)Check(Byte()<25);End();row.team=Byte();Check(row.team<25);Take(4);
        Node();String();String();
        const auto parts=Collection(1024);for(uint32_t i=0;i<parts;++i)String();End();
        const auto parents=Scalars(4,1024),slots=Scalars(4,1024);Check(parts==parents && parts==slots);
        row.difficulty=Number();Check(row.difficulty<=2);row.peaceful=Boolean();return row;
    }
};
}
inline bool Read(const std::vector<unsigned char>& input,Snapshot& output){
    output={};Detail::Reader r{input};r.Tag("bin1");r.Check(r.Number()==1);r.Check(r.Number()==0);
    r.Check(r.Number()==8);r.Check(r.Number()==1);
    // Original Random/Seed node, not a class ID or a constant checkpoint.
    // Gold's original saved reader at 0x8acd25..0x8acd58 reads this uint32.
    const auto seed=r.Number();r.Check(r.Collection(25)==25);Snapshot result;result.seed=seed;
    for(unsigned i=0;i<25 && r.okay;++i)result.rows[i]=r.Player(i);
    r.End();if(!r.okay)return false;result.bytes=r.at;output=result;return true;
}
// The seats of the save for the lobby page: "<seat>:<H|C|N>:<team>:<name as hex>" for each seat, joined with '|'.
// H: a person played it, C: a computer player (also for somebody who left: controller 3 or no index), N: nobody.
inline std::string Roster(const Snapshot& players,unsigned capacity){
    std::string out;
    if(!players.bytes || capacity>8)return out;
    for(unsigned slot=1;slot<=capacity;++slot){
        const auto& row=players.rows[slot];
        const bool own=row.index==slot;
        const char kind=own && row.kind==1 && row.controller==3?'H':row.kind==2 && ((own && (row.controller==1 || row.controller==3)) || (row.controller==1 && row.index==UINT32_MAX))?'C':'N';
        if(slot>1)out+='|';
        out+=std::to_string(slot)+':'+kind+':'+std::to_string(row.team<=8?row.team:0)+':';
        if(kind!='N')for(size_t i=0;i<row.name.size() && i<64;++i){
            const auto c=static_cast<unsigned char>(row.name[i]);
            out+="0123456789abcdef"[c>>4];out+="0123456789abcdef"[c&15];
        }
    }
    return out;
}
}
