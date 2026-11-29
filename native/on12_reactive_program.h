#pragma once
#include "on12_pose_bindings.h"
#include <vector>

namespace On12Graphics {
struct ReactivePixelProgram {std::vector<DWORD> code;DWORD target=0,constant=0;};
// Native counterpart of on12_reactive_pixel.py. Original execution is retained;
// the caller must provide independent blending and exact frame/target guards.
inline bool BuildReactivePixel(const void* opaque,size_t bytes,ReactivePixelProgram& output)noexcept {
    output={};try{
        if(!opaque||bytes<16||bytes>65536||bytes%4)return false;
        const auto* data=static_cast<const unsigned char*>(opaque);
        const auto word=[&](size_t at){DWORD value=0;std::memcpy(&value,data+at*4,4);return value;};
        if(word(0)!=D3DPS_VERSION(3,0))return false;
        PoseBindings bindings;if(!bindings.Load(opaque,bytes,false))return false;
        auto used=bindings.floats;std::array<bool,4> colors{};size_t first=0;UINT instructions=0;bool ended=false;
        for(size_t at=1;at<bytes/4;){const auto token=word(at),op=token&0xffff;
            if(token==0xffff){if(at!=bytes/4-1)return false;ended=true;break;}
            const bool comment=op==0xfffe,setup=comment||op==31||op==47||op==48||op==81;
            const size_t count=comment?(token>>16)&0x7fff:(token>>24)&15;
            if(count>bytes/4-at-1||(!comment&&(token&0x50000000||op==25||op==26||op==28||op==30)))return false;
            if(!setup){if(!first)first=at;++instructions;}else if(first&&!comment)return false;
            if((op==31&&count!=2)||((op==48||op==81)&&count!=5)||(op==47&&count!=2))return false;
            if(!comment)for(size_t n=1;n<=count;++n){if((op==47||op==48||op==81)&&n>1)break;
                const auto parameter=word(at+n);if(!(parameter&0x80000000u))return false;
                const auto kind=((parameter>>28)&7)|((parameter>>8)&0x18),index=parameter&0x7ff;
                if(kind==11||kind==12||kind==13)return false;
                if(kind==2){if(parameter&0x2000||index>=224)return false;used[index]=true;}
                if(kind==8){if(index>=4)return false;colors[index]=true;}
            }
            at+=count+1;
        }
        if(!ended||!first||!colors[0]||instructions+1>512)return false;
        DWORD target=0,constant=224;for(DWORD n=1;n<4;++n)if(!colors[n]){target=n;break;}
        for(DWORD n=224;n>0;--n)if(!used[n-1]){constant=n-1;break;}
        if(!target||constant==224||bytes+36>65536)return false;
        output.code.reserve(bytes/4+9);
        for(size_t n=0;n<first;++n)output.code.push_back(word(n));
        const DWORD definition[]{0x05000051,0xa00f0000u|constant,0x3f800000,0x3f800000,0x3f800000,0x3f800000};
        output.code.insert(output.code.end(),std::begin(definition),std::end(definition));
        for(size_t n=first;n<bytes/4-1;++n)output.code.push_back(word(n));
        const DWORD tail[]{0x02000001,0x800f0800u|target,0xa0e40000u|constant,0xffff};
        output.code.insert(output.code.end(),std::begin(tail),std::end(tail));output.target=target;output.constant=constant;return true;
    }catch(...){output={};return false;}
}
}
