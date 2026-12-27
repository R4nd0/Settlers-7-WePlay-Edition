#pragma once
// Host side of worker presentation (frame generation), x86 game process.
// While active, the SDK worker owns the only swap chain of the top-level game
// window; D3D9 keeps calling Present, which the patched runtime turns into a
// flush for that window (WePlayOn12PresentationControl). The window returns
// to D3D9 only after the worker released its swap chain (acknowledged or
// exited), so D3D9 never presents into a window that still has a foreign
// flip swap chain. One owner thread (the game's render/window thread).
#include <windows.h>
#include <array>
#include <cstdint>

namespace On12Graphics {
// The operations the policy needs; the hook implements them with the frame
// context and the runtime export, the fixture with a script.
class WorkerPresentationTarget {
public:
    virtual ~WorkerPresentationTarget()=default;
    virtual bool SessionReady()=0;                         // reconstruction session usable
    virtual bool Bound()=0;                                // worker presentation bound
    virtual bool MarkExternal(HWND,bool external)=0;       // runtime mark; false: runtime lacks it
    virtual std::uint32_t RuntimeReleases()=0;             // runtime swap-chain releases so far
    virtual std::uint32_t RuntimeSuppressed()=0;           // Presents the runtime turned into a flush so far
    // The runtime shows nothing in this window (D3D9 refuses the Present, see
    // on12_own_present.h): it holds no swap chain. The host drops its own one here.
    virtual bool GiveUpOwnPresent(){return false;}
    // flags: PresentWire::BindFlags.
    virtual HRESULT Bind(HWND,std::uint32_t generation,std::uint32_t flags,std::array<char,64>* provider)=0;
    virtual HRESULT Control(std::uint32_t generation)=0;
    // Copies the finished frame (and the HUD-less frame when requested) to the
    // worker. S_OK: handed over; S_FALSE: no latency slot in time.
    virtual HRESULT Present(float frame_ms,bool hudless)=0;
    virtual HRESULT Stop()=0;                              // S_OK once released (acknowledged/exited)
    virtual bool WorkerExited()=0;
};
class WorkerPresentation {
public:
    enum class State:int {Native=0,Arming=1,Worker=2,Releasing=3};
    enum Reason:std::uint32_t {None=0,NoWindow=1,RuntimeUnsupported=3,RuntimeKeptSwapChain=4,Fullscreen=5,NotTopLevel=6,ClearFailed=7,BindFailed=8,PresentFailed=9,Unresponsive=10};
    struct Stats {std::uint64_t presents=0,hudless_presents=0,timeouts=0,failures=0,binds=0,releases=0;HRESULT result=S_FALSE;std::uint32_t reason=None;};
    static constexpr unsigned TimeoutLimit=8;
    // The game's Present did not reach the runtime for this window (or the
    // runtime kept its swap chain): retry a few times.
    static constexpr unsigned RetryFrames=120,RetryLimit=4;
    // generation: 0 off, 1 on, 2 automatic; bind_flags (PresentWire::BindFlags
    // other than HudlessSlots) apply from the next binding. A new setting also
    // retries after a failure.
    void Configure(std::uint32_t generation,bool hudless,std::uint32_t bind_flags=0){generation_=generation;hudless_=hudless;flags_=bind_flags&~1u;failed_=false;retries_=0;retry_wait_=0;}
    // The host's frame limiter knows the frame rate, so it settles whether an
    // automatic (or on) setting generates on this display; without it the
    // worker decides automatic generation for the fixed 60 fps cap.
    void Resolve(bool known,bool generate){resolved_=!known?-1:generate?1:0;}
    // Before D3D9 Present. window: the device's top-level window (null with the
    // reason when unsuitable); hudless_ready: this frame's HUD-less copy exists.
    void Frame(WorkerPresentationTarget&,HWND window,std::uint32_t window_reason,bool minimized,float frame_ms,bool hudless_ready);
    // Device reset, shutdown or session replacement: give the window back.
    void Release(WorkerPresentationTarget&);
    State Current()const{return state_;}bool Active()const{return state_==State::Worker;}bool WantsHudless()const{return state_==State::Worker&&hudless_;}
    std::uint32_t Generation()const{return generation_;}const Stats& Report()const{return stats_;}const std::array<char,64>& Provider()const{return provider_;}
private:
    std::uint32_t Wire()const{return generation_&&resolved_>=0?static_cast<std::uint32_t>(resolved_):generation_;}
    void Clear(WorkerPresentationTarget&);
    void Fail(WorkerPresentationTarget& t,std::uint32_t reason,HRESULT hr){stats_.reason=reason;stats_.result=hr;++stats_.failures;failed_=true;Release(t);}
    State state_=State::Native;HWND window_=nullptr;std::uint32_t generation_=0,active_generation_=0,releases_before_=0,suppressed_before_=0;bool hudless_=true,failed_=false;int resolved_=-1;std::uint32_t flags_=0;unsigned timeouts_=0,retries_=0,retry_wait_=0;
    Stats stats_;std::array<char,64> provider_{};
};
inline void WorkerPresentation::Clear(WorkerPresentationTarget& t){
    if(window_&&!t.MarkExternal(window_,false))stats_.reason=ClearFailed;state_=State::Native;window_=nullptr;++stats_.releases;}
inline void WorkerPresentation::Release(WorkerPresentationTarget& t){
    if(state_==State::Native)return;
    // A stop that failed while the worker still runs keeps the mark until it exits.
    if(state_==State::Releasing){if(t.WorkerExited())Clear(t);return;}
    if(state_==State::Worker){const HRESULT hr=t.Stop();
        if(FAILED(hr)&&!t.WorkerExited()){stats_.result=hr;state_=State::Releasing;return;}}
    Clear(t);
}
inline void WorkerPresentation::Frame(WorkerPresentationTarget& t,HWND window,std::uint32_t window_reason,bool minimized,float frame_ms,bool hudless_ready){
    const bool want=generation_!=0&&t.SessionReady();
    if(state_==State::Releasing){Release(t);return;}
    if(state_==State::Native){
        if(failed_&&stats_.reason==RuntimeKeptSwapChain&&retries_<RetryLimit&&++retry_wait_>=RetryFrames){failed_=false;retry_wait_=0;++retries_;}
        if(!want||failed_)return;
        if(!window){stats_.reason=window_reason?window_reason:NoWindow;failed_=true;return;}
        // This frame's D3D9 Present releases the runtime's own swap chain.
        releases_before_=t.RuntimeReleases();suppressed_before_=t.RuntimeSuppressed();
        if(!t.MarkExternal(window,true)){stats_.reason=RuntimeUnsupported;failed_=true;return;}
        window_=window;state_=State::Arming;return;}
    if(!want||(state_==State::Worker&&!t.Bound())){Release(t);return;}
    if(state_==State::Arming){
        // A Present that was turned into a flush without a release found no swap
        // chain: right after the start the runtime has not made one yet.
        if(!t.GiveUpOwnPresent()&&t.RuntimeReleases()==releases_before_&&t.RuntimeSuppressed()==suppressed_before_){Fail(t,RuntimeKeptSwapChain,E_UNEXPECTED);return;}
        const HRESULT hr=t.Bind(window_,Wire(),flags_|(hudless_?1u:0u),&provider_);if(FAILED(hr)){Fail(t,BindFailed,hr);return;}
        state_=State::Worker;active_generation_=Wire();timeouts_=0;++stats_.binds;stats_.result=hr;}
    if(active_generation_!=Wire()){const HRESULT hr=t.Control(Wire());if(FAILED(hr)){Fail(t,BindFailed,hr);return;}active_generation_=Wire();}
    if(minimized)return;
    const bool hudless=hudless_&&hudless_ready;const HRESULT hr=t.Present(frame_ms,hudless);stats_.result=hr;
    if(hr==S_OK){++stats_.presents;if(hudless)++stats_.hudless_presents;timeouts_=0;return;}
    // A worker that stops accepting frames hands the window back to D3D9.
    if(hr==S_FALSE){++stats_.timeouts;if(++timeouts_<TimeoutLimit)return;Fail(t,Unresponsive,hr);return;}
    Fail(t,PresentFailed,hr);
}
}
