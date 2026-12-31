#include "crossplay_diag.h"
#include "crossplay_room_clock.h"
#include <cstring>
#include <string>
#include <array>
#include "crossplay_room_root_flag.h"

// The failure line must survive the support package filter [a-z0-9][a-z0-9-]{0,95} for any marker values.
static bool Kept(const char* line){
    const size_t n=std::strlen(line);
    if(!n || n>96 || !((line[0]>='a' && line[0]<='z') || (line[0]>='0' && line[0]<='9')))return false;
    for(size_t i=0;i<n;++i){
        const char c=line[i];
        if(!((c>='a' && c<='z') || (c>='0' && c<='9') || c=='-'))return false;
    }
    return true;
}

int main(){
    for(unsigned count=0;count<=10;++count)if(CrossplayDiag::PlayerCount(count)!=(count>=2 && count<=8))return 30;
    char line[128]{};
    CrossplayDiag::fail_line=1234;CrossplayDiag::failed_at=790;CrossplayDiag::bound=12;
    if(!CrossplayDiag::FailureLine(line,sizeof(line),4,CrossplayDiag::Offer|CrossplayDiag::Host,1,10234))return 1;
    if(std::string(line)!="crossplay-fail-l1234-m790-p4-f65-r1-a102-b12-h0-o0-v0-j0")return 2;
    if(!Kept(line))return 3;
    // Source lines and markers have at most five digits: the longest such line still fits the filter.
    CrossplayDiag::fail_line=CrossplayDiag::failed_at=CrossplayDiag::bound=CrossplayDiag::hold=CrossplayDiag::root=
        CrossplayDiag::view=CrossplayDiag::reject=99999u;
    if(!CrossplayDiag::FailureLine(line,sizeof(line),6,127,255,~0ull) || !Kept(line))return 4;
    if(std::strstr(line,"-a9999-")==nullptr)return 5;
    // Values that cannot fit are refused, never cut into a misleading line.
    CrossplayDiag::reject=4294967295u;CrossplayDiag::view=4294967295u;CrossplayDiag::root=4294967295u;
    if(CrossplayDiag::FailureLine(line,sizeof(line),4294967295u,4294967295u,4294967295u,0))return 7;
    char small[16]{};
    if(CrossplayDiag::FailureLine(small,sizeof(small),0,0,0,0))return 6;
    // The guest wait line: the first differing byte of the readback against the offer, with both sizes.
    CrossplayDiag::Wait(871);
    const std::vector<unsigned char> offer{1,2,3,4,5},readback{1,2,9,4,7,0};
    CrossplayDiag::Difference(readback,offer,2);
    if(!CrossplayDiag::WaitLine(line,sizeof(line)) || std::string(line)!="crossplay-wait-w871-d3-c2-x9-y3-s6-e5-t2-k0" || !Kept(line))return 8;
    CrossplayDiag::Difference(offer,offer,0);
    if(!CrossplayDiag::WaitLine(line,sizeof(line)) || std::string(line)!="crossplay-wait-w871-d0-c0-x0-y0-s5-e5-t0-k0")return 9;
    // The refused snapshot check stays across a later difference.
    if(CrossplayDiag::Snap(21) || CrossplayDiag::wait.snap!=21)return 12;
    CrossplayDiag::Difference(offer,offer,0);
    if(!CrossplayDiag::WaitLine(line,sizeof(line)) || std::string(line)!="crossplay-wait-w871-d0-c0-x0-y0-s5-e5-t0-k21")return 13;
    const std::vector<unsigned char> longer{1,2,3,4,5,6};
    CrossplayDiag::Difference(longer,offer,0);
    if(CrossplayDiag::wait.offset!=6 || CrossplayDiag::wait.count!=0)return 10;
    // The timer line, and which ticks are slow.
    if(CrossplayDiag::Ticked(3) || !CrossplayDiag::Ticked(10) || !CrossplayDiag::Ticked(212) || CrossplayDiag::Ticked(9))return 17;
    if(!CrossplayDiag::TickLine(line,sizeof(line)) || std::string(line)!="crossplay-tick-max212-slow2" || !Kept(line))return 18;
    CrossplayDiag::Ticked(~0ull);CrossplayDiag::ticks.slow=99999;CrossplayDiag::Ticked(10);
    if(!CrossplayDiag::TickLine(line,sizeof(line)) || std::string(line)!="crossplay-tick-max99999-slow99999" || !Kept(line))return 19;
    CrossplayDiag::last=317;
    if(!CrossplayDiag::RestartLine(line,sizeof(line),true) || std::string(line)!="crossplay-room-restarted-m317-s1" || !Kept(line))return 40;
    CrossplayDiag::wait={99999,99999,9999,255,255,99999,99999,99999,999};
    if(!CrossplayDiag::WaitLine(line,sizeof(line)) || !Kept(line))return 11;
    // A guest whose setup root differs from the host's names the first differing byte of the first chunk.
    std::vector<unsigned char> frame(92,0);frame[48]=5;frame.insert(frame.end(),{1,2,3,4,5});
    CrossplayDiag::wait={};
    CrossplayDiag::RootDifference({1,2,8,4,5},frame,92);
    if(!CrossplayDiag::WaitLine(line,sizeof(line)) || std::string(line)!="crossplay-wait-w2000-d3-c1-x8-y3-s5-e5-t0-k0" || !Kept(line))return 14;
    CrossplayDiag::RootDifference({1,2,3,4},frame,92);
    if(CrossplayDiag::wait.offset!=5 || CrossplayDiag::wait.actual_size!=4 || CrossplayDiag::wait.expected_size!=5)return 15;
    // An equal root, a later chunk or a frame without a payload leaves the earlier wait reason.
    CrossplayDiag::wait={};CrossplayDiag::Wait(862);
    CrossplayDiag::RootDifference({1,2,3,4,5},frame,92);
    frame[53]=64;CrossplayDiag::RootDifference({9,9,9,9,9},frame,92);
    CrossplayDiag::RootDifference({9},std::vector<unsigned char>(92,0),92);
    if(CrossplayDiag::wait.line!=862 || CrossplayDiag::wait.offset)return 16;
    // The map flag: a guest takes the value whose whole root has the host's digest, also when the size changes with it.
    {
        using Digest=std::array<unsigned char,32>;
        unsigned flag=0;
        const auto root=[&](unsigned value){return value?std::vector<unsigned char>{7,1,9}:std::vector<unsigned char>{7,0,9,3,4};};
        const auto hash=[](const std::vector<unsigned char>& own,Digest& digest){digest={};for(size_t i=0;i<own.size();++i)digest[i]=own[i];digest[31]=static_cast<unsigned char>(own.size());return true;};
        const auto set=[&](unsigned value){flag=value;return true;};
        const auto capture=[&](std::vector<unsigned char>& own){own=root(flag);return true;};
        const auto announced=[&](const std::vector<unsigned char>& own){Digest digest;hash(own,digest);std::vector<unsigned char> f(60,0);f.insert(f.end(),digest.begin(),digest.end());return f;};
        for(unsigned host:{0u,1u})for(unsigned own:{0u,1u}){
            flag=own;
            if(!CrossplayRoomRootFlag::Adopt<Digest>(announced(root(host)),own,set,capture,hash) || flag!=host)return 30;
        }
        flag=1;  // another difference stays a refusal, and the flag keeps its value
        if(CrossplayRoomRootFlag::Adopt<Digest>(announced({7,1,8}),1,set,capture,hash) || flag!=1)return 31;
        if(CrossplayRoomRootFlag::Adopt<Digest>(std::vector<unsigned char>(91,0),1,set,capture,hash) || flag!=1)return 32;
        if(CrossplayRoomRootFlag::Adopt<Digest>(announced(root(0)),1,set,[](std::vector<unsigned char>&){return false;},hash) || flag!=1)return 33;
    }
    // The room's match against the menu clock. Simple menu: the same object stands on turn 1 and the match starts on 1.
    using namespace CrossplayRoomClock;
    const Menu simple=Capture(true,0x5106638,1),menu3d=Capture(true,0x5106638,843),gone=Capture(false,0,0);
    if(!Idle(simple) || Idle(menu3d) || Idle(gone) || !gone.gone)return 20;
    if(!Replaced(simple,0x5106638,1,false,0) || !Replaced(simple,0x5106638,2,false,0))return 21;
    // 3D menu: its running clock never counts, the fall back to turn 1 does.
    if(Replaced(menu3d,0x5106638,843,false,0) || Replaced(menu3d,0x5106638,900,false,0) || !Replaced(menu3d,0x5106638,1,false,0))return 22;
    if(!Replaced(menu3d,0x5200000,900,false,0) || !Replaced(gone,0x5106638,7,false,0))return 23;
    // A saved match: only its stored turn, also with the simple menu.
    if(Replaced(simple,0x5106638,1,true,301) || !Replaced(simple,0x5106638,301,true,301))return 24;
    if(Replaced(menu3d,0x5106638,843,true,301) || !Replaced(menu3d,0x5106638,301,true,301))return 25;
    if(!RefusedLine(line,sizeof(line),false,false,2,4294967295u,simple)
        || std::string(line)!="crossplay-world-refused-f0-b0-r2-t9999999-m1-g0" || !Kept(line))return 26;
    // Two lobby rows on one seat: numbers only, and the longest values still fit the support package filter.
    CrossplayDiag::roster_count=2;CrossplayDiag::roster_second={1,2,1,0x400001,0x1f,1,1};
    if(!CrossplayDiag::RosterLine(line,sizeof(line),CrossplayDiag::roster_second)
        || std::string(line)!="crossplay-roster-n2-i1-u2-s1-c400001-t1f-l1-h1" || !Kept(line))return 27;
    CrossplayDiag::roster_count=24;
    if(!CrossplayDiag::RosterLine(line,sizeof(line),{23,6,4294967295u,4294967295u,4294967295u,1,1})
        || std::string(line)!="crossplay-roster-n24-i23-u6-s99-cffffffff-tffffffff-l1-h1" || !Kept(line))return 28;
    // Why the team exchange does not begin: always a refusal, and the longest values still fit the filter.
    CrossplayDiag::last=178;
    if(CrossplayDiag::Teams(8,3,3,1,2,0) || !CrossplayDiag::TeamsLine(line,sizeof(line))
        || std::string(line)!="crossplay-teams-refused-k8-s3-c3-i1-t2-e0-m178" || !Kept(line))return 34;
    CrossplayDiag::last=4294967295u;
    if(CrossplayDiag::Teams(4294967295u,4294967295u,4294967295u,4294967295u,4294967295u,4294967295u)
        || !CrossplayDiag::TeamsLine(line,sizeof(line))
        || std::string(line)!="crossplay-teams-refused-k99-s99-c99-i99-t99-e99-m9999" || !Kept(line))return 35;
    if(CrossplayDiag::GoldTurnRefused(9,3,1,1,4294967295u,8) || !CrossplayDiag::GoldTurnLine(line,sizeof(line))
        || std::string(line)!="crossplay-gold-turn-refused-n9-r3-k1-c1-i99-d8" || !Kept(line))return 41;
    return 0;
}
