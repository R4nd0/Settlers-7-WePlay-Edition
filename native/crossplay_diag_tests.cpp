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
    return 0;
}
