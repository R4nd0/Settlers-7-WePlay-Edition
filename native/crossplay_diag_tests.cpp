#include "crossplay_diag.h"
#include <cstring>
#include <string>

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
    CrossplayDiag::wait={99999,99999,9999,255,255,99999,99999,99999,999};
    if(!CrossplayDiag::WaitLine(line,sizeof(line)) || !Kept(line))return 11;
    return 0;
}
