#pragma once
// Which game frame rate a display can show evenly, and whether generated
// frames fit. Shared by the host (limiter) and the SDK worker (automatic frame
// generation); pure arithmetic, tested by on12_frame_pacing_fixture.
#include <cmath>
#include <cstdint>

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
// Choose knows the planned rate, this watches the one the game really reaches. Below about 40 real frames a
// second the generator guesses too far between two pictures, so it is held off until the game has room again.
// The way back needs more frames than the way out and a longer time, and longer each time it was taken too
// early: a game at the border does not switch back and forth. Loading and pauses (one long frame) do not count.
class GenerationGuard {
public:
    static constexpr double WindowMs=1000,GapMs=250,ReturnFps=48,Reached=.92,Free=.96,SettledMs=60000;static constexpr unsigned LowWindows=3,HighWindows=5,MostWindows=60;
    // Another display or setting: a fresh start, the count of the report stays.
    void Reset(){const auto holds=holds_;*this={};holds_=holds;}
    bool Held()const{return held_;}double Fps()const{return fps_;}unsigned Holds()const{return holds_;}
    // Below which rate generation ends, and from which it may return. The cap itself can lie just above 40 (165 Hz: 41.25).
    static double Low(double generated_cap){return (std::fmin)(MinimumGeneratedFps,Reached*generated_cap);}
    static double High(double plain_cap){return (std::fmin)(ReturnFps,Free*plain_cap);}
    // Once per real frame: the time since the one before, whether the setting generates on this display, its cap
    // with and the cap without generation. True when Held() changed.
    bool Sample(double ms,bool generates,double generated_cap,double plain_cap){
        if(!(ms>0))return false;
        if(ms>GapMs){time_=0;frames_=0;return false;}
        time_+=ms;++frames_;if(!held_)since_+=ms;if(time_<WindowMs)return false;
        fps_=frames_*1000/time_;time_=0;frames_=0;
        if(!generates){run_=0;return false;}
        run_=(held_?fps_>=High(plain_cap):fps_<Low(generated_cap))?run_+1:0;
        if(run_<(held_?wait_:LowWindows))return false;
        run_=0;held_=!held_;
        if(held_){++holds_;wait_=returned_&&since_<SettledMs?(wait_*2<MostWindows?wait_*2:MostWindows):HighWindows;}
        else{returned_=true;since_=0;}
        return true;}
private:
    double time_=0,fps_=0,since_=0;unsigned frames_=0,run_=0,wait_=HighWindows,holds_=0;bool held_=false,returned_=false;
};
// Where in a refresh a frame is released decides whether both displayed frames
// of a pair stay two refreshes apart. The worker presents about GenerationMs
// later, and the desktop picks a window's frame up about PickupMs before the
// refresh: a present that lands on that edge is shown one refresh early or
// late by chance (17 % of the frames at 180 Hz with the release at .1).
// Aim half a refresh away from the edge: shown as planned 97 to 98 % there, 84 %
// a third behind it. Measured on one PC, therefore only the start value of
// PhaseSearch.
constexpr double GenerationMs=2.7,PickupMs=2.2,BehindPickup=.5;
inline double GeneratedPhase(double refresh_hz){if(!(refresh_hz>0))return 0;const double p=BehindPickup-(GenerationMs+PickupMs)*refresh_hz/1000;return p-std::floor(p);}
// Two 16-bit counters of the worker's swap chain (frames presented, refresh at
// which the last of them was shown) in one word; 0: not known.
inline std::uint32_t PackShown(std::uint32_t frames,std::uint32_t refreshes){return (frames&0xffffu)<<16|(refreshes&0xffffu);}
// Keeps the release point where the display shows the frames evenly. Counts how
// often the shown frames took another number of refreshes than planned; when
// that stays above Disturbed (an edge gives about .3) it tries the other quarters of the refresh and keeps the best.
class PhaseSearch {
public:
    static constexpr unsigned Window=90,Skip=6,Positions=4;static constexpr double Limit=.1,Disturbed=.18,Gain=.05;
    void Reset(){*this={};}
    double Offset()const{constexpr double order[Positions]={0,.5,.25,.75};return order[position_];}
    double Uneven()const{return score_;}unsigned Moves()const{return moves_;}
    // Once per game frame. refreshes: planned per shown frame. late: the game
    // missed its release, so the display cannot be even around this frame.
    // Returns true when the release point moved.
    bool Sample(std::uint32_t shown,unsigned refreshes,bool late){
        if(!shown||!refreshes){last_=0;return false;}
        const auto before=last_;last_=shown;if(late)skip_=Skip;
        const unsigned frames=(shown>>16)-(before>>16)&0xffffu,took=(shown-before)&0xffffu;
        if(!before||!frames){if(!frames)last_=before?before:shown;return false;}
        if(skip_){--skip_;return false;}if(frames>8)return false;
        if(took!=frames*refreshes)++uneven_;
        if(++samples_<Window)return false;
        score_=static_cast<double>(uneven_)/samples_;samples_=uneven_=0;
        if(!tried_){ // holding a position
            if(rest_){--rest_;return false;}
            if(score_<=Disturbed){high_=0;return false;}if(++high_<3)return false;
            high_=0;start_=position_;for(auto& s:scores_)s=2;}
        scores_[position_]=score_;++tried_;
        if(score_<=Limit||tried_==Positions){
            // Move for good only where it helps clearly.
            unsigned best=start_;for(unsigned n=0;n<Positions;++n)if(scores_[n]<scores_[start_]-Gain&&scores_[n]<scores_[best])best=n;
            // No position was even: something else disturbs, so ask less often.
            if(scores_[best]>Limit){wait_=wait_?(wait_<120?wait_*2:wait_):15;rest_=wait_;}else wait_=0;
            tried_=0;return Move(best);}
        for(unsigned n=0;n<Positions;++n)if(scores_[n]>1)return Move(n);
        return false;}
private:
    bool Move(unsigned to){if(to==position_)return false;position_=to;++moves_;skip_=Skip;return true;}
    std::uint32_t last_=0;unsigned position_=0,start_=0,skip_=0,samples_=0,uneven_=0,high_=0,tried_=0,rest_=0,wait_=0,moves_=0;double score_=0,scores_[Positions]{2,2,2,2};
};
}
