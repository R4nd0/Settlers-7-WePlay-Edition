#pragma once
#include "on12_alpha_dependencies.h"
#include "on12_alpha_history_policy.h"

namespace On12Graphics {
// Reuse the strict alpha-snapshot structure validator on a proof-only slice.
// Never execute this slice: original RGB/lighting instructions remain in the
// actual shader. Independent data flow proves those reads cannot affect alpha
// or discard. Other sampling coordinates must be independent of source0;
// their exact material versions remain mandatory outside this structural slice.
inline bool ColourAlphaHistoryPolicy(const std::vector<DWORD>& code,DWORD target,DWORD confidence,AlphaDependencies& output){
    output={};AlphaDependencies dependencies;
    if(!BuildAlphaDependencies(code.data(),code.size()*4,dependencies)||!dependencies.binary_alpha
        ||dependencies.source_zero_rgb||dependencies.source_zero_samples!=1||!(dependencies.material.samplers&1)
        ||(dependencies.source_zero_coordinate_samplers&dependencies.material.samplers))return false;
    const auto kind=[](DWORD token){return ((token>>28)&7)|((token>>8)&24);};
    std::vector<DWORD> proof;proof.reserve(code.size());proof.push_back(code[0]);
    for(size_t at=1;at<code.size();){const auto token=code[at],op=token&65535;
        if(token==65535){if(at+1!=code.size())return false;proof.push_back(token);break;}
        const size_t count=op==65534?(token>>16)&32767:(token>>24)&15;if(count>code.size()-at-1)return false;
        if(op==66&&count==3&&kind(code[at+3])==10){const auto slot=code[at+3]&2047;
            if(slot>=16)return false;
            // Other coverage samplers retain their exact material versions.
            // Their coordinates must not depend on source0 before inspection
            // can omit those loads; the executed shader remains unchanged.
            if(slot!=0&&slot!=15){
                const auto destination=code[at+1];if(kind(destination)!=0)return false;
                proof.insert(proof.end(),{0x02000001u,destination,0x80e40000u|(destination&2047)});at+=count+1;continue;
            }
            const auto start=proof.size();proof.insert(proof.end(),code.begin()+at,code.begin()+at+count+1);
            if(!slot)proof[start+1]=(proof[start+1]&~0xf0000u)|0x80000u;
        }else proof.insert(proof.end(),code.begin()+at,code.begin()+at+count+1);
        at+=count+1;
    }
    if(!AlphaHistoryPolicy(proof,target,confidence))return false;output=dependencies;return true;
}

inline bool BuildColourMotionProgram(const std::vector<DWORD>& source,DWORD motion,DWORD& reactive,std::vector<DWORD>& output)noexcept {
    output.clear();reactive=0;
    try{
        if(source.size()<4||source.size()>16384||source[0]!=D3DPS_VERSION(3,0)||source.back()!=65535||motion<1||motion>3)return false;
        PoseBindings declared;if(!declared.Load(source.data(),source.size()*4,false))return false;
        auto occupied=declared.floats;std::array<bool,32> temporary{};std::array<bool,4> colours{};
        const auto kind=[](DWORD token){return ((token>>28)&7)|((token>>8)&24);};
        struct Instruction{size_t at=0,count=0;DWORD op=0;};std::vector<Instruction> instructions;
        size_t motion_at=0;UINT motion_writes=0,colour_writes=0;bool alpha_written=false;
        const auto arithmetic=[](DWORD op){return(op>=1&&op<=19)||op==32||op==35||op==36||op==88||op==90;};
        for(size_t at=1;at<source.size();){const DWORD token=source[at],op=token&65535;
            if(token==65535){if(at+1!=source.size())return false;break;}
            const size_t count=op==65534?(token>>16)&32767:(token>>24)&15;if(count>source.size()-at-1)return false;
            if((op!=65534&&(token&0x50000000u))||(op>=20&&op<=30)||(op>=38&&op<=45)||op==94||op==96)return false;
            instructions.push_back({at,count,op});
            if(op!=65534){const size_t first=op==31?2:1,last=(op==81||op==48||op==47)?1:count;
                for(size_t n=first;n<=last;++n){const auto parameter=source[at+n],type=kind(parameter),index=parameter&2047;
                    if(parameter&8192)return false;
                    if(type==0){if(index>=32)return false;temporary[index]=true;}
                    if(type==2){if(index>=224)return false;occupied[index]=true;}
                    if(type==8){if(index>=4||n!=1||op==65)return false;colours[index]=true;}}
                const bool setup=op==31||op==47||op==48||op==81;
                if(!setup&&op!=65&&count&&kind(source[at+1])==8){const auto target=source[at+1]&2047;
                    if(!target){if(!arithmetic(op))return false;++colour_writes;alpha_written|=(source[at+1]&0x80000)!=0;}
                    if(target==motion){++motion_writes;motion_at=at;if((source[at+1]&0xf0000)!=0xf0000)return false;}}
            }
            at+=count+1;
        }
        if(!colour_writes||!alpha_written||motion_writes!=1||instructions.empty()||motion_at!=instructions.back().at)return false;
        DWORD colour_shadow=32,motion_shadow=32,constant=224,coverage=0;
        for(DWORD n=32;n>0;--n)if(!temporary[n-1]){if(colour_shadow==32)colour_shadow=n-1;else{motion_shadow=n-1;break;}}
        for(DWORD n=224;n>0;--n)if(!occupied[n-1]){constant=n-1;break;}
        for(DWORD n=1;n<4;++n)if(!colours[n]){coverage=n;break;}
        if(motion_shadow==32||constant==224||!coverage)return false;
        const auto reg=[](DWORD type,DWORD index){return 0x80000000u|((type&7)<<28)|((type&24)<<8)|index;};
        const auto dst=[&](DWORD type,DWORD index,DWORD mask){return reg(type,index)|(mask<<16);};
        const auto src=[&](DWORD type,DWORD index,DWORD component){return reg(type,index)|((component*0x55)<<16);};
        std::vector<DWORD> result;result.reserve(source.size()+64);result.push_back(source[0]);bool inserted=false;UINT execution=0;
        for(const auto& instruction:instructions){const auto at=instruction.at;const auto op=instruction.op;const bool setup=op==65534||op==31||op==47||op==48||op==81;
            if(!inserted&&!setup){result.insert(result.end(),{0x05000051u,dst(2,constant,15),0x3f800000u,0,0,0});inserted=true;}
            const auto start=result.size();result.insert(result.end(),source.begin()+at,source.begin()+at+instruction.count+1);
            if(at==motion_at)result[start+1]=(result[start+1]&~(0x70001800u|2047u))|reg(0,motion_shadow);
            if(!setup){++execution;if(op!=65&&instruction.count&&kind(source[at+1])==8&&!(source[at+1]&2047)){
                result.insert(result.end(),source.begin()+at,source.begin()+at+instruction.count+1);
                result[result.size()-instruction.count]=(source[at+1]&~(0x70001800u|2047u))|reg(0,colour_shadow);++execution;}}
        }
        const DWORD tail[]{
            0x03000002u,dst(0,motion_shadow,8),src(0,motion_shadow,3),src(2,constant,0)|0x01000000u,
            0x02000023u,dst(0,motion_shadow,8),src(0,motion_shadow,3),
            0x04000058u,dst(0,motion_shadow,8),src(0,motion_shadow,3)|0x01000000u,src(2,constant,0),src(2,constant,1),
            0x03000005u,dst(8,motion,7),reg(0,motion_shadow)|0x00e40000u,src(0,motion_shadow,3),
            0x02000001u,dst(8,motion,8),src(0,colour_shadow,3),
            0x03000002u,dst(8,coverage,1),src(2,constant,0),src(0,motion_shadow,3)|0x01000000u,
            0x02000001u,dst(8,coverage,6),src(2,constant,1),
            0x02000001u,dst(8,coverage,8),src(0,colour_shadow,3),65535u};
        result.insert(result.end(),std::begin(tail),std::end(tail));if(!inserted||execution+8>512||result.size()>16384)return false;
        output.swap(result);reactive=coverage;return true;
    }catch(...){output.clear();reactive=0;return false;}
}

inline bool ColourMotionPolicy(const std::vector<DWORD>& code,DWORD motion,DWORD raster,DWORD confidence,DWORD& reactive,AlphaDependencies& dependencies,std::vector<DWORD>* coverage_vertex=nullptr)noexcept {
    reactive=0;dependencies={};
    if(coverage_vertex)coverage_vertex->clear();
    try{
        if(code.size()<4||code.size()>16384||code[0]!=D3DPS_VERSION(3,0)||code.back()!=65535||motion<1||motion>3||raster>=224||confidence>=224||raster==confidence)return false;
        bool found=false;DWORD declared_reactive=0;std::vector<DWORD> stripped,guarded,coverage;stripped.reserve(code.size());stripped.push_back(code[0]);
        for(size_t at=1;at<code.size();){const auto token=code[at],op=token&65535;
            if(token==65535){if(at+1!=code.size())return false;stripped.push_back(token);break;}
            const size_t count=op==65534?(token>>16)&32767:(token>>24)&15;if(count>code.size()-at-1)return false;
            if(op==65534&&count&&code[at+1]==0x4d433753u){
                if(found||count<11||(code[at+2]!=1&&code[at+2]!=2)||code[at+3]!=motion||code[at+5]!=raster||code[at+6]!=confidence)return false;
                const bool uv=code[at+2]==2;const size_t start=uv?9:8,words=code[at+7],uv_words=uv?code[at+8]:0;
                if(words<4||(uv&&uv_words<4)||count+1!=start+words+uv_words)return false;
                found=true;declared_reactive=code[at+4];guarded.assign(code.begin()+at+start,code.begin()+at+start+words);
                if(uv){coverage.assign(code.begin()+at+start+words,code.begin()+at+count+1);PoseBindings bindings;
                    if(coverage[0]!=D3DVS_VERSION(3,0)||!bindings.Load(coverage.data(),coverage.size()*4)||bindings.samplers)return false;}
            }else stripped.insert(stripped.end(),code.begin()+at,code.begin()+at+count+1);
            at+=count+1;
        }
        DWORD expected_reactive=0;std::vector<DWORD> expected;AlphaDependencies checked;
        if(!found||!BuildColourMotionProgram(guarded,motion,expected_reactive,expected)||expected_reactive!=declared_reactive||expected!=stripped
            ||!ColourAlphaHistoryPolicy(guarded,motion,confidence,checked))return false;
        reactive=expected_reactive;dependencies=checked;if(coverage_vertex)*coverage_vertex=std::move(coverage);return true;
    }catch(...){return false;}
}
}
