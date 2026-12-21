#pragma once
#include <cstdio>
#include <cstddef>
// Read-only failure markers for room start diagnostics: integer stage codes only (no identities, paths or traffic).
namespace CrossplayDiag {
// Player count of the loaded map in the original row buffer: the skirmish maps have 2 to 4 players.
inline bool PlayerCount(unsigned count){return count>=2 && count<=4;}
inline unsigned reject=0,bound=0,hold=0,root=0,view=0,last=0,failed_at=0,fail_line=0;
inline bool Mark(unsigned n){last=n;return false;}
inline bool Bound(unsigned n){if(!bound)bound=n;return false;}
inline bool Hold(unsigned n){if(!hold)hold=n;return false;}
inline bool Root(unsigned n){if(!root)root=n;return false;}
// The first failure of a launch as one native-status line (room drops in the field, 2026-12-21): the line of the
// failing call, the last marked line, the runtime phase, the room configuration flags (Flags), the configuration
// receipts, the age of the configuration step in tenths of a second, and the first markers above. Lower-case letters,
// digits and hyphens only, under 96 characters: the support package keeps exactly such lines (desktop_backend).
enum Flags : unsigned {Offer=1,ConsumerSeen=2,ReceiptSent=4,ConfigurationComplete=8,CacheCaptured=16,Primed=32,Host=64};
inline bool FailureLine(char* out,size_t size,unsigned phase,unsigned flags,unsigned receipts,unsigned long long age_ms){
    const unsigned age=age_ms/100>9999?9999u:static_cast<unsigned>(age_ms/100);
    const int written=std::snprintf(out,size,"crossplay-fail-l%u-m%u-p%u-f%u-r%u-a%u-b%u-h%u-o%u-v%u-j%u",
        fail_line,failed_at,phase,flags,receipts,age,bound,hold,root,view,reject);
    return written>0 && static_cast<size_t>(written)<size && written<96;
}
}
