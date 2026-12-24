// Part of on12_spatial_hook.cpp: roads, paths and yards (docs/REMASTER-ROADS.md).
// Owns: the road programs and their switch.
#pragma once
#include "remaster_roads.h"

namespace {
// Ground decals (remaster_roads.h, on12-roads.private.command: 1 full, 2 light level). Off by default.
// Never destroyed: a static object would release Direct3D objects while Windows unloads this DLL.
RemasterRoads::Roads& roads=*new RemasterRoads::Roads;bool roads_active=false,roads_opened=false;DWORD roads_sequence=0,roads_enabled=0;
enum class RoadChoice{Unknown,Original,Replaced};RoadChoice road_choice=RoadChoice::Unknown;auto road_generation=shader_generation;

struct RoadFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(ReadCommand(L"on12-roads.private.command",packet)&&packet.enabled<=2&&packet.sequence>roads_sequence){
            roads_sequence=packet.sequence;roads_enabled=packet.enabled;
            RemasterRoads::Settings wanted;wanted.enabled=roads_enabled!=0;wanted.edge[2]=roads_enabled==1?1.f:0.f;
            // The file is read when it is switched on for the first time.
            if(roads_enabled&&!roads_opened){roads_opened=true;try{roads.Open(directory+L"\\on12-roads-programs.private.bin",directory+L"\\on12-roads-detail.private.bin",wanted);}catch(...){roads.Close();}}
            roads.Set(wanted);road_choice=RoadChoice::Unknown;
        }
        roads_active=roads_enabled&&roads.Ready();
    }
    static void Rebind()noexcept{road_choice=RoadChoice::Unknown;if(roads_active)roads.Frame();}
    static void Release(IDirect3DDevice9* device)noexcept{road_choice=RoadChoice::Unknown;if(roads_opened)roads.Release(device);}
    static void Stop(IDirect3DDevice9* device)noexcept{roads_active=false;Release(device);}
    static void Report(std::ostringstream& text){
        const auto& c=roads.counters;
        text<<",\"roads_sequence\":"<<roads_sequence<<",\"roads_enabled\":"<<roads_enabled<<",\"roads_active\":"<<roads_active
            <<",\"roads_draws\":"<<c.draws<<",\"roads_pairs\":"<<c.pairs<<",\"roads_unknown_pairs\":"<<c.unknown<<",\"roads_programs\":"<<c.programs<<",\"roads_failed\":"<<c.failed;
    }
    // Replaces the pixel program of one ground decal and puts the game's back.
    struct Draw {
        bool replaced=false;
        explicit Draw(IDirect3DDevice9* d)noexcept{if(roads_active)Begin(d);}
        ~Draw(){if(replaced){Guard guard;Scope scope;roads.End(context->NativeDevice());}}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        void Begin(IDirect3DDevice9* d)noexcept{
            // Most draws are no roads: they leave by the shader generation or the host's shader pointers.
            const bool same=draw_cache_enabled&&road_generation==shader_generation;
            if(same&&road_choice==RoadChoice::Original)return;
            if(!same&&draw_cache_enabled&&draw_state.shader_generation==shader_generation&&SUCCEEDED(draw_state.shader_hr)&&roads.Foreign(draw_state.vs,draw_state.ps)){
                road_generation=shader_generation;road_choice=RoadChoice::Original;return;}
            if(ForeignTarget()||!SceneGeometryDraw(d))return;
            try{Guard guard;Scope scope;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!SceneColourDraw(d,vs,ps))return;
                if(same&&road_choice==RoadChoice::Replaced)replaced=roads.Again(context->NativeDevice());
                if(!replaced)replaced=roads.Begin(context->NativeDevice(),vs.Get(),ps.Get());
                road_generation=shader_generation;road_choice=replaced?RoadChoice::Replaced:RoadChoice::Original;
            }catch(...){roads_active=false;}
        }
    };
};
}
