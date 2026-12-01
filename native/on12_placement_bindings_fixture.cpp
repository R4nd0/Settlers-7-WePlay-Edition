#include "on12_placement_bindings.h"
#include <cstdio>
namespace {
unsigned checks=0;bool Check(bool value,UINT line){++checks;if(!value)std::fprintf(stderr,"placement binding check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
struct Binding {std::string name;WORD set,first,count,kind,type,rows,columns,elements;};
std::vector<DWORD> Program(const std::vector<Binding>& bindings){
    std::vector<unsigned char> table(28+bindings.size()*36);const auto u32=[&](size_t at,DWORD value){std::memcpy(table.data()+at,&value,4);};
    const auto u16=[&](size_t at,WORD value){std::memcpy(table.data()+at,&value,2);};
    u32(0,28);u32(8,D3DVS_VERSION(3,0));u32(12,static_cast<DWORD>(bindings.size()));u32(16,28);
    for(size_t n=0;n<bindings.size();++n){const auto& b=bindings[n];const size_t item=28+n*20,type=28+bindings.size()*20+n*16;
        const auto name=static_cast<DWORD>(table.size());table.insert(table.end(),b.name.begin(),b.name.end());table.push_back(0);
        u32(item,name);u16(item+4,b.set);u16(item+6,b.first);u16(item+8,b.count);u32(item+12,static_cast<DWORD>(type));
        u16(type,b.kind);u16(type+2,b.type);u16(type+4,b.rows);u16(type+6,b.columns);u16(type+8,b.elements);
    }
    while(table.size()%4)table.push_back(0);std::vector<DWORD> code{D3DVS_VERSION(3,0),0xfffeu|static_cast<DWORD>((table.size()/4+1)<<16),0x42415443};
    const auto at=code.size();code.resize(at+table.size()/4);std::memcpy(code.data()+at,table.data(),table.size());
    code.insert(code.end(),{0x02000001,0x800f0000,0x90e40000,0xffff});return code;
}
std::vector<unsigned char> Read(const wchar_t* path){FILE* file=nullptr;if(_wfopen_s(&file,path,L"rb")||!file)return{};std::fseek(file,0,SEEK_END);const auto bytes=std::ftell(file);std::rewind(file);std::vector<unsigned char> raw;
    if(bytes>0&&bytes<=65536){raw.resize(bytes);if(std::fread(raw.data(),1,raw.size(),file)!=raw.size())raw.clear();}std::fclose(file);return raw;}
std::array<unsigned char,44> Mask(const On12Graphics::PlacementBindings& bindings){
    std::array<unsigned char,44> output{};std::array<DWORD,11> words{};words[0]=bindings.Ready()?1u:0u;const auto& kept=bindings.Retained();
    for(UINT n=0;n<256;++n)if(kept.floats[n])words[1+n/32]|=1u<<(n%32);
    for(UINT n=0;n<16;++n){if(kept.integers[n])words[9]|=1u<<n;if(kept.booleans[n])words[10]|=1u<<n;}
    std::memcpy(output.data(),words.data(),sizeof(output));return output;
}
}
int wmain(int argc,wchar_t** argv){
    using namespace On12Graphics;
    if(argc==3){const auto raw=Read(argv[1]),expected=Read(argv[2]);REQUIRE(!raw.empty()&&expected.size()==44);PlacementBindings bindings;
        const bool ready=bindings.Load(raw.data(),raw.size());const auto mask=Mask(bindings);REQUIRE((ready==(expected[0]!=0))&&!std::memcmp(mask.data(),expected.data(),44));
        std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"placement_supported\":%s}\n",checks,ready?"true":"false");return 0;}
    if(argc!=1)return 1;
    const std::vector<Binding> bindings{{"g_VSMainViewProjectionMatrix",2,12,4,3,3,4,4,1},{"g_VSCamera",2,17,1,1,3,1,4,1},
        {"g_WorldMatrix",2,68,4,3,3,4,4,1},{"g_Wind",2,43,1,1,3,1,4,1},{"g_Timer",2,63,1,0,3,1,1,1},
        {"g_Mode",1,0,1,1,2,1,4,1},{"g_Visible",0,0,1,0,1,1,1,1},{"g_UnknownPlacement",2,230,1,1,3,1,4,1},
        {"g_SkinningMatrixArray",2,80,150,1,3,1,4,150}};
    const auto code=Program(bindings);PlacementBindings policy;REQUIRE(policy.Load(code.data(),code.size()*4));
    ShaderPose before;for(UINT n=0;n<4;++n){before.floats[(12+n)*4+n]=1;before.floats[(68+n)*4+n]=1;}
    before.booleans[0]=-1;before.integers[0]=5;std::vector<unsigned char> first,changed;
    REQUIRE(policy.Key(before,first)&&first.size()==100);
    auto now=before;now.floats[15*4]=.5f;now.floats[17*4]=10;now.floats[43*4]=.7f;now.floats[63*4]=2;now.floats[80*4]=.3f;now.booleans[0]=1;
    REQUIRE(policy.Key(now,changed)&&changed==first);
    PoseHistory history;PoseKey key{1,2,3,4,1};REQUIRE(history.Begin(1,1)&&history.Observe(key,before,AllPoseProofs).status==PoseStatus::FirstSeen&&history.Commit());
    REQUIRE(history.Begin(2,1));const auto previous=history.Observe(key,now,AllPoseProofs);PackedShaderPose packed{};REQUIRE(PackShaderPose(before,packed));
    REQUIRE(previous.status==PoseStatus::Previous&&previous.previous&&*previous.previous==packed&&history.Commit());
    auto moved=now;moved.floats[71*4]+=1;REQUIRE(policy.Key(moved,changed)&&changed!=first);
    moved=now;moved.floats[230*4]+=1;REQUIRE(policy.Key(moved,changed)&&changed!=first);
    moved=now;moved.integers[0]+=1;REQUIRE(policy.Key(moved,changed)&&changed!=first);
    moved=now;moved.booleans[0]=0;REQUIRE(policy.Key(moved,changed)&&changed!=first);
    moved=now;moved.floats[43*4]=NAN;REQUIRE(!policy.Key(moved,changed)&&changed.empty());
    moved=now;moved.integers[0]=16777217;REQUIRE(!policy.Key(moved,changed)&&changed.empty());
    auto malformed=bindings;malformed.back().first=13;auto bad=Program(malformed);REQUIRE(!policy.Load(bad.data(),bad.size()*4)&&!policy.Ready());
    malformed=bindings;malformed.back().name="g_WorldMatrix";bad=Program(malformed);REQUIRE(!policy.Load(bad.data(),bad.size()*4));
    malformed=bindings;malformed[0].first=64;bad=Program(malformed);REQUIRE(!policy.Load(bad.data(),bad.size()*4));
    malformed=bindings;malformed[0].name="NoMainProjection";bad=Program(malformed);REQUIRE(!policy.Load(bad.data(),bad.size()*4));
    malformed=bindings;malformed[2].name="bad name";bad=Program(malformed);REQUIRE(!policy.Load(bad.data(),bad.size()*4));
    for(size_t bytes=0;bytes<code.size()*4;bytes+=7)REQUIRE(!policy.Load(code.data(),bytes)&&!policy.Ready());
    REQUIRE(policy.Load(code.data(),code.size()*4)&&policy.Key(now,changed)&&changed==first);
    PoseBindings observed;REQUIRE(observed.Load(code.data(),code.size()*4));
    const auto legacy=[&](const ShaderPose& pose,std::vector<unsigned char>& output){
        output.clear();const auto& retained=policy.Retained();
        for(UINT r=0;r<256;++r)if(observed.floats[r])for(UINT c=0;c<4;++c)if(!std::isfinite(pose.floats[r*4+c]))return false;
        for(UINT r=0;r<16;++r)if(observed.integers[r])for(UINT c=0;c<4;++c)if(pose.integers[r*4+c]<-16777216||pose.integers[r*4+c]>16777216)return false;
        const auto append=[&](const void* value,size_t bytes){const auto* p=static_cast<const unsigned char*>(value);output.insert(output.end(),p,p+bytes);};
        for(UINT r=0;r<256;++r)if(retained.floats[r])append(pose.floats.data()+r*4,16);
        for(UINT r=0;r<16;++r)if(retained.integers[r])append(pose.integers.data()+r*4,16);
        for(UINT r=0;r<16;++r)if(retained.booleans[r]){const std::int32_t value=pose.booleans[r]?1:0;append(&value,4);}return true;
    };
    DWORD random_state=0x63812347;const auto random=[&](){random_state^=random_state<<13;random_state^=random_state>>17;return random_state^=random_state<<5;};
    std::vector<unsigned char> expected;
    for(UINT test=0;test<16000;++test){ShaderPose pose;
        for(auto& value:pose.floats){auto bits=random();if(test&1)bits&=0xfeffffff;std::memcpy(&value,&bits,4);}
        for(auto& value:pose.integers)value=static_cast<int>(random()%33554433)-16777216;
        for(auto& value:pose.booleans)value=static_cast<int>(random());
        if(test%7==0)pose.integers[0]=16777217;
        const bool a=legacy(pose,expected),b=policy.Key(pose,changed);REQUIRE(a==b);
        if(a)REQUIRE(expected==changed);else REQUIRE(changed.empty());
    }
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"camera_and_deformation_preserved_in_previous_pose\":true,\"placement_changes_reset_identity\":true,\"game_taa_enabled\":false}\n",checks);return 0;
}
