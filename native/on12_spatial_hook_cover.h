// Part of on12_spatial_hook.cpp: how much smoke, fog, fire and falling water hide (tap 4.4
// of docs/REMASTER-FRAME-CONTRACT.md).
// Owns: the finite numbers of the mist pass (on12_fog_finite.h); the share the mist of the map hides, and the way of the cover through the alpha of the scene target into the green channel of
// the sun mask. The picture itself is not changed: only the alpha channel is written.
// Needs the water and effect features (what they draw), the sun mask and ScreenPass.
#pragma once
#include "on12_fog_finite.h"
#include "on12_spatial_hook_effects.h"
#include "on12_spatial_hook_remaster.h"
#include "on12_spatial_hook_sun_mask.h"
#include "on12_spatial_hook_water.h"

namespace {
// The light passes of the worker see the depth, the normal and the shade of the ground behind such
// things. What they may still change there is what still shows, so they need the share of it, not
// the difference of two pictures: that one grows with the contrast and leaves patches.
std::uint64_t cover_frame=0,cover_frames=0,cover_draws=0,cover_kept=0,cover_mists=0;IDirect3DSurface9* cover_target=nullptr;HRESULT cover_hr=S_FALSE;
ComPtr<IDirect3DPixelShader9> cover_shader,cover_mist_shader;ComPtr<IDirect3DTexture9> cover_texture;ComPtr<IDirect3DSurface9> cover_surface;volatile long long cover_ticks=0;
bool CoverDrawing()noexcept{return cover_frame==presents+1;}
void ReleaseFog()noexcept;
void ReleaseCover()noexcept{ReleaseFog();cover_frame=0;cover_target=nullptr;cover_shader.Reset();cover_mist_shader.Reset();cover_surface.Reset();cover_texture.Reset();}
HRESULT CoverShader(){
    if(cover_shader)return S_OK;static const char source[]="sampler2D Scene:register(s0);float4 P:register(c0);float4 main(float2 uv:TEXCOORD0):COLOR0{return P.x>0?1:P.y*(1-tex2D(Scene,uv).a);}";
    ComPtr<ID3DBlob> code,messages;auto hr=D3DCompile(source,sizeof(source)-1,"on12-cover",nullptr,nullptr,"main","ps_3_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&messages);
    return SUCCEEDED(hr)?context->NativeDevice()->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()),&cover_shader):hr;
}
// Before the first such draw of a frame: nothing is hidden yet.
bool StartCover(IDirect3DSurface9* target)noexcept{
    try{cover_hr=CoverShader();const float whole[4]{1,0,0,0};
        if(SUCCEEDED(cover_hr))cover_hr=ScreenPass(target,cover_shader.Get(),nullptr,nullptr,whole,D3DCOLORWRITEENABLE_ALPHA,false);
    }catch(...){cover_hr=E_OUTOFMEMORY;}
    if(FAILED(cover_hr))return false;cover_frame=presents+1;cover_target=target;return true;
}
// At the composite: the scene is complete. Green gets the hidden share, 0 in a frame without such draws.
// Without it the copy counts as missing for this frame.
void FinishCover()noexcept{
    if(!sun_mask_surface||sun_mask_frame!=presents+1||sun_mask_complete==presents+1)return;On12Graphics::On12Ticks timer(cover_ticks);
    try{const bool drawn=CoverDrawing();cover_hr=CoverShader();auto* raw=context->NativeDevice();
        if(SUCCEEDED(cover_hr)&&drawn&&!cover_surface){cover_hr=raw->CreateTexture(render_width,render_height,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&cover_texture,nullptr);
            if(SUCCEEDED(cover_hr))cover_hr=cover_texture->GetSurfaceLevel(0,&cover_surface);}
        if(SUCCEEDED(cover_hr)&&drawn)cover_hr=raw->StretchRect(cover_target,nullptr,cover_surface.Get(),nullptr,D3DTEXF_NONE);
        const float share[4]{0,drawn?1.f:0.f,0,0};
        if(SUCCEEDED(cover_hr))cover_hr=ScreenPass(sun_mask_surface,cover_shader.Get(),drawn?cover_texture.Get():nullptr,nullptr,share,D3DCOLORWRITEENABLE_GREEN,false);
        if(SUCCEEDED(cover_hr)){sun_mask_complete=presents+1;cover_frames+=drawn;}
    }catch(...){cover_hr=E_OUTOFMEMORY;}
}
// The mist of the map (option Fog) is not made of such draws. One opaque pass mixes it into the finished ground:
// picture * (clear + (1 - clear) * rest) + (1 - clear) * light. The same draw again, with a program that only writes
// the alpha: the share of the ground in a pixel of middle brightness. Not of the real one, which would grow with the
// contrast and leave patches. s0 depth, s1 the ground, c3 eye, c10 sun, c30 air, c86 mist: as the game has set them.
static constexpr char CoverMistSource[]="sampler2D Depth:register(s0);sampler2D Ground:register(s1);float4 Eye:register(c3);float4 Sun:register(c10);float4 Air[8]:register(c30);float4 Mist:register(c86);float4 P:register(c200);"
    "float4 main(float4 uv:TEXCOORD0,float3 ray:TEXCOORD1):COLOR0{float3 way=tex2D(Depth,uv.xy).r*ray;float range=max(length(way),1);float rise=Mist.z*way.z*.01;"
    "float thick=abs(rise)>1e-4?(1-exp(-rise))/rise:1,clear=saturate(exp2(Mist.y-thick*range*.01*Mist.x));"
    "float2 air=(exp(-(Eye.z+way.z)/float2(1500000,500000))+Air[7].xy)*range*1e-6;float3 rest=exp(-Air[2].rgb*air.x-Air[0].rgb*air.y);"
    "float toward=-dot(Sun.xyz,way/range),down=way.z/range;float3 light=(Air[3].rgb*(1+toward*toward)*pow(max(Air[1].w+Air[0].w*toward,1e-4),-1.5)+Air[5].rgb*.75*(2-down*down))*(1-rest)*Air[6].rgb*Air[4].w;"
    "const float3 Grey=float3(.2126,.7152,.0722);float ground=P.y*(clear+(1-clear)*dot(rest,Grey)),shows=ground/(ground+(1-clear)*max(dot(light,Grey),0));return shows*(P.x>0?tex2D(Ground,uv.xy).a:1);}";
