// Part of on12_spatial_hook.cpp: windows, glowing parts, cloth, building sites and ruins (docs/REMASTER-CLOTH.md).
// Owns: their programs and their switch.
#pragma once
#include "remaster_cloth.h"

namespace {
// remaster_cloth.h, on12-cloth.private.command: 1 windows and glowing parts, 2 cloth, 4 building
// sites and ruins, 8 the cheaper programs. Off by default. Never destroyed: a static object would
// release Direct3D objects while Windows unloads this DLL.
RemasterCloth::Cloth& cloth=*new RemasterCloth::Cloth;bool cloth_active=false,cloth_opened=false;DWORD cloth_sequence=0,cloth_enabled=0;
enum class ClothChoice{Unknown,Original,Replaced};ClothChoice cloth_choice=ClothChoice::Unknown;auto cloth_generation=shader_generation;

struct ClothFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(ReadCommand(L"on12-cloth.private.command",packet)&&packet.enabled<=(RemasterCloth::All|RemasterCloth::Simple)&&packet.sequence>cloth_sequence){
            cloth_sequence=packet.sequence;cloth_enabled=packet.enabled;
            RemasterCloth::Settings wanted;wanted.groups=cloth_enabled;
            // The file is read when it is switched on for the first time.
            if(cloth_enabled&&!cloth_opened){cloth_opened=true;try{cloth.Open(directory+L"\\on12-cloth-programs.private.bin",wanted);}catch(...){cloth.Close();}}
            cloth.Set(wanted);cloth_choice=ClothChoice::Unknown;
        }
        cloth_active=(cloth_enabled&RemasterCloth::All)&&cloth.Ready();
    }
    static void Rebind()noexcept{cloth_choice=ClothChoice::Unknown;if(cloth_active)cloth.Frame();}
    static void Release(IDirect3DDevice9*)noexcept{cloth_choice=ClothChoice::Unknown;if(cloth_opened)cloth.Release();}
    static void Stop(IDirect3DDevice9* device)noexcept{cloth_active=false;Release(device);}
    static void Report(std::ostringstream& text){
        const auto& c=cloth.counters;
        text<<",\"cloth_sequence\":"<<cloth_sequence<<",\"cloth_enabled\":"<<cloth_enabled<<",\"cloth_active\":"<<cloth_active
            <<",\"cloth_draws\":"<<c.draws<<",\"cloth_pairs\":"<<c.pairs<<",\"cloth_unknown_pairs\":"<<c.unknown<<",\"cloth_programs\":"<<c.programs<<",\"cloth_failed\":"<<c.failed;
    }
    // Replaces the pixel program of one draw and puts the game's back.
    struct Draw {
        bool replaced=false;
        explicit Draw(IDirect3DDevice9* d)noexcept{if(cloth_active)Begin(d);}
        ~Draw(){if(replaced){Guard guard;Scope scope;cloth.End(context->NativeDevice());}}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        void Begin(IDirect3DDevice9* d)noexcept{
            // Most draws are of other kinds: they leave by the shader generation or the host's shader pointers.
            const bool same=draw_cache_enabled&&cloth_generation==shader_generation;
            if(same&&cloth_choice==ClothChoice::Original)return;
            if(!same&&draw_cache_enabled&&draw_state.shader_generation==shader_generation&&SUCCEEDED(draw_state.shader_hr)&&cloth.Foreign(draw_state.vs,draw_state.ps)){
                cloth_generation=shader_generation;cloth_choice=ClothChoice::Original;return;}
            if(ForeignTarget()||!SceneGeometryDraw(d))return;
            try{Guard guard;Scope scope;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!SceneColourDraw(d,vs,ps))return;
                if(same&&cloth_choice==ClothChoice::Replaced)replaced=cloth.Again(context->NativeDevice());
                if(!replaced)replaced=cloth.Begin(context->NativeDevice(),vs.Get(),ps.Get());
                cloth_generation=shader_generation;cloth_choice=replaced?ClothChoice::Replaced:ClothChoice::Original;
            }catch(...){cloth_active=false;}
        }
    };
};
}
