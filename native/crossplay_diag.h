#pragma once
// Read-only failure markers for room start diagnostics: integer stage codes only (no identities, paths or traffic).
namespace CrossplayDiag {
// Player count of the loaded map in the original row buffer: the skirmish maps have 2 to 4 players.
inline bool PlayerCount(unsigned count){return count>=2 && count<=4;}
inline unsigned reject=0,bound=0,hold=0,root=0,view=0;
inline bool Bound(unsigned n){if(!bound)bound=n;return false;}
inline bool Hold(unsigned n){if(!hold)hold=n;return false;}
inline bool Root(unsigned n){if(!root)root=n;return false;}
}