template<class Again> void CoverMist(IDirect3DDevice9* d,Again&& again)noexcept{
    if(!boundary->GroundFog()||!SunMaskWanted()||sun_mask_frame!=presents+1||!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui())return;
    Guard guard;Scope scope;On12Graphics::On12Ticks timer(cover_ticks);IDirect3DSurface9* target=nullptr;D3DSURFACE_DESC desc{};
    if(!CachedTarget(target,desc)||desc.Format!=D3DFMT_A8R8G8B8||!ColourTarget(desc)||desc.MultiSampleType!=D3DMULTISAMPLE_NONE)return;
    auto* raw=context->NativeDevice();
    try{if(!cover_mist_shader){ComPtr<ID3DBlob> code,messages;cover_hr=D3DCompile(CoverMistSource,sizeof(CoverMistSource)-1,"on12-cover-mist",nullptr,nullptr,"main","ps_3_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&messages);
        if(SUCCEEDED(cover_hr))cover_hr=raw->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()),&cover_mist_shader);if(FAILED(cover_hr))return;}
    }catch(...){cover_hr=E_OUTOFMEMORY;return;}
    ComPtr<IDirect3DPixelShader9> program;float kept[4]{};const float own[4]{CoverDrawing()?1.f:0.f,.35f,0,0};DWORD write=0;
    if(FAILED(raw->GetPixelShader(&program))||FAILED(raw->GetPixelShaderConstantF(200,kept,1))||FAILED(raw->GetRenderState(D3DRS_COLORWRITEENABLE,&write)))return;
    raw->SetPixelShader(cover_mist_shader.Get());raw->SetPixelShaderConstantF(200,own,1);raw->SetRenderState(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_ALPHA);
    cover_hr=again(raw);
    raw->SetRenderState(D3DRS_COLORWRITEENABLE,write);raw->SetPixelShaderConstantF(200,kept,1);raw->SetPixelShader(program.Get());
    // What comes now is drawn into this target; what the ground target had so far is part of the alpha above.
    if(SUCCEEDED(cover_hr)){cover_frame=presents+1;cover_target=target;++cover_mists;}
}
// The mist pass itself, with the program that stays finite. For this one draw; the game's program is bound again after it.
ComPtr<IDirect3DPixelShader9> fog_finite;IDirect3DPixelShader9* fog_finite_source=nullptr;std::uint64_t fog_finite_draws=0;HRESULT fog_finite_hr=S_FALSE;
struct FogDraw{
    explicit FogDraw(IDirect3DDevice9* d)noexcept{
        if(!boundary->GroundFog()||!SceneOwn(d))return;
        Guard guard;Scope scope;auto* raw=context->NativeDevice();
        if(FAILED(raw->GetPixelShader(&game_))||!game_)return;
        if(fog_finite_source!=game_.Get()){fog_finite_source=game_.Get();fog_finite.Reset();
            try{UINT bytes=0;std::vector<std::uint32_t> source,program;fog_finite_hr=game_->GetFunction(nullptr,&bytes);source.resize(bytes/4);
                if(SUCCEEDED(fog_finite_hr))fog_finite_hr=game_->GetFunction(source.data(),&bytes);
                if(SUCCEEDED(fog_finite_hr))fog_finite_hr=On12Graphics::FogFinite::Generate(source,program)?raw->CreatePixelShader(reinterpret_cast<const DWORD*>(program.data()),&fog_finite):E_UNEXPECTED;
            }catch(...){fog_finite_hr=E_OUTOFMEMORY;}}
        if(fog_finite&&SUCCEEDED(raw->SetPixelShader(fog_finite.Get()))){raw_=raw;++fog_finite_draws;}
    }
    ~FogDraw(){if(raw_){Guard guard;Scope scope;raw_->SetPixelShader(game_.Get());}}
    FogDraw(const FogDraw&)=delete;FogDraw& operator=(const FogDraw&)=delete;
private:
    IDirect3DDevice9* raw_=nullptr;ComPtr<IDirect3DPixelShader9> game_;
};
void ReleaseFog()noexcept{fog_finite.Reset();fog_finite_source=nullptr;}
struct CoverFeature:On12Graphics::HookFeature {
    static void Release(IDirect3DDevice9*)noexcept{ReleaseCover();}
    static void Stop(IDirect3DDevice9*)noexcept{ReleaseCover();}
    static void Report(std::ostringstream& text){text<<",\"fog_finite_draws\":"<<fog_finite_draws<<",\"fog_finite_hr\":"<<static_cast<long>(fog_finite_hr);text<<",\"cover_frames\":"<<cover_frames<<",\"cover_draws\":"<<cover_draws<<",\"cover_kept\":"<<cover_kept<<",\"cover_mists\":"<<cover_mists<<",\"cover_hr\":"<<static_cast<long>(cover_hr)<<",\"cover_ticks\":"<<cover_ticks;}
    // From the first such draw to the composite the alpha of the scene is the share of the scene that still
    // shows. Smoke, fog, clouds, fire and falls multiply it by 1 - alpha; every other draw leaves it alone.
    struct Draw {
        explicit Draw(IDirect3DDevice9* d)noexcept{
            const bool covers=water.covers||effects.covers||boundary->CloudLayer();if(!covers&&!CoverDrawing())return;
            if(!SunMaskWanted()||sun_mask_frame!=presents+1||!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui())return;
            Guard guard;Scope scope;IDirect3DSurface9* target=nullptr;D3DSURFACE_DESC desc{};
            if(!CachedTarget(target,desc)||desc.Format!=D3DFMT_A8R8G8B8||!ColourTarget(desc)||desc.MultiSampleType!=D3DMULTISAMPLE_NONE||(CoverDrawing()&&target!=cover_target))return;
            auto* raw=context->NativeDevice();DWORD blend=0,source=0,destination=0,write=0;
            if(FAILED(raw->GetRenderState(D3DRS_COLORWRITEENABLE,&write))||FAILED(raw->GetRenderState(D3DRS_ALPHABLENDENABLE,&blend))||FAILED(raw->GetRenderState(D3DRS_SRCBLEND,&source))||FAILED(raw->GetRenderState(D3DRS_DESTBLEND,&destination)))return;
            const bool hides=covers&&blend&&(write&7)&&(destination==D3DBLEND_INVSRCALPHA||(destination==D3DBLEND_ONE&&source==D3DBLEND_SRCALPHA));
            if(hides&&!CoverDrawing()&&!StartCover(target))return;
            if(!CoverDrawing())return;
            if(hides){++cover_draws;Set(raw,D3DRS_COLORWRITEENABLE,write|D3DCOLORWRITEENABLE_ALPHA);Set(raw,D3DRS_SEPARATEALPHABLENDENABLE,TRUE);Set(raw,D3DRS_SRCBLENDALPHA,D3DBLEND_ZERO);
                Set(raw,D3DRS_DESTBLENDALPHA,D3DBLEND_INVSRCALPHA);Set(raw,D3DRS_BLENDOPALPHA,D3DBLENDOP_ADD);}
            else if(write&D3DCOLORWRITEENABLE_ALPHA){++cover_kept;Set(raw,D3DRS_COLORWRITEENABLE,write&~static_cast<DWORD>(D3DCOLORWRITEENABLE_ALPHA));}
        }
        ~Draw(){if(count_){Guard guard;Scope scope;auto* raw=context->NativeDevice();while(count_){--count_;raw->SetRenderState(states_[count_].first,states_[count_].second);}}}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        void Set(IDirect3DDevice9* raw,D3DRENDERSTATETYPE state,DWORD value)noexcept{DWORD old=0;if(FAILED(raw->GetRenderState(state,&old))||old==value)return;states_[count_++]={state,old};raw->SetRenderState(state,value);}
        std::array<std::pair<D3DRENDERSTATETYPE,DWORD>,5> states_{};size_t count_=0;
    };
};
}
