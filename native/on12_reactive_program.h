#pragma once
#include "on12_pose_bindings.h"
#include <vector>

namespace On12Graphics {
struct ReactivePixelProgram {std::vector<DWORD> code;DWORD target=0,constant=0;bool zero_alpha_noop=false;};
// Native counterpart of on12_reactive_pixel.py (value 1). Original execution is retained;
// `value` is the constant coverage written (water uses a reduced value);
// the caller must provide independent blending and exact frame/target guards.
inline bool BuildReactivePixel(const void* opaque,size_t bytes,ReactivePixelProgram& output,float value=1.0f)noexcept {
    output={};try{
        if(!(value>0.0f&&value<=1.0f))return false;DWORD bits=0;std::memcpy(&bits,&value,4);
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
        const DWORD definition[]{0x05000051,0xa00f0000u|constant,bits,bits,bits,bits};
        output.code.insert(output.code.end(),std::begin(definition),std::end(definition));
        for(size_t n=first;n<bytes/4-1;++n)output.code.push_back(word(n));
        const DWORD tail[]{0x02000001,0x800f0800u|target,0xa0e40000u|constant,0xffff};
        output.code.insert(output.code.end(),std::begin(tail),std::end(tail));output.target=target;output.constant=constant;return true;
    }catch(...){output={};return false;}
}
// Only standard source-alpha RGB blending makes finite RGB with exactly zero
// source alpha an identity operation. Other blend modes retain full coverage.
inline bool ZeroAlphaRgbNoop(DWORD source,DWORD destination,DWORD operation)noexcept {
    return source==D3DBLEND_SRCALPHA&&destination==D3DBLEND_INVSRCALPHA&&operation==D3DBLENDOP_ADD;
}
// Additive blending (ONE or SRCALPHA onto ONE) adds RGB (or RGB*alpha).
inline bool AdditiveRgb(DWORD source,DWORD destination,DWORD operation)noexcept {
    return (source==D3DBLEND_ONE||source==D3DBLEND_SRCALPHA)&&destination==D3DBLEND_ONE&&operation==D3DBLENDOP_ADD;
}
// Graded coverage: how strongly the draw replaces what lies behind it.
//   Binary   1 where the draw has non-zero alpha (SRCALPHA/INVSRCALPHA only)
//   Alpha    saturate(|alpha|) * scale                  (SRCALPHA/INVSRCALPHA)
//   AddRgb   saturate(max|rgb|) * scale                 (ONE onto ONE)
//   AddRgbA  saturate(max|rgb| * |alpha|) * scale       (SRCALPHA onto ONE)
// Non-finite colour always yields 1. The reactive target blends with MAX.
enum class ReactiveGrade:DWORD {Binary=0,Alpha=1,AddRgb=2,AddRgbAlpha=3};
// scale (graded variants only): coverage multiplier, e.g. <1 for smoke so FSR
// keeps part of the history behind thick particles.
inline bool BuildReactivePixelIgnoringZeroAlpha(const void* opaque,size_t bytes,ReactivePixelProgram& output,ReactiveGrade grade=ReactiveGrade::Binary,float scale=1.0f)noexcept {
    if(!BuildReactivePixel(opaque,bytes,output))return false;
    try{
        const auto* data=static_cast<const unsigned char*>(opaque);
        const auto word=[&](size_t at){DWORD value=0;std::memcpy(&value,data+at*4,4);return value;};
        const auto kind=[](DWORD token){return ((token>>28)&7)|((token>>8)&24);};
        std::array<bool,32> used{};size_t first=0;UINT instructions=0,writes=0;DWORD written=0;
        const auto supported=[](DWORD op){return(op>=1&&op<=19)||op==32||op==35||op==36||op==88||op==90;};
        for(size_t at=1;at<bytes/4-1;){const auto op=word(at)&65535;const bool comment=op==65534,setup=comment||op==31||op==47||op==48||op==81;
            const size_t count=comment?(word(at)>>16)&32767:(word(at)>>24)&15;
            if((op>=20&&op<=30)||(op>=38&&op<=45)||op==94||op==96)return true;
            if(!setup){if(!first)first=at;++instructions;if(op!=65&&count&&kind(word(at+1))==8&&(word(at+1)&2047)==0){
                if(!supported(op)||count<2)return true;++writes;written|=word(at+1)&0xf0000;}}
            if(!comment)for(size_t n=(op==31?2u:1u);n<=count;++n){if((op==47||op==48||op==81)&&n>1)break;
                const auto token=word(at+n),type=kind(token),index=token&2047;
                if(type==0){if(index>=32)return true;used[index]=true;}
                if(type==8&&n!=1)return true;}
            at+=count+1;
        }
        if(written!=0xf0000||instructions+writes+(grade==ReactiveGrade::Binary?6u:12u)>512)return true;
        DWORD shadow=32,scratch=32;for(DWORD n=32;n>0;--n)if(!used[n-1]){if(shadow==32)shadow=n-1;else{scratch=n-1;break;}}
        if(scratch==32)return true;
        const auto reg=[](DWORD type,DWORD index){return 0x80000000u|((type&7)<<28)|((type&24)<<8)|index;};
        const auto dst=[&](DWORD type,DWORD index,DWORD mask){return reg(type,index)|(mask<<16);};
        const auto src=[&](DWORD type,DWORD index,DWORD component){return reg(type,index)|((component*0x55)<<16);};
        const auto c=output.constant;std::vector<DWORD> code;code.reserve(bytes/4+40);code.push_back(word(0));
        for(size_t at=1;at<bytes/4-1;){const auto op=word(at)&65535;const size_t count=op==65534?(word(at)>>16)&32767:(word(at)>>24)&15;
            if(at==first){DWORD scale_bits=0;if(grade!=ReactiveGrade::Binary){if(!(scale>0.0f&&scale<=1.0f))return false;std::memcpy(&scale_bits,&scale,4);}
                const DWORD definition[]{0x05000051,dst(2,c,15),0x3f800000,scale_bits,0x40400000,0x7f7fffff};code.insert(code.end(),std::begin(definition),std::end(definition));}
            for(size_t n=0;n<=count;++n)code.push_back(word(at+n));
            if(op!=65534&&op!=31&&op!=47&&op!=48&&op!=81&&op!=65&&count&&kind(word(at+1))==8&&(word(at+1)&2047)==0){code.push_back(word(at));code.push_back((word(at+1)&~(0x70001800u|2047u))|reg(0,shadow));for(size_t n=2;n<=count;++n)code.push_back(word(at+n));}
            at+=count+1;
        }
        const bool additive=grade==ReactiveGrade::AddRgb||grade==ReactiveGrade::AddRgbAlpha;
        std::vector<DWORD> tail{0x02000023,dst(0,scratch,15),reg(0,shadow)|0xe40000};          // abs scratch, shadow
        if(additive){                                                                          // shadow.y = max|rgb| (*|a|)
            tail.insert(tail.end(),{0x0300000b,dst(0,shadow,2),src(0,scratch,0),src(0,scratch,1),
                                    0x0300000b,dst(0,shadow,2),src(0,shadow,1),src(0,scratch,2)});
            if(grade==ReactiveGrade::AddRgbAlpha)tail.insert(tail.end(),{0x03000005,dst(0,shadow,2),src(0,shadow,1),src(0,scratch,3)});
        }
        tail.insert(tail.end(),{
            0x0300000c,dst(0,scratch,7),reg(0,scratch)|0xe40000,src(2,c,3),                    // finite rgb flags
            0x03000008,dst(0,scratch,1),reg(0,scratch)|0xe40000,src(2,c,0),
            0x03000002,dst(0,scratch,1),src(0,scratch,0),src(2,c,2)|0x01000000});
        if(grade==ReactiveGrade::Binary)
            tail.insert(tail.end(),{0x04000058,dst(0,shadow,1),src(0,scratch,3)|0x01000000,src(2,c,1),src(2,c,0)});
        else                                                                                   // shadow.x = saturate(base) * scale
            // Saturate before scaling: additive glow has HDR colour, so the scale
            // must be an upper bound, not a factor applied before saturation.
            tail.insert(tail.end(),{0x02000001,dst(0,shadow,1)|0x00100000,additive?src(0,shadow,1):src(0,scratch,3),
                                    0x03000005,dst(0,shadow,1),src(0,shadow,0),src(2,c,1)});
        // Alpha-weighted grades (particles): non-finite colour counts as the
        // brightest graded value, saturate(|alpha|*FLT_MAX)*scale: 0 for zero
        // alpha, else the particle cap. S7's soft particles emit NaN/inf colour
        // on large areas (Whitewater Falls); a fully reactive value removed all
        // history there although the 8-bit blend shows ordinary smoke.
        const bool alpha_weighted=grade==ReactiveGrade::Alpha||grade==ReactiveGrade::AddRgbAlpha;
        if(alpha_weighted)tail.insert(tail.end(),{0x03000005,dst(0,shadow,4)|0x00100000,src(0,scratch,3),src(2,c,3),
                                                  0x03000005,dst(0,shadow,4),src(0,shadow,2),src(2,c,1)});
        tail.insert(tail.end(),{0x04000058,dst(8,output.target,15),src(0,scratch,0),src(0,shadow,0),alpha_weighted?src(0,shadow,2):src(2,c,0),0xffff});
        code.insert(code.end(),tail.begin(),tail.end());if(code.size()*4>65536)return true;
        output.code=std::move(code);output.zero_alpha_noop=true;return true;
    }catch(...){return true;}
}
}
