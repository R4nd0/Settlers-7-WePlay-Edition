#pragma once
// Runtime side of external presentation (x86 D3D9On12 build only).
// While a window is marked external, the SDK worker owns that window's only
// flip swap chain. D3D9On12 then releases its own DXGI swap chain once and,
// for every D3D9 Present into that window, submits the frame's work without
// presenting. Clearing the mark lets the next Present recreate the swap chain.
#include <windows.h>
#include <cstdint>

namespace On12PresentationControl {
#pragma pack(push,4)
// Exported as WePlayOn12PresentationControl(void*): the caller passes this
// packet; the runtime fills the counters and returns a Status.
struct Packet {
    std::uint32_t size=sizeof(Packet),version=1,operation=0,window=0,external=0;
    std::uint32_t releases=0,suppressed=0,windows=0;
};
#pragma pack(pop)
static_assert(sizeof(Packet)==32,"On12 presentation control ABI");
enum Operation:std::uint32_t {Query=0,Set=1};
enum Status:DWORD {Accepted=0,Malformed=1,Full=2};
// Called from Device::Present with the target window.
bool External(HWND window)noexcept;
void Released()noexcept;
void Suppressed()noexcept;
}
