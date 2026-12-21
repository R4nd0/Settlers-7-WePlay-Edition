#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>

// Decides when the replay clock belongs to the room's own match and no longer to the main menu. The NEO ledger must not
// begin on a menu clock, and the game's scripts stop for good (loading screen that never closes) when the match is
// refused after its map is loaded.
//
// Two menus exist and both have to work (docs/OPEN-ROOMS-PLAN.md):
// - 3D menu: its own world runs, the clock is far beyond turn 1 and falls back to 1 with the match.
// - Simple menu (-noMapInMainMenu, the default): no world runs. The same clock object stands still on turn 1 and the
//   match starts on turn 1 too, so there is nothing that could fall back (measured on both History editions
//   2026-12-21). Waiting for a replacement would wait forever.
namespace CrossplayRoomClock {
struct Menu {uintptr_t root=0;uint32_t turn=0;bool gone=false;};
inline Menu Capture(bool readable,uintptr_t root,uint32_t turn){
    if(!readable)return {0,0,true};
    return {root,turn,false};
}
inline bool Idle(const Menu& menu){return !menu.gone && menu.turn<=1;}
// A saved match continues on its stored turn: only that turn proves the loaded world, with either menu.
inline bool Replaced(const Menu& menu,uintptr_t root,uint32_t turn,bool resume,uint32_t resume_turn){
    if(menu.gone || root!=menu.root)return true;
    if(resume)return turn==resume_turn && turn!=menu.turn;
    return Idle(menu) || (turn<=1 && turn<menu.turn);
}
// One line for native-status.txt when the match is refused to the game's scripts: codes only.
inline bool RefusedLine(char* out,size_t size,bool fresh,bool begun,unsigned reason,uint32_t turn,const Menu& menu){
    const int written=std::snprintf(out,size,"crossplay-world-refused-f%u-b%u-r%u-t%u-m%u-g%u",fresh?1u:0u,begun?1u:0u,
        reason>99?99:reason,turn>9999999?9999999:turn,menu.turn>9999999?9999999:menu.turn,menu.gone?1u:0u);
    return written>0 && static_cast<size_t>(written)<size && written<96;
}
}
