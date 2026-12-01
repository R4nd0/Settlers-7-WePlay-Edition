#pragma once
#include "water_on12_identity.h"
#include "on12_alpha_history_policy.h"
#include "on12_colour_motion_policy.h"
#include <vector>
#include <array>

namespace On12Graphics {
struct MotionShaderAsset {
    std::string vertex_key,pixel_key;
    std::vector<DWORD> vertex,pixel;
    DWORD target=0,raster=0,confidence=0,previous_sampler=0;
    bool executable_keys=false;
    bool alpha_history=false;
    bool colour_motion=false;DWORD reactive_target=0;AlphaDependencies coverage;std::vector<DWORD> coverage_vertex;
};
inline bool ExecutableShaderKey(const void* opaque,size_t bytes,std::string& key){
    if(!opaque||bytes<16||bytes>65536||bytes%4)return false;const auto* data=static_cast<const unsigned char*>(opaque);
    const auto word=[&](size_t at){DWORD value=0;std::memcpy(&value,data+at*4,4);return value;};
    const auto version=word(0);if(version!=0xfffe0300u&&version!=0xffff0300u)return false;
    std::vector<DWORD> code;code.reserve(bytes/4);code.push_back(version);
    for(size_t at=1;at<bytes/4;){const auto token=word(at),op=token&0xffff;
        if(token==0xffff){if(at!=bytes/4-1)return false;code.push_back(token);return WaterOn12Identity::Hash(code.data(),static_cast<ULONG>(code.size()*4),key);}
        const size_t count=op==0xfffe?(token>>16)&0x7fff:(token>>24)&15;if(count>bytes/4-at-1)return false;
        if(op!=0xfffe)for(size_t n=0;n<=count;++n)code.push_back(word(at+n));at+=count+1;
    }return false;
}
// Metadata describes a prepared shader pair, never object/motion/reactive proof.
// The lab deployment still pins the complete asset file through its manifest.
class MotionShaderAssets {
public:
    bool Load(const void* bytes,size_t size)noexcept {
        entries_.clear();fingerprint_.clear();
        try {
            if(!bytes||size<52||size>16*1024*1024)return false;
            const auto* data=static_cast<const unsigned char*>(bytes);
            auto word=[&](size_t at){DWORD value=0;std::memcpy(&value,data+at,4);return value;};
            const DWORD count=word(12);
            const auto version=word(8);
            if(std::memcmp(data,"S7MOTN1\0",8)||(version!=1&&version!=2&&version!=3)||!count||count>256||word(16)!=size-52)return false;
            std::string digest;
            if(!WaterOn12Identity::Hash(data+52,static_cast<ULONG>(size-52),digest)||digest!=Hex(data+20))return false;
            std::vector<MotionShaderAsset> pending;pending.reserve(count);size_t at=52;
            for(DWORD n=0;n<count;++n){
                if(at>size||size-at<96)return false;
                MotionShaderAsset entry;entry.vertex_key=Hex(data+at);entry.pixel_key=Hex(data+at+32);
                const auto vertex_bytes=word(at+64),pixel_bytes=word(at+68);
                entry.target=word(at+72);entry.raster=word(at+76);entry.confidence=word(at+80);entry.previous_sampler=word(at+84);
                entry.executable_keys=word(at+88)==7;
                const auto policy=word(at+92);entry.alpha_history=(policy&1)!=0;entry.colour_motion=(policy&2)!=0;
                if((word(at+88)!=3&&word(at+88)!=7)||(version==1?policy!=0:version==2?policy>1:(policy!=0&&policy!=1&&policy!=3))||entry.target<1||entry.target>3||entry.raster>=224||entry.confidence>=224
                    ||entry.raster==entry.confidence||entry.previous_sampler!=3||entry.vertex_key==std::string(64,'0')||entry.pixel_key==std::string(64,'0'))return false;
                for(const auto& prior:pending)if(prior.vertex_key==entry.vertex_key&&prior.pixel_key==entry.pixel_key)return false;
                at+=96;if(vertex_bytes>size-at||pixel_bytes>size-at-vertex_bytes)return false;
                if(!Program(data+at,vertex_bytes,true,entry.vertex)||!Program(data+at+vertex_bytes,pixel_bytes,false,entry.pixel))return false;
                if(entry.colour_motion){if(entry.target!=1||!ColourMotionPolicy(entry.pixel,entry.target,entry.raster,entry.confidence,entry.reactive_target,entry.coverage,&entry.coverage_vertex)||entry.reactive_target!=2)return false;}
                else if(entry.alpha_history&&!AlphaHistoryPolicy(entry.pixel,entry.target,entry.confidence))return false;
                at+=static_cast<size_t>(vertex_bytes)+pixel_bytes;pending.push_back(std::move(entry));
            }
            if(at!=size)return false;entries_.swap(pending);fingerprint_=digest;return true;
        }catch(...){entries_.clear();fingerprint_.clear();return false;}
    }
    const MotionShaderAsset* Find(const std::string& vertex,const std::string& pixel,bool executable=false)const noexcept {
        for(const auto& entry:entries_)if(entry.executable_keys==executable&&entry.vertex_key==vertex&&entry.pixel_key==pixel)return &entry;return nullptr;
    }
    const MotionShaderAsset* Find(const std::array<unsigned char,32>& vertex,const std::array<unsigned char,32>& pixel,bool executable=true)const {
        return Find(Hex(vertex.data()),Hex(pixel.data()),executable);
    }
    bool HasExecutableKeys()const noexcept {for(const auto& entry:entries_)if(entry.executable_keys)return true;return false;}
    const std::string& Fingerprint()const noexcept {return fingerprint_;}
    size_t Size()const noexcept {return entries_.size();}
    size_t ColourSize()const noexcept {size_t count=0;for(const auto& entry:entries_)if(entry.colour_motion)++count;return count;}
private:
    static std::string Hex(const unsigned char* data){const char* digits="0123456789abcdef";std::string result;result.reserve(64);
        for(size_t n=0;n<32;++n){result+=digits[data[n]>>4];result+=digits[data[n]&15];}return result;}
    static bool Program(const unsigned char* data,size_t size,bool vertex,std::vector<DWORD>& output){
        if(size<16||size>65536||size%4)return false;DWORD first=0,last=0;std::memcpy(&first,data,4);std::memcpy(&last,data+size-4,4);
        if(first!=(vertex?0xfffe0300u:0xffff0300u)||last!=0xffff)return false;output.resize(size/4);std::memcpy(output.data(),data,size);return true;
    }
    std::vector<MotionShaderAsset> entries_;
    std::string fingerprint_;
};
}
