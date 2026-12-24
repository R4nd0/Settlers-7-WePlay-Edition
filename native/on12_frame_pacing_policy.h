#pragma once
// Which game frame rate a display can show evenly, and whether generated
// frames fit. Shared by the host (limiter) and the SDK worker (automatic frame
// generation); pure arithmetic, tested by on12_frame_pacing_fixture.
#include <cmath>

namespace On12Graphics::Pacing {
constexpr double PreferredFps=60,MinimumGeneratedFps=40,MaximumFps=75,Tolerance=.02;
struct Choice {unsigned refreshes=0;double cap=0;bool generate=false;};  // refreshes: display periods per real frame
// value is a whole multiple (at least once) of step; the tolerance covers
// 59.94/143.9/179.9 Hz and the truncated integers Windows reports for them.
inline bool WholeMultiple(double value,double step){if(!(value>0)||!(step>0))return false;const double r=value/step,n=std::floor(r+.5);return n>=1&&std::fabs(r-n)<=n*Tolerance;}
// Generated frames are even only when every one of the doubled frames gets the
// same whole number of refreshes: 120/240 Hz at 60 fps, 144 Hz at 72 fps.
inline bool GenerationFits(double refresh_hz,double cap){return WholeMultiple(refresh_hz,2*cap);}
// The divisor of the refresh rate nearest to `preferred` (by ratio). step 2:
// only divisors that leave room for one generated frame.
inline unsigned Divisor(double refresh_hz,double preferred,unsigned step){
    unsigned best=0;double distance=0;
    for(unsigned n=step;n<=32;n+=step){const double d=std::fabs(std::log(refresh_hz/n/preferred));if(!best||d<distance){best=n;distance=d;}}return best;}
// mode: 0 off, 1 on, 2 automatic. Automatic keeps the frame rate that suits
// the display without generation and generates only if the doubled rate fits.
// On lowers the real frame rate to one that fits (180 Hz: 45), but not below
// MinimumGeneratedFps, where interpolation no longer has enough input.
inline Choice Choose(double refresh_hz,unsigned mode,double preferred=PreferredFps){
    if(!(refresh_hz>=30)||refresh_hz>1000)return {};Choice c;c.refreshes=Divisor(refresh_hz,preferred,1);
    if(mode==1){
        // An even divisor whose rate the game can be expected to reach; the refresh
        // tolerance keeps 144/2 = 72 and rejects 90 (180/2) and 82.5 (165/2).
        unsigned best=0;double distance=0;
        for(unsigned n=2;n<=32;n+=2){const double fps=refresh_hz/n;if(fps<MinimumGeneratedFps||fps>MaximumFps)continue;const double d=std::fabs(std::log(fps/preferred));if(!best||d<distance){best=n;distance=d;}}
        if(best){c.refreshes=best;c.generate=true;}
    }
    c.cap=refresh_hz/c.refreshes;if(mode==2)c.generate=c.refreshes%2==0&&c.cap>=MinimumGeneratedFps;return c;
}
}
