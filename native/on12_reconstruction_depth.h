#pragma once
#include <array>
#include <cstdint>
#include <algorithm>
#include <cmath>

namespace On12Graphics::Reconstruction {
enum DepthFlags : std::uint32_t { Reversed=1, Infinite=2 };
struct DepthParameters {
    float a=0,b=0,scale=0,clear=1;
    std::uint32_t width=0,height=0,flags=0,reserved=0;
};
static_assert(sizeof(DepthParameters)==32,"Reconstruction depth constants ABI");
struct DepthProjection {DepthParameters parameters;double near_plane=0,far_plane=0;};
inline bool ValidDepth(const DepthParameters& p)noexcept {
    if(!p.width||!p.height||p.width>16384||p.height>16384||p.flags>3||p.reserved||!std::isfinite(p.a)||!std::isfinite(p.b)
        ||!std::isfinite(p.scale)||p.scale<=0||p.scale>1e9f||p.clear!=((p.flags&Reversed)?0.f:1.f))return false;
    return p.flags==0?(p.a>1&&p.b<0):p.flags==Infinite?(p.a==1&&p.b<0):p.flags==Reversed?(p.a<0&&p.b>0):(p.a==0&&p.b>0);
}
// Raw game float4 registers, column-major VP. clipW must be view distance;
// oblique/orthographic/scaled projections cannot use this depth-only mapping.
inline bool BuildDepth(const std::array<float,16>& matrix,float scale,std::uint32_t width,std::uint32_t height,DepthProjection& result)noexcept {
    result={};for(const float value:matrix)if(!std::isfinite(value))return false;
    double norm=0,dot=0;for(unsigned c=0;c<3;++c){norm+=static_cast<double>(matrix[c*4+3])*matrix[c*4+3];dot+=static_cast<double>(matrix[c*4+2])*matrix[c*4+3];}
    if(std::fabs(norm-1)>0.001)return false;
    DepthProjection candidate;auto& p=candidate.parameters;p.a=static_cast<float>(dot/norm);
    for(unsigned c=0;c<3;++c)if(std::fabs(static_cast<double>(matrix[c*4+2])-static_cast<double>(p.a)*matrix[c*4+3])>1e-5*(std::max)(1.0,std::fabs(static_cast<double>(matrix[c*4+2]))))return false;
    p.b=static_cast<float>(static_cast<double>(matrix[14])-static_cast<double>(p.a)*matrix[15]);p.scale=scale;p.width=width;p.height=height;
    if(p.b>0){p.flags=Reversed;p.clear=0;if(p.a==0)p.flags|=Infinite;}
    else if(p.a==1)p.flags=Infinite;
    if(!ValidDepth(p))return false;
    candidate.near_plane=(p.flags&Reversed)?static_cast<double>(p.b)/(1.0-p.a):-static_cast<double>(p.b)/p.a;
    candidate.far_plane=(p.flags&Infinite)?0:(p.flags&Reversed)?-static_cast<double>(p.b)/p.a:-static_cast<double>(p.b)/(p.a-1.0);
    if(!std::isfinite(candidate.near_plane)||candidate.near_plane<=0||!std::isfinite(candidate.far_plane)
        ||(!(p.flags&Infinite)&&candidate.far_plane<=candidate.near_plane))return false;
    result=candidate;return true;
}
inline bool DeviceDepth(float normalized,const DepthParameters& p,float& value)noexcept {
    value=p.clear;if(!ValidDepth(p)||!std::isfinite(normalized)||normalized<=0||normalized>=1)return false;
    const float distance=normalized*p.scale;if(!std::isfinite(distance)||distance<=0)return false;
    const float z=p.a+p.b/distance;
    // Match hardware clipping at a plane within float rounding tolerance only.
    if(!std::isfinite(z)||z < -1e-5f||z>1.00001f)return false;
    value=(std::max)(0.f,(std::min)(1.f,z));return true;
}
}
