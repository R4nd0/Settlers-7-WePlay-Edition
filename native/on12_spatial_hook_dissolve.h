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
    static DWORD Part()noexcept{const DWORD draw=dissolve_block.draw;return !dissolve_active||(!(draw&255)&&(draw>>8&255)>=64)?0:draw;}
    // What the next draw keeps, 0 = everything. Depth pass and shadow maps (ForeignTarget) are never drawn with the test EQUAL.
    static DWORD Wanted(IDirect3DDevice9* d)noexcept{
        const DWORD draw=Part();if(!draw||!SceneOwn(d))return 0;
        if(ForeignTarget())return draw;Guard guard;Scope scope;return dissolve.Equal(context->NativeDevice())?0:draw;
    }
    // The thinned program stays bound as long as DispatchedFeatures lets it; range 0 = none is bound.
    inline static DWORD range=0;inline static unsigned pattern=0;inline static std::uint64_t pattern_frame=~0ull;
    static void Set(DWORD draw)noexcept{
        if(!draw){End();return;}
        if(pattern_frame!=presents){pattern_frame=presents;const unsigned now=DissolveShift();if(now!=pattern){End();pattern=now;}}  // one pattern for all draws of a frame
        if(draw==range){++dissolve.counters.draws;Count();return;}
        try{Guard guard;Scope scope;auto* const native=context->NativeDevice();
            if(range&&!dissolve.Change(native,draw,pattern)){dissolve.End(native);range=0;return;}
            if(!range&&!dissolve.Begin(native,draw,pattern))return;
            range=draw;Count();}
        catch(...){dissolve_active=false;dissolve_block.ready=0;}
    }
    static void Count()noexcept{if(ForeignTarget())++(draw_state.desc.Width==draw_state.desc.Height?dissolve_shadow:dissolve_depth);}  // the maps of the light are square
    static void End()noexcept{if(!range)return;range=0;Guard guard;Scope scope;dissolve.End(context->NativeDevice());}
    static void Drop()noexcept{if(!range)return;range=0;Guard guard;Scope scope;dissolve.Drop(context->NativeDevice());}
};
// The next draw of the depth pass, asked by AutomaticBeforeDraw: inside its Scope, where Wanted answers no.
bool DepthDrawDissolves()noexcept{return DissolveFeature::Part()!=0;}
}
