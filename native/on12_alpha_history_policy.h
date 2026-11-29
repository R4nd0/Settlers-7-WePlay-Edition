#pragma once
#include <vector>
#include <cstdint>
#include <cstddef>
#include <algorithm>
namespace On12Graphics {
// A policy bit alone never authorizes relaxed texture-version matching.
template<class Word> inline bool AlphaHistoryPolicy(const std::vector<Word>& code,std::uint32_t target,std::uint32_t confidence){
    using U=Word;const auto reg=[](U kind,U index){return 0x80000000u|((kind&7)<<28)|((kind&24)<<8)|index;};
    const auto type=[](U token){return ((token>>28)&7)|((token>>8)&24);};
    const auto src=[&](U kind,U index,U component){return reg(kind,index)|((component*0x55)<<16);};
    const auto dst=[&](U kind,U index,U mask){return reg(kind,index)|(mask<<16);};
    if(code.size()<43||code[0]!=0xffff0300||code.back()!=0xffff||target<1||target>3||confidence>=224)return false;
    const size_t tail=code.size()-39;const U scratch=code[tail+1]&2047,shadow=code[tail+32]&2047,zero=code[tail+10]&2047;
    if(scratch>=32||shadow>=32||scratch==shadow||zero>=224||zero==confidence)return false;
    const std::vector<U> expected{
        0x03000002,dst(0,scratch,1),src(0,scratch,2),src(0,scratch,3)|0x01000000,
        0x02000023,dst(0,scratch,1),src(0,scratch,0),
        0x04000058,dst(0,scratch,1),src(0,scratch,0)|0x01000000,src(2,zero,1),src(2,zero,0),
        0x02000001,dst(0,scratch,2),src(2,confidence,1),
        0x03000002,dst(0,scratch,2),src(0,scratch,1),src(2,zero,1)|0x01000000,
        0x02000023,dst(0,scratch,2),src(0,scratch,1),
        0x04000058,dst(0,scratch,2),src(0,scratch,1)|0x01000000,src(2,zero,1),src(2,zero,0),
        0x03000005,dst(0,scratch,1),src(0,scratch,0),src(0,scratch,1),
        0x03000005,dst(0,shadow,8),src(0,shadow,3),src(0,scratch,0),
        0x02000001,dst(8,target,15),reg(0,shadow)|0x00e40000};
    if(expected.size()!=38||!std::equal(expected.begin(),expected.end(),code.begin()+tail))return false;
    struct Instruction{size_t at,count;U op;};std::vector<Instruction> instructions;
    unsigned definitions=0,history_declarations=0,source_declarations=0;
    for(size_t at=1;at<tail;){const U token=code[at],op=token&65535;const size_t count=op==65534?(token>>16)&32767:(token>>24)&15;
        if(token==65535||count>tail-at-1||token&0x50000000)return false;
        if(op==81&&count==5&&code[at+1]==dst(2,zero,15)){
            if(code[at+2]||code[at+3]!=0x3f800000||code[at+4]||code[at+5])return false;++definitions;
        }
        if(op==31&&count==2&&type(code[at+2])==10){const auto slot=code[at+2]&2047;
            if(slot==0||slot==15){if(((code[at+1]>>27)&15)!=2)return false;if(slot==0)++source_declarations;else ++history_declarations;}}
        instructions.push_back({at,count,op});at+=count+1;
    }
    if(definitions!=1||history_declarations!=1||source_declarations!=1||instructions.empty())return false;
    const auto& last=instructions.back();if(last.count<2||type(code[last.at+1])!=0||(code[last.at+1]&2047)!=shadow||(code[last.at+1]&0xf0000)!=0xf0000)return false;
    size_t source_load=SIZE_MAX;unsigned previous_loads=0;U sample_register=0,live_rgb=0;
    for(size_t n=0;n<instructions.size();++n){const auto& ins=instructions[n];const auto at=ins.at;const auto op=ins.op;
        if(op==65534||op==31||op==81||op==48||op==47)continue;
        if((op>=20&&op<=30)||(op>=38&&op<=45)||op==94||op==96)return false;
        if(op==66&&ins.count==3){const U slot=code[at+3]&2047;if(slot==15)++previous_loads;
            if(slot==0){if(source_load!=SIZE_MAX||n==0||n+1>=instructions.size()||code[at]!=0x03000042)return false;
                const auto& prior=instructions[n-1];const auto& save=instructions[n+1];const U destination=code[at+1];
                if(prior.op!=66||prior.count!=3||code[prior.at]!=code[at]||code[prior.at+1]!=(dst(0,scratch,15)|(destination&0x00f00000))||code[prior.at+2]!=code[at+2]
                    ||code[prior.at+3]!=((code[at+3]&~2047u)|15u)||type(destination)!=0||!(destination&0x80000)||(destination&2047)==scratch||(destination&2047)==shadow
                    ||save.op!=1||save.count!=2||code[save.at+1]!=dst(0,scratch,4)||code[save.at+2]!=src(0,destination&2047,3))return false;
                source_load=n;sample_register=destination&2047;live_rgb=(destination>>16)&7;continue;
            }}
        if(source_load!=SIZE_MAX&&n>source_load){if(op==66||op==91||op==92||op==93||op==95)return false;
            if(op==65){if(type(code[at+1])==0&&(code[at+1]&2047)==sample_register&&live_rgb)return false;}
            else {for(size_t p=2;p<=ins.count;++p){const U token=code[at+p];if(type(token)==0&&(token&2047)==sample_register){
                    const U modifier=(token>>24)&15;if(modifier!=0&&modifier!=1&&modifier!=11&&modifier!=12)return false;
                    for(U c=0;c<4;++c)if(live_rgb&(1u<<((token>>(16+2*c))&3)))return false;}}
                if(type(code[at+1])==0&&(code[at+1]&2047)==sample_register)live_rgb&=~((code[at+1]>>16)&15);}}
        for(size_t p=1;p<=ins.count;++p){const U token=code[at+p];if(token&0x2000)return false;
            if(type(token)==8&&(token&2047)==target)return false;}
    }
    if(source_load==SIZE_MAX||previous_loads!=1)return false;
    for(size_t n=0;n<instructions.size();++n){const auto& ins=instructions[n];if(ins.op==65534)continue;
        const size_t first=ins.op==31?2:1,last_parameter=(ins.op==81||ins.op==48||ins.op==47)?1:ins.count;
        for(size_t p=first;p<=last_parameter;++p){const U token=code[ins.at+p],kind=type(token),index=token&2047;if(token&0x2000)return false;
            if(kind==0&&index==scratch&&n!=source_load-1&&n!=source_load+1)return false;
            if(kind==0&&index==shadow&&(n+1!=instructions.size()||p!=1))return false;
            if(kind==2&&index==zero&&!(ins.op==81&&p==1))return false;
            if(kind==10&&index==15&&ins.op!=31&&n!=source_load-1)return false;
        }
    }
    return true;
}
}
