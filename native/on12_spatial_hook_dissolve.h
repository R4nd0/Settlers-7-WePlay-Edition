// Part of on12_spatial_hook.cpp: objects that change their version dissolve (docs/REMASTER-LOD.md, section 2).
// Owns: the block through which the adapter says which pixels its next draws keep, and the programs with the test.
// Switch: on12-dissolve.private.command, 0 off, 1 on. Off by default; the adapter then sends nothing.
// Last of the features: it changes the program that really runs, a replaced one as well.
#pragma once
#include "remaster_dissolve.h"

namespace {
WePlayLodDissolve dissolve_block;                                   // for the life of the DLL
RemasterDissolve::Dissolve& dissolve=*new RemasterDissolve::Dissolve;  // never destroyed, as the other features
bool dissolve_active=false;DWORD dissolve_sequence=0;std::uint64_t dissolve_elsewhere=0;

struct DissolveFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-dissolve.private.command",packet)||packet.enabled>1||packet.sequence<=dissolve_sequence)return;
        dissolve_sequence=packet.sequence;dissolve_active=packet.enabled!=0;dissolve_block.ready=dissolve_active;
    }
    static void Release(IDirect3DDevice9*)noexcept{dissolve.Release();}
    static void Stop(IDirect3DDevice9*)noexcept{dissolve_active=false;dissolve_block.ready=0;dissolve.Release();}
    static void Report(std::ostringstream& text){
        const auto& c=dissolve.counters;
        text<<",\"dissolve_sequence\":"<<dissolve_sequence<<",\"dissolve_ready\":"<<dissolve_block.ready<<",\"dissolve_native\":"<<dissolve_block.native_ready
            <<",\"dissolve_fading\":"<<dissolve_block.fading<<",\"dissolve_dropped\":"<<dissolve_block.dropped<<",\"dissolve_draws\":"<<c.draws<<",\"dissolve_elsewhere\":"<<dissolve_elsewhere
            <<",\"dissolve_equal\":"<<c.equal<<",\"dissolve_empty\":"<<c.empty<<",\"dissolve_whole\":"<<c.whole<<",\"dissolve_programs\":"<<c.programs<<",\"dissolve_failed\":"<<c.failed;
    }
    // One load and one test for every other draw.
    struct Draw {
        bool changed=false;
        explicit Draw(IDirect3DDevice9* d)noexcept{const DWORD draw=dissolve_block.draw;if(draw)Begin(d,draw);}
        ~Draw(){if(changed){Guard guard;Scope scope;dissolve.End(context->NativeDevice());}}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        void Begin(IDirect3DDevice9* d,DWORD draw)noexcept{
            if(!dissolve_active||!SceneOwn(d)||internal)return;
            try{Guard guard;Scope scope;changed=dissolve.Begin(context->NativeDevice(),draw,0);if(changed&&ForeignTarget())++dissolve_elsewhere;}
            catch(...){dissolve_active=false;dissolve_block.ready=0;}
        }
    };
};
}
