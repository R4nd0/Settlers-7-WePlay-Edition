// Part of on12_spatial_hook.cpp: scene and boundary.
// Owns: the scene targets, the scene/UI boundary, the saved device functions, the
// scene extent and what was seen of the game's own antialiasing.
#pragma once

namespace {
On12Graphics::SceneTargets* scene = nullptr;
On12Graphics::SceneBoundary* boundary = nullptr;
std::array<void*,119> scene_original{};
bool scene_mode = false;
std::uint64_t ui_draw_calls = 0, composite_draw_calls = 0;
bool scene_extent_ready=true;
On12Graphics::SceneExtent scene_extent_basis;
std::uint64_t native_aa_observed_draws=0,native_aa_last_frame=0,native_aa_sample_generation=0;
HRESULT native_aa_sample_hr=S_FALSE;float native_aa_kernel=0;UINT native_aa_width=0,native_aa_height=0;

template<class T> T SceneOriginal(UINT slot){return reinterpret_cast<T>(scene_original[slot]);}
bool SceneOwn(IDirect3DDevice9* d){return scene&&d==admitted&&!internal&&!stopped&&GetCurrentThreadId()==owner;}
template<class Call> HRESULT SceneAccess(Call call){Guard guard;Scope scope;try{return call();}catch(...){failure=403;return E_OUTOFMEMORY;}}
// The two tests of a feature that replaces scene draws. First: a world draw of
// the scene (call it before any Scope, SceneOwn is false inside one).
bool SceneGeometryDraw(IDirect3DDevice9* d){return SceneOwn(d)&&scene->Active()&&!scene->Suspended()&&!scene->Ui()&&boundary->Geometry();}
bool ColourTarget(const D3DSURFACE_DESC& desc)noexcept{return (desc.Format==D3DFMT_A8R8G8B8||desc.Format==D3DFMT_X8R8G8B8)&&desc.Width==render_width&&desc.Height==render_height;}
// Before both, integers only: the cached target already says no (depth pass, shadow map). Needs no
// Guard; about two thousand draws of a frame leave here, in each feature that replaces draws.
bool ForeignTarget()noexcept{return draw_cache_enabled&&draw_state.target_generation==target_generation&&(FAILED(draw_state.target_hr)||!ColourTarget(draw_state.desc));}
// Second, inside Guard and Scope: it goes to the colour target; gives the game's shaders.
bool SceneColourDraw(IDirect3DDevice9* d,Bound<IDirect3DVertexShader9>& vs,Bound<IDirect3DPixelShader9>& ps){
    IDirect3DSurface9* target=nullptr;D3DSURFACE_DESC desc{};
    if(!CachedTarget(target,desc)||!ColourTarget(desc))return false;
    return CachedShaders(d,vs,ps)&&vs&&ps;}
}
