// Part of on12_spatial_hook.cpp: remaster passes of the worker (docs/REMASTER-FRAME-CONTRACT.md).
// Owns: the wanted passes and what was last sent.
#pragma once

namespace {
// Remaster passes in the worker (on12-remaster.private.command). Off by default.
DWORD remaster_sequence=0,remaster_enabled=0,remaster_view=0,remaster_look=0;std::uint64_t remaster_sent_frame=0;std::uint32_t remaster_accepted=0;bool remaster_pending=false;HRESULT remaster_hr=S_FALSE;

void RemasterCommand()noexcept {
    // Bits of `enabled`: On12Graphics::Remaster::SwitchNames; `view` 1..3 shows
    // occlusion, contact shadow or normals instead of the picture; `look` 0
    // default, 1 subtle, 2 strong.
    struct Command{DWORD size=24,version=1,sequence=0,enabled=0,view=0,look=0;};Command command;
    if(!ReadCommand(L"on12-remaster.private.command",command)||command.look>=On12Graphics::Remaster::Wire::Looks
        ||command.enabled>On12Graphics::Remaster::AllSwitches||command.view>3||command.sequence<=remaster_sequence)return;
    remaster_sequence=command.sequence;remaster_enabled=command.enabled;remaster_view=command.view;remaster_look=command.look;remaster_pending=true;
}
// Hands a new choice to the worker, repeats it for a reconnected worker and
// reads the pass timers every 60 frames. Nothing is sent while all is off.
void RemasterPasses()noexcept {
    if(!context||!context->ReconstructionReady())return;
    if(remaster_accepted!=reconstruction_accepted_sequence){remaster_accepted=reconstruction_accepted_sequence;remaster_pending|=remaster_enabled!=0;}
    if(!remaster_pending&&(!remaster_enabled||presents<remaster_sent_frame+60))return;
    remaster_pending=false;remaster_sent_frame=presents;remaster_hr=context->ControlPasses(remaster_enabled,remaster_view,remaster_look);
}
struct RemasterFeature:On12Graphics::HookFeature {
    static void Command()noexcept{RemasterCommand();RemasterPasses();}
    static void Report(std::ostringstream& text){const auto passes=context?context->Passes():On12Graphics::Reconstruction::PassState{};
        text << ",\"remaster_supported\":true,\"remaster_sequence\":" << remaster_sequence << ",\"remaster_enabled\":" << passes.enabled << ",\"remaster_view\":" << passes.view << ",\"remaster_look\":" << passes.look
            << ",\"remaster_hr\":" << static_cast<long>(remaster_hr) << ",\"remaster_result\":" << static_cast<long>(passes.result) << ",\"remaster_reports\":" << passes.reports << ",\"remaster_ms\":{";
        bool first=true;if(passes.count==On12Graphics::Remaster::Timers)for(std::uint32_t n=0;n<passes.count;++n)if(passes.ran>>n&1){text << (first?"\"":",\"") << On12Graphics::Remaster::TimerNames[n] << "\":" << passes.milliseconds[n];first=false;}
        text << '}';
    }
};
}
