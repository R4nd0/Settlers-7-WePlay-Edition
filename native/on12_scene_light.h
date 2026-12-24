#pragma once
// The game's light constants, read once per frame at the first terrain base
// draw of the main view (tap 4.1 of docs/REMASTER-FRAME-CONTRACT.md). Pure
// data: no device access, so the acceptance rules are checked by a fixture.
#include "on12_frame_generation_camera.h"
#include "remaster_frame_contract.h"
#include <cstring>

namespace On12Graphics {
struct SceneLight {
    static constexpr unsigned Registers=23;             // pixel constants c0..c22
    using Block=std::array<std::array<float,4>,Registers>;
    enum Result:std::uint32_t {Accepted,NotFinite,NoCamera,OtherView,NoSun};
    std::uint32_t fields=0;                             // Remaster::Wire::Field bits
    std::array<float,4> shadow_factor{},sun_direction{},sun_diffuse{},sun_specular{},sky{},fog_colour{};
    std::array<float,4> fog{};                          // ReadAir; all 0: no haze known
    std::array<std::array<float,4>,6> ambient{};
    // Every shader of the main view gets its eye position in c3. Only a block
    // whose c3 is the position of the unjittered c12..c15 vertex matrix can
    // belong to that view; shadow, reflection and icon views fail here.
    static Result Read(const Block& block,const std::array<float,16>& camera,SceneLight& out)noexcept {
        out={};for(unsigned n:{2u,3u,5u,6u,7u,8u,12u,13u,14u,15u,16u,17u,22u})if(!Remaster::Wire::Finite(block[n].data(),4))return NotFinite;
        Reconstruction::CameraBasis basis;if(!Reconstruction::DeriveCameraBasis(camera,basis))return NoCamera;
        for(unsigned n=0;n<3;++n)if(!(std::fabs(block[3][n]-basis.position[n])<=1))return OtherView;
        const auto& s=block[5];const double length=std::sqrt(static_cast<double>(s[0])*s[0]+static_cast<double>(s[1])*s[1]+static_cast<double>(s[2])*s[2]);
        if(!(std::fabs(length-1)<=.01))return NoSun;
        for(unsigned n=0;n<3;++n)out.sun_direction[n]=static_cast<float>(s[n]/length);
        out.shadow_factor=block[2];out.sun_diffuse=block[6];out.sun_specular=block[7];out.sky=block[8];out.fog_colour=block[22];
        for(unsigned n=0;n<6;++n)out.ambient[n]=block[12+n];
        out.fields=Remaster::Wire::HasSun|Remaster::Wire::HasAmbient|Remaster::Wire::HasFog;return Accepted;
    }
    void Fill(Remaster::Wire::ExtrasPacket& p,std::uint32_t agreed)const noexcept {
        p.fields=fields&agreed;p.shadow_factor=shadow_factor;p.sun_direction=sun_direction;p.sun_diffuse=sun_diffuse;p.sun_specular=sun_specular;
        p.sky=sky;p.ambient=ambient;p.fog=fog;p.fog_colour=fog_colour;
    }
};
// The haze of the map as its own full-screen program computes it: c86 (density per metre, offset, growth
// with height) and c30..c37 (scattering). out: these three and the loss of light inside the haze per metre.
inline bool ReadAir(const std::array<float,4>& fog,const std::array<std::array<float,4>,8>& scatter,std::array<float,4>& out)noexcept {
    out={};if(!Remaster::Wire::Finite(fog.data(),3)||!Remaster::Wire::Finite(scatter[0].data(),32)||fog[0]<0||fog[0]>10||std::fabs(fog[1])>100||std::fabs(fog[2])>10)return false;
    const float weight[3]{.2126f,.7152f,.0722f};float loss=0;
    for(unsigned n=0;n<3;++n)loss+=weight[n]*(scatter[2][n]*(1+scatter[7][0])+scatter[0][n]*(1+scatter[7][1]));  // Rayleigh and Mie, near the ground
    if(!(loss>=0&&loss<1e4f))return false;
    out={fog[0],fog[1],fog[2],loss*1e-4f};return true;  // the program counts in millionths of a centimetre
}
}
