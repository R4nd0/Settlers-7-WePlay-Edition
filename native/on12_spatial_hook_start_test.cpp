// Runs on12_spatial_hook_start.h alone: every moment in one part, the frame windows, a second world, valid JSON.
#include <windows.h>
#include <d3d9.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <sstream>
#include <vector>
namespace {DWORD owner=GetCurrentThreadId();std::array<void*,119> scene_original{};template<class T> T SceneOriginal(UINT slot){return reinterpret_cast<T>(scene_original[slot]);}}
#include "on12_spatial_hook_start.h"
static int failures=0;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);++failures;}}while(false)
static void Spin(long long us){LARGE_INTEGER f;QueryPerformanceFrequency(&f);const auto end=StartNow()+us*f.QuadPart/1000000;while(StartNow()<end){}}
static HRESULT STDMETHODCALLTYPE Copy(IDirect3DDevice9*,IDirect3DBaseTexture9* a,IDirect3DBaseTexture9* b){Spin(300);return a==nullptr&&b==nullptr?S_FALSE:E_FAIL;}
int main(){
    CHECK(!start_timer.asked);StartFrame(0);const auto done=[]{for(int n=0;n<200&&start_timer.busy;++n)Sleep(5);return !start_timer.busy;};CHECK(done());
    CHECK(start_timer.result==TIMERR_NOERROR&&start_timer.before>=900&&start_timer.after>=900&&!start_timer.world);
    CHECK(start_timer.after<4000);   // steps of about 1 ms, not of 15.6 ms
    start_timing={};
    scene_original[31]=reinterpret_cast<void*>(Copy);std::uint64_t worlds=0;const auto& t=start_timing;
    const auto frame=[&](bool world){{const StartScope draw(StartPart::Draw);Spin(50);{const StartScope inner(StartPart::DrawD3d);Spin(100);}}
        CHECK((StartTimed<31,StartPart::Upload,IDirect3DBaseTexture9*,IDirect3DBaseTexture9*>(nullptr,nullptr,nullptr)==S_FALSE));StartFrame(worlds+=world);};
    for(int n=0;n<40;++n)frame(false);CHECK(t.on&&!t.worlds);
    for(int n=0;n<400;++n)frame(true);CHECK(!t.on&&t.worlds==1&&t.age==StartEnd);
    const unsigned frames[]{StartFirst,StartEarly-StartFirst,StartEnd-StartLater};LARGE_INTEGER f;QueryPerformanceFrequency(&f);
    for(size_t k=0;k<3;++k){const auto& w=t.windows[k];long long sum=0;for(auto v:w.sum)sum+=v;CHECK(w.frames==frames[k]);CHECK(sum==w.total);
        CHECK(w.calls[1]==w.frames&&w.calls[2]==w.frames&&w.calls[10]==w.frames&&!w.calls[4]);
        CHECK(w.sum[1]*1000000/f.QuadPart>=49LL*w.frames&&w.sum[2]*1000000/f.QuadPart>=99LL*w.frames&&w.sum[10]*1000000/f.QuadPart>=299LL*w.frames&&w.sum[1]<w.sum[10]);
        CHECK(w.own&&w.own<=w.all+w.all/50&&w.own<=w.clock+w.clock/4);}
    for(int n=0;n<20;++n)frame(false);frame(true);CHECK(t.worlds==1&&!t.on);   // a short pause is the same world
    for(int n=0;n<31;++n)frame(false);frame(true);CHECK(t.worlds==2&&t.age==0&&t.windows[0].frames==1);
    CHECK(done()&&start_timer.world>=900&&start_timer.world<4000);
    std::ostringstream text;StartReport(text);std::printf("{\"failures\":%d%s}\n",failures,text.str().c_str());return failures?1:0;
}
