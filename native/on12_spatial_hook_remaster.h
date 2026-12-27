// Part of on12_spatial_hook.cpp: remaster passes of the worker (docs/REMASTER-FRAME-CONTRACT.md).
// Owns: the wanted passes, what was last sent and the relief of a weak card.
#pragma once
#include "on12_remaster_relief.h"

namespace {
// Remaster passes in the worker (on12-remaster.private.command). Off by default.
DWORD remaster_sequence=0,remaster_enabled=0,remaster_view=0,remaster_look=0;std::uint64_t remaster_sent_frame=0;std::uint32_t remaster_accepted=0;bool remaster_pending=false;HRESULT remaster_hr=S_FALSE;
// Relief (on12_remaster_relief.h): `remaster_enabled` stays what the player chose, the worker gets less of it.
// on12-remaster-relief.private.command, for tests: 0 automatic, 1 never, 2..4 step 1..3 for good.
On12Graphics::Remaster::Relief remaster_relief;DWORD relief_sequence=0,relief_mode=0;LARGE_INTEGER relief_time{};std::uint64_t relief_frame=0;
unsigned ReliefStep()noexcept{return remaster_view||relief_mode==1?0:relief_mode>1?relief_mode-1:remaster_relief.Step();}
std::uint32_t RemasterActive()noexcept{return On12Graphics::Remaster::Relief::Mask(remaster_enabled,ReliefStep());}
void ReliefCommand()noexcept {
    struct Command{DWORD size=16,version=1,sequence=0,mode=0;};Command command;
    if(!ReadCommand(L"on12-remaster-relief.private.command",command)||command.mode>1+On12Graphics::Remaster::Relief::Steps||command.sequence<=relief_sequence)return;
    relief_sequence=command.sequence;relief_mode=command.mode;remaster_relief.Reset();remaster_pending|=remaster_enabled!=0;
}
// After each report of the worker: the rate since the last one and what the card needed.
void ReliefSample()noexcept {
    LARGE_INTEGER now{},rate{};QueryPerformanceCounter(&now);QueryPerformanceFrequency(&rate);const auto passes=context->Passes();
    On12Graphics::Remaster::Relief::Sample s;s.ms=relief_time.QuadPart?1e3*static_cast<double>(now.QuadPart-relief_time.QuadPart)/static_cast<double>(rate.QuadPart):0;s.frames=static_cast<unsigned>(presents-relief_frame);
    s.cap=frame_limiter.Enabled()?frame_limiter.Current().cap:0;if(passes.count==On12Graphics::Remaster::Timers&&(passes.ran&1)){s.passes_ms=passes.milliseconds[0];s.wait_ms=passes.milliseconds[On12Graphics::Remaster::Timers-1];}
    relief_time=now;relief_frame=presents;if(!relief_mode&&!remaster_view&&remaster_relief.Update(remaster_enabled,s))remaster_pending=true;
}

void RemasterCommand()noexcept {
    // Bits of `enabled`: On12Graphics::Remaster::SwitchNames; `view` 1..3 shows
    // occlusion, contact shadow or normals instead of the picture; `look` 0
    // default, 1 subtle, 2 strong.
    struct Command{DWORD size=24,version=1,sequence=0,enabled=0,view=0,look=0;};Command command;
    if(!ReadCommand(L"on12-remaster.private.command",command)||command.look>=On12Graphics::Remaster::Wire::Looks
        ||command.enabled>On12Graphics::Remaster::AllSwitches||command.view>3||command.sequence<=remaster_sequence)return;
    if(command.enabled!=remaster_enabled||command.look!=remaster_look)remaster_relief.Reset();  // another choice of the player starts whole
    remaster_sequence=command.sequence;remaster_enabled=command.enabled;remaster_view=command.view;remaster_look=command.look;remaster_pending=true;
}
// Hands a new choice to the worker, repeats it for a reconnected worker and
// reads the pass timers every 60 frames. Nothing is sent while all is off.
void RemasterPasses()noexcept {
    if(!context||!context->ReconstructionReady())return;
    if(remaster_accepted!=reconstruction_accepted_sequence){remaster_accepted=reconstruction_accepted_sequence;remaster_pending|=remaster_enabled!=0;relief_time={};}
    if(!remaster_pending&&(!remaster_enabled||presents<remaster_sent_frame+60))return;
    remaster_pending=false;remaster_sent_frame=presents;remaster_hr=context->ControlPasses(RemasterActive(),remaster_view,remaster_look);if(SUCCEEDED(remaster_hr)&&remaster_enabled)ReliefSample();
}
struct RemasterFeature:On12Graphics::HookFeature {
    static void Command()noexcept{RemasterCommand();ReliefCommand();RemasterPasses();}
    static void Report(std::ostringstream& text){const auto passes=context?context->Passes():On12Graphics::Reconstruction::PassState{};
        text << ",\"remaster_supported\":true,\"remaster_sequence\":" << remaster_sequence << ",\"remaster_enabled\":" << passes.enabled << ",\"remaster_wanted\":" << remaster_enabled << ",\"remaster_relief\":" << ReliefStep() << ",\"remaster_relief_changes\":" << remaster_relief.Changes() << ",\"remaster_fps\":" << remaster_relief.Fps() << ",\"remaster_view\":" << passes.view << ",\"remaster_look\":" << passes.look
            << ",\"remaster_hr\":" << static_cast<long>(remaster_hr) << ",\"remaster_result\":" << static_cast<long>(passes.result) << ",\"remaster_reports\":" << passes.reports << ",\"remaster_ms\":{";
        bool first=true;if(passes.count==On12Graphics::Remaster::Timers)for(std::uint32_t n=0;n<passes.count;++n)if(passes.ran>>n&1){text << (first?"\"":",\"") << On12Graphics::Remaster::TimerNames[n] << "\":" << passes.milliseconds[n];first=false;}
        text << '}';
    }
};
}
