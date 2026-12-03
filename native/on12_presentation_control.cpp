#include "pch.h"
#include "on12_presentation_control.h"
#include <atomic>

namespace On12PresentationControl {
namespace {
constexpr unsigned Capacity=4;
SRWLOCK lock=SRWLOCK_INIT;HWND windows[Capacity]{};
std::atomic<std::uint32_t> releases{0},suppressed{0},count{0};
}
bool External(HWND window)noexcept{
    if(!window||!count.load(std::memory_order_acquire))return false;
    AcquireSRWLockShared(&lock);bool found=false;for(HWND w:windows)if(w==window){found=true;break;}ReleaseSRWLockShared(&lock);return found;
}
void Released()noexcept{releases.fetch_add(1,std::memory_order_relaxed);}
void Suppressed()noexcept{suppressed.fetch_add(1,std::memory_order_relaxed);}
}
extern "C" DWORD WINAPI WePlayOn12PresentationControl(void* opaque){
    using namespace On12PresentationControl;Packet p;SIZE_T bytes=0;
    if(!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&p,sizeof(p),&bytes)||bytes!=sizeof(p)||p.size!=sizeof(p)||p.version!=1||p.operation>Set||p.external>1)return Malformed;
    DWORD status=Accepted;
    if(p.operation==Set){const HWND window=reinterpret_cast<HWND>(static_cast<std::uintptr_t>(p.window));
        if(!window||!IsWindow(window))return Malformed;
        AcquireSRWLockExclusive(&lock);int slot=-1,empty=-1;for(unsigned n=0;n<Capacity;++n){if(windows[n]==window)slot=static_cast<int>(n);else if(!windows[n]&&empty<0)empty=static_cast<int>(n);}
        if(p.external){if(slot<0){if(empty<0)status=Full;else{windows[empty]=window;count.fetch_add(1,std::memory_order_release);}}}
        else if(slot>=0){windows[slot]=nullptr;count.fetch_sub(1,std::memory_order_release);}
        ReleaseSRWLockExclusive(&lock);}
    p.releases=releases.load(std::memory_order_relaxed);p.suppressed=suppressed.load(std::memory_order_relaxed);p.windows=count.load(std::memory_order_acquire);
    if(!WriteProcessMemory(GetCurrentProcess(),opaque,&p,sizeof(p),&bytes)||bytes!=sizeof(p))return Malformed;return status;
}
