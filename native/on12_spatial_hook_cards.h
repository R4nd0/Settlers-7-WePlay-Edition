// Part of on12_spatial_hook.cpp: larger pictures of the far trees (native/remaster_cards.h; docs/REMASTER-FOLIAGE.md).
// Switch: on12-cards.private.command, 0 off, 1 on. Off by default; off draws nothing and holds nothing.
#pragma once
#include "remaster_cards.h"

namespace {
RemasterCards::Cards& cards=*new RemasterCards::Cards;  // never destroyed, as the other features
bool cards_active=false,cards_target=false;DWORD cards_sequence=0;unsigned cards_stages=0;std::uint64_t cards_generation=0;
constexpr float CardsLevel=-1;  // one level finer than one texel per pixel: a model at the same distance is as crisp
auto cards_programs_generation=shader_generation;bool cards_stages_known=false;

// Around one draw call: a card reads the larger picture, with its smaller levels.
struct CardsDraw{
    explicit CardsDraw(IDirect3DDevice9* d)noexcept{
        if(!cards_active||!cards.Ready())return;
        // Nearly every draw leaves here: its program is known and draws no card.
        const bool same=draw_cache_enabled&&cards_stages_known&&cards_programs_generation==shader_generation;if((same&&!cards_stages)||!SceneOwn(d))return;
        try{Guard guard;Scope scope;
            if(!same){Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!CachedShaders(d,vs,ps))return;
                cards_stages=cards.Stages(ps.Get());cards_programs_generation=shader_generation;cards_stages_known=true;if(!cards_stages)return;}
            auto* raw=context->NativeDevice();const float ratio=CardsLevel+(render_width&&output_width?std::log2(static_cast<float>(render_width)/output_width):0.f);DWORD bias;std::memcpy(&bias,&ratio,4);
            // Bits 0-15: sampler of the colour picture, 16-31: of the light.
            for(size_t n=0;n<kept.size();++n){const unsigned at=(cards_stages>>(16*n))&0xffffu;if(!at)continue;
                auto& k=kept[n];k.stage=0;while(!(at>>k.stage&1))++k.stage;raw->GetTexture(k.stage,&k.texture);auto* own=cards.Own(k.texture.Get());if(!own){k.texture.Reset();continue;}
                raw->GetSamplerState(k.stage,D3DSAMP_MIPFILTER,&k.mip);raw->GetSamplerState(k.stage,D3DSAMP_MIPMAPLODBIAS,&k.bias);
                raw->SetTexture(k.stage,own);raw->SetSamplerState(k.stage,D3DSAMP_MIPFILTER,D3DTEXF_LINEAR);raw->SetSamplerState(k.stage,D3DSAMP_MIPMAPLODBIAS,bias);changed=true;}
            if(changed)++cards.counters.exchanged;
        }catch(...){cards_active=false;}
    }
    ~CardsDraw(){if(!changed)return;Guard guard;Scope scope;auto* raw=context->NativeDevice();
        for(auto& k:kept)if(k.texture){raw->SetTexture(k.stage,k.texture.Get());raw->SetSamplerState(k.stage,D3DSAMP_MIPFILTER,k.mip);raw->SetSamplerState(k.stage,D3DSAMP_MIPMAPLODBIAS,k.bias);}}
    CardsDraw(const CardsDraw&)=delete;CardsDraw& operator=(const CardsDraw&)=delete;
private:
    struct Kept{ComPtr<IDirect3DBaseTexture9> texture;DWORD stage=0,mip=0,bias=0;};std::array<Kept,2> kept;bool changed=false;
};

// After an indexed draw of the game: is it one of the pictures being made?
template<class Again> void CardsDrew(IDirect3DDevice9* d,Again&& again)noexcept{
    if(!cards_active||(cards_generation==target_generation&&!cards_target)||internal||stopped||d!=admitted||!context||GetCurrentThreadId()!=owner)return;
    try{Guard guard;Scope scope;auto* raw=context->NativeDevice();
        if(cards_generation!=target_generation){cards_generation=target_generation;cards_target=cards.Target(raw);}
        if(cards_target)cards.Drew(raw,[&]{return again(raw);});
    }catch(...){cards_active=false;}
}

struct CardsFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-cards.private.command",packet)||packet.enabled>1||packet.sequence<=cards_sequence)return;
        cards_sequence=packet.sequence;const bool active=packet.enabled!=0;if(active==cards_active)return;
        cards_active=active;cards_stages_known=false;cards_generation=0;if(!active)cards.Release();
    }
    static void Rebind()noexcept{static std::uint64_t seen=0;cards_stages_known=false;if(cards_active&&seen!=presents){seen=presents;cards.Frame();cards_generation=0;}}
    static void Release(IDirect3DDevice9*)noexcept{cards.Release();cards_stages_known=false;cards_generation=0;}
    static void Stop(IDirect3DDevice9*)noexcept{cards_active=false;cards.Release();}
    static void Report(std::ostringstream& text){
        const auto& c=cards.counters;
        text<<",\"cards_sequence\":"<<cards_sequence<<",\"cards_active\":"<<cards_active<<",\"cards_ready\":"<<c.ready<<",\"cards_cells\":"<<c.cells<<",\"cards_atlases\":"<<c.atlases
            <<",\"cards_drawn\":"<<c.drawn<<",\"cards_kept\":"<<c.kept<<",\"cards_rested\":"<<c.rested<<",\"cards_exchanged\":"<<c.exchanged<<",\"cards_failed\":"<<c.failed<<",\"cards_last\":"<<c.last;
    }
};
}
