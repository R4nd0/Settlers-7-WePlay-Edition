#pragma once
#include "crossplay_seats.h"
#include <cstdio>
#include <cstddef>
#include <vector>
// Read-only failure markers for room start diagnostics: integer stage codes only (no identities, paths or traffic).
namespace CrossplayDiag {
// Player count of the loaded map in the original row buffer: 2 to 4 on the original skirmish maps, up to 8 on others.
inline bool PlayerCount(unsigned count){return CrossplaySeats::MapPlayers(count);}
inline unsigned reject=0,bound=0,hold=0,root=0,view=0,last=0,failed_at=0,fail_line=0;
inline bool Mark(unsigned n){last=n;return false;}
inline bool Bound(unsigned n){if(!bound)bound=n;return false;}
inline bool Hold(unsigned n){if(!hold)hold=n;return false;}
inline bool Root(unsigned n){if(!root)root=n;return false;}
// The first failure of a launch as one native-status line (room drops in the field, 2026-12-21): the line of the
// failing call, the last marked line, the runtime phase, the room configuration flags (Flags), the configuration
// receipts, the age of the configuration step in tenths of a second, and the first markers above. Lower-case letters,
// digits and hyphens only, under 96 characters: the support package keeps exactly such lines (desktop_backend).
// Marked lines of the two files that run after START: room_root.inc and room_world.inc (line plus this base).
constexpr unsigned RootFile=2000,WorldFile=4000;
// The first refused check of a guest's seat ready change (crossplay_ready_state_codec.h and the preparation rows in
// crossplay_history_preparation.h), marked as ReadyFile plus this code: it used to end the room without any mark.
constexpr unsigned ReadyFile=6000;
inline unsigned ready=0;
inline bool Ready(unsigned n){if(!ready)ready=n;return false;}
// The refused check of the last session or castle read (crossplay_participant.cpp, 0 = it was read), and the base under
// which the first lobby read of a room reports it: Gold ended every room after its first match there without a reason.
constexpr unsigned CaptureFile=8000;
inline unsigned session=0;
// Base of the marks for a loaded match in Gold (CrossplayGoldResume::refused): why the world was not the saved one.
constexpr unsigned ResumeFile=10000;
inline bool Session(unsigned n){session=n;return false;}
// Two lobby rows with the same connection or seat (Session 9, lab run 9: Gold in every room after a match). Kept are
// the row numbers and the local values of both rows; no names and no account numbers.
struct RosterRow {unsigned index=0,status=0,seat=0,connection=0,station=0,local=0,host=0;};
inline RosterRow roster_first{},roster_second{};
inline unsigned roster_count=0;
inline bool RosterLine(char* out,size_t size,const RosterRow& row){
    const int written=std::snprintf(out,size,"crossplay-roster-n%u-i%u-u%u-s%u-c%x-t%x-l%u-h%u",roster_count,row.index,row.status,
        row.seat>99?99u:row.seat,row.connection,row.station,row.local,row.host);
    return written>0 && static_cast<size_t>(written)<size && written<96;
}
// Host: which check keeps the team exchange before START from beginning (lab run 10: a Gold host with two guests and one
// CPU waited for ever without any reason). Codes: 1 phase, 2 someone not Ready, 3 native lobby is not the offered roster,
// 4 offer hash, 5 routes, 6 lobby, 7 preparation rows, 8 a person's row, 9 seats, 10 a CPU's row, 11 a closed seat's row,
// 12 team of an occupied seat, 13 changed while reading. slot to same: the row of codes 8, 10 and 11. line: the last
// marked line, for code 3 the refused CPU check (0: the seats differ).
struct TeamState {unsigned code=0,slot=0,controller=0,kind=0,team=0,same=0,line=0;};
inline TeamState teams{};
inline bool Teams(unsigned code,unsigned slot=0,unsigned controller=0,unsigned kind=0,unsigned team=0,unsigned same=0){
    teams={code,slot,controller,kind,team,same,last};return false;
}
inline bool TeamsLine(char* out,size_t size){
    const auto two=[](unsigned n){return n>99?99u:n;};
    const int written=std::snprintf(out,size,"crossplay-teams-refused-k%u-s%u-c%u-i%u-t%u-e%u-m%u",two(teams.code),two(teams.slot),
        two(teams.controller),two(teams.kind),two(teams.team),two(teams.same),teams.line>9999?9999u:teams.line);
    return written>0 && static_cast<size_t>(written)<size && written<96;
}
// Gold only: which check refused the turn of a running room, right before the process ends itself (a match that Gold
// hosted ended without a reason when a guest left, 2026-12-28). code: the check; then the row it looked at and the rows
// of members that left (bit = seat).
struct GoldTurn {unsigned code=0,row=0,kind=0,controller=0,index=0,departed=0;};
inline GoldTurn gold_turn{};
inline bool GoldTurnRefused(unsigned code,unsigned row=0,unsigned kind=0,unsigned controller=0,unsigned index=0,unsigned departed=0){
    gold_turn={code,row,kind,controller,index,departed};return false;
}
inline bool GoldTurnLine(char* out,size_t size){
    const auto two=[](unsigned n){return n>99?99u:n;};
    const int written=std::snprintf(out,size,"crossplay-gold-turn-refused-n%u-r%u-k%u-c%u-i%u-d%u",two(gold_turn.code),two(gold_turn.row),
        two(gold_turn.kind),two(gold_turn.controller),two(gold_turn.index),gold_turn.departed&0x1ffu);
    return written>0 && static_cast<size_t>(written)<size && written<96;
}
// How long the adapter's 20 ms timer took. The game draws only when no message waits, so a tick of 20 ms or more used to
// stop its picture completely (lab run 12): the longest tick and how many were longer than SlowTick milliseconds.
constexpr unsigned SlowTick=10;
struct TickState {unsigned longest=0,slow=0;};
inline TickState ticks{};
inline bool Ticked(unsigned long long ms){
    const unsigned time=ms>99999?99999u:static_cast<unsigned>(ms);
    if(time>ticks.longest)ticks.longest=time;
    if(time<SlowTick)return false;
    if(ticks.slow<99999)++ticks.slow;
    return true;
}
inline bool TickLine(char* out,size_t size){
    const int written=std::snprintf(out,size,"crossplay-tick-max%u-slow%u",ticks.longest,ticks.slow);
    return written>0 && static_cast<size_t>(written)<size && written<96;
}
// The lobby of an open room began again without ending: the marked line, and whether the host's START was lost with it.
inline bool RestartLine(char* out,size_t size,bool start_lost){
    const int written=std::snprintf(out,size,"crossplay-room-restarted-m%u-s%u",last>9999?9999u:last,start_lost?1u:0u);
    return written>0 && static_cast<size_t>(written)<size && written<96;
}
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
// The first difference between a guest's own setup root and the host's first root chunk (the room ends right after START
// when they differ): same fields as the room configuration above, reported as line RootFile.
inline void RootDifference(const std::vector<unsigned char>& own,const std::vector<unsigned char>& frame,size_t header){
    if(frame.size()<=header || header<56)return;
    if(frame[52] || frame[53] || frame[54] || frame[55])return;  // only the chunk at offset 0
    const std::vector<unsigned char> host(frame.begin()+static_cast<std::ptrdiff_t>(header),frame.end());
    const size_t total=frame[48]|frame[49]<<8|frame[50]<<16;
    const std::vector<unsigned char> mine(own.begin(),own.begin()+static_cast<std::ptrdiff_t>(own.size()<host.size()?own.size():host.size()));
    WaitState kept=wait;
    Difference(mine,host,0);
    if(!wait.count && own.size()==total){wait=kept;return;}
    wait.line=RootFile;
    wait.actual_size=static_cast<unsigned>(own.size()>99999?99999:own.size());
    wait.expected_size=static_cast<unsigned>(total>99999?99999:total);
}
inline bool WaitLine(char* out,size_t size){
    const int written=std::snprintf(out,size,"crossplay-wait-w%u-d%u-c%u-x%u-y%u-s%u-e%u-t%u-k%u",wait.line,wait.offset,
        wait.count,wait.actual,wait.expected,wait.actual_size,wait.expected_size,wait.slots_at,wait.snap);
    return written>0 && static_cast<size_t>(written)<size && written<96;
}
}
