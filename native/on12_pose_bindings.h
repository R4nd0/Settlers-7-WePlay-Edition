#pragma once
#include "on12_pose_history.h"
#include <d3d9.h>
#include <vector>

namespace On12Graphics {
struct PoseBindings {
    std::array<bool,256> floats{};std::array<bool,16> integers{},booleans{};DWORD samplers=0;
    bool Load(const void* opaque,size_t bytes,bool require_table=true){
        *this={};if(!opaque||bytes<16||bytes>65536||bytes%4)return false;const auto* data=static_cast<const unsigned char*>(opaque);
        auto u32=[&](size_t at){DWORD v=0;std::memcpy(&v,data+at,4);return v;};auto u16=[&](size_t at){WORD v=0;std::memcpy(&v,data+at,2);return v;};
        const auto version=u32(0);if(version!=D3DVS_VERSION(3,0)&&version!=D3DPS_VERSION(3,0))return false;bool table=false;
        for(size_t at=4;at<bytes;){const auto token=u32(at),op=token&0xffff;if(token==0xffff)return at==bytes-4&&(!require_table||table);
            const size_t count=op==D3DSIO_COMMENT?(token>>16)&0x7fff:(token>>24)&15;if(count>(bytes-at-4)/4)return false;
            if(op==D3DSIO_COMMENT&&count&&u32(at+4)==0x42415443){
                if(table||count<8)return false;table=true;const size_t base=at+8,length=(count-1)*4;
                if(u32(base)!=28||u32(base+8)!=version)return false;const auto n=u32(base+12),offset=u32(base+16);
                if(n>256||(n&&(offset<28||offset>length||n>(length-offset)/20)))return false;
                for(DWORD i=0;i<n;++i){const size_t item=base+offset+i*20;const auto set=u16(item+4),start=u16(item+6),size=u16(item+8);
                    if(!size||set>3)return false;const UINT capacity=set==2?256:16;if(start>=capacity||size>capacity-start)return false;
                    for(UINT r=start;r<static_cast<UINT>(start)+size;++r){if(set==2)floats[r]=true;else if(set==1)integers[r]=true;else if(set==0)booleans[r]=true;}
                }
            }else if(op==D3DSIO_DCL&&count==2){const auto reg=u32(at+8),type=((reg&D3DSP_REGTYPE_MASK)>>D3DSP_REGTYPE_SHIFT)|((reg&D3DSP_REGTYPE_MASK2)>>D3DSP_REGTYPE_SHIFT2);
                if(type==D3DSPR_SAMPLER){const auto index=reg&D3DSP_REGNUM_MASK;if(index>=16)return false;samplers|=1u<<index;}}
            at+=(count+1)*4;
        }return false;
    }
    ShaderPose Canonical(const ShaderPose& input)const {
        ShaderPose result;for(UINT r=0;r<256;++r)if(floats[r])std::memcpy(result.floats.data()+r*4,input.floats.data()+r*4,16);
        for(UINT r=0;r<16;++r){if(integers[r])std::memcpy(result.integers.data()+r*4,input.integers.data()+r*4,16);if(booleans[r])result.booleans[r]=input.booleans[r]?1:0;}return result;
    }
    bool Matches(const ShaderPose& logical,const ShaderPose& physical,UINT projection,float jitter_x,float jitter_y,UINT width,UINT height)const {
        auto expected=Canonical(logical);const auto actual=Canonical(physical);
        if(projection){if((projection!=12&&projection!=64)||!width||!height)return false;
            for(UINT c=0;c<4;++c){const auto r=projection+c;if(!floats[r])return false;
                if(jitter_x)expected.floats[r*4]+=2*jitter_x/static_cast<float>(width)*expected.floats[r*4+3];
                if(jitter_y)expected.floats[r*4+1]-=2*jitter_y/static_cast<float>(height)*expected.floats[r*4+3];}}
        else if(jitter_x||jitter_y)return false;
        return !std::memcmp(expected.floats.data(),actual.floats.data(),sizeof(expected.floats))
            &&!std::memcmp(expected.integers.data(),actual.integers.data(),sizeof(expected.integers))
            &&expected.booleans==actual.booleans;
    }
};

// Freeze the declared register ranges once per shader pair. Compare observed
// values directly instead of constructing two padded 4 KiB canonical poses for
// every draw. Projection arithmetic and bitwise equality remain identical.
class CompiledPoseBindings {
public:
    explicit CompiledPoseBindings(const PoseBindings& bindings):observed_(bindings.floats){
        for(UINT n=0;n<256;++n)if(bindings.floats[n]){
            if(float_count_&&floats_[float_count_-1].first+floats_[float_count_-1].count==n)++floats_[float_count_-1].count;
            else floats_[float_count_++]={n,1};
        }
        for(UINT n=0;n<16;++n){if(bindings.integers[n])integers_[integer_count_++]=n;if(bindings.booleans[n])booleans_[boolean_count_++]=n;}
    }
    ShaderPose Canonical(const ShaderPose& input)const {
        ShaderPose result;
        for(UINT n=0;n<float_count_;++n){const auto r=floats_[n];std::memcpy(result.floats.data()+r.first*4,input.floats.data()+r.first*4,r.count*16);}
        for(UINT n=0;n<integer_count_;++n){const auto r=integers_[n];std::memcpy(result.integers.data()+r*4,input.integers.data()+r*4,16);}
        for(UINT n=0;n<boolean_count_;++n){const auto r=booleans_[n];result.booleans[r]=input.booleans[r]?1:0;}
        return result;
    }
    bool Matches(const ShaderPose& logical,const ShaderPose& physical,UINT projection,float jx,float jy,UINT width,UINT height)const {
        if(projection){if((projection!=12&&projection!=64)||!width||!height)return false;for(UINT r=projection;r<projection+4;++r)if(!observed_[r])return false;}
        else if(jx||jy)return false;
        for(UINT n=0;n<float_count_;++n){const auto span=floats_[n];const UINT end=span.first+span.count;
            if(!projection||end<=projection||span.first>=projection+4){if(std::memcmp(logical.floats.data()+span.first*4,physical.floats.data()+span.first*4,span.count*16))return false;continue;}
            if(span.first<projection&&std::memcmp(logical.floats.data()+span.first*4,physical.floats.data()+span.first*4,(projection-span.first)*16))return false;
            if(end>projection+4&&std::memcmp(logical.floats.data()+(projection+4)*4,physical.floats.data()+(projection+4)*4,(end-projection-4)*16))return false;
        }
        if(projection)for(UINT r=projection;r<projection+4;++r){std::array<float,4> expected;std::memcpy(expected.data(),logical.floats.data()+r*4,16);
            if(jx)expected[0]+=2*jx/static_cast<float>(width)*expected[3];
            if(jy)expected[1]-=2*jy/static_cast<float>(height)*expected[3];
            if(std::memcmp(expected.data(),physical.floats.data()+r*4,16))return false;
        }
        for(UINT n=0;n<integer_count_;++n){const auto r=integers_[n];if(std::memcmp(logical.integers.data()+r*4,physical.integers.data()+r*4,16))return false;}
        for(UINT n=0;n<boolean_count_;++n){const auto r=booleans_[n];if(!!logical.booleans[r]!=!!physical.booleans[r])return false;}
        return true;
    }
private:
    struct Range{UINT first=0,count=0;};std::array<Range,256> floats_{};std::array<bool,256> observed_{};
    std::array<UINT,16> integers_{},booleans_{};UINT float_count_=0,integer_count_=0,boolean_count_=0;
};

// Explicit opt-in for constant-addressed previous-pose texture reads. Every
// texture fetch must address a literal texel centre; dynamic/relative programs
// retain the texture path. Slots are outside both CTAB inputs and every original
// constant operand. The caller uploads the same packed float4 bytes and restores
// the complete logical vertex constants after the original draw.
class PreviousPoseConstants {
public:
    struct Binding{UINT texel=0,constant=0;};
    const std::vector<Binding>& Bindings()const{return bindings_;}
    bool Build(const std::vector<DWORD>& source,std::vector<DWORD>& output)noexcept {
        bindings_.clear();output.clear();
        try{
            PoseBindings declared;if(!declared.Load(source.data(),source.size()*4))return false;
            auto occupied=declared.floats;std::array<std::array<float,4>,256> definitions{};std::array<bool,256> defined{};
            struct Instruction{size_t at=0,count=0;DWORD op=0;};std::vector<Instruction> instructions;
            const auto kind=[](DWORD token){return ((token>>28)&7)|((token>>8)&24);};bool enabled=false,executing=false;
            for(size_t at=1;at<source.size();){const auto token=source[at],op=token&65535;
                if(token==65535){if(at+1!=source.size())return false;break;}
                const size_t count=op==65534?(token>>16)&32767:(token>>24)&15;if(count>source.size()-at-1)return false;
                instructions.push_back({at,count,op});
                if(op==65534){if(count&&source[at+1]==0x43503753u){if(enabled||count!=3||source[at+2]!=1||source[at+3]!=1)return false;enabled=true;}}
                else {
                    const bool setup=op==31||op==47||op==48||op==81;if(setup&&executing)return false;if(!setup)executing=true;
                    if((op==81||op==48)&&count!=5)return false;if(op==47&&count!=2)return false;if(op==31&&count!=2)return false;
                    const size_t first=op==31?2:1,last=(op==81||op==48||op==47)?1:count;
                    for(size_t n=first;n<=last;++n){const auto parameter=source[at+n],type=kind(parameter),index=parameter&2047;
                        if(!(parameter&0x80000000u))return false;
                        if(type==2){if(index>=256||(parameter&8192))return false;occupied[index]=true;}
                        if(type==10&&index==3&&!(op==31&&n==2)&&(!(op==95&&n==3)||(parameter&~(0x70001800u|2047u))!=0x80e40000u))return false;
                    }
                    if(op==81){const auto parameter=source[at+1],index=parameter&2047;if(kind(parameter)!=2||index>=256||defined[index])return false;
                        std::memcpy(definitions[index].data(),source.data()+at+2,16);defined[index]=true;}
                }
                at+=count+1;
            }
            if(!enabled)return false;
            std::vector<std::pair<size_t,UINT>> replacements;
            for(const auto& instruction:instructions){if(instruction.op!=95||instruction.count!=3||kind(source[instruction.at+3])!=10||(source[instruction.at+3]&2047)!=3)continue;
                const auto coordinate=source[instruction.at+2],index=coordinate&2047;
                if(source[instruction.at]!=0x0300005fu||kind(coordinate)!=2||index>=256||!defined[index]||(coordinate&0x0f002000u))return false;
                std::array<float,4> sample{};for(UINT c=0;c<4;++c)sample[c]=definitions[index][(coordinate>>(16+c*2))&3];
                if(!FinitePoseFloats(sample.data(),4)||sample[0]<0||sample[0]>=1||sample[1]!=.5f||sample[3]!=0)return false;
                const float position=sample[0]*288.f;const auto texel=static_cast<UINT>(position);
                if(texel>=288||std::fabs(position-(static_cast<float>(texel)+.5f))>.0001f)return false;
                UINT slot=256;for(const auto& binding:bindings_)if(binding.texel==texel){slot=binding.constant;break;}
                if(slot==256){for(UINT n=256;n>0;--n)if(!occupied[n-1]){slot=n-1;break;}if(slot==256)return false;occupied[slot]=true;bindings_.push_back({texel,slot});}
                replacements.push_back({instruction.at,slot});
            }
            if(replacements.empty())return false;
            std::vector<DWORD> pending;pending.reserve(source.size());pending.push_back(source[0]);size_t replacement=0;
            for(const auto& instruction:instructions){const auto at=instruction.at;
                if(instruction.op==31&&kind(source[at+2])==10&&(source[at+2]&2047)==3)continue;
                if(replacement<replacements.size()&&replacements[replacement].first==at){pending.insert(pending.end(),{0x02000001u,source[at+1],0xa0e40000u|replacements[replacement].second});++replacement;}
                else pending.insert(pending.end(),source.begin()+at,source.begin()+at+instruction.count+1);
            }
            pending.push_back(65535);output.swap(pending);return true;
        }catch(...){bindings_.clear();output.clear();return false;}
    }
private:std::vector<Binding> bindings_;
};

// Compile an immutable shader declaration once. Material identity retains every
// declared application value and its numeric guards, without storing the zero
// padding of unused register banks in every ordered-map key.
class MaterialPoseBindings {
public:
    explicit MaterialPoseBindings(const PoseBindings& bindings){
        for(UINT n=0;n<256;++n)if(bindings.floats[n]){
            masks_[n/32]|=1u<<(n%32);bytes_+=16;
            if(float_count_&&floats_[float_count_-1].first+floats_[float_count_-1].count==n)++floats_[float_count_-1].count;
            else floats_[float_count_++]={n,1};
        }
        for(UINT n=0;n<16;++n){
            if(bindings.integers[n]){masks_[8]|=1u<<n;integers_[integer_count_++]=n;bytes_+=16;}
            if(bindings.booleans[n]){masks_[8]|=1u<<(n+16);booleans_[boolean_count_++]=n;bytes_+=4;}
        }
    }
    bool Key(const ShaderPose& pose,std::vector<unsigned char>& output)const {
        output.clear();
        for(UINT n=0;n<float_count_;++n)if(!FinitePoseFloats(pose.floats.data()+floats_[n].first*4,floats_[n].count*4))return false;
        for(UINT n=0;n<integer_count_;++n)for(UINT c=0;c<4;++c){const auto value=pose.integers[integers_[n]*4+c];if(value<-16777216||value>16777216)return false;}
        output.resize(bytes_);auto* cursor=output.data();std::memcpy(cursor,masks_.data(),sizeof(masks_));cursor+=sizeof(masks_);
        for(UINT n=0;n<float_count_;++n){const auto bytes=floats_[n].count*16;std::memcpy(cursor,pose.floats.data()+floats_[n].first*4,bytes);cursor+=bytes;}
        for(UINT n=0;n<integer_count_;++n){std::memcpy(cursor,pose.integers.data()+integers_[n]*4,16);cursor+=16;}
        for(UINT n=0;n<boolean_count_;++n){const std::uint32_t value=pose.booleans[booleans_[n]]?1:0;std::memcpy(cursor,&value,4);cursor+=4;}
        return true;
    }
private:
    struct Range{UINT first=0,count=0;};
    std::array<Range,256> floats_{};std::array<UINT,16> integers_{},booleans_{};std::array<std::uint32_t,9> masks_{};
    UINT float_count_=0,integer_count_=0,boolean_count_=0;size_t bytes_=sizeof(masks_);
};
}
