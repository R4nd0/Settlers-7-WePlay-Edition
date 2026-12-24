// Part of on12_spatial_hook.cpp: filled sides on ultrawide screens (docs/REMASTER-UI.md).
// Owns: the side fill and its switch.
#pragma once
#include "remaster_ui.h"

namespace {
// Off by default (on12-ui.private.command: 1 on). Never destroyed: a static object would
// release Direct3D objects while Windows unloads this DLL.
RemasterUi::Sidefill& sidefill=*new RemasterUi::Sidefill;bool ui_active=false;DWORD ui_sequence=0,ui_enabled=0;
std::uint64_t ui_time_frame=0;LONGLONG ui_ticks=0,ui_ticks_worst=0,ui_ticks_sum=0;std::uint64_t ui_timed=0;

struct UiFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-ui.private.command",packet)||packet.enabled>1||packet.sequence<=ui_sequence)return;
        ui_sequence=packet.sequence;ui_enabled=packet.enabled;ui_active=ui_enabled!=0;
        ui_ticks=ui_ticks_worst=ui_ticks_sum=0;ui_timed=0;
        if(!ui_active)sidefill.Release();
    }
    static void Release(IDirect3DDevice9*)noexcept{sidefill.Release();}
    static void Stop(IDirect3DDevice9*)noexcept{ui_active=false;sidefill.Release();}
    static void Report(std::ostringstream& text){
        const auto& c=sidefill.counters;LARGE_INTEGER f{};QueryPerformanceFrequency(&f);const double us=f.QuadPart?1e6/static_cast<double>(f.QuadPart):0;
        text<<",\"ui_sequence\":"<<ui_sequence<<",\"ui_enabled\":"<<ui_enabled<<",\"ui_active\":"<<ui_active<<",\"ui_boards\":"<<c.boards<<",\"ui_loadings\":"<<c.loadings
            <<",\"ui_textures\":"<<c.textures<<",\"ui_declined\":"<<c.declined<<",\"ui_failed\":"<<c.failed
            <<",\"ui_frame_us\":"<<(ui_timed?static_cast<double>(ui_ticks_sum)*us/static_cast<double>(ui_timed):0)<<",\"ui_worst_us\":"<<static_cast<double>(ui_ticks_worst)*us;
    }
    // Draws before the game's own interface draw and leaves its state as it was. World draws leave at once.
    struct Draw {
        explicit Draw(IDirect3DDevice9* d)noexcept{if(ui_active&&scene&&scene->Ui()&&SceneOwn(d))Before(d);}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        static void Before(IDirect3DDevice9* d)noexcept{
            LARGE_INTEGER from{},to{};QueryPerformanceCounter(&from);
            try{Guard guard;Scope scope_;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;
                if(CachedShaders(d,vs,ps)&&vs&&ps&&sidefill.Interface(vs.Get()))sidefill.Before(context->NativeDevice(),presents);
            }catch(...){ui_active=false;}
            QueryPerformanceCounter(&to);
            if(ui_time_frame!=presents){if(ui_ticks){ui_ticks_sum+=ui_ticks;++ui_timed;ui_ticks_worst=(std::max)(ui_ticks_worst,ui_ticks);}ui_ticks=0;ui_time_frame=presents;}
            ui_ticks+=to.QuadPart-from.QuadPart;
        }
    };
};
}
