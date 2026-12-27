#pragma once
// Frame limiter of the On12 host: releases each finished frame at a fixed
// place inside a refresh period of the display the window is on, a whole
// number of refreshes after the previous one. A plain timer (dxwrapper's
// limiter) drifts against the display, so frames slip across a refresh and one
// real frame is shown for two, the next for four refreshes.
#include "on12_frame_pacing_policy.h"
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace On12Graphics::Pacing {
// Refresh times of a display from noisy observations. An observation is never
// early, only late (thread wake-up), so each burst contributes its earliest one.
class DisplayClock {
public:
    void Reset(double period){period_=period;nominal_=period;origin_=0;bursts_=0;}
    // residual of a burst's earliest sample; times in ticks.
    void Burst(const double* times,unsigned count){
        if(!count||!(period_>0))return;
        if(!bursts_){origin_=times[0];for(unsigned n=1;n<count;++n){const double r=Residual(times[n]);if(r<0)origin_+=r;}last_=origin_;++bursts_;return;}
        double r=Residual(times[0]);for(unsigned n=1;n<count;++n){const double next=Residual(times[n]);if(next<r)r=next;}
        const double elapsed=std::floor((times[0]-last_)/period_+.5);
        // Phase follows quickly, the period slowly and only near its nominal value.
        const double gain=bursts_<4?.5:.1;origin_+=r*(bursts_<4?1:.4);
        if(elapsed>=1){period_+=gain*r/elapsed;if(std::fabs(period_/nominal_-1)>.02)period_=nominal_;}
        origin_+=std::floor((times[0]-origin_)/period_)*period_;last_=times[0];error_=r;++bursts_;}
    bool Locked()const{return bursts_>=4;}double Period()const{return period_;}double Error()const{return error_;}
    // First time >= t at `phase` (0..1) inside a refresh period.
    double Next(double t,double phase)const{const double base=origin_+phase*period_;return base+std::ceil((t-base)/period_-1e-6)*period_;}
private:
    double Residual(double t)const{const double n=std::floor((t-origin_)/period_+.5);return t-origin_-n*period_;}
    double period_=0,nominal_=0,origin_=0,last_=0,error_=0;unsigned bursts_=0;
};
// A frame this much of a refresh late still reaches the same refresh (the desktop
// picks frames up near 0.45 at the measured 180 Hz) and is released at once.
constexpr double Grace=.25;
// Release time of the next frame: `refreshes` after the previous one. A later
// frame takes the next refresh, not the next multiple; a pause starts afresh.
inline double Release(const DisplayClock& clock,double now,double previous,unsigned refreshes,double phase,bool& late){
    const double due=previous+refreshes*clock.Period();const bool missed=previous>0&&now>due+Grace*clock.Period();late=missed;
    if(previous>0&&now>=due&&!missed)return due;
    if(!(previous>0)||now>=due)return clock.Next(now,phase);
    return clock.Next(due-.5*clock.Period(),phase);}

class FrameLimiter {
public:
    static constexpr double DefaultPhase=.1;
    struct Stats {std::uint64_t frames=0,late=0,restarts=0;double cap=0,refresh=0,clock_error_us=0,wait_ms=0,phase=0,uneven=0,fps=0;unsigned refreshes=0,phase_moves=0,holds=0;bool locked=false,held=false;};
    void Configure(bool enabled,unsigned mode,double preferred,double phase){if(enabled&&enabled_&&mode==mode_&&preferred==preferred_&&phase==phase_)return;
        enabled_=enabled;mode_=mode;preferred_=preferred;phase_=phase;previous_=ended_=0;search_.Reset();guard_.Reset();Choose();if(!enabled)Stop();}
    bool Enabled()const{return enabled_;}const Choice& Current()const{return choice_;}
    Stats Report()const{auto s=stats_;s.cap=choice_.cap;s.refreshes=choice_.refreshes;s.refresh=refresh_;s.phase=Phase();s.uneven=search_.Uneven();s.phase_moves=search_.Moves();s.fps=guard_.Fps();s.held=guard_.Held();s.holds=guard_.Holds();return s;}
    // Owner thread, after Wait: what the worker's swap chain reported (PackShown),
    // 0 while the worker does not present or generate.
    void Shown(std::uint32_t shown){if(enabled_&&choice_.generate)search_.Sample(shown,choice_.refreshes/2,late_);}

    // Owner thread, directly before the frame is handed to its presenter.
    void Wait(HWND window){
        if(!enabled_)return;if(!(stats_.frames++%60))Display(window);if(!choice_.refreshes)return;
        const double now=Now();DisplayClock clock;{std::lock_guard<std::mutex> lock(shared_->lock);clock=shared_->clock;}
        if(!clock.Locked())clock.Reset(frequency_/refresh_);  // no phase yet: steady rate only
        stats_.locked=clock.Locked();stats_.clock_error_us=clock.Error()*1e6/frequency_;
        bool late=false;const double target=clock.Locked()?Release(clock,now,previous_,choice_.refreshes,Phase(),late):(std::max)(now,previous_+choice_.refreshes*clock.Period());
        late_=late;if(late)++stats_.late;stats_.wait_ms+=((std::max)(target-now,0.)*1e3/frequency_-stats_.wait_ms)*.05;
        Sleep(target);previous_=target;
        const double end=Now();if(ended_>0&&guard_.Sample((end-ended_)*1e3/frequency_,planned_.generate,planned_.cap,plain_.cap))Choose();ended_=end;}
    void Stop(){if(!thread_)return;shared_->stop=true;WaitForSingleObject(thread_,1000);CloseHandle(thread_);thread_=nullptr;}
private:
    // Outlives the DLL's statics: at process exit the thread is already gone.
    struct Shared {std::mutex lock;DisplayClock clock;std::atomic<bool> stop{false};wchar_t device[32]{};double period=0;};
    static double Now(){LARGE_INTEGER v;QueryPerformanceCounter(&v);return static_cast<double>(v.QuadPart);}
    // The set phase holds without generation. A worker that generates presents
    // later than the release, see GeneratedPhase.
    double Phase()const{if(!choice_.generate)return phase_;const double p=phase_-DefaultPhase+GeneratedPhase(refresh_)+search_.Offset();return p-std::floor(p);}
    // Held: the setting stays, the game only runs as it would with generation off.
    void Choose(){planned_=refresh_>0?Pacing::Choose(refresh_,mode_,preferred_):Choice{};plain_=refresh_>0?Pacing::Choose(refresh_,0,preferred_):Choice{};choice_=guard_.Held()?plain_:planned_;}
    void Display(HWND window){
        MONITORINFOEXW info{};info.cbSize=sizeof(info);DEVMODEW mode{};mode.dmSize=sizeof(mode);
        const auto monitor=MonitorFromWindow(window,MONITOR_DEFAULTTOPRIMARY);
        if(!monitor||!GetMonitorInfoW(monitor,&info)||!EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode)||mode.dmDisplayFrequency<30)mode.dmDisplayFrequency=60;
        if(thread_&&refresh_==mode.dmDisplayFrequency&&!wcscmp(info.szDevice,device_))return;
        Stop();LARGE_INTEGER f;QueryPerformanceFrequency(&f);frequency_=static_cast<double>(f.QuadPart);refresh_=mode.dmDisplayFrequency;wcscpy_s(device_,info.szDevice);previous_=ended_=0;search_.Reset();guard_.Reset();Choose();++stats_.restarts;
        shared_=new Shared;shared_->period=frequency_/refresh_;shared_->clock.Reset(shared_->period);wcscpy_s(shared_->device,device_);
        thread_=CreateThread(nullptr,0,Observe,shared_,0,nullptr);if(thread_)SetThreadPriority(thread_,THREAD_PRIORITY_TIME_CRITICAL);}
    static DWORD WINAPI Observe(void* context){
        auto& s=*static_cast<Shared*>(context);
        struct Open {HDC dc;UINT adapter;LUID luid;UINT source;};struct Blank {UINT adapter,device,source;};struct Close {UINT adapter;};
        const auto gdi=GetModuleHandleW(L"gdi32.dll");
        const auto open=reinterpret_cast<LONG(APIENTRY*)(Open*)>(GetProcAddress(gdi,"D3DKMTOpenAdapterFromHdc"));
        const auto wait=reinterpret_cast<LONG(APIENTRY*)(const Blank*)>(GetProcAddress(gdi,"D3DKMTWaitForVerticalBlankEvent"));
        const auto close=reinterpret_cast<LONG(APIENTRY*)(const Close*)>(GetProcAddress(gdi,"D3DKMTCloseAdapter"));
        if(!open||!wait||!close)return 1;
        const HDC dc=CreateDCW(nullptr,s.device,nullptr,nullptr);if(!dc)return 2;Open o{};o.dc=dc;const auto opened=open(&o);DeleteDC(dc);if(opened<0)return 3;
        const Blank blank{o.adapter,0,o.source};
        for(unsigned burst=0;!s.stop.load();++burst){
            double times[6];unsigned count=0;
            for(;count<6&&!s.stop.load();++count){if(wait(&blank)<0)break;times[count]=Now();}
            if(count==6){std::lock_guard<std::mutex> lock(s.lock);s.clock.Burst(times,count);}
            ::Sleep(burst<8?20:count==6?250:1000);}
        const Close c{o.adapter};close(&c);return 0;}
    void Sleep(double target){
        if(!timer_)timer_=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        for(;;){const double left=(target-Now())/frequency_;if(left<=0)return;if(left>1)return;  // never hold a frame for a second
            if(left>.0007&&timer_){LARGE_INTEGER due;due.QuadPart=-static_cast<LONGLONG>((left-.0005)*1e7);if(SetWaitableTimer(timer_,&due,0,nullptr,nullptr,FALSE)){WaitForSingleObject(timer_,1000);continue;}}
            YieldProcessor();}}
    bool enabled_=false;unsigned mode_=0;double preferred_=PreferredFps,phase_=DefaultPhase,previous_=0,ended_=0,frequency_=1,refresh_=0;Choice choice_,planned_,plain_;Stats stats_;PhaseSearch search_;GenerationGuard guard_;bool late_=false;
    wchar_t device_[32]{};Shared* shared_=nullptr;HANDLE thread_=nullptr,timer_=nullptr;
};
}
