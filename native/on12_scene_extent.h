#pragma once
#include <cstdint>
#include <algorithm>
#include <numeric>
namespace On12Graphics {
struct SceneExtent {std::uint32_t render_width=0,render_height=0,output_width=0,output_height=0;};
// Keep the configured scale across resets, while preserving exact aspect and
// even SDK input dimensions. The runtime backbuffer determines the output.
inline bool ResizeSceneExtent(const SceneExtent& basis,std::uint32_t width,std::uint32_t height,SceneExtent& out)noexcept {
    if(!basis.render_width||!basis.render_height||basis.render_width>basis.output_width||basis.render_height>basis.output_height
        ||basis.output_width>4096||basis.output_height>4096||static_cast<std::uint64_t>(basis.render_width)*basis.output_height!=static_cast<std::uint64_t>(basis.render_height)*basis.output_width
        ||!width||!height||width>4096||height>4096)return false;
    // Native AA retains a 1:1 scene on every reset, including odd dimensions.
    if(basis.render_width==basis.output_width&&basis.render_height==basis.output_height){out={width,height,width,height};return true;}
    const auto common=std::gcd(width,height),aw=width/common,ah=height/common;
    const auto numerator=static_cast<std::uint64_t>(common)*basis.render_width,denominator=static_cast<std::uint64_t>(basis.output_width);
    auto count=static_cast<std::uint32_t>(2*((numerator+denominator)/(2*denominator)));
    const auto minimum_width=(std::min)(640u,basis.render_width),minimum_height=(std::min)(360u,basis.render_height);
    count=(std::max)(count,(std::max)((minimum_width+aw-1)/aw,(minimum_height+ah-1)/ah));count=(std::max)(count,(common+1)/2);count=(count+1)&~1u;
    // No smaller scene has exactly this aspect (1366x768, a window pulled to any size):
    // keep the reconstruction and render 1:1. Slivers stay without it.
    if(!count||count>=common){if(width<640||height<360)return false;out={width,height,width,height};return true;}
    out={aw*count,ah*count,width,height};return true;
}
}
