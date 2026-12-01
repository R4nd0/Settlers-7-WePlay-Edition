#pragma once
#include "on12_motion_assets.h"
#include <algorithm>
#include <cmath>

namespace On12Graphics {
class ReactiveSources {
public:
    // StaticBlend: blended passes onto static geometry (terrain layers, ground
    // and building decals). Their motion is the base pass's; no reactive mask.
    enum Role:DWORD {Unknown=0,Water=1,MainColourAnchor=2,ColourMotion=3,StaticBlend=4};
    struct Pair {std::array<unsigned char,32> vertex{},pixel{};DWORD role=Unknown;};
    bool Load(const void* opaque,size_t bytes)noexcept {
        pairs_.clear();try{
            if(!opaque||bytes<52||bytes>52+1024*68)return false;const auto* data=static_cast<const unsigned char*>(opaque);
            const auto word=[&](size_t at){DWORD value=0;std::memcpy(&value,data+at,4);return value;};
            const auto count=word(12);std::string digest;
            if(std::memcmp(data,"S7REACT1",8)||word(8)!=1||!count||count>1024||word(16)!=count*68||bytes!=52+count*68
                ||!WaterOn12Identity::Hash(data+52,static_cast<ULONG>(bytes-52),digest)||digest!=Hex(data+20))return false;
            std::vector<Pair> pending;pending.reserve(count);
            for(DWORD n=0;n<count;++n){Pair pair;const auto* row=data+52+n*68;std::memcpy(pair.vertex.data(),row,32);std::memcpy(pair.pixel.data(),row+32,32);pair.role=word(52+n*68+64);
                if((pair.role!=Water&&pair.role!=MainColourAnchor&&pair.role!=ColourMotion&&pair.role!=StaticBlend)||!Nonzero(pair.vertex)||!Nonzero(pair.pixel))return false;
                if(!pending.empty()&&!Less(pending.back(),pair))return false;pending.push_back(pair);
            }
            pairs_.swap(pending);return true;
        }catch(...){pairs_.clear();return false;}
    }
    DWORD Find(const std::array<unsigned char,32>& vertex,const std::array<unsigned char,32>& pixel)const noexcept {
        for(const auto& pair:pairs_)if(pair.vertex==vertex&&pair.pixel==pixel)return pair.role;return Unknown;
    }
    size_t Size()const noexcept{return pairs_.size();}
    bool Has(DWORD role)const noexcept{for(const auto& pair:pairs_)if(pair.role==role)return true;return false;}
private:
    static bool Nonzero(const std::array<unsigned char,32>& key){for(const auto c:key)if(c)return true;return false;}
    static bool Less(const Pair& a,const Pair& b){return a.vertex==b.vertex?a.pixel<b.pixel:a.vertex<b.vertex;}
    static std::string Hex(const unsigned char* data){const char* digits="0123456789abcdef";std::string out;out.reserve(64);
        for(size_t n=0;n<32;++n){out+=digits[data[n]>>4];out+=digits[data[n]&15];}return out;}
    std::vector<Pair> pairs_;
};

// A source role and dimensions alone never select the main colour surface.
// Its anchor must use the already observed main-depth camera. Competing
// anchors or transparency before that anchor invalidate the entire frame.
class ReactiveSelection {
public:
    using Camera=std::array<float,16>;
    struct Draw {std::uint64_t resource=0;DWORD role=0;bool full=false,geometry=false,blend=false,camera_known=false;Camera camera{};};
    void Begin(std::uint64_t frame){frame_=frame;colour_=0;camera_={};camera_known_=false;valid_=frame!=0;before_.clear();}
    bool Depth(const Camera& camera){
        if(!valid_||!Finite(camera))return valid_=false;
        if(camera_known_&&std::memcmp(camera_.data(),camera.data(),sizeof(camera)))return valid_=false;
        camera_=camera;camera_known_=true;return true;
    }
    bool Observe(const Draw& draw){
        if(!valid_||!draw.full||!draw.resource)return false;
        if(draw.role==ReactiveSources::MainColourAnchor&&draw.geometry&&draw.camera_known&&camera_known_
            &&!std::memcmp(camera_.data(),draw.camera.data(),sizeof(camera_))){
            if(colour_&&colour_!=draw.resource){valid_=false;return false;}
            colour_=draw.resource;
            if(std::find(before_.begin(),before_.end(),colour_)!=before_.end()){valid_=false;return false;}
        }
        const bool candidate=draw.blend||draw.role==ReactiveSources::Water||draw.role==ReactiveSources::ColourMotion;
        if(!colour_&&candidate){if(std::find(before_.begin(),before_.end(),draw.resource)==before_.end()){
                if(before_.size()>=64)valid_=false;else before_.push_back(draw.resource);}return false;}
        return valid_&&candidate&&colour_==draw.resource;
    }
    void Invalidate(){valid_=false;}
    bool Selected()const{return valid_&&camera_known_&&colour_&&frame_;}
    bool MainCamera(const Camera& camera)const{return Selected()&&!std::memcmp(camera_.data(),camera.data(),sizeof(camera_));}
    std::uint64_t Colour()const{return colour_;}
private:
    static bool Finite(const Camera& camera){bool nonzero=false;for(const auto value:camera){if(!std::isfinite(value))return false;nonzero|=value!=0;}return nonzero;}
    std::uint64_t frame_=0,colour_=0;Camera camera_{};bool camera_known_=false,valid_=false;std::vector<std::uint64_t> before_;
};
}
