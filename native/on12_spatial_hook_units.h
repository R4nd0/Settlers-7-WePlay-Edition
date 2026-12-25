// Part of on12_spatial_hook.cpp: unit replacements (docs/REMASTER-UNITS.md).
// Owns: the unit programs and their switch.
#pragma once
#include "remaster_units.h"
#include "on12_spatial_hook_materials.h"

namespace {
// People, soldiers, animals and what they carry (remaster_units.h, on12-units.private.command: 1 subtle, 2 full). Off by default. Never
// destroyed: a static object would release Direct3D objects while Windows unloads this DLL.
RemasterUnits::Units& units=*new RemasterUnits::Units;bool units_active=false,units_opened=false;DWORD units_sequence=0,units_enabled=0;
enum class UnitsChoice{Unknown,Original,Replaced};UnitsChoice units_choice=UnitsChoice::Unknown;auto units_generation=shader_generation;

struct UnitsFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(ReadCommand(L"on12-units.private.command",packet)&&packet.enabled<=RemasterUnits::Full&&packet.sequence>units_sequence){
            units_sequence=packet.sequence;units_enabled=packet.enabled;
            const RemasterUnits::Settings wanted=RemasterUnits::Look(units_enabled);
            // The file is read when it is switched on for the first time.
            if(units_enabled&&!units_opened){units_opened=true;try{units.Open(directory+L"\\on12-units-programs.private.bin",wanted);}catch(...){units.Close();}}
            units.Set(wanted);units_choice=UnitsChoice::Unknown;
        }
        units_active=units_enabled&&units.Ready();
    }
    static void Rebind()noexcept{units_choice=UnitsChoice::Unknown;if(units_active)units.Frame();}
    static void Release(IDirect3DDevice9*)noexcept{units_choice=UnitsChoice::Unknown;if(units_opened)units.Release();}
    static void Stop(IDirect3DDevice9* device)noexcept{units_active=false;Release(device);}
    static void Report(std::ostringstream& text){
        const auto& c=units.counters;
        text<<",\"units_sequence\":"<<units_sequence<<",\"units_enabled\":"<<units_enabled<<",\"units_active\":"<<units_active
            <<",\"units_draws\":"<<c.draws<<",\"units_pairs\":"<<c.pairs<<",\"units_unknown_pairs\":"<<c.unknown<<",\"units_programs\":"<<c.programs<<",\"units_failed\":"<<c.failed;
    }
    // Replaces the pixel program of one unit draw and puts the game's back.
    struct Draw {
        bool replaced=false;
        explicit Draw(IDirect3DDevice9* d)noexcept{if(units_active)Begin(d);}
        ~Draw(){if(replaced){Guard guard;Scope scope;units.End(context->NativeDevice());}}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        void Begin(IDirect3DDevice9* d)noexcept{
            // Most draws are no units: they leave by the shader generation or the host's shader pointers.
            const bool same=draw_cache_enabled&&units_generation==shader_generation;
            if(same&&units_choice==UnitsChoice::Original)return;
            if(!same&&draw_cache_enabled&&draw_state.shader_generation==shader_generation&&SUCCEEDED(draw_state.shader_hr)&&units.Foreign(draw_state.vs,draw_state.ps)){
                units_generation=shader_generation;units_choice=UnitsChoice::Original;return;}
            if(ForeignTarget()||!SceneGeometryDraw(d))return;
            try{Guard guard;Scope scope;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!SceneColourDraw(d,vs,ps))return;
                if(same&&units_choice==UnitsChoice::Replaced)replaced=units.Again(context->NativeDevice());
                if(!replaced)units.Surfaces(material_active&&materials.Lend(context->NativeDevice()));
                if(!replaced)replaced=units.Begin(context->NativeDevice(),vs.Get(),ps.Get());
                units_generation=shader_generation;units_choice=replaced?UnitsChoice::Replaced:UnitsChoice::Original;
            }catch(...){units_active=false;}
        }
    };
};
}
