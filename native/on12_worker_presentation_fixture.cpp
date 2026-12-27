// CPU fixture for the worker-presentation policy: every transition that can
// leave D3D9 presenting into a window that still has the worker's swap chain,
// or leave the window without any presenter, is checked against a scripted target.
#include "on12_worker_presentation.h"
#include <cstdio>
using On12Graphics::WorkerPresentation;using State=WorkerPresentation::State;
namespace {
struct Target final:On12Graphics::WorkerPresentationTarget {
    bool ready=true,bound=false,exited=false,runtime=true,marked=false,runtime_releases_on_present=true,holds=true;std::uint32_t releases=0,suppressed=0;
    HRESULT bind=S_OK,control=S_OK,present=S_OK,stop=S_OK;unsigned binds=0,controls=0;std::uint32_t generation=9;unsigned presents=0,hudless=0,stops=0;
    bool SessionReady()override{return ready;}bool Bound()override{return bound;}
    bool MarkExternal(HWND,bool external)override{if(!runtime)return false;marked=external;return true;}
    std::uint32_t RuntimeReleases()override{return releases;}std::uint32_t RuntimeSuppressed()override{return suppressed;}
    std::uint32_t flags=0;HRESULT Bind(HWND,std::uint32_t g,std::uint32_t f,std::array<char,64>*)override{++binds;flags=f;generation=g;if(SUCCEEDED(bind))bound=true;return bind;}
    HRESULT Control(std::uint32_t g)override{++controls;generation=g;return control;}
    HRESULT Present(float,bool h)override{++presents;if(h)++hudless;return present;}
    HRESULT Stop()override{++stops;if(SUCCEEDED(stop)||exited)bound=false;return stop;}
    bool WorkerExited()override{return exited;}
    // The game's D3D9 Present: the runtime releases its swap chain for a marked window.
    bool refuses=false;unsigned given_up=0;bool GiveUpOwnPresent()override{if(refuses)++given_up;return refuses;}
    void D3D9Present(){if(marked&&runtime_releases_on_present){++suppressed;if(holds)++releases;}holds=!marked;}
};
HWND Window(){return reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x1234));}
int checks=0,failures=0;
void Check(bool okay,const char* what){++checks;if(!okay){++failures;std::printf("failed: %s\n",what);}}
// One game frame: policy before Present, then D3D9 Present.
void Frame(WorkerPresentation& p,Target& t,bool minimized=false,bool hudless=true){p.Frame(t,Window(),0,minimized,16.f,hudless);t.D3D9Present();}
void Bring(WorkerPresentation& p,Target& t){p.Configure(1,true);Frame(p,t);Frame(p,t);}
}
int main(){
    {WorkerPresentation p;Target t;Frame(p,t);Check(p.Current()==State::Native&&!t.marked,"off stays native");}
    {WorkerPresentation p;Target t;p.Configure(1,true);Frame(p,t);
        Check(p.Current()==State::Arming&&t.marked&&t.binds==0,"first frame only marks; D3D9 Present releases the runtime chain");
        Frame(p,t);Check(p.Current()==State::Worker&&t.binds==1&&t.presents==1&&t.hudless==1,"second frame binds and presents");
        Frame(p,t,false,false);Check(t.presents==2&&t.hudless==1&&p.Report().hudless_presents==1,"HUD-less only when captured");
        Frame(p,t,true);Check(t.presents==2&&p.Current()==State::Worker&&t.marked,"minimised: nothing handed over, mark kept");}
    {WorkerPresentation p;Target t;t.runtime_releases_on_present=false;p.Configure(1,true);Frame(p,t);Frame(p,t);
        Check(p.Current()==State::Native&&!t.marked&&t.binds==0&&p.Report().reason==WorkerPresentation::RuntimeKeptSwapChain,"runtime that kept its chain: never bind");
        Frame(p,t);Check(p.Current()==State::Native&&!t.marked,"no retry before the wait");
        for(unsigned n=0;n+2<WorkerPresentation::RetryFrames;++n)Frame(p,t);Check(p.Current()==State::Native&&!t.marked,"still waiting");
        t.runtime_releases_on_present=true;Frame(p,t);Check(p.Current()==State::Arming&&t.marked,"retry after the wait arms again");
        Frame(p,t);Check(p.Current()==State::Worker&&t.binds==1,"a runtime that now releases its chain binds");}
    {WorkerPresentation p;Target t;t.runtime_releases_on_present=false;p.Configure(1,true);
        for(unsigned n=0;n<(WorkerPresentation::RetryLimit+2)*(WorkerPresentation::RetryFrames+2);++n)Frame(p,t);
        Check(p.Current()==State::Native&&!t.marked&&p.Report().failures==WorkerPresentation::RetryLimit+1,"bounded retries, then native for good");}
    {WorkerPresentation p;Target t;t.holds=false;p.Configure(1,true);Frame(p,t);Frame(p,t);
        Check(p.Current()==State::Worker&&t.binds==1&&!p.Report().failures,"a runtime without a swap chain yet has nothing to release: bind at once");}
    {WorkerPresentation p;Target t;t.refuses=true;t.runtime_releases_on_present=false;p.Configure(1,true);Frame(p,t);Check(t.given_up==0,"arming frame still shown by the host");Frame(p,t);
        Check(p.Current()==State::Worker&&t.binds==1&&t.given_up==1&&!p.Report().failures,"D3D9 refuses the window: the host gives up its own chain, then bind");}
    {WorkerPresentation p;Target t;t.runtime=false;p.Configure(1,true);Frame(p,t);Check(p.Current()==State::Native&&p.Report().reason==WorkerPresentation::RuntimeUnsupported,"runtime without export");}
    {WorkerPresentation p;Target t;t.bind=E_FAIL;p.Configure(1,true);Frame(p,t);Frame(p,t);
        Check(p.Current()==State::Native&&!t.marked&&t.stops==0&&p.Report().failures==1,"bind failure returns the window at once");
        p.Configure(1,true);t.bind=S_OK;Frame(p,t);Frame(p,t);Check(p.Current()==State::Worker&&t.binds==2,"a new setting retries");}
    {WorkerPresentation p;Target t;Bring(p,t);t.present=S_FALSE;
        for(unsigned n=0;n+1<WorkerPresentation::TimeoutLimit;++n)Frame(p,t);Check(p.Current()==State::Worker&&t.marked,"single timeouts keep the worker");
        Frame(p,t);Check(p.Current()==State::Native&&!t.marked&&t.stops==1&&p.Report().reason==WorkerPresentation::Unresponsive,"repeated timeouts release");}
    {WorkerPresentation p;Target t;Bring(p,t);t.present=E_FAIL;Frame(p,t);Check(p.Current()==State::Native&&!t.marked&&t.stops==1,"present failure releases");}
    {WorkerPresentation p;Target t;Bring(p,t);p.Configure(2,true);Frame(p,t);Check(t.controls==1&&p.Current()==State::Worker,"generation change without rebinding");
        p.Configure(0,true);Frame(p,t);Check(p.Current()==State::Native&&!t.marked&&t.stops==1,"off: stop, then clear");}
    {WorkerPresentation p;Target t;Bring(p,t);t.stop=E_FAIL;p.Configure(0,true);Frame(p,t);
        Check(p.Current()==State::Releasing&&t.marked,"stuck worker: mark kept, D3D9 must not present into its window");
        t.stop=S_OK;Frame(p,t);Check(p.Current()==State::Releasing&&t.marked,"a later stop acknowledgement alone is not enough");
        t.exited=true;Frame(p,t);Check(p.Current()==State::Native&&!t.marked,"cleared once the worker exited");}
    {WorkerPresentation p;Target t;Bring(p,t);t.bound=false;Frame(p,t);Check(p.Current()==State::Native&&!t.marked,"session lost its presentation: release");}
    {WorkerPresentation p;Target t;Bring(p,t);t.ready=false;Frame(p,t);Check(p.Current()==State::Native&&!t.marked,"session not ready: release");}
    {WorkerPresentation p;Target t;Bring(p,t);p.Release(t);Check(p.Current()==State::Native&&!t.marked&&t.stops==1,"reset/shutdown release");
        p.Release(t);Check(t.stops==1,"release is idempotent");}
    {WorkerPresentation p;Target t;p.Configure(1,true,2);Frame(p,t);Frame(p,t);Check(t.flags==3&&p.Current()==State::Worker,"pacing choice and HUD-less slots reach the binding");}
    {WorkerPresentation p;Target t;p.Configure(1,false,2|1);Frame(p,t);Frame(p,t);Check(t.flags==2,"HUD-less slots follow the HUD-less setting only");}
    {WorkerPresentation p;Target t;p.Configure(1,true);Frame(p,t);p.Release(t);Check(p.Current()==State::Native&&!t.marked&&t.stops==0,"release while arming only clears the mark");}
    {WorkerPresentation p;Target t;p.Configure(2,true);p.Resolve(true,false);Frame(p,t);Frame(p,t);Check(t.generation==0&&p.Current()==State::Worker&&p.Generation()==2,"automatic on an unsuitable display: worker presents without generation");
        p.Resolve(true,true);Frame(p,t);Check(t.controls==1&&t.generation==1&&t.stops==0,"another display switches generation without rebinding");
        p.Resolve(false,false);Frame(p,t);Check(t.controls==2&&t.generation==2,"without a limiter the worker decides");
        p.Resolve(true,true);p.Configure(0,true);Frame(p,t);Check(p.Current()==State::Native&&!t.marked,"off stays off");}
    {WorkerPresentation p;Target t;p.Configure(1,true);p.Frame(t,nullptr,WorkerPresentation::Fullscreen,false,16.f,true);
        Check(p.Current()==State::Native&&!t.marked&&p.Report().reason==WorkerPresentation::Fullscreen,"unsuitable window stays native");}
    std::printf("{\"passed\":%s,\"checks\":%d,\"failed\":%d}\n",failures?"false":"true",checks,failures);return failures?1:0;
}
