// Part of on12_spatial_hook.cpp: the cascades of the game's shadows look alike where they meet
// (native/remaster_shadow.h; docs/REMASTER-FRAME-CONTRACT.md, "Shadow cascades").
// Switch: on12-shadow.private.command, 0 off, 1 on. Off by default.
#pragma once
#include "remaster_shadow.h"

namespace {
RemasterShadow::Cascades& cascades=*new RemasterShadow::Cascades;  // never destroyed, as the other features
bool cascades_active=false;DWORD cascades_sequence=0;

struct ShadowFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-shadow.private.command",packet)||packet.enabled>1||packet.sequence<=cascades_sequence)return;
        cascades_sequence=packet.sequence;cascades_active=packet.enabled!=0;
    }
    static void Release(IDirect3DDevice9*)noexcept{cascades.Release();}
    static void Stop(IDirect3DDevice9*)noexcept{cascades_active=false;cascades.Release();}
    static void Report(std::ostringstream& text){
        const auto& c=cascades.counters;
        text<<",\"shadow_sequence\":"<<cascades_sequence<<",\"shadow_active\":"<<cascades_active<<",\"shadow_draws\":"<<c.draws<<",\"shadow_softened\":"<<c.softened<<",\"shadow_ratio\":"<<c.ratio
            <<",\"shadow_ranges\":"<<c.ranges<<",\"shadow_lone\":"<<c.lone<<",\"shadow_programs\":"<<c.programs<<",\"shadow_failed\":"<<c.failed;
    }
    struct Draw {
        bool replaced=false;
        explicit Draw(IDirect3DDevice9* d)noexcept{
            if(!cascades_active||ForeignTarget()||!SceneOwn(d)||scene->Ui()||scene->Suspended())return;
            if(draw_cache_enabled&&draw_state.shader_generation==shader_generation&&SUCCEEDED(draw_state.shader_hr)&&cascades.Foreign(draw_state.ps))return;
            try{Guard guard;Scope scope;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;
                if(SceneColourDraw(d,vs,ps))replaced=cascades.Begin(context->NativeDevice(),ps.Get(),presents);
            }catch(...){cascades_active=false;}
        }
        ~Draw(){if(replaced){Guard guard;Scope scope;cascades.End(context->NativeDevice());}}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    };
};
}
