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
}
