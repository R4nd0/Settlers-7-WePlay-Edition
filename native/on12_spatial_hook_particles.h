// Part of on12_spatial_hook.cpp: soft smoke, dust and mist (docs/REMASTER-PARTICLES.md).
// Owns: the particle programs and their switch.
#pragma once
#include "remaster_particles.h"

namespace {
// Particle programs (remaster_particles.h, on12-particles.private.command). Off by default.
// Never destroyed: a static object would release Direct3D objects while Windows unloads this DLL.
RemasterParticles::Particles& particles=*new RemasterParticles::Particles;
bool particles_active=false,particles_opened=false;DWORD particles_sequence=0,particles_enabled=0;std::uint64_t particles_foreign=0;volatile long long particles_ticks=0;
// What the game asks for per draw: fade length in cm, scene light, destination blend. Eight kinds, for the report; every 32nd draw is asked.
struct ParticleKind{DWORD length=0,lit=0,blend=0;std::uint64_t draws=0;};std::array<ParticleKind,8> particle_kinds{};

struct ParticleFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-particles.private.command",packet)||packet.enabled>1||packet.sequence<=particles_sequence)return;
        particles_sequence=packet.sequence;particles_enabled=packet.enabled;
        if(particles_enabled&&!particles_opened){particles_opened=true;Open();}
        particles_foreign=0;particles_active=particles_enabled&&particles.Ready();
    }
    static void Release(IDirect3DDevice9*)noexcept{particles_foreign=0;if(particles_opened)particles.Release();}
    static void Stop(IDirect3DDevice9* device)noexcept{particles_active=false;Release(device);}
    static void Report(std::ostringstream& text){
        const auto& c=particles.counters;
        text<<",\"particles_sequence\":"<<particles_sequence<<",\"particles_enabled\":"<<particles_enabled<<",\"particles_active\":"<<particles_active<<",\"particles_draws\":"<<c.draws
            <<",\"particles_pairs\":"<<c.pairs<<",\"particles_unknown_pairs\":"<<c.unknown<<",\"particles_programs\":"<<c.programs<<",\"particles_failed\":"<<c.failed<<",\"particles_ticks\":"<<particles_ticks<<",\"particles_kinds\":[";
        bool first=true;for(const auto& k:particle_kinds)if(k.draws){text<<(first?"":",")<<"["<<k.length<<","<<k.lit<<","<<k.blend<<","<<k.draws<<"]";first=false;}text<<"]";
    }
    // Replaces the pixel program of one particle draw and puts the game's back. All other
    // draws leave by the shader generation or the host's shader pointers, as water does.
    struct Draw {
        bool replaced=false;
        explicit Draw(IDirect3DDevice9* d)noexcept{
            if(!particles_active||particles_foreign==shader_generation)return;
            if(draw_cache_enabled&&draw_state.shader_generation==shader_generation&&SUCCEEDED(draw_state.shader_hr)&&particles.Foreign(draw_state.vs,draw_state.ps)){particles_foreign=shader_generation;return;}
            Begin(d);
        }
        ~Draw(){if(replaced){Guard guard;Scope scope;particles.End(context->NativeDevice());}}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        void Begin(IDirect3DDevice9* d)noexcept{
            if(!SceneGeometryDraw(d))return;
            try{Guard guard;Scope scope;On12Graphics::On12Ticks timer(particles_ticks);Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!SceneColourDraw(d,vs,ps))return;
                replaced=particles.Begin(context->NativeDevice(),vs.Get(),ps.Get());
                if(replaced&&!(particles.counters.draws&31))Kind(context->NativeDevice());
            }catch(...){particles_active=false;}
        }
    };
private:
    static void Open()noexcept{
        MotionAssetFile file;LARGE_INTEGER size{};DWORD got=0;
        file.value=CreateFileW((directory+L"\\on12-particle-programs.private.bin").c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(file.value==INVALID_HANDLE_VALUE||!GetFileSizeEx(file.value,&size)||size.QuadPart<=0||size.QuadPart>1<<20)return;
        try{std::vector<char> raw(static_cast<size_t>(size.QuadPart));if(ReadFile(file.value,raw.data(),static_cast<DWORD>(raw.size()),&got,nullptr)&&got==raw.size())particles.Open(raw);}catch(...){particles.Close();}
    }
    static void Kind(IDirect3DDevice9* raw){
        float camera[4]{},own[12]{};DWORD blend=0;
        if(FAILED(raw->GetPixelShaderConstantF(0,camera,1))||FAILED(raw->GetPixelShaderConstantF(72,own,3))||FAILED(raw->GetRenderState(D3DRS_DESTBLEND,&blend)))return;
        const float length=own[0]>0?camera[3]/own[0]:0;const DWORD rounded=length>0&&length<1e6f?static_cast<DWORD>(length+.5f):0,lit=own[8]!=0;
        for(auto& k:particle_kinds)if(!k.draws||(k.length==rounded&&k.lit==lit&&k.blend==blend)){k.length=rounded;k.lit=lit;k.blend=blend;++k.draws;return;}
    }
};
}
