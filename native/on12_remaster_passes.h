#pragma once
// Names behind the bits of the remaster pass packets, shared by host and
// worker (remaster_frame_contract.h, native/remaster_effects.h).
#include "remaster_frame_contract.h"
#include <cstring>

namespace On12Graphics::Remaster {
// Bit n of ControlPacket.enabled switches SwitchNames[n]. Off is the default.
inline constexpr const char* SwitchNames[]{"ambient_occlusion","contact_shadow","bounce_light","aerial_perspective","light_shafts","bloom","local_contrast","grading","sun_and_shade","valley_fog","indirect_light","sun_contact","cloud_shadows","far_shadows","foot_shade"};
inline constexpr std::uint32_t Switches=static_cast<std::uint32_t>(sizeof(SwitchNames)/sizeof(*SwitchNames)),AllSwitches=(1u<<Switches)-1;
// Entry n of ReportPacket.milliseconds and bit n of ReportPacket.ran. The last one is no pass: how long a frame
// waited in the worker for the graphics card to finish the frame before, about 0 while the card keeps up.
inline constexpr const char* TimerNames[]{"total","surface","crowns","ambient_occlusion","contact_shadow","bounce_light","shade","sun_contact","indirect_light","sun_and_shade","valley_fog","aerial_perspective","light_shafts","tone","bloom","local_contrast","grading","finish","cloud_shadows","far_shadows","foot_shade","ground_shade","gpu_wait"};
inline constexpr std::uint32_t Timers=static_cast<std::uint32_t>(sizeof(TimerNames)/sizeof(*TimerNames));
static_assert(Timers<=Wire::MaxPasses,"Pass report capacity");
inline std::uint32_t SwitchIndex(const char* name)noexcept{for(std::uint32_t n=0;n<Switches;++n)if(!std::strcmp(name,SwitchNames[n]))return n;return Switches;}
inline std::uint32_t TimerIndex(const char* name)noexcept{for(std::uint32_t n=0;n<Timers;++n)if(!std::strcmp(name,TimerNames[n]))return n;return Timers;}
}
