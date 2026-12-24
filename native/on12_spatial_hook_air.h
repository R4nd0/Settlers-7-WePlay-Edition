// Part of on12_spatial_hook.cpp: the haze of the map for the worker (docs/REMASTER-FRAME-CONTRACT.md, tap 4.1).
// Owns: the shape of the game's haze of this frame. Reads constants at one draw per frame while a
// worker pass is on; changes nothing.
#pragma once
#include "on12_spatial_hook_remaster.h"
#include "remaster_material.h"

namespace {
std::uint64_t air_frame=0,air_frames=0,air_rejects=0;IDirect3DPixelShader9* air_program=nullptr;long long air_other=-1;
struct AirFeature:On12Graphics::HookFeature {
    static void Release(IDirect3DDevice9*)noexcept{if(air_program)air_program->Release();air_program=nullptr;air_other=-1;}
    static void Stop(IDirect3DDevice9* d)noexcept{Release(d);}
    static void Report(std::ostringstream& text){text<<",\"air_frames\":"<<air_frames<<",\"air_rejects\":"<<air_rejects;}
    // The game lays haze over the finished surfaces with one full-screen draw, after the terrain that gave the light.
    struct Draw{explicit Draw(IDirect3DDevice9* d)noexcept{
        if((!remaster_enabled&&!remaster_view)||air_frame==presents+1||scene_light_frame!=presents+1||air_other==static_cast<long long>(shader_generation)||scene->Ui())return;
        Take(d);
    }
    static void Take(IDirect3DDevice9* d)noexcept{
        Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!CachedShaders(d,vs,ps)||!ps)return;
        if(air_program!=ps.Get()){
            // Full-screen draws only: no geometry with the camera's matrix. Few programs are left to compare.
            if(boundary->Geometry()){air_other=static_cast<long long>(shader_generation);return;}
            Guard guard;Scope scope;bool same=false;RemasterMaterial::Key key{};
            // PSScatteringMain without its comments, the same in every library of the game.
            static constexpr RemasterMaterial::Key Scattering{0x0f,0x1b,0xc2,0x82,0xa0,0x0b,0xcb,0x7b,0xa9,0x3c,0x9d,0xe9,0x47,0xdd,0x0a,0x96,0xa1,0x19,0xad,0xcd,0x12,0xc7,0x2c,0x4d,0xe4,0x32,0xfb,0x74,0x23,0x39,0xea,0x95};
            try{same=RemasterMaterial::Identity(ps.Get(),key)&&key==Scattering;}catch(...){}
            if(!same){air_other=static_cast<long long>(shader_generation);return;}
            if(air_program)air_program->Release();air_program=ps.Get();air_program->AddRef();
        }
        Guard guard;Scope scope;std::array<std::array<float,4>,8> scatter{};std::array<float,4> fog{};auto* raw=context->NativeDevice();
        air_frame=presents+1;
        if(SUCCEEDED(raw->GetPixelShaderConstantF(30,scatter[0].data(),8))&&SUCCEEDED(raw->GetPixelShaderConstantF(86,fog.data(),1))&&On12Graphics::ReadAir(fog,scatter,scene_light.fog))++air_frames;
        else{scene_light.fog={};++air_rejects;}
    }};
};
}
