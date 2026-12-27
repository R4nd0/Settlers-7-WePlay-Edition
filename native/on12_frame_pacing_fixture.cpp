// CPU fixture: display divisors, the automatic frame-generation rule and the
// refresh clock of the frame limiter.
#include <algorithm>
#include "on12_frame_limiter.h"
#include "on12_remaster_relief.h"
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
    // The rate really reached: a game that needs `plain` ms a frame, and `extra` ms more with generation, behind the limiter's cap.
    struct Seen {bool held=false;unsigned switches=0,holds=0;double first=0,shortest=1e9;};
    const auto game=[&](double hz,unsigned mode,double seconds,const auto& cost){GenerationGuard g;const auto planned=Choose(hz,mode),plain=Choose(hz,0);Seen r;double t=0,last=0;std::normal_distribution<double> jitter(0,1.5);
        while(t<seconds*1000){const bool on=planned.generate&&!g.Held();const double ms=(std::max)(1000/(on?planned.cap:plain.cap),cost(t/1000,on)+jitter(random));t+=ms;
            if(g.Sample(ms,planned.generate,planned.cap,plain.cap)){if(!r.switches)r.first=t/1000;else r.shortest=(std::min)(r.shortest,(t-last)/1000);last=t;++r.switches;}}
        r.held=g.Held();r.holds=g.Holds();return r;};
    const auto steady=[](double ms,double extra){return [=](double,bool on){return ms+(on?extra:0);};};
    for(double hz:{60.,75.,120.,143.9,144.,165.,179.9,180.,240.,360.})for(unsigned mode=0;mode<3;++mode)Check(!game(hz,mode,300,steady(12,2)).switches,"a game that reaches its rate keeps its setting");
    for(double hz:{120.,144.,165.,180.,240.}){const auto r=game(hz,1,120,steady(31,3));Check(r.held&&r.switches==1&&r.first>2.5&&r.first<4.5,"about 30 frames a second: off after three seconds, and it stays off");}
    Check(game(120,2,120,steady(31,3)).held&&!game(180,2,120,steady(31,3)).switches,"automatic: the same rule where it generates");
    {const auto r=game(180,1,600,steady(23,3));Check(r.held&&r.switches==1,"43 without and 38 with generation: stays off");}
    {const auto r=game(180,1,60,[](double t,bool on){return (t>10&&t<30?30.:14.)+(on?2:0);});Check(!r.held&&r.switches==2&&r.shortest>17,"a heavy view of twenty seconds: off once and back");}
    // The worst case: fast without generation, too slow with it. The pauses grow to a minute.
    {const auto r=game(180,1,1800,steady(18,9));Check(r.switches>4&&r.switches<70&&r.shortest>2.5,"generation that costs too much is tried ever more rarely");}
    {GenerationGuard g;for(unsigned k=0;k<200;++k)Check(!g.Sample(k%4?16.7:900,true,45,60)&&!g.Held(),"loading and pauses are not a slow game");}
    // Relief of a weak card: whole sessions of a game that needs `cpu` ms of the processor and `gpu` ms of the card a frame, passes included.
    {using On12Graphics::Remaster::Relief;constexpr std::uint32_t Full=32248,Subtle=511;const double share[]{1,.8,.65,.4};
        struct Played {unsigned step=0,changes=0;double first=0,shortest=1e9;};
        const auto relief=[&](std::uint32_t wanted,double minutes,double cap,const auto& cpu,const auto& gpu,double passes){Relief r;Played p;double t=0,last=0;std::normal_distribution<double> noise(0,.4);
            while(t<minutes*60000){const double fx=passes*share[r.Step()],c=cpu(t/1000),g=gpu(t/1000)+fx,ms=(std::max)({1000/cap,c,g})+std::fabs(noise(random));Relief::Sample s;s.frames=60;s.ms=60*ms;s.cap=cap;s.passes_ms=fx;s.wait_ms=(std::max)(0.,g-(std::max)(c,1000/cap))+.02;t+=s.ms;
                if(r.Update(wanted,s)){if(!p.changes)p.first=t/1000;else p.shortest=(std::min)(p.shortest,(t-last)/1000);last=t;++p.changes;}}
            p.step=r.Step();return p;};
        const auto always=[](double ms){return [ms](double){return ms;};};
        for(double cap:{45.,60.,90.})for(std::uint32_t w:{Full,Subtle}){Check(!relief(w,60,cap,always(8),always(4),1).changes,"a strong card keeps the whole picture");Check(!relief(w,60,cap,always(30),always(12),4).changes,"a slow processor takes nothing from the picture");}
        {const auto seen=relief(Full,60,60,always(12),always(30),7);Check(seen.step==3&&seen.changes==3&&seen.first>6&&seen.first<14&&seen.shortest>14,"a card that is far too slow: three steps, apart, and no more");}
        {const auto seen=relief(Subtle,60,60,always(12),always(30),5);Check(seen.step==2&&seen.changes==2,"subtle has two steps");}
        {const auto seen=relief(Full,60,60,always(8),always(12.5),6.6);Check(seen.step&&seen.step<3&&seen.changes<=3*3,"a card that is a little too slow: only what is needed");}
        for(double turn:{20.,60.,200.,600.}){const auto seen=relief(Full,240,60,always(8),[=](double t){return std::fmod(t,turn)<turn/2?22.:6.;},6);Check(seen.changes<=9&&seen.shortest>=14,"heavy and light views in turn: nine changes at most, however long");}
        {const auto seen=relief(Full,60,60,always(8),[](double t){return t>60&&t<80?25.:6.;},4);Check(!seen.step&&seen.changes>=2,"one heavy view: everything comes back");}
        {const auto seen=relief(Full,60,60,always(8),[](double t){return t>60&&t<64?40.:6.;},4);Check(!seen.changes,"four slow seconds change nothing");}
        {Relief r;Relief::Sample s;s.frames=60;s.ms=60*600;s.passes_ms=6;s.wait_ms=20;for(unsigned k=0;k<50;++k)Check(!r.Update(Full,s),"loading is no slow card");s.ms=60*40;s.passes_ms=0;for(unsigned k=0;k<50;++k)Check(!r.Update(Full,s),"a menu without passes counts nothing");}
        Check(Relief::Mask(Full,3)==(8u|16|32|64|128|256|4096)&&Relief::Mask(Full,0)==Full&&Relief::Mask(0,3)==0,"what stays: haze, shafts, bloom, contrast, grading, form, clouds");}
    std::printf("{\"passed\":%s,\"checks\":%d,\"failed\":%d,\"phase_error\":%.4f}\n",failures?"false":"true",checks,failures,worst);return failures?1:0;
}
