#pragma once
// Relief for a weak card: takes the dearest remaster passes out of the picture,
// least visible first, while the card and not the processor holds the game back.
// Knows only numbers, so the fixture can play whole sessions. The player's
// setting stays what it is; only what the worker is told changes.
#include "on12_remaster_passes.h"

namespace On12Graphics::Remaster {
class Relief {
public:
    // LowMs: how long the game must run below its rate; SettleMs: pause after a change, before the next is considered;
    // ReturnMs: how long the card must have been idle at the full rate before one step comes back.
    static constexpr double LowMs=6000,SettleMs=8000,ReturnMs=120000,Rate=60,Reached=.9,Full=.97,GapMs=250,WaitMs=1,FreeMs=.2,Share=.05;static constexpr unsigned Steps=3;
    static constexpr std::uint32_t Bit(const char* name){for(std::uint32_t n=0;n<Switches;++n){const char *a=name,*b=SwitchNames[n];while(*a&&*a==*b)++a,++b;if(*a==*b)return 1u<<n;}return 0;}
    // What step n (from 1) turns off. Haze, bloom, grading, the form of the light and cloud shadows stay: they make the look and cost little.
    static constexpr std::uint32_t Drops(unsigned n){return n==1?Bit("sun_contact")|Bit("far_shadows")|Bit("contact_shadow")|Bit("bounce_light"):n==2?Bit("foot_shade")|Bit("ambient_occlusion"):n==3?Bit("indirect_light"):0;}
    static constexpr std::uint32_t Mask(std::uint32_t wanted,unsigned step){for(unsigned n=1;n<=step&&n<=Steps;++n)wanted&=~Drops(n);return wanted;}
    struct Sample {
        double ms=0;         // time since the sample before, `frames` real frames
        unsigned frames=0;
        double cap=0;        // rate the game is held at; 0 not known
        double passes_ms=0;  // GPU time of all passes in a frame, 0: they did not run (menu, loading)
        double wait_ms=0;    // time a frame waited for the card to finish the one before
    };
    void Reset(){*this={};}
    unsigned Step()const{return step_;}unsigned Changes()const{return changes_;}double Fps()const{return fps_;}
    // True when Step() changed.
    bool Update(std::uint32_t wanted,const Sample& s){
        if(!(s.ms>0)||!s.frames||s.ms>GapMs*s.frames||!(s.passes_ms>0)){low_=free_=0;return false;}  // loading, a menu, a window in the background
        const double target=s.cap>0&&s.cap<Rate?s.cap:Rate,frame=s.ms/s.frames;fps_=1000/frame;
        if(settle_>0){settle_-=s.ms;return false;}
        // A slow processor also gives a low rate, but then the card has long finished the frame before: nothing to gain.
        low_=fps_<Reached*target&&s.wait_ms>=WaitMs&&s.passes_ms>=Share*frame?low_+s.ms:0;
        // A single stutter in two minutes costs a few seconds of the wait, not all of it.
        free_=!step_||s.wait_ms>FreeMs?0:fps_>=Full*target?free_+s.ms:free_>4*s.ms?free_-4*s.ms:0;
        if(low_>=LowMs){unsigned next=step_+1;while(next<=Steps&&!(Mask(wanted,step_)&Drops(next)))++next;low_=0;if(next>Steps)return false;return Set(next);}
        // One way back for each step, not more: what a second heavy view takes again stays away until the setting changes.
        if(free_>=ReturnMs&&!(returned_>>step_&1)){returned_|=1u<<step_;unsigned next=step_-1;while(next&&!(Mask(wanted,next-1)&Drops(next)))--next;return Set(next);}
        return false;}
private:
    bool Set(unsigned step){step_=step;++changes_;low_=free_=0;settle_=SettleMs;return true;}
    double low_=0,free_=0,settle_=0,fps_=0;unsigned step_=0,changes_=0,returned_=0;
};
static_assert(Relief::Drops(1)&&Relief::Drops(2)&&Relief::Drops(3)&&!(Relief::Drops(1)&Relief::Drops(2))&&Relief::Mask(AllSwitches,3)==(AllSwitches&~(Relief::Drops(1)|Relief::Drops(2)|Relief::Drops(3))),"Relief steps");
}
