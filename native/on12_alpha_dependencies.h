#pragma once
#include "on12_pose_bindings.h"
#include <bitset>

namespace On12Graphics {
struct AlphaDependencies {
    PoseBindings material;
    bool source_zero_rgb=false,binary_alpha=false;UINT source_zero_samples=0;DWORD source_zero_coordinate_samplers=0;
};
// Component-level coverage dependencies, independently checked against the
// Python preparer. Caller still proves geometry/UV stability and retains exact
// sampler/image versions. Lighting that only reaches RGB cannot reset opacity.
inline bool BuildAlphaDependencies(const void* opaque,size_t bytes,AlphaDependencies& output)noexcept {
    output={};
    if(!opaque||bytes<16||bytes>65536||bytes%4)return false;
    const auto* raw=static_cast<const unsigned char*>(opaque);
    const auto word=[&](size_t at){DWORD v=0;std::memcpy(&v,raw+at*4,4);return v;};
    if(word(0)!=D3DPS_VERSION(3,0))return false;
    using Dependencies=std::bitset<306>;constexpr UINT RGB=304,Unknown=305;
    std::array<std::array<Dependencies,4>,32> temporary;
    for(auto& row:temporary)for(auto& cell:row)cell.set(Unknown);
    std::array<std::array<Dependencies,4>,4> colours;
    for(auto& row:colours)for(auto& cell:row)cell.set(Unknown);
    std::array<std::array<bool,4>,32> temporary_binary{};std::array<std::array<bool,4>,4> colour_binary{};
    std::array<std::array<std::array<bool,4>,256>,3> defined_binary{};
    std::array<std::bitset<256>,3> defined;Dependencies visibility;UINT source_zero_samples=0;DWORD source_zero_coordinates=0;
    const auto kind=[](DWORD token){return ((token>>28)&7)|((token>>8)&24);};
    const auto read=[&](DWORD token,UINT component){Dependencies result;const auto type=kind(token),index=token&2047,swizzle=(token>>(16+2*component))&3;
        if(!(token&0x80000000u)||(token&8192)||((token>>24)&15)==9||((token>>24)&15)==10){result.set(Unknown);return result;}
        if(type==0){if(index<32)return temporary[index][swizzle];result.set(Unknown);return result;}
        if(type==1&&index<10)return result; // Caller owns the complete VS input/UV proof.
        if(type==2&&index<224){if(!defined[0][index])result.set(index);return result;}
        if(type==7&&index<16){if(!defined[1][index])result.set(256+index);return result;}
        if(type==14&&index<16){if(!defined[2][index])result.set(272+index);return result;}
        result.set(Unknown);return result;
    };
    const auto binary_read=[&](DWORD token,UINT component){const auto type=kind(token),index=token&2047,swizzle=(token>>(16+2*component))&3,modifier=(token>>24)&15;
        if((token&8192)||(modifier!=0&&modifier!=6&&modifier!=11&&modifier!=13))return false;
        if(type==0&&index<32)return temporary_binary[index][swizzle];
        if(type==2&&index<224&&defined[0][index])return defined_binary[0][index][swizzle];
        if(type==7&&index<16&&defined[1][index])return defined_binary[1][index][swizzle];
        if(type==14&&index<16)return !defined[2][index]||defined_binary[2][index][swizzle];
        return false;
    };
    bool ended=false;
    for(size_t at=1;at<bytes/4;){const DWORD token=word(at),op=token&65535;
        if(token==65535){if(at+1!=bytes/4)return false;ended=true;break;}
        const size_t count=op==65534?(token>>16)&32767:(token>>24)&15;if(count>bytes/4-at-1)return false;
        if(op==31&&count!=2)return false;
        if(op==65534||op==31||op==0){at+=count+1;continue;}
        if(token&0x50000000u||(op>=20&&op<=30)||(op>=38&&op<=45)||op==94||op==96)return false;
        if(op==81||op==48||op==47){const UINT expected=op==47?2:5;if(count!=expected)return false;const auto parameter=word(at+1),type=kind(parameter),index=parameter&2047;
            if((op==81&&(type!=2||index>=224))||(op==48&&(type!=7||index>=16))||(op==47&&(type!=14||index>=16)))return false;
            const UINT bank=op==81?0:op==48?1:2;defined[bank].set(index);
            for(UINT c=0;c<4;++c){const auto literal=word(at+2+(op==47?0:c));defined_binary[bank][index][c]=op==81?((literal&0x7fffffffu)==0||literal==0x3f800000u):(literal==0||literal==1);}
            at+=count+1;continue;}
        if(op==65){if(count!=1)return false;for(UINT c=0;c<4;++c)visibility|=read(word(at+1),c);at+=count+1;continue;}
        UINT operands=0;
        switch(op){case 1:case 6:case 7:case 14:case 15:case 16:case 19:case 35:operands=2;break;
            case 2:case 3:case 5:case 8:case 9:case 10:case 11:case 12:case 13:case 17:case 32:case 66:operands=3;break;
            case 4:case 18:case 88:case 90:operands=4;break;default:break;}
        if(operands&&count!=operands)return false;
        if(!count)return false;const auto destination=word(at+1),type=kind(destination),index=destination&2047;
        if(type==9)return false;
        for(size_t n=1;n<=count;++n)if(word(at+n)&8192)return false;
        const bool scalar=op==6||op==7||op==14||op==15||op==32;
        const bool component=op==1||op==2||op==3||op==4||op==5||op==10||op==11||op==12||op==13||op==18||op==19||op==35||op==88;
        std::array<Dependencies,4> values;std::array<bool,4> binary_values{};
        for(UINT c=0;c<4;++c){auto& value=values[c];
            if(op==66){if(count!=3)return false;const auto sampler=word(at+3),slot=sampler&2047;
                if(kind(sampler)!=10||slot>=16||(sampler&8192))return false;
                if(token!=0x03000042u)value.set(Unknown);
                else{value=read(word(at+2),0)|read(word(at+2),1);if(value[288])source_zero_coordinates|=1u<<slot;value.set(288+slot);if(!slot&&c<3)value.set(RGB);}
            }else if(op==8||op==9||op==16||op==17||op==90){
                for(size_t n=2;n<=count;++n){const UINT lanes=op==8?3u:(op==9||op==16||op==17)?4u:n<4?2u:1u;for(UINT lane=0;lane<lanes;++lane)value|=read(word(at+n),lane);}
            }else if(component||scalar){for(size_t n=2;n<=count;++n)value|=read(word(at+n),scalar?0:c);}
            else value.set(Unknown);
            bool b=op==12||op==13;
            if(op==1||op==5||op==10||op==11||op==35||op==88){b=true;for(size_t n=op==88?3:2;n<=count;++n)b=b&&binary_read(word(at+n),c);}
            binary_values[c]=b&&!(destination&0x0f000000u);
        }
        if(op==66&&!(word(at+3)&2047))++source_zero_samples;
        for(UINT c=0;c<4;++c)if(destination&(1u<<(16+c))){
            if(type==0&&index<32){temporary[index][c]=values[c];temporary_binary[index][c]=binary_values[c];}
            else if(type==8&&index<4){colours[index][c]=values[c];colour_binary[index][c]=binary_values[c];}
            else return false;
        }
        at+=count+1;
    }
    if(!ended)return false;const auto result=colours[0][3]|visibility;if(result[Unknown])return false;
    AlphaDependencies prepared;prepared.source_zero_rgb=result[RGB];prepared.source_zero_samples=source_zero_samples;prepared.binary_alpha=colour_binary[0][3];prepared.source_zero_coordinate_samplers=source_zero_coordinates;
    for(UINT n=0;n<256;++n)prepared.material.floats[n]=result[n];
    for(UINT n=0;n<16;++n){prepared.material.integers[n]=result[256+n];prepared.material.booleans[n]=result[272+n];if(result[288+n])prepared.material.samplers|=1u<<n;}
    output=prepared;return true;
}
}
