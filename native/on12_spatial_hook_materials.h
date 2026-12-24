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
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-material.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.enabled>(RemasterMaterial::Rock|RemasterMaterial::Stone)||command.sequence<=material_sequence)return;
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
        // SceneOwn is false inside a Scope: check it first.
        if(!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui()||!boundary->Geometry())return;
        try{Guard guard;Scope scope;IDirect3DSurface9* target=nullptr;D3DSURFACE_DESC desc{};
            if(!CachedTarget(target,desc)||(desc.Format!=D3DFMT_A8R8G8B8&&desc.Format!=D3DFMT_X8R8G8B8)||desc.Width!=render_width||desc.Height!=render_height)return;
            Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!CachedShaders(d,vs,ps)||!vs||!ps)return;
            replaced=materials.Begin(context->NativeDevice(),vs.Get(),ps.Get());
        }catch(...){material_active=false;}
    }
};
}
