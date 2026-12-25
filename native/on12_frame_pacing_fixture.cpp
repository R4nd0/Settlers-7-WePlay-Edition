// CPU fixture: display divisors, the automatic frame-generation rule and the
// refresh clock of the frame limiter.
#include <algorithm>
#include "on12_frame_limiter.h"
#include <cstdio>
#include <random>
using namespace On12Graphics::Pacing;
namespace {int checks=0,failures=0;void Check(bool okay,const char* what){++checks;if(!okay){++failures;std::printf("failed: %s\n",what);}}
bool Is(const Choice& c,unsigned refreshes,bool generate){return c.refreshes==refreshes&&c.generate==generate;}}
int main(){
    // The fixed 60 fps cap: generation only on whole multiples of 120.
    for(double hz:{120.,119.88,119.,240.,239.,239.76,360.,359.})Check(GenerationFits(hz,60),"multiple of 120 generates");
    for(double hz:{0.,59.94,60.,75.,90.,100.,144.,143.9,165.,170.,180.,179.9,200.,280.})Check(!GenerationFits(hz,60),"other rates do not generate at 60");
    Check(GenerationFits(143.9,72)&&GenerationFits(179.9,45)&&GenerationFits(179.9,90)&&!GenerationFits(179.9,60),"other caps");
    Check(Is(Choose(180,2),3,false)&&Is(Choose(60,2),1,false)&&Is(Choose(165,2),3,false)&&Is(Choose(75,2),1,false),"automatic: even without generation");
    Check(Is(Choose(120,2),2,true)&&Is(Choose(144,2),2,true)&&Is(Choose(143,2),2,true)&&Is(Choose(240,2),4,true),"automatic: generates where the doubled rate fits");
    Check(Is(Choose(180,1),4,true)&&Is(Choose(144,1),2,true)&&Is(Choose(120,1),2,true)&&Is(Choose(240,1),4,true)&&Is(Choose(165,1),4,true),"on: a rate that leaves room for generated frames");
    Check(Is(Choose(60,1),1,false)&&Is(Choose(75,1),1,false)&&Is(Choose(59,1),1,false),"on: too slow a display does not halve the game");
    Check(Is(Choose(180,0),3,false)&&Is(Choose(144,0),2,false)&&Is(Choose(0,1),0,false),"off, and unknown display");
    for(double hz=48;hz<=500;hz+=1)for(unsigned mode=0;mode<3;++mode){const auto c=Choose(hz,mode);Check(c.refreshes&&(!c.generate||GenerationFits(hz,c.cap)),"every generated rate fits");}
    // Clock: 179.93 Hz reported as 180, wake-ups 0..0.4 ms late.
    std::mt19937 random(7);std::uniform_real_distribution<double> late(0,4000);const double period=1e7/179.93;DisplayClock clock;clock.Reset(1e7/180);double n=0;
    for(unsigned burst=0;burst<60;++burst){double times[6];for(auto& t:times)t=1e9+(n+=1)*period+late(random);clock.Burst(times,6);n+=45;}
    double worst=0;for(unsigned k=0;k<100;++k){const double at=clock.Next(1e9+(n+k)*period+period*.25,.5);const double phase=(at-1e9)/period;worst=(std::max)(worst,std::fabs(phase-std::floor(phase)-.5));}
    Check(clock.Locked()&&worst<.05,"phase within five percent of a period");
    // Limiter: exact spacing, one refresh later after a miss, fresh start after a pause.
    bool missed=false;const double first=clock.Next(1e9+n*period,.5),p=clock.Period();
    double next=Release(clock,first+p,first,4,.5,missed);Check(!missed&&std::fabs(next-first-4*p)<1,"four refreshes later");
    next=Release(clock,first+4.2*p,first,4,.5,missed);Check(!missed&&std::fabs(next-first-4*p)<1,"a slightly late frame keeps its refresh");
    next=Release(clock,first+4.3*p,first,4,.5,missed);Check(missed&&std::fabs(next-first-5*p)<1,"a late frame takes the next refresh");
    next=Release(clock,first+100.2*p,first,4,.5,missed);Check(std::fabs(next-first-101*p)<1,"a pause is not caught up");
    // Release point with generation: a display that picks frames up at .6 of a
    // refresh and a worker that presents `delay` refreshes after the release.
    Check(std::fabs(GeneratedPhase(180)-.618)<.001&&GeneratedPhase(240)>0&&GeneratedPhase(60)<1&&!GeneratedPhase(0),"start value of the release point");
    const auto play=[&](double delay,double noise,unsigned miss,unsigned& moves){PhaseSearch s;std::uint32_t count=65000,base=65400;std::normal_distribution<double> jitter(0,noise);double worst_tail=0;unsigned tail=0,bad=0;long previous=0;
        for(unsigned f=0;f<6000;++f){const bool late=miss&&!(random()%miss);const double at=.618+s.Offset()+delay+jitter(random)+f*4.;const long shown=static_cast<long>(std::floor(at+.4))+(late?1:0);count+=2;
            if(f>5000){++tail;if(shown-previous!=4&&!late)++bad;}previous=shown;s.Sample(PackShown(count,base+static_cast<std::uint32_t>(shown)),2,late);}
        moves=s.Moves();worst_tail=static_cast<double>(bad)/tail;return worst_tail;};
    unsigned moves=0;Check(play(.48,.04,0,moves)<.02&&!moves,"even from the start: the release point stays");
    Check(play(.98,.04,0,moves)<.02&&moves==1,"slower generation on the edge: half a refresh away");
    for(double d=0;d<1;d+=.05)Check(play(d,.05,0,moves)<.19,"every generation time ends even");
    Check(play(.98,.05,40,moves)<.1,"missed frames do not hide the edge");
    static_cast<void>(play(.48,.6,0,moves));Check(moves<=24,"noise at every position: the search rests");
    {PhaseSearch s;for(unsigned k=0;k<1000;++k)Check(!s.Sample(0,2,false),"no report, no move");}
    std::printf("{\"passed\":%s,\"checks\":%d,\"failed\":%d,\"phase_error\":%.4f}\n",failures?"false":"true",checks,failures,worst);return failures?1:0;
}
