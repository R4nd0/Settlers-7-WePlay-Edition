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
    // Diagnostic: why the last frame lost its selection (0 = none) and how many
    // anchor draws it saw. 1 camera changed, 2 competing anchor, 3 anchor target
    // already used by transparency, 4 too many early targets, 5 host invalidation.
    void Begin(std::uint64_t frame){frame_=frame;colour_=0;camera_={};camera_known_=false;valid_=frame!=0;before_.clear();provisional_=0;reset_=false;reason_=0;early_missed_=0;anchors_=0;anchor_camera_mismatch_=0;}
    bool Depth(const Camera& camera){
        if(!valid_||!Finite(camera))return valid_=false;
        if(camera_known_&&std::memcmp(camera_.data(),camera.data(),sizeof(camera))){reason_=1;return valid_=false;}
        camera_=camera;camera_known_=true;return true;
    }
    bool Observe(const Draw& draw){
        if(!valid_||!draw.full||!draw.resource)return false;
        if(draw.role==ReactiveSources::MainColourAnchor){++anchors_;if(!(draw.geometry&&draw.camera_known&&camera_known_&&!std::memcmp(camera_.data(),draw.camera.data(),sizeof(camera_))))++anchor_camera_mismatch_;}
        if(draw.role==ReactiveSources::MainColourAnchor&&draw.geometry&&draw.camera_known&&camera_known_
            &&!std::memcmp(camera_.data(),draw.camera.data(),sizeof(camera_))){
            if(colour_&&colour_!=draw.resource){reason_=2;valid_=false;return false;}
            // The first transparency of a frame may precede the anchor (water or
            // waterfalls drawn before the terrain). It provisionally selected its
            // target; the anchor must confirm exactly that target.
            // A provisional target the anchor does not confirm was an offscreen
            // pass: its coverage must be discarded (TakeReset) before continuing.
            // Early transparency on this target that was not provisional is missed
            // by the mask (counted, not fatal): a usable frame beats rejecting it.
            if(provisional_&&provisional_!=draw.resource){provisional_=0;reset_=true;}
            colour_=draw.resource;
            if(std::find(before_.begin(),before_.end(),colour_)!=before_.end())++early_missed_;
        }
        const bool candidate=draw.blend||draw.role==ReactiveSources::Water||draw.role==ReactiveSources::ColourMotion;
        if(!colour_&&candidate){
            // Transparency before the anchor (water, waterfalls, reflection passes)
            // is not covered: the runtime pins one colour target per frame, and
            // the target is only known once the anchor confirms it.
            if(std::find(before_.begin(),before_.end(),draw.resource)==before_.end()){
                if(before_.size()>=64){reason_=4;valid_=false;}else before_.push_back(draw.resource);}return false;}
        return valid_&&candidate&&colour_==draw.resource;
    }
    void Invalidate(){if(valid_&&!reason_)reason_=5;valid_=false;}
    // Selected, or provisionally engaged by an early transparency (not yet confirmed).
    bool TakeReset(){const bool value=reset_;reset_=false;return value;}
    bool Engaged()const{return valid_&&(colour_||provisional_);}std::uint64_t Target()const{return colour_?colour_:provisional_;}
    DWORD Reason()const{return reason_;}DWORD EarlyMissed()const{return early_missed_;}DWORD Anchors()const{return anchors_;}DWORD AnchorCameraMismatch()const{return anchor_camera_mismatch_;}
    bool Selected()const{return valid_&&camera_known_&&colour_&&frame_;}
    bool MainCamera(const Camera& camera)const{return Selected()&&!std::memcmp(camera_.data(),camera.data(),sizeof(camera_));}
    std::uint64_t Colour()const{return colour_;}
private:
    static bool Finite(const Camera& camera){bool nonzero=false;for(const auto value:camera){if(!std::isfinite(value))return false;nonzero|=value!=0;}return nonzero;}
    std::uint64_t frame_=0,colour_=0;Camera camera_{};bool camera_known_=false,valid_=false;std::vector<std::uint64_t> before_;std::uint64_t provisional_=0;bool reset_=false;DWORD early_missed_=0,reason_=0,anchors_=0,anchor_camera_mismatch_=0;
};
}
