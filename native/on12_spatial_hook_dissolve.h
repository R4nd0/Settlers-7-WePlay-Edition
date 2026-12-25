// Part of on12_spatial_hook.cpp: objects that change their version dissolve (docs/REMASTER-LOD.md, section 2).
// Owns: the block through which the adapter says which pixels its next draws keep, and the programs with the test.
// Switch: on12-dissolve.private.command, 0 off, 1 on, 2 on with a pattern that stands (to compare). Off by default; the adapter then sends nothing.
// Goes around the draw after every exchange (DispatchedFeatures::Draw): it changes the program that really runs.
#pragma once
#include "remaster_dissolve.h"

namespace {
WePlayLodDissolve dissolve_block;                                   // for the life of the DLL
RemasterDissolve::Dissolve& dissolve=*new RemasterDissolve::Dissolve;  // never destroyed, as the other features
bool dissolve_active=false,dissolve_stands=false;DWORD dissolve_sequence=0;std::uint64_t dissolve_shadow=0,dissolve_depth=0;

// With a running jitter the pattern moves with it: over a cycle every pixel shows each version for its share
// of the frames, and the upscaler and the still view take the mean. The same phase has the same pattern, so a
// change that rests is no change to the still view. Without jitter nothing takes a mean: the pattern stands.
unsigned DissolveShift()noexcept{
    if(dissolve_stands||!projection_jitter||!projection_jitter->Enabled())return 0;
    return RemasterDissolve::Shift(projection_jitter->JitterSequence(),projection_jitter->Phases());
}

struct DissolveFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-dissolve.private.command",packet)||packet.enabled>2||packet.sequence<=dissolve_sequence)return;
        dissolve_sequence=packet.sequence;dissolve_active=packet.enabled!=0;dissolve_stands=packet.enabled==2;dissolve_block.ready=dissolve_active;
    }
    static void Release(IDirect3DDevice9*)noexcept{dissolve.Release();}
    static void Stop(IDirect3DDevice9*)noexcept{dissolve_active=false;dissolve_block.ready=0;dissolve.Release();}
    static void Report(std::ostringstream& text){
        const auto& c=dissolve.counters;
        text<<",\"dissolve_sequence\":"<<dissolve_sequence<<",\"dissolve_ready\":"<<dissolve_block.ready<<",\"dissolve_native\":"<<dissolve_block.native_ready
            <<",\"dissolve_fading\":"<<dissolve_block.fading<<",\"dissolve_dropped\":"<<dissolve_block.dropped<<",\"dissolve_draws\":"<<c.draws<<",\"dissolve_depth\":"<<dissolve_depth<<",\"dissolve_shadow\":"<<dissolve_shadow
            <<",\"dissolve_equal\":"<<c.equal<<",\"dissolve_empty\":"<<c.empty<<",\"dissolve_whole\":"<<c.whole<<",\"dissolve_programs\":"<<c.programs<<",\"dissolve_failed\":"<<c.failed;
    }
    struct Thinned {
        bool changed=false;
        explicit Thinned(IDirect3DDevice9* d)noexcept{Begin(d,dissolve_block.draw);}
        ~Thinned(){if(changed){Guard guard;Scope scope;dissolve.End(context->NativeDevice());}}
        Thinned(const Thinned&)=delete;Thinned& operator=(const Thinned&)=delete;
    private:
        void Begin(IDirect3DDevice9* d,DWORD draw)noexcept{
            if(!dissolve_active||!SceneOwn(d)||internal)return;
            try{Guard guard;Scope scope;changed=dissolve.Begin(context->NativeDevice(),draw,DissolveShift());if(changed&&ForeignTarget())++(draw_state.desc.Width==draw_state.desc.Height?dissolve_shadow:dissolve_depth);}  // the maps of the light are square
            catch(...){dissolve_active=false;dissolve_block.ready=0;}
        }
    };
};
}
