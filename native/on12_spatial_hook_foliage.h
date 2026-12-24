// Part of on12_spatial_hook.cpp: foliage replacements (docs/REMASTER-FOLIAGE.md).
// Owns: the foliage programs and their switch.
#pragma once
#include "remaster_foliage.h"
#include "on12_spatial_hook_materials.h"

namespace {
// Tree programs (remaster_foliage.h, on12-foliage.private.command: 1 trees, 2 also
// small plants, 3 the same with cheaper plants). Off by default. Never
// destroyed: a static object would release Direct3D objects while Windows unloads this DLL.
RemasterFoliage::Foliage& foliage=*new RemasterFoliage::Foliage;bool foliage_active=false,foliage_opened=false;DWORD foliage_sequence=0,foliage_enabled=0;
enum class FoliageChoice{Unknown,Original,Replaced};FoliageChoice foliage_choice=FoliageChoice::Unknown;auto foliage_generation=shader_generation;
// The colour motion of tree billboards names their original program to the native layer. The shipped
// camera motion mode skips it (bit 7); with it, trees stay original, near ones too.
bool FoliageBlocked()noexcept{return colour_motion_enabled&&!(camera_motion_mode&128);}

struct FoliageFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(ReadCommand(L"on12-foliage.private.command",packet)&&packet.enabled<=3&&packet.sequence>foliage_sequence){
            foliage_sequence=packet.sequence;foliage_enabled=packet.enabled;
            RemasterFoliage::Settings wanted;wanted.enabled=foliage_enabled!=0;wanted.plants=foliage_enabled>=2;wanted.dense=foliage_enabled==2;
            // The file is read when it is switched on for the first time.
            if(foliage_enabled&&!foliage_opened){foliage_opened=true;try{foliage.Open(directory+L"\\on12-foliage-programs.private.bin",wanted);}catch(...){foliage.Close();}}
            foliage.Set(wanted);foliage_choice=FoliageChoice::Unknown;
        }
        foliage_active=foliage_enabled&&foliage.Ready()&&!FoliageBlocked();
    }
    static void Rebind()noexcept{foliage_choice=FoliageChoice::Unknown;if(foliage_active)foliage.Frame();}
    static void Release(IDirect3DDevice9* device)noexcept{foliage_choice=FoliageChoice::Unknown;if(foliage_opened)foliage.Release(device);}
    static void Stop(IDirect3DDevice9* device)noexcept{foliage_active=false;Release(device);}
    static void Report(std::ostringstream& text){
        const auto& c=foliage.counters;
        text<<",\"foliage_sequence\":"<<foliage_sequence<<",\"foliage_enabled\":"<<foliage_enabled<<",\"foliage_active\":"<<foliage_active<<",\"foliage_blocked\":"<<FoliageBlocked()
            <<",\"foliage_draws\":"<<c.draws<<",\"foliage_plant_draws\":"<<c.plant_draws<<",\"foliage_pairs\":"<<c.pairs<<",\"foliage_unknown_pairs\":"<<c.unknown<<",\"foliage_programs\":"<<c.programs<<",\"foliage_failed\":"<<c.failed;
    }
    // Replaces the pixel program of one tree draw and puts the game's back.
    struct Draw {
        bool replaced=false;
        explicit Draw(IDirect3DDevice9* d)noexcept{if(foliage_active)Begin(d);}
        ~Draw(){if(replaced){Guard guard;Scope scope;foliage.End(context->NativeDevice());}}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        void Begin(IDirect3DDevice9* d)noexcept{
            // Most draws are no plants: they leave by the shader generation or the host's shader pointers.
            const bool same=draw_cache_enabled&&foliage_generation==shader_generation;
            if(same&&foliage_choice==FoliageChoice::Original)return;
            if(!same&&draw_cache_enabled&&draw_state.shader_generation==shader_generation&&SUCCEEDED(draw_state.shader_hr)&&foliage.Foreign(draw_state.vs,draw_state.ps)){
                foliage_generation=shader_generation;foliage_choice=FoliageChoice::Original;return;}
            if(ForeignTarget()||!SceneGeometryDraw(d))return;
            try{Guard guard;Scope scope;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!SceneColourDraw(d,vs,ps))return;
                // The materials come first in the list: meadow grass may carry their ground detail already.
                const bool ground=material_active&&material_generation==shader_generation&&material_choice==MaterialChoice::Replaced;
                if(same&&foliage_choice==FoliageChoice::Replaced)replaced=foliage.Again(context->NativeDevice(),ground);
                if(!replaced)replaced=foliage.Begin(context->NativeDevice(),vs.Get(),ps.Get(),ground);
                foliage_generation=shader_generation;foliage_choice=replaced?FoliageChoice::Replaced:FoliageChoice::Original;
            }catch(...){foliage_active=false;}
        }
    };
};
}
