// The mist of the map (PSScatteringMain) with finite numbers. The game raises a term of the view and sun direction to the
// power -1.5 and multiplies the result with colours that some weathers set to zero. D3D9 takes the amount of a
// negative base, and 0 * infinity is 0 on its drivers; D3D9On12 gives no number, which draws black. An authored edit:
// the original program comes from the player's own game.
#pragma once
#include <cstdint>
#include <vector>

namespace On12Graphics {
struct FogFinite {
    static constexpr std::uint32_t Limit=0x49742400;  // 1e6: brighter than any light of the game, and 0 * 1e6 = 0
    static constexpr std::size_t Words=356,FirstPow=235,SecondPow=252,Definitions=88;
    static bool Generate(const std::vector<std::uint32_t>& source,std::vector<std::uint32_t>& result){
        const std::uint32_t first[]{0x03000020,0x80010002,0x80ff0000,0xa0aa0001},second[]{0x03000020,0x80020002,0x80550000,0xa0aa0001};
        if(source.size()!=Words||source.front()!=0xffff0300||source.back()!=0xffff||source[Definitions]!=0x05000051)return false;
        for(std::size_t n=0;n<4;++n)if(source[FirstPow+n]!=first[n]||source[SecondPow+n]!=second[n])return false;
        result=source;
        // pow r2.x, |r0.w|, c1.z and pow r2.y, |r0.y|, c1.z; then min r2.xy, r2, c223.x (c223 is free in this program).
        result[FirstPow+2]=0x8bff0000;result[SecondPow+2]=0x8b550000;
        result.insert(result.begin()+SecondPow+4,{0x0300000a,0x80030002,0x80e40002,0xa00000df});
        result.insert(result.begin()+Definitions,{0x05000051,0xa00f00df,Limit,0,0,0});
        return true;
    }
};
}
