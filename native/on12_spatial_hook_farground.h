// Part of on12_spatial_hook.cpp: far ground replacements (docs/REMASTER-FARGROUND.md).
// Owns: the far ground programs and their switch.
//
// The base ground is also the draw by which the host finds the main colour pass and reads the
// sun (ReactiveSources::MainColourAnchor). That happens in DrawHooks, by the game's own shader
// objects, before any feature draws: SceneDraw and SceneDrawIndexed. The replacement is bound
// only while the original draw call runs, on the device below, so neither the game's nor the host's
// view of the bound pair ever changes.
#pragma once
#include "remaster_farground.h"

namespace {
// Switch: on12-farground.private.command, 1 light, 2 full. Off by default. Never destroyed: a
// static object would release Direct3D objects while Windows unloads this DLL.
RemasterFarGround::FarGround& farground=*new RemasterFarGround::FarGround;bool farground_active=false,farground_opened=false;DWORD farground_sequence=0,farground_level=0;
enum class FarGroundChoice{Unknown,Original,Replaced};FarGroundChoice farground_choice=FarGroundChoice::Unknown;auto farground_generation=shader_generation;

struct FarGroundFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-farground.private.command",packet)||(packet.enabled&~DWORD(RemasterFarGround::GameSeason))>RemasterFarGround::Full||packet.sequence<=farground_sequence)return;
        farground_sequence=packet.sequence;farground_level=packet.enabled&~DWORD(RemasterFarGround::GameSeason);RemasterSeason::wanted=farground_level&&!(packet.enabled&RemasterFarGround::GameSeason);
        RemasterFarGround::Settings wanted;wanted.level=farground_level;wanted.mip_bias=render_width&&output_width?std::log2(static_cast<float>(render_width)/output_width):0.f;
        // The files are read when it is switched on for the first time.
        if(farground_level&&!farground_opened){farground_opened=true;try{farground.Open(directory+L"\\on12-farground-programs.private.bin",directory+L"\\on12-farground-land.private.bin",wanted);}catch(...){farground.Close();}}
        farground.Set(wanted);farground_active=farground_level&&farground.Ready();farground_choice=FarGroundChoice::Unknown;
    }
    static void Rebind()noexcept{farground_choice=FarGroundChoice::Unknown;if(farground_active)farground.Frame();}
    static void Look()noexcept{if(farground.Looking()){Guard guard;Scope scope;farground.Look(context->NativeDevice());}}
    static void Release(IDirect3DDevice9* device)noexcept{farground_choice=FarGroundChoice::Unknown;if(farground_opened)farground.Release(device);}
    static void Stop(IDirect3DDevice9* device)noexcept{farground_active=false;Release(device);}
    static void Report(std::ostringstream& text){
        const auto& c=farground.counters;
        text<<",\"farground_sequence\":"<<farground_sequence<<",\"farground_level\":"<<farground_level<<",\"farground_active\":"<<farground_active
            <<",\"farground_draws\":"<<c.draws<<",\"farground_pairs\":"<<c.pairs<<",\"farground_unknown_pairs\":"<<c.unknown<<",\"farground_programs\":"<<c.programs<<",\"farground_failed\":"<<c.failed
            <<",\"farground_map_share\":"<<c.map.share<<",\"farground_map_metres\":"<<c.map.metres<<",\"farground_no_extent\":"<<c.no_extent<<",\"farground_whole_maps\":"<<c.whole_maps<<",\"farground_windows\":"<<c.windows
            <<",\"season_known\":"<<(RemasterSeason::wanted&&RemasterSeason::tint[0][3]>0)<<",\"season_grass\":["<<RemasterSeason::tint[1][0]<<","<<RemasterSeason::tint[1][1]<<","<<RemasterSeason::tint[1][2]<<"],\"season_bare\":["<<RemasterSeason::tint[0][0]<<","<<RemasterSeason::tint[0][1]<<","<<RemasterSeason::tint[0][2]<<"]";
    }
    // Replaces the pixel program of one ground draw and puts the game's back.
    struct Draw {
        bool replaced=false;
        explicit Draw(IDirect3DDevice9* d)noexcept{if(farground_active)Begin(d);}
        ~Draw(){if(replaced){Guard guard;Scope scope;farground.End(context->NativeDevice());}}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        void Begin(IDirect3DDevice9* d)noexcept{
            const bool same=draw_cache_enabled&&farground_generation==shader_generation;
            if(same&&farground_choice==FarGroundChoice::Original)return;
            if(!same&&draw_cache_enabled&&draw_state.shader_generation==shader_generation&&SUCCEEDED(draw_state.shader_hr)&&farground.Foreign(draw_state.vs,draw_state.ps)){
                farground_generation=shader_generation;farground_choice=FarGroundChoice::Original;return;}
            if(ForeignTarget()||!SceneGeometryDraw(d))return;
            try{Guard guard;Scope scope;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!SceneColourDraw(d,vs,ps))return;
                if(same&&farground_choice==FarGroundChoice::Replaced)replaced=farground.Again(context->NativeDevice());
                if(!replaced)replaced=farground.Begin(context->NativeDevice(),vs.Get(),ps.Get());
                farground_generation=shader_generation;farground_choice=replaced?FarGroundChoice::Replaced:FarGroundChoice::Original;
            }catch(...){farground_active=false;}
        }
    };
};
}
