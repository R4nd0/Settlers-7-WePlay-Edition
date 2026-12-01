#pragma once
#include "on12_pose_bindings.h"
#include <string>

namespace On12Graphics {
// A render-surface identity supplements, rather than invents, application IDs.
// Geometry lifetime/content, topology, exact shader and material remain part of
// the history key. Placement constants distinguish reused meshes; camera and
// known deformation constants stay in the previous pose, not in that identity.
class PlacementBindings {
public:
    bool Load(const void* opaque,size_t bytes)noexcept {
        *this={};try {
            PoseBindings declared;if(!declared.Load(opaque,bytes)||!opaque)return false;
            const auto* data=static_cast<const unsigned char*>(opaque);
            const auto word=[&](size_t at){DWORD value=0;std::memcpy(&value,data+at,4);return value;};
            if(word(0)!=D3DVS_VERSION(3,0))return false;
            for(size_t at=4;at<bytes;){const auto token=word(at),op=token&0xffff;
                if(token==0xffff)break;const size_t count=op==0xfffe?(token>>16)&0x7fff:(token>>24)&15;
                if(op==0xfffe&&count&&word(at+4)==0x42415443){
                    const size_t base=at+8,length=(count-1)*4;const auto entries=word(base+12),offset=word(base+16);
                    const auto u16=[&](size_t position){WORD value=0;std::memcpy(&value,data+base+position,2);return value;};
                    PoseBindings seen,retained;std::vector<std::string> names;bool projection=false;
                    for(DWORD n=0;n<entries;++n){const size_t item=offset+n*20;
                        const auto name_offset=word(base+item),type_offset=word(base+item+12);
                        const auto set=u16(item+4),first=u16(item+6),size=u16(item+8);
                        if(set>2||name_offset<28||name_offset>=length||type_offset<28||type_offset>length||length-type_offset<16)return false;
                        size_t end=name_offset;for(;end<length&&end-name_offset<256&&data[base+end];++end){const auto c=data[base+end];
                            if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||c=='$'||(end>name_offset&&((c>='0'&&c<='9')||c=='.'||c=='['||c==']'))))return false;}
                        if(end==name_offset||end==length||end-name_offset>=256)return false;
                        std::string name(reinterpret_cast<const char*>(data+base+name_offset),end-name_offset);
                        for(const auto& prior:names)if(prior==name)return false;names.push_back(name);
                        const auto kind=u16(type_offset),type=u16(type_offset+2),rows=u16(type_offset+4),columns=u16(type_offset+6),elements=u16(type_offset+8),members=u16(type_offset+10);
                        if(kind>3||!rows||rows>4||!columns||columns>4||!elements||elements>256||members
                            ||type!=(set==2?3:set==1?2:1)||size!=elements*(kind<2?1:kind==2?rows:columns))return false;
                        const bool main=name=="g_VSMainViewProjectionMatrix";
                        if(main&&(set!=2||first!=12||size!=4||kind!=3||rows!=4||columns!=4||elements!=1))return false;
                        projection|=main;
                        const bool transient=set==2&&(main||Transient(name,first,size));
                        for(UINT r=first;r<static_cast<UINT>(first)+size;++r){
                            if(set==2){if(seen.floats[r])return false;seen.floats[r]=true;retained.floats[r]=!transient;}
                            else if(set==1){if(seen.integers[r])return false;seen.integers[r]=retained.integers[r]=true;}
                            else {if(seen.booleans[r])return false;seen.booleans[r]=retained.booleans[r]=true;}
                        }
                    }
                    if(!projection)return false;observed_=declared;retained_=retained;Compile();ready_=true;return true;
                }
                at+=(count+1)*4;
            }return false;
        }catch(...){*this={};return false;}
    }
    bool Key(const ShaderPose& pose,std::vector<unsigned char>& output)const noexcept {
        output.clear();if(!ready_)return false;try {
            for(const auto& range:observed_float_ranges_)if(!FinitePoseFloats(pose.floats.data()+range.first*4,range.count*4))return false;
            for(const auto r:observed_integers_)for(UINT c=0;c<4;++c)if(pose.integers[r*4+c]<-16777216||pose.integers[r*4+c]>16777216)return false;
            output.resize(key_bytes_);auto* destination=output.data();
            for(const auto& range:retained_float_ranges_){const auto bytes=range.count*16;std::memcpy(destination,pose.floats.data()+range.first*4,bytes);destination+=bytes;}
            for(const auto r:retained_integers_){std::memcpy(destination,pose.integers.data()+r*4,16);destination+=16;}
            for(const auto r:retained_booleans_){const std::int32_t value=pose.booleans[r]?1:0;std::memcpy(destination,&value,4);destination+=4;}return true;
        }catch(...){output.clear();return false;}
    }
    bool Ready()const noexcept{return ready_;}
    const PoseBindings& Retained()const noexcept{return retained_;}
private:
    struct Range{UINT first,count;};
    void Compile(){
        // Declarations are immutable after Load. Keep the legacy key byte order
        // and all validation, including transient camera/deformation values.
        const auto ranges=[](const auto& mask,std::vector<Range>& output){
            for(UINT r=0;r<256;++r)if(mask[r]){
                if(!output.empty()&&output.back().first+output.back().count==r)++output.back().count;
                else output.push_back({r,1});}};
        ranges(observed_.floats,observed_float_ranges_);ranges(retained_.floats,retained_float_ranges_);
        for(const auto& range:retained_float_ranges_)key_bytes_+=range.count*16;
        for(UINT r=0;r<16;++r){
            if(observed_.integers[r])observed_integers_.push_back(r);
            if(retained_.integers[r]){retained_integers_.push_back(r);key_bytes_+=16;}
            if(retained_.booleans[r]){retained_booleans_.push_back(r);key_bytes_+=4;}}
    }
    static bool Transient(const std::string& name,UINT first,UINT size){
        if(size==1){
            if((name=="g_VSCamera"&&first==17)||(name=="g_VSEye"&&first==16)
                ||(name=="g_vCameraAngles"&&first==72)||(name=="g_fCameraAzimuth"&&first==71)||(name=="g_vCameraAzimuthTrig"&&first==73))return true;
            if((name=="g_Wind"&&(first==43||first==74||first==75))||(name=="g_VSWindParam"&&first==44)
                ||(name=="g_MainAnimation"&&(first==75||first==94))||(name=="g_DetailAnimation"&&(first==76||first==95))
                ||(name=="g_Timer"&&(first==63||first==68)))return true;
        }
        return ((name=="g_SkinningMatrixArray"||name=="g_Bones")&&first==80&&size==150)
            ||(name=="g_WindMatrixArray"&&first==120&&size==32)||(name=="g_LeafAngleArray"&&first==97&&size==8);
    }
    PoseBindings observed_,retained_;bool ready_=false;
    std::vector<Range> observed_float_ranges_,retained_float_ranges_;
    std::vector<UINT> observed_integers_,retained_integers_,retained_booleans_;size_t key_bytes_=0;
};
}
