// Part of on12_spatial_hook.cpp: material replacements (docs/REMASTER-MATERIALS.md).
// Owns: the material table and its switch.
#pragma once

namespace {
// Material replacements (remaster_material.h, on12-material.private.command: 1
// cliffs and mountains, 2 buildings, 4 ground, 8 relief on them, 16 relief with fewer samples, 32 own drawn surfaces on buildings). Off by default. Never destroyed: a static
// object would release Direct3D objects while Windows unloads this DLL.
RemasterMaterial::Materials& materials=*new RemasterMaterial::Materials;bool material_active=false,material_opened=false;DWORD material_sequence=0,material_groups=0;

// Most draws follow one with the same programs: one decision holds until the game binds others (shader_generation).
enum class MaterialChoice{Unknown,Original,Replaced};MaterialChoice material_choice=MaterialChoice::Unknown;auto material_generation=shader_generation;

void MaterialCommand()noexcept {
    if(stopped||stopping)return;  // Present goes on after Stop; its Direct3D objects stay released.
    struct Command{DWORD size=16,version=1,sequence=0,enabled=0;};Command command;
    if(!ReadCommand(L"on12-material.private.command",command)||command.enabled>(RemasterMaterial::Rock|RemasterMaterial::Stone|RemasterMaterial::Ground|RemasterMaterial::Relief|RemasterMaterial::Few|RemasterMaterial::Surfaces)||command.sequence<=material_sequence)return;
    material_sequence=command.sequence;material_groups=command.enabled;
    // The files are read when a group is switched on for the first time. Without grass and soil the ground stays original.
    if(material_groups&&!material_opened){material_opened=true;materials.Open(directory+L"\\on12-materials.private.bin",directory+L"\\on12-material-rock.private.bin",{},directory+L"\\on12-material-grass.private.bin",directory+L"\\on12-material-soil.private.bin");materials.Drawn(directory+L"\\on12-material-classes.private.bin",directory+L"\\on12-material-surfaces.private.bin");}
    RemasterMaterial::Settings wanted;wanted.groups=material_groups;wanted.mip_bias=render_width&&output_width?std::log2(static_cast<float>(render_width)/output_width):0.f;materials.Set(wanted);
    material_active=material_groups!=0&&materials.Ready();material_choice=MaterialChoice::Unknown;
}
// Replaces the pixel program of one opaque scene draw and puts the game's back.
// Runs after the draw hooks: they find their roles by the original program.
struct MaterialDraw {
    bool replaced=false;
    explicit MaterialDraw(IDirect3DDevice9* d)noexcept{if(material_active)Begin(d);}
    ~MaterialDraw(){if(replaced){Guard guard;Scope scope;materials.End(context->NativeDevice());}}
    MaterialDraw(const MaterialDraw&)=delete;MaterialDraw& operator=(const MaterialDraw&)=delete;
private:
    void Begin(IDirect3DDevice9* d)noexcept{
        // First what costs least: most draws of a frame belong to programs no group replaces.
        const bool same=draw_cache_enabled&&material_generation==shader_generation;
        if(same&&material_choice==MaterialChoice::Original)return;
        if(!same&&draw_cache_enabled&&draw_state.shader_generation==shader_generation&&materials.Unchanged(draw_state.vs,draw_state.ps)){material_generation=shader_generation;material_choice=MaterialChoice::Original;return;}
        if(ForeignTarget()||!SceneGeometryDraw(d))return;
        try{Guard guard;Scope scope;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!SceneColourDraw(d,vs,ps))return;
            if(same&&material_choice==MaterialChoice::Replaced)replaced=materials.Again(context->NativeDevice());
            if(!replaced)replaced=materials.Begin(context->NativeDevice(),vs.Get(),ps.Get());
            material_generation=shader_generation;material_choice=replaced?MaterialChoice::Replaced:MaterialChoice::Original;
        }catch(...){material_active=false;}
    }
};
struct MaterialFeature:On12Graphics::HookFeature {
    static void Command()noexcept{MaterialCommand();}
    static void Rebind()noexcept{material_choice=MaterialChoice::Unknown;if(material_active)materials.Frame();}
    static void Release(IDirect3DDevice9* device)noexcept{material_choice=MaterialChoice::Unknown;if(material_opened)materials.Release(device);}
    static void Stop(IDirect3DDevice9* device)noexcept{material_active=false;Release(device);}
    static void Report(std::ostringstream& text){
        text << ",\"material_sequence\":" << material_sequence << ",\"material_groups\":" << material_groups << ",\"material_active\":" << material_active << ",\"material_draws\":" << materials.counters.draws
            << ",\"material_pairs\":" << materials.counters.pairs << ",\"material_unknown_pairs\":" << materials.counters.unknown << ",\"material_programs\":" << materials.counters.programs << ",\"material_failed\":" << materials.counters.failed;
    }
    using Draw=MaterialDraw;
};
}
