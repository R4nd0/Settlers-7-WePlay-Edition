// Part of on12_spatial_hook.cpp: water replacements (docs/REMASTER-WATER.md).
// Owns: the water programs, the scene copy and their switch.
#pragma once
#include "remaster_water.h"

namespace {
// Water programs (remaster_water.h, on12-water.private.command: 1 calm, 2 strong look; 5 and 6
// the same with ocean, falling water, shores and lava). Off by
// default. Never destroyed: a static object would release Direct3D objects while
// Windows unloads this DLL.
RemasterWater::Water& water=*new RemasterWater::Water;bool water_active=false,water_opened=false;DWORD water_sequence=0,water_enabled=0;std::uint64_t water_present=0,water_foreign=0;

struct WaterFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-water.private.command",packet)||(packet.enabled&~4u)>2||packet.enabled==4||packet.sequence<=water_sequence)return;
        water_sequence=packet.sequence;water_enabled=packet.enabled;
        RemasterWater::Settings wanted;wanted.enabled=water_enabled!=0;wanted.strong=(water_enabled&3)==2?1.f:0.f;wanted.more=(water_enabled&4)!=0;
        // The files are read when it is switched on for the first time.
        if(water_enabled&&!water_opened){water_opened=true;try{water.Open(directory+L"\\on12-water-programs.private.bin",directory+L"\\on12-water-detail.private.bin",wanted);}catch(...){water.Close();}}
        water.Set(wanted);water_foreign=0;water_active=water_enabled&&water.Ready();
    }
    // Also runs for each applied state block: only a new Present may take a new scene copy.
    static void Rebind()noexcept{if(!water_active)return;if(water_present!=presents){water_present=presents;water.Frame();}else water.Rebind();}
    static void Release(IDirect3DDevice9* device)noexcept{water_foreign=0;if(water_opened)water.Release(device);}
    static void Stop(IDirect3DDevice9* device)noexcept{water_active=false;Release(device);}
    static void Report(std::ostringstream& text){
        const auto& c=water.counters;
        text<<",\"water_sequence\":"<<water_sequence<<",\"water_enabled\":"<<water_enabled<<",\"water_more\":"<<((water_enabled&4)!=0)<<",\"water_active\":"<<water_active<<",\"water_draws\":"<<c.draws<<",\"water_scene_copies\":"<<c.copies
            <<",\"water_pairs\":"<<c.pairs<<",\"water_unknown_pairs\":"<<c.unknown<<",\"water_programs\":"<<c.programs<<",\"water_failed\":"<<c.failed<<",\"water_falls\":"<<c.feet<<",\"water_rain\":"<<c.rain<<",\"water_shaded\":"<<c.shaded;
    }
    // Replaces the pixel program of one water draw and puts the game's back.
    struct Draw {
        bool replaced=false;
        // Thousands of draws, about a hundred of them water. With the draw cache on, all others leave
        // here: by the shader generation of the last foreign draw, else by the host's shader pointers.
        explicit Draw(IDirect3DDevice9* d)noexcept{
            if(!water_active||water_foreign==shader_generation)return;
            if(draw_cache_enabled&&draw_state.shader_generation==shader_generation&&SUCCEEDED(draw_state.shader_hr)&&water.Foreign(draw_state.vs,draw_state.ps)){water_foreign=shader_generation;return;}
            Begin(d);
        }
        ~Draw(){if(replaced){Guard guard;Scope scope;water.End(context->NativeDevice());}}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        void Begin(IDirect3DDevice9* d)noexcept{
            if(ForeignTarget()||!SceneGeometryDraw(d))return;
            try{Guard guard;Scope scope;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!SceneColourDraw(d,vs,ps))return;
                // The distance of the scene, as the reconstruction has it: the ocean of medium quality gets none from the game.
                ComPtr<IDirect3DTexture9> distance;if(temporal_camera_frame==presents+1&&automatic_depth)automatic_depth->GetContainer(__uuidof(IDirect3DTexture9),reinterpret_cast<void**>(distance.GetAddressOf()));
                replaced=water.Begin(context->NativeDevice(),vs.Get(),ps.Get(),distance.Get(),sun_mask_surface&&sun_mask_frame==presents+1?sun_mask_texture:nullptr);
            }catch(...){water_active=false;}
        }
    };
};
}
