// Part of on12_spatial_hook.cpp: where the time of the first frames of a world goes (docs/ON12-LOADING.md).
// Owns: the parts, their sums and the frame lists, and the timer step of the process. After the last frame it looks at,
// and until the next world opens, a part costs one comparison.
#pragma once
#include <intrin.h>
#include <psapi.h>
#include <timeapi.h>
#include <atomic>
#pragma comment(lib,"winmm.lib")

namespace {
// Every moment of the owner thread belongs to exactly one part: a part inside another one takes its time out of it.
// game: everything outside, that is its simulation, state calls, locks of buffers and textures.
// draw: our work around a draw; draw_d3d: the draw in D3D9On12, with the uploads of managed textures it brings.
enum class StartPart:unsigned{Game,Draw,DrawD3d,Scene,Limiter,Worker,Present,Frame,Report,Make,Upload,Readback,Count};
constexpr const char* start_names[]{"game","draw","draw_d3d","scene","limiter","worker","present","frame","report","make","upload","readback"};
constexpr size_t StartParts=static_cast<size_t>(StartPart::Count);static_assert(std::size(start_names)==StartParts);
constexpr unsigned StartFirst=3,StartEarly=120,StartLater=240,StartEnd=360,StartPause=30;
struct StartWindow{unsigned frames=0;std::array<long long,StartParts> sum{},most{};std::array<unsigned,StartParts> calls{};
    long long total=0,longest=0;std::uint64_t own=0,all=0,clock=0,faults=0,read=0;};
struct StartTiming{
    bool on=false;StartPart part=StartPart::Game;long long last=0,began=0;std::array<long long,StartParts> now{};std::array<unsigned,StartParts> calls{};
    std::uint64_t own=0,all=0,clock=0,faults=0,read=0,composites=0;unsigned pause=StartPause,age=StartEnd,worlds=0;
    std::array<StartWindow,3> windows{};std::array<std::array<unsigned,3>,StartEarly> list{};  // microseconds: whole frame, game, draws
} start_timing;
long long StartNow()noexcept{LARGE_INTEGER t;QueryPerformanceCounter(&t);return t.QuadPart;}
// The game evens out its frame time: a frame between 30 and 80 % of the recent average waits, in steps of Sleep(1), until it
// has 80 %. At the timer step of 15.6 ms each step may overshoot by most of a refresh, which keeps the average up. So the
// host asks for steps of 1 ms, for this process and until it ends (the host stays loaded). A thread of its own measures
// one Sleep(1) in microseconds: before, after, and at the start of the last world. The game's thread never waits for it.
struct StartTimer{std::atomic<unsigned> before{0},after{0},world{0},result{~0u};std::atomic<bool> busy{false};bool asked=false;} start_timer;
unsigned StartSleep()noexcept{LARGE_INTEGER f{};QueryPerformanceFrequency(&f);Sleep(1);const auto at=StartNow();for(int n=0;n<8;++n)Sleep(1);
    return static_cast<unsigned>((StartNow()-at)*125000/f.QuadPart);}
DWORD WINAPI StartTimerThread(void* first)noexcept{
    if(first){start_timer.before=StartSleep();start_timer.result=timeBeginPeriod(1);start_timer.after=StartSleep();}else start_timer.world=StartSleep();
    start_timer.busy=false;return 0;}
void StartTimerAsk(bool first)noexcept{
    if(start_timer.busy.exchange(true))return;
    const HANDLE thread=CreateThread(nullptr,0,StartTimerThread,first?&start_timer:nullptr,0,nullptr);
    if(thread)CloseHandle(thread);else{if(first)start_timer.result=timeBeginPeriod(1);start_timer.busy=false;}
}
struct StartScope{
    bool active;StartPart before=StartPart::Game;
    explicit StartScope(StartPart part)noexcept:active(start_timing.on&&GetCurrentThreadId()==owner){if(!active)return;auto& t=start_timing;Charge(t);before=t.part;t.part=part;++t.calls[static_cast<size_t>(part)];}
    ~StartScope(){if(!active)return;auto& t=start_timing;Charge(t);t.part=before;}
    StartScope(const StartScope&)=delete;StartScope& operator=(const StartScope&)=delete;
    static void Charge(StartTiming& t)noexcept{const auto at=StartNow();t.now[static_cast<size_t>(t.part)]+=at-t.last;t.last=at;}
};
// At the start of each Present: the frame since the last one is complete.
void StartFrame(std::uint64_t composites)noexcept{
    auto& t=start_timing;const bool world=composites!=t.composites;t.composites=composites;
    if(!start_timer.asked){start_timer.asked=true;StartTimerAsk(true);}
    if(world){if(t.pause>=StartPause){StartTimerAsk(false);t.age=0;t.windows={};t.list={};++t.worlds;}else if(t.age<StartEnd)++t.age;t.pause=0;}else if(t.pause<StartPause)++t.pause;
    // Between two worlds it runs as well: when the next one opens its first frame is already under way.
    const bool wanted=t.age<StartEnd||t.pause>=StartPause;if(!wanted){t.on=false;return;}
    std::uint64_t own_cycles=0,all_cycles=0;QueryThreadCycleTime(GetCurrentThread(),&own_cycles);QueryProcessCycleTime(GetCurrentProcess(),&all_cycles);const std::uint64_t clock=__rdtsc();
    PROCESS_MEMORY_COUNTERS memory{};memory.cb=sizeof(memory);GetProcessMemoryInfo(GetCurrentProcess(),&memory,sizeof(memory));IO_COUNTERS io{};GetProcessIoCounters(GetCurrentProcess(),&io);
    if(t.on)StartScope::Charge(t);const auto at=t.on?t.last:StartNow();
    if(t.on&&world){const long long whole=at-t.began;
        const int which=t.age<StartFirst?0:t.age<StartEarly?1:t.age>=StartLater&&t.age<StartEnd?2:-1;
        if(which>=0){auto& w=t.windows[static_cast<size_t>(which)];++w.frames;w.total+=whole;w.longest=(std::max)(w.longest,whole);
            for(size_t n=0;n<StartParts;++n){w.sum[n]+=t.now[n];w.most[n]=(std::max)(w.most[n],t.now[n]);w.calls[n]+=t.calls[n];}
            w.own+=own_cycles-t.own;w.all+=all_cycles-t.all;w.clock+=clock-t.clock;w.faults+=static_cast<DWORD>(memory.PageFaultCount-static_cast<DWORD>(t.faults));w.read+=io.ReadTransferCount-t.read;}
        if(t.age<StartEarly){static LARGE_INTEGER frequency{};if(!frequency.QuadPart)QueryPerformanceFrequency(&frequency);
            const auto us=[&](long long v){return static_cast<unsigned>(v*1000000/frequency.QuadPart);};
            t.list[t.age]={us(whole),us(t.now[0]),us(t.now[1]+t.now[2])};}}
    t.on=true;t.part=StartPart::Game;t.now={};t.calls={};t.last=t.began=at;t.own=own_cycles;t.all=all_cycles;t.clock=clock;t.faults=memory.PageFaultCount;t.read=io.ReadTransferCount;
}
// Milliseconds: [sum, longest in one frame, calls]. threads_*: processors kept busy by the owner thread and by the process.
void StartReport(std::ostringstream& text){
    const auto& t=start_timing;LARGE_INTEGER f{};QueryPerformanceFrequency(&f);const auto ms=[&](long long v){return static_cast<double>(v*10000/f.QuadPart)/10;};
    text<<",\"timer_result\":"<<static_cast<int>(start_timer.result.load())<<",\"timer_sleep_us\":["<<start_timer.before<<','<<start_timer.after<<','<<start_timer.world<<']';
    text<<",\"start_worlds\":"<<t.worlds<<",\"start_age\":"<<t.age;const char* names[]{"start_first","start_early","start_later"};
    for(size_t k=0;k<3;++k){const auto& w=t.windows[k];text<<",\""<<names[k]<<"\":{\"frames\":"<<w.frames<<",\"total\":["<<ms(w.total)<<','<<ms(w.longest)<<']';
        for(size_t n=0;n<StartParts;++n)text<<",\""<<start_names[n]<<"\":["<<ms(w.sum[n])<<','<<ms(w.most[n])<<','<<w.calls[n]<<']';
        const auto share=[&](std::uint64_t v){return w.clock?static_cast<double>(v*100/w.clock)/100:0.;};
        text<<",\"threads_own\":"<<share(w.own)<<",\"threads_all\":"<<share(w.all)<<",\"page_faults\":"<<w.faults<<",\"read_kb\":"<<w.read/1024<<'}';}
    text<<",\"start_frames_us\":[";for(size_t n=0;n<t.list.size()&&n<=t.age;++n)text<<(n?",[":"[")<<t.list[n][0]<<','<<t.list[n][1]<<','<<t.list[n][2]<<']';text<<']';
}
// The game makes, fills and reads resources. Passed on unchanged, only timed.
template<UINT Slot,StartPart Part,class... Argument> HRESULT STDMETHODCALLTYPE StartTimed(IDirect3DDevice9* d,Argument... value){
    const StartScope scope(Part);return SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,Argument...)>(Slot)(d,value...);}
}
