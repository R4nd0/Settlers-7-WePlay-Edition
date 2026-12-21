#pragma once
#include <cstdio>
#include <cstddef>
#include <vector>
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
// Why a guest has not sent its configuration receipt yet (room drops with the simple menu, 2026-12-21): the line of
// the last wait in the receipt step, and the first difference between the game's room readback and the configuration
// the host offered (offset plus one, 0 when equal), the count of differing bytes, both bytes there, both sizes and
// the readback's slot table offset (0 when it cannot be read), and the last refused check of the room snapshot read
// (Snap codes in crossplay_configuration_native.h and the room lobby; 0 none).
struct WaitState {unsigned line=0,offset=0,count=0,actual=0,expected=0,actual_size=0,expected_size=0,slots_at=0,snap=0;};
inline WaitState wait{};
inline bool Wait(unsigned n){wait.line=n;return true;}
inline bool Snap(unsigned k){wait.snap=k>999?999:k;return false;}
inline void Difference(const std::vector<unsigned char>& actual,const std::vector<unsigned char>& expected,size_t slots_at){
    WaitState next{};next.line=wait.line;next.snap=wait.snap;
    next.actual_size=static_cast<unsigned>(actual.size()>99999?99999:actual.size());
    next.expected_size=static_cast<unsigned>(expected.size()>99999?99999:expected.size());
    next.slots_at=static_cast<unsigned>(slots_at>99999?99999:slots_at);
    const size_t n=actual.size()<expected.size()?actual.size():expected.size();
    for(size_t i=0;i<n;++i){
        if(actual[i]==expected[i])continue;
        if(!next.offset){next.offset=static_cast<unsigned>(i+1>99999?99999:i+1);next.actual=actual[i];next.expected=expected[i];}
        if(next.count<9999)++next.count;
    }
    if(!next.offset && actual.size()!=expected.size())next.offset=static_cast<unsigned>(n+1>99999?99999:n+1);
    wait=next;
}
inline bool WaitLine(char* out,size_t size){
    const int written=std::snprintf(out,size,"crossplay-wait-w%u-d%u-c%u-x%u-y%u-s%u-e%u-t%u-k%u",wait.line,wait.offset,
        wait.count,wait.actual,wait.expected,wait.actual_size,wait.expected_size,wait.slots_at,wait.snap);
    return written>0 && static_cast<size_t>(written)<size && written<96;
}
}
