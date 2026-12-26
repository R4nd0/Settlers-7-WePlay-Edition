// Part of on12_spatial_hook.cpp: the game's shadow result for the worker (tap 4.4
// of docs/REMASTER-FRAME-CONTRACT.md).
// Owns: the copy of the mask and its state. Works only while the worker pass that
// reads it is on; otherwise no texture exists and no call is made.
// Needs on12_spatial_hook_remaster.h (wanted passes).
#pragma once

namespace {
IDirect3DTexture9* sun_mask_texture=nullptr;IDirect3DSurface9* sun_mask_surface=nullptr;
std::uint64_t sun_mask_frame=0,sun_mask_tried=0,sun_mask_frames=0,sun_mask_rejects=0;HRESULT sun_mask_hr=S_FALSE;volatile long long sun_mask_ticks=0;bool sun_mask_stopped=false;
std::uint64_t sun_mask_complete=0;  // the frame whose copy also has the cover in green (on12_spatial_hook_cover.h)
// A view without any pass asks for the copy alone: for its cost and for the proof that it changes nothing.
bool SunMaskWanted()noexcept{return (!remaster_enabled&&remaster_view)||((remaster_enabled>>On12Graphics::Remaster::SwitchIndex("sun_and_shade"))&1)!=0;}
void ReleaseSunMask()noexcept{if(sun_mask_surface)sun_mask_surface->Release();if(sun_mask_texture)sun_mask_texture->Release();sun_mask_surface=nullptr;sun_mask_texture=nullptr;sun_mask_frame=0;}
// At the terrain base draw that gave the light constants of this frame: the
// finished mask is bound at sampler 2. One copy on the raw device, which changes no
// device state; the game may reuse its texture afterwards.
void TakeSunMask()noexcept {
    sun_mask_tried=presents+1;On12Graphics::On12Ticks timer(sun_mask_ticks);auto* raw=context->NativeDevice();
    ComPtr<IDirect3DBaseTexture9> bound;ComPtr<IDirect3DTexture9> texture;ComPtr<IDirect3DSurface9> source;D3DSURFACE_DESC desc{};
    sun_mask_hr=raw->GetTexture(2,&bound);if(SUCCEEDED(sun_mask_hr))sun_mask_hr=bound?bound.As(&texture):E_NOINTERFACE;
    if(SUCCEEDED(sun_mask_hr))sun_mask_hr=texture->GetSurfaceLevel(0,&source);if(SUCCEEDED(sun_mask_hr))sun_mask_hr=source->GetDesc(&desc);
    if(SUCCEEDED(sun_mask_hr)&&(desc.Format!=D3DFMT_A8R8G8B8||desc.Width!=render_width||desc.Height!=render_height||!(desc.Usage&D3DUSAGE_RENDERTARGET)||desc.MultiSampleType!=D3DMULTISAMPLE_NONE))sun_mask_hr=D3DERR_WRONGTEXTUREFORMAT;
    if(SUCCEEDED(sun_mask_hr)&&!sun_mask_surface){sun_mask_hr=raw->CreateTexture(render_width,render_height,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&sun_mask_texture,nullptr);
        if(SUCCEEDED(sun_mask_hr))sun_mask_hr=sun_mask_texture->GetSurfaceLevel(0,&sun_mask_surface);if(FAILED(sun_mask_hr))ReleaseSunMask();}
    if(SUCCEEDED(sun_mask_hr))sun_mask_hr=raw->StretchRect(source.Get(),nullptr,sun_mask_surface,nullptr,D3DTEXF_NONE);
    if(SUCCEEDED(sun_mask_hr)){sun_mask_frame=presents+1;++sun_mask_frames;}else ++sun_mask_rejects;
}
struct SunMaskFeature:On12Graphics::HookFeature {
    static void Release(IDirect3DDevice9*)noexcept{ReleaseSunMask();}
    static void Stop(IDirect3DDevice9*)noexcept{sun_mask_stopped=true;ReleaseSunMask();}
    static void Scene(On12Graphics::ReconstructionSceneSettings& handover)noexcept{if(sun_mask_surface&&sun_mask_frame==presents+1&&sun_mask_complete==presents+1)handover.sun_mask=sun_mask_surface;}
    static void Report(std::ostringstream& text){text << ",\"sun_mask_frames\":" << sun_mask_frames << ",\"sun_mask_rejects\":" << sun_mask_rejects << ",\"sun_mask_hr\":" << static_cast<long>(sun_mask_hr) << ",\"sun_mask_ticks\":" << sun_mask_ticks;}
    struct Draw{explicit Draw(IDirect3DDevice9*)noexcept{if(SunMaskWanted()&&scene_light_frame==presents+1&&sun_mask_tried!=presents+1&&!sun_mask_stopped){Guard guard;Scope scope;TakeSunMask();}}};
};
}
