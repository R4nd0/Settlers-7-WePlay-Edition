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
                    if(!projection)return false;observed_=declared;retained_=retained;ready_=true;return true;
                }
                at+=(count+1)*4;
            }return false;
        }catch(...){*this={};return false;}
    }
    bool Key(const ShaderPose& pose,std::vector<unsigned char>& output)const noexcept {
        output.clear();if(!ready_)return false;try {
            for(UINT r=0;r<256;++r)if(observed_.floats[r])for(UINT c=0;c<4;++c)if(!std::isfinite(pose.floats[r*4+c]))return false;
            for(UINT r=0;r<16;++r)if(observed_.integers[r])for(UINT c=0;c<4;++c)if(pose.integers[r*4+c]<-16777216||pose.integers[r*4+c]>16777216)return false;
            size_t bytes=0;for(const auto r:retained_.floats)bytes+=r?16:0;for(const auto r:retained_.integers)bytes+=r?16:0;for(const auto r:retained_.booleans)bytes+=r?4:0;output.reserve(bytes);
            const auto append=[&](const void* value,size_t size){const auto* data=static_cast<const unsigned char*>(value);output.insert(output.end(),data,data+size);};
            for(UINT r=0;r<256;++r)if(retained_.floats[r])append(pose.floats.data()+r*4,16);
            for(UINT r=0;r<16;++r)if(retained_.integers[r])append(pose.integers.data()+r*4,16);
            for(UINT r=0;r<16;++r)if(retained_.booleans[r]){const std::int32_t value=pose.booleans[r]?1:0;append(&value,4);}return true;
        }catch(...){output.clear();return false;}
    }
    bool Ready()const noexcept{return ready_;}
    const PoseBindings& Retained()const noexcept{return retained_;}
private:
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
};
}
