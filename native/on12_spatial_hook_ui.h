// Part of on12_spatial_hook.cpp: filled sides on ultrawide screens (docs/REMASTER-UI.md).
// Owns: the side fill and its switch, and the marks of the world in generated frames.
#pragma once
#include "remaster_marks.h"

namespace {
// Off by default (on12-ui.private.command: 1 on). Never destroyed: a static object would
// release Direct3D objects while Windows unloads this DLL.
RemasterUi::Sidefill& sidefill=*new RemasterUi::Sidefill;bool ui_active=false;DWORD ui_sequence=0,ui_enabled=0;
std::uint64_t mark_draws=0,mark_failures=0;std::uint64_t ui_time_frame=0;LONGLONG ui_ticks=0,ui_ticks_worst=0,ui_ticks_sum=0;std::uint64_t ui_timed=0;

struct UiFeature:On12Graphics::HookFeature {
    static void Command()noexcept{
        if(stopped||stopping)return;
        struct Packet{DWORD size=16,version=1,sequence=0,enabled=0;}packet;
        if(!ReadCommand(L"on12-ui.private.command",packet)||packet.enabled>1||packet.sequence<=ui_sequence)return;
        ui_sequence=packet.sequence;ui_enabled=packet.enabled;ui_active=ui_enabled!=0;
        ui_ticks=ui_ticks_worst=ui_ticks_sum=0;ui_timed=0;
        if(!ui_active)sidefill.Release();
    }
    static void Release(IDirect3DDevice9*)noexcept{sidefill.Release();}
    static void Stop(IDirect3DDevice9*)noexcept{ui_active=false;sidefill.Release();}
    static void Report(std::ostringstream& text){
        const auto& c=sidefill.counters;LARGE_INTEGER f{};QueryPerformanceFrequency(&f);const double us=f.QuadPart?1e6/static_cast<double>(f.QuadPart):0;
        text<<",\"ui_sequence\":"<<ui_sequence<<",\"ui_enabled\":"<<ui_enabled<<",\"ui_active\":"<<ui_active<<",\"ui_boards\":"<<c.boards<<",\"ui_loadings\":"<<c.loadings
            <<",\"ui_textures\":"<<c.textures<<",\"ui_declined\":"<<c.declined<<",\"ui_failed\":"<<c.failed
            <<",\"mark_draws\":"<<mark_draws<<",\"mark_failures\":"<<mark_failures<<",\"ui_frame_us\":"<<(ui_timed?static_cast<double>(ui_ticks_sum)*us/static_cast<double>(ui_timed):0)<<",\"ui_worst_us\":"<<static_cast<double>(ui_ticks_worst)*us;
    }
    // Draws before the game's own interface draw and leaves its state as it was. World draws leave at once.
    struct Draw {
        explicit Draw(IDirect3DDevice9* d)noexcept{if(ui_active&&scene&&scene->Ui()&&SceneOwn(d))Before(d);}
        Draw(const Draw&)=delete;Draw& operator=(const Draw&)=delete;
    private:
        static void Before(IDirect3DDevice9* d)noexcept{
            LARGE_INTEGER from{},to{};QueryPerformanceCounter(&from);
            try{Guard guard;Scope scope_;Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;
                if(CachedShaders(d,vs,ps)&&vs&&ps&&sidefill.Interface(vs.Get()))sidefill.Before(context->NativeDevice(),presents);
            }catch(...){ui_active=false;}
            QueryPerformanceCounter(&to);
            if(ui_time_frame!=presents){if(ui_ticks){ui_ticks_sum+=ui_ticks;++ui_timed;ui_ticks_worst=(std::max)(ui_ticks_worst,ui_ticks);}ui_ticks=0;ui_time_frame=presents;}
            ui_ticks+=to.QuadPart-from.QuadPart;
        }
    };
};

// Goods that stand in the world belong into the HUD-less frame as well: generated frames then move them with
// their carriers. The game's own draw stays as it is. `first` and `count` of a triangle list of the interface.
RemasterUi::Marks world_marks;std::vector<RemasterUi::Range> mark_ranges;
void WorldMarks(IDirect3DDevice9* d,UINT first,UINT count)noexcept{
    if(!presentation.WantsHudless()||!context||!scene||!scene->Ui()||!SceneOwn(d)||fg_hudless_frame!=presents+1||!world_marks.Open(presents+1)||count<2||count>8192||count%2)return;
    try{Guard guard;Scope scope_;auto* raw=context->NativeDevice();Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;
        if(!CachedShaders(d,vs,ps)||!vs||!ps||!sidefill.Interface(vs.Get()))return;
        ComPtr<IDirect3DVertexBuffer9> buffer;UINT offset=0,stride=0;constexpr UINT Size=sizeof(RemasterUi::Vertex);void* data=nullptr;
        if(FAILED(raw->GetStreamSource(0,&buffer,&offset,&stride))||!buffer||stride!=Size||FAILED(buffer->Lock(offset+first*Size,count*3*Size,&data,D3DLOCK_READONLY|D3DLOCK_NOOVERWRITE)))return;
        world_marks.Scan(static_cast<const RemasterUi::Vertex*>(data),count/2,output_width,output_height,mark_ranges);buffer->Unlock();
        if(mark_ranges.empty())return;
        ComPtr<IDirect3DSurface9> before;D3DVIEWPORT9 view{};RECT scissor{};if(FAILED(raw->GetRenderTarget(0,&before))||FAILED(raw->GetViewport(&view))||FAILED(raw->GetScissorRect(&scissor)))return;
        HRESULT hr=raw->SetRenderTarget(0,fg_hudless_surface.Get());if(SUCCEEDED(hr))hr=raw->SetViewport(&view);if(SUCCEEDED(hr))hr=raw->SetScissorRect(&scissor);
        for(const auto& r:mark_ranges)if(SUCCEEDED(hr)){hr=raw->DrawPrimitive(D3DPT_TRIANGLELIST,first+r.first*3,r.count);++mark_draws;}
        if(FAILED(hr))++mark_failures;
        raw->SetRenderTarget(0,before.Get());raw->SetViewport(&view);raw->SetScissorRect(&scissor);
    }catch(...){++mark_failures;}
}
}
