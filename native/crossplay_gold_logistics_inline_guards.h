#pragma once
namespace GoldLogisticsInline {
// The first range covers the whole function around the patched comparison (0x91afe0 to 0x91cbb1). The saved-game
// reset hook of CrossplayGoldResume (0x91b971) lies inside it: that hook is installed after and released before
// this one (crossplay_room_hooks.h).
inline constexpr CrossplayGuardRegions::Region GuardRegions[]={
 {0x91afe0,7122,0xfcd04c8ce166c68bull},
 {0x91b747,9,0x80a840e4e491c1efull},
 {0x9516e0,68,0x44eddc6941ed31b6ull},
};
inline bool Guard() {
 for(const auto& region:GuardRegions)if(GoldLogisticsSort::RegionHash(region.at,region.length)!=region.hash)return false;
 return true;
}
}
