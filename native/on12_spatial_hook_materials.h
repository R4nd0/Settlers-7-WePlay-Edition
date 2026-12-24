// Part of on12_spatial_hook.cpp: material replacements (docs/REMASTER-MATERIALS.md).
// Owns: the material table and its switch.
#pragma once

namespace {
// Material replacements (remaster_material.h, on12-material.private.command: 1
// cliffs and mountains, 2 buildings). Off by default. Never destroyed: a static
// object would release Direct3D objects while Windows unloads this DLL.
RemasterMaterial::Materials& materials=*new RemasterMaterial::Materials;bool material_active=false,material_opened=false;DWORD material_sequence=0,material_groups=0;

void MaterialCommand()noexcept {
    if(stopped||stopping)return;  // Present goes on after Stop; its Direct3D objects stay released.
    struct Command{DWORD size=16,version=1,sequence=0,enabled=0;};Command command;
    if(!ReadCommand(L"on12-material.private.command",command)||command.enabled>(RemasterMaterial::Rock|RemasterMaterial::Stone)||command.sequence<=material_sequence)return;
    material_sequence=command.sequence;material_groups=command.enabled;
    // The files are read when a group is switched on for the first time.
    if(material_groups&&!material_opened){material_opened=true;materials.Open(directory+L"\\on12-materials.private.bin",directory+L"\\on12-material-rock.private.bin",{});}
    RemasterMaterial::Settings wanted;wanted.groups=material_groups;wanted.mip_bias=render_width&&output_width?std::log2(static_cast<float>(render_width)/output_width):0.f;materials.Set(wanted);
    material_active=material_groups!=0&&materials.Ready();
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
        if(!SceneGeometryDraw(d))return;
        try{Guard guard;Scope scope;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!SceneColourDraw(d,vs,ps))return;
            replaced=materials.Begin(context->NativeDevice(),vs.Get(),ps.Get());
        }catch(...){material_active=false;}
    }
};
struct MaterialFeature:On12Graphics::HookFeature {
    static void Command()noexcept{MaterialCommand();}
    static void Rebind()noexcept{if(material_active)materials.Frame();}
    static void Release(IDirect3DDevice9* device)noexcept{if(material_opened)materials.Release(device);}
    static void Stop(IDirect3DDevice9* device)noexcept{material_active=false;Release(device);}
    static void Report(std::ostringstream& text){
        text << ",\"material_sequence\":" << material_sequence << ",\"material_groups\":" << material_groups << ",\"material_active\":" << material_active << ",\"material_draws\":" << materials.counters.draws
            << ",\"material_pairs\":" << materials.counters.pairs << ",\"material_unknown_pairs\":" << materials.counters.unknown << ",\"material_programs\":" << materials.counters.programs << ",\"material_failed\":" << materials.counters.failed;
    }
    using Draw=MaterialDraw;
};
}
