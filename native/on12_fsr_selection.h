#pragma once
// Which FSR version runs (docs/ON12-ALL-GPUS.md). Pure policy without SDK or
// GPU: the SDK's own list of offered versions decides, never a vendor list.
// The backend creates the candidates in order; the first context that is
// really created wins, and every version passed over keeps its reason.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace On12Graphics::Reconstruction {
// Automatic: best first (4.1, 3.1, 2.3). A named version comes first and falls
// back in the automatic order.
enum class FsrSelection {Automatic,Analytic31,MachineLearning41,Fsr23};
// The generation of an SDK version name ("4.1.2" -> 4), 0 when unknown.
inline unsigned FsrFamily(const std::string& name)noexcept {
    if(name.size()<3||name[1]!='.'||name[2]<'0'||name[2]>'9')return 0;return name[0]>='2'&&name[0]<='4'?static_cast<unsigned>(name[0]-'0'):0;
}
inline const char* FsrLabel(unsigned family)noexcept{return family==4?"4.1":family==3?"3.1":family==2?"2.3":"?";}
inline std::uint64_t FsrRank(const std::string& name)noexcept {
    std::uint64_t rank=0;const char* at=name.c_str();
    for(unsigned part=0;part<3;++part){char* end=nullptr;const auto value=std::strtoul(at,&end,10);rank=(rank<<16)|(value>0xffff?0xffff:value);at=*end=='.'?end+1:end;}return rank;
}
struct FsrStep {unsigned family=0;bool offered=false;std::size_t index=0;};  // index into the SDK's list
inline std::vector<FsrStep> PlanFsr(const std::vector<std::string>& offered,FsrSelection selection){
    unsigned order[3]{4,3,2};
    if(selection==FsrSelection::Analytic31){order[0]=3;order[1]=4;}
    if(selection==FsrSelection::Fsr23){order[0]=2;order[1]=4;order[2]=3;}
    std::vector<FsrStep> plan;
    for(const unsigned family:order){FsrStep step;step.family=family;
        for(std::size_t n=0;n<offered.size();++n)if(FsrFamily(offered[n])==family&&(!step.offered||FsrRank(offered[n])>FsrRank(offered[step.index]))){step.offered=true;step.index=n;}
        plan.push_back(step);}
    return plan;
}
// One version passed over before the running one. sdk_result: 0 when the SDK
// does not offer it, otherwise the refused creation's return code.
struct FsrSkip {unsigned family=0;std::uint32_t sdk_result=0;};
inline std::string FsrSkipText(const std::vector<FsrSkip>& skipped){
    std::string text;for(const auto& s:skipped){if(!text.empty())text+=", ";text+=FsrLabel(s.family);text+=s.sdk_result?" failed "+std::to_string(s.sdk_result):" not offered";}return text;
}
// Fits the 64 byte provider field of the worker status, plain ASCII.
inline std::string FsrDescription(const std::string& selected,const std::vector<FsrSkip>& skipped){return skipped.empty()?selected:selected+" ("+FsrSkipText(skipped)+")";}
// Values that differ from the SDK defaults, per FSR generation; negative: SDK
// default. FSR 4 ignores the four history values and the reactive mask.
struct FsrTuning {float velocity=-1,reactiveness=-1,shading=-1,accumulation=-1,disocclusion=-2,sharpness=.65f,still_sharpness=1.f;};  // sharpness: docs/ON12-STATIC-VIEW-STABILITY.md
// Sharpening flickers only while the camera moves: full strength at rest, gliding so that neither start nor stop is a step.
inline float FsrSharpness(float now,const FsrTuning& t,float camera_pixels,float ms,bool reset)noexcept{
    const float goal=camera_pixels<.05f?t.still_sharpness:t.sharpness;if(reset||!(now>=0))return goal;
    const float step=(ms>0&&ms<100?ms:16.f)*(goal<now?.002f:.0005f);return now<goal?(now+step<goal?now+step:goal):(now-step>goal?now-step:goal);
}
inline FsrTuning FsrTuningFor(unsigned)noexcept{return {};}
}
