// Part of on12_spatial_hook.cpp: effect replacements (docs/REMASTER-EFFECTS.md).
// Owns: the programs of smoke, fire, sky, rain and lightning and their switch.
#pragma once
#include "remaster_fx.h"

namespace {
// Effect programs (remaster_fx.h, on12-effects.private.command: 1 light level, 2 full). Off by default.
// Never destroyed: a static object would release Direct3D objects while Windows unloads this DLL.
RemasterFx::Effects& effects=*new RemasterFx::Effects;bool effects_active=false,effects_opened=false;DWORD effects_sequence=0,effects_enabled=0;std::uint64_t effects_foreign=0;

struct EffectsFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-effects.private.command",packet)||packet.enabled>2||packet.sequence<=effects_sequence)return;
        effects_sequence=packet.sequence;effects_enabled=packet.enabled;
        RemasterFx::Settings wanted;wanted.enabled=effects_enabled!=0;wanted.full=effects_enabled==2;
        // The file is read when it is switched on for the first time.
        if(effects_enabled&&!effects_opened){effects_opened=true;try{effects.Open(directory+L"\\on12-effects-programs.private.bin",wanted);}catch(...){effects.Close();}}
        effects.Set(wanted);effects_foreign=0;effects_active=effects_enabled&&effects.Ready();
    }
    static void Rebind()noexcept{if(effects_active)effects.Frame();}
    static void Release(IDirect3DDevice9*)noexcept{effects_foreign=0;if(effects_opened)effects.Release();}
    static void Stop(IDirect3DDevice9* device)noexcept{effects_active=false;Release(device);}
    static void Report(std::ostringstream& text){
        const auto& c=effects.counters;
        text<<",\"effects_sequence\":"<<effects_sequence<<",\"effects_enabled\":"<<effects_enabled<<",\"effects_active\":"<<effects_active<<",\"effects_draws\":"<<c.draws<<",\"effects_particles\":"<<c.particles
            <<",\"effects_pairs\":"<<c.pairs<<",\"effects_unknown_pairs\":"<<c.unknown<<",\"effects_programs\":"<<c.programs<<",\"effects_failed\":"<<c.failed<<",\"effects_sunless\":"<<c.sunless<<",\"effects_pointed\":"<<c.pointed
            <<",\"effects_sun\":["<<effects.sun[0]<<','<<effects.sun[1]<<','<<effects.sun[2]<<']';
    }
    // Replaces the pixel program of one effect draw and puts the game's back.
    struct Draw {
        bool replaced=false;
        // Thousands of draws, at most some hundred effects: the others leave as in the water feature.
        explicit Draw(IDirect3DDevice9* d)noexcept{
            if(!effects_active||effects_foreign==shader_generation)return;
            if(draw_cache_enabled&&draw_state.shader_generation==shader_generation&&SUCCEEDED(draw_state.shader_hr)&&effects.Foreign(draw_state.vs,draw_state.ps)){effects_foreign=shader_generation;return;}
            Begin(d);
        }
        ~Draw(){if(replaced){Guard guard;Scope scope;effects.End(context->NativeDevice());}}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        void Begin(IDirect3DDevice9* d)noexcept{
            // Not SceneGeometryDraw: the sky and the flash in the clouds use no projection of the world.
            if(ForeignTarget()||!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui())return;
            try{Guard guard;Scope scope;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!SceneColourDraw(d,vs,ps))return;
                replaced=effects.Begin(context->NativeDevice(),vs.Get(),ps.Get());
            }catch(...){effects_active=false;}
        }
    };
};
}
