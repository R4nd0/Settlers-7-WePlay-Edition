#pragma once
#include <limits>
// Authored end-to-end D3D9 -> shared native queue -> TAA -> D3D9 checks.
unsigned PresentedGray(const On12Graphics::Temporal::Image& image,UINT x,UINT y,float jitter_x,float jitter_y){
    const double sx=x+static_cast<double>(jitter_x),sy=y+static_cast<double>(jitter_y);
    const int ix=static_cast<int>(std::floor(sx)),iy=static_cast<int>(std::floor(sy));
    auto pixel=[&](int xx,int yy){xx=(std::max)(0,(std::min)(xx,static_cast<int>(image.width)-1));yy=(std::max)(0,(std::min)(yy,static_cast<int>(image.height)-1));
        return static_cast<double>(std::lround(image.color[yy*image.width+xx].r*255));};
    auto kernel=[](double d){d=std::fabs(d);return d<=1?1.5*d*d*d-2.5*d*d+1:d<2?-.5*d*d*d+2.5*d*d-4*d+2:0;};
    double value=0,low=255,high=0;
    for(int dy=-1;dy<=2;++dy)for(int dx=-1;dx<=2;++dx){const double sample=pixel(ix+dx,iy+dy);value+=sample*kernel(sx-ix-dx)*kernel(sy-iy-dy);
        if(dx>=0&&dx<=1&&dy>=0&&dy<=1){low=(std::min)(low,sample);high=(std::max)(high,sample);}}
    return static_cast<unsigned>(std::lround((std::max)(low,(std::min)(value,high))));
}
int TemporalHandoffGpu(IDirect3DDevice9* device,ID3DBlob* spatial_vs,ID3DBlob* spatial_ps){
    constexpr UINT w=8,h=8,n=w*h;constexpr UINT compile=D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS|D3DCOMPILE_OPTIMIZATION_LEVEL3;
    std::array<ComPtr<ID3DBlob>,4> shaders;ComPtr<ID3DBlob> error;
    for(UINT i=0;i<4;++i){error.Reset();const auto hr=D3DCompileFromFile(i<2?L"on12_temporal.hlsl":L"on12_temporal_camera.hlsl",nullptr,nullptr,i%2?"PS":"VS",i%2?"ps_5_0":"vs_5_0",compile,0,&shaders[i],&error);
        if(FAILED(hr)&&error)std::fprintf(stderr,"%s",static_cast<const char*>(error->GetBufferPointer()));REQUIRE(SUCCEEDED(hr));}
    FrameContext context;REQUIRE(SUCCEEDED(context.Initialize(device,spatial_vs->GetBufferPointer(),spatial_vs->GetBufferSize(),spatial_ps->GetBufferPointer(),spatial_ps->GetBufferSize())));
    auto prepare=[&](FrameContext& c,bool invalid){return c.PrepareTemporal(shaders[0]->GetBufferPointer(),shaders[0]->GetBufferSize(),shaders[invalid?0:1]->GetBufferPointer(),shaders[invalid?0:1]->GetBufferSize(),shaders[2]->GetBufferPointer(),shaders[2]->GetBufferSize(),shaders[3]->GetBufferPointer(),shaders[3]->GetBufferSize());};
    REQUIRE(SUCCEEDED(prepare(context,false)));
    ComPtr<IDirect3DSurface9> color,target;REQUIRE(SUCCEEDED(device->CreateRenderTarget(w,h,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&color,nullptr))&&SUCCEEDED(device->CreateRenderTarget(w,h,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&target,nullptr)));
    std::array<ComPtr<IDirect3DTexture9>,4> textures;std::array<ComPtr<IDirect3DSurface9>,4> data;
    ComPtr<IDirect3DSurface9> previous,depth;D3DVIEWPORT9 viewport{};
    REQUIRE(SUCCEEDED(device->GetRenderTarget(0,&previous))&&SUCCEEDED(device->GetDepthStencilSurface(&depth))&&SUCCEEDED(device->GetViewport(&viewport))&&SUCCEEDED(device->SetDepthStencilSurface(nullptr)));
    for(UINT i=0;i<4;++i){REQUIRE(SUCCEEDED(device->CreateTexture(w,h,1,D3DUSAGE_RENDERTARGET,i==3?D3DFMT_A32B32G32R32F:D3DFMT_R32F,D3DPOOL_DEFAULT,&textures[i],nullptr))&&SUCCEEDED(textures[i]->GetSurfaceLevel(0,&data[i])));
        REQUIRE(SUCCEEDED(device->SetRenderTarget(0,data[i].Get()))&&SUCCEEDED(device->Clear(0,nullptr,D3DCLEAR_TARGET,i==0?0xff400000:i==1?0xffffffff:i==3?0xffff0040:0xff000000,1,0)));
        const D3DRECT area{static_cast<LONG>(i==1?0:6),0,static_cast<LONG>(i==1?2:8),8};
        if(i==1||i==2)REQUIRE(SUCCEEDED(device->Clear(1,&area,D3DCLEAR_TARGET,i==1?0xff000000:0xffffffff,1,0)));
    }
    REQUIRE(SUCCEEDED(device->SetRenderTarget(0,previous.Get()))&&SUCCEEDED(device->SetDepthStencilSurface(depth.Get()))&&SUCCEEDED(device->SetViewport(&viewport)));
    On12Graphics::TemporalSceneSettings in;in.normalized_depth=data[0].Get();in.static_confidence=data[1].Get();in.reactive=data[2].Get();
    in.frame.enabled=true;in.frame.projection_epoch=1;in.frame.width=w;in.frame.height=h;in.frame.proofs=On12Graphics::Temporal::AllProofs;
    On12Graphics::Temporal::CameraMatrix camera{};camera[0]=1.5f;camera[5]=2;camera[10]=100.0f/99.9f;camera[11]=1;camera[14]=-0.1f*camera[10];
    On12Graphics::Temporal::History history;On12Graphics::Temporal::HistoryState state;SpatialSettings spatial;spatial.enabled=1;
    for(UINT frame=1;frame<=4;++frame){in.frame.sequence=frame;const auto jitter=On12Graphics::Temporal::Jitter(frame);in.frame.jitter_x=jitter[0];in.frame.jitter_y=jitter[1];
        REQUIRE(On12Graphics::Temporal::BuildCamera(camera,camera,1,w,h,jitter[0],jitter[1],0,in.camera));
        in.geometry_motion=frame>=3?data[3].Get():nullptr;
        in.geometry_motion_frame=in.geometry_motion?frame:0;
        On12Graphics::Temporal::Image image;image.width=w;image.height=h;image.color.resize(n);image.depth.resize(n);image.motion.resize(n);image.reactive.resize(n);
        for(UINT y=0;y<h;++y)for(UINT x=0;x<w;++x){const auto i=y*w+x;const bool white=((x+frame)&1)!=0;const RECT pixel{static_cast<LONG>(x),static_cast<LONG>(y),static_cast<LONG>(x+1),static_cast<LONG>(y+1)};
            REQUIRE(SUCCEEDED(device->ColorFill(color.Get(),&pixel,white?0x4dffffff:0x4d000000)));const float value=white?1.0f:0.0f;
            image.color[i]={value,value,value,77.0f/255};image.reactive[i]=x>=6?1.0f:0.0f;
            REQUIRE(On12Graphics::Temporal::CameraMotion(in.camera,x,y,64.0f/255,x<2?0.0f:1.0f,image.motion[i],image.depth[i]));
        }
        auto camera_only=image;
        if(in.geometry_motion)for(auto& motion:image.motion)motion={1,0,64.0f/255,1};
        if(frame==1){auto invalid=in;invalid.normalized_depth=color.Get();REQUIRE(context.RenderTemporal(color.Get(),target.Get(),spatial,invalid)==E_INVALIDARG&&!context.Stats().checkouts);}
        if(frame==3){auto invalid=in;invalid.geometry_motion=data[0].Get();const auto before=context.Stats().checkouts;
            REQUIRE(context.RenderTemporal(color.Get(),target.Get(),spatial,invalid)==E_INVALIDARG&&context.Stats().checkouts==before);
            invalid=in;--invalid.geometry_motion_frame;REQUIRE(context.RenderTemporal(color.Get(),target.Get(),spatial,invalid)==E_INVALIDARG&&context.Stats().checkouts==before);}
        if(frame==4){auto missing=in;missing.frame.proofs&=~On12Graphics::Temporal::DynamicMotionAndReactive;const auto before=context.Stats().checkouts;
            REQUIRE(context.RenderTemporal(color.Get(),target.Get(),spatial,missing)==S_FALSE&&context.Stats().checkouts==before);state.Abort();}
        const auto decision=state.Prepare(in.frame,in.quality);On12Graphics::Temporal::Image expected;On12Graphics::Temporal::History next;
        REQUIRE(decision.dispatch&&On12Graphics::Temporal::Resolve(image,history,decision.parameters,expected,next));
        if(frame==3){On12Graphics::Temporal::Image wrong;On12Graphics::Temporal::History ignored;
            REQUIRE(On12Graphics::Temporal::Resolve(camera_only,history,decision.parameters,wrong,ignored));unsigned different=0;float maximum_delta=0;
            // Compare within the known, nonreactive interior; neither motion
            // path may borrow a sample previously excluded at the boundary.
            for(UINT y=1;y<7;++y)for(UINT x=2;x<4;++x){const auto i=y*w+x;
                REQUIRE(history.depth[i]>0&&history.depth[i+1]>0&&history.depth[i+2]>0);
                const float delta=std::fabs(expected.color[i].r-wrong.color[i].r);maximum_delta=(std::max)(maximum_delta,delta);if(delta>.01f)++different;}
            std::fprintf(stderr,"known geometry-motion counterexample: pixels=%u maximum_delta=%.9g\n",different,maximum_delta);REQUIRE(different>0);}
        auto* output=frame==2?color.Get():target.Get();const auto result=context.RenderTemporal(color.Get(),output,spatial,in);
        if(result!=S_OK)std::fprintf(stderr,"temporal handoff=%08lx frame=%u\n",result,frame);REQUIRE(result==S_OK&&context.SafeForD3D9()&&state.Commit(in.frame));
        std::vector<DWORD> pixels;REQUIRE(Read(device,output,w,h,pixels));
        for(UINT y=0;y<h;++y)for(UINT x=0;x<w;++x){const auto i=y*w+x;const auto value=PresentedGray(expected,x,y,jitter[0],jitter[1]);
            REQUIRE(Color(pixels[i],0xff000000|value*0x010101,2)&&((pixels[i]>>24)&255)==77);
        }history=std::move(next);
    }
    REQUIRE(SUCCEEDED(context.Drain(5000)));const auto stats=context.Stats();
    REQUIRE(stats.temporal_applied==4&&stats.temporal_reused==2&&stats.temporal_rejected==1&&stats.checkouts==21&&stats.returns==21&&!stats.failed_returns);
    REQUIRE(SUCCEEDED(context.Shutdown(5000)));
    FrameContext bad;REQUIRE(SUCCEEDED(bad.Initialize(device,spatial_vs->GetBufferPointer(),spatial_vs->GetBufferSize(),spatial_ps->GetBufferPointer(),spatial_ps->GetBufferSize()))&&SUCCEEDED(prepare(bad,true)));
    REQUIRE(FAILED(bad.RenderTemporal(color.Get(),target.Get(),spatial,in))&&bad.SafeForD3D9()&&bad.Stats().checkouts==6&&bad.Stats().returns==6&&SUCCEEDED(bad.Shutdown(5000)));
    // An analytically jittered planar ramp must land back on the same screen
    // coordinates, in both axes, at native resolution and after 2x scaling.
    // Reactive=current-only isolates presentation from the history model.
    FrameContext presentation;REQUIRE(SUCCEEDED(presentation.Initialize(device,spatial_vs->GetBufferPointer(),spatial_vs->GetBufferSize(),spatial_ps->GetBufferPointer(),spatial_ps->GetBufferSize()))&&SUCCEEDED(prepare(presentation,false)));
    REQUIRE(SUCCEEDED(device->ColorFill(data[2].Get(),nullptr,0xffff0000)));
    ComPtr<IDirect3DSurface9> doubled;REQUIRE(SUCCEEDED(device->CreateRenderTarget(16,16,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&doubled,nullptr)));
    unsigned ramp_checks=0;in.frame.proofs=On12Graphics::Temporal::AllProofs;in.geometry_motion=nullptr;in.geometry_motion_frame=0;
    for(UINT scale:{1u,2u})for(UINT phase=1;phase<=8;++phase){
        const auto jitter=On12Graphics::Temporal::Jitter(phase);in.frame.sequence=(scale-1)*8+phase;in.frame.jitter_x=jitter[0];in.frame.jitter_y=jitter[1];
        REQUIRE(On12Graphics::Temporal::BuildCamera(camera,camera,1,w,h,jitter[0],jitter[1],0,in.camera));
        for(UINT y=0;y<h;++y)for(UINT x=0;x<w;++x){const auto value=static_cast<DWORD>(std::lround(64+12*x+8*y-12*jitter[0]-8*jitter[1]));
            const RECT pixel{static_cast<LONG>(x),static_cast<LONG>(y),static_cast<LONG>(x+1),static_cast<LONG>(y+1)};
            REQUIRE(SUCCEEDED(device->ColorFill(color.Get(),&pixel,0x4d000000|value*0x010101)));}
        auto* output=scale==1?target.Get():doubled.Get();const auto presented=presentation.RenderTemporal(color.Get(),output,spatial,in);
        if(presented!=S_OK)std::fprintf(stderr,"ramp presentation=%08lx scale=%u phase=%u\n",presented,scale,phase);REQUIRE(presented==S_OK);
        std::vector<DWORD> pixels;REQUIRE(Read(device,output,w*scale,h*scale,pixels));
        for(UINT y=2*scale;y<(h-2)*scale;++y)for(UINT x=2*scale;x<(w-2)*scale;++x){
            const auto expected=static_cast<DWORD>(std::lround(64+12*((x+.5)/scale-.5)+8*((y+.5)/scale-.5)));
            REQUIRE(Color(pixels[y*w*scale+x],0xff000000|expected*0x010101,2)&&((pixels[y*w*scale+x]>>24)&255)==77);++ramp_checks;}
    }
    REQUIRE(SUCCEEDED(presentation.Shutdown(5000)));std::fprintf(stderr,"unjittered TAA presentation: %u analytical ramp pixels across 8 phases at 1x/2x; alpha exact\n",ramp_checks);
    D3DVIEWPORT9 after{};ComPtr<IDirect3DSurface9> current;
    REQUIRE(SUCCEEDED(device->GetViewport(&after))&&!std::memcmp(&after,&viewport,sizeof(viewport))&&SUCCEEDED(device->GetRenderTarget(0,&current))&&current.Get()==previous.Get());
    std::fprintf(stderr,"temporal handoff: frames=%llu checkouts=%llu returns=%llu geometry/camera/reactive/in-place/failed-PSO passed\n",static_cast<unsigned long long>(stats.temporal_applied),static_cast<unsigned long long>(stats.checkouts),static_cast<unsigned long long>(stats.returns));return 0;
}

int SceneTemporalHandoffGpu(IDirect3DDevice9* wrapped,FrameContext& context,On12Graphics::SceneTargets& scene,IDirect3DSurface9* main,UINT w=16){
    const UINT h=w;std::array<ComPtr<ID3DBlob>,4> programs;ComPtr<ID3DBlob> errors;
    for(UINT n=0;n<4;++n){errors.Reset();REQUIRE(SUCCEEDED(D3DCompileFromFile(n<2?L"on12_temporal.hlsl":L"on12_temporal_camera.hlsl",nullptr,nullptr,n%2?"PS":"VS",n%2?"ps_5_0":"vs_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&programs[n],&errors)));}
    REQUIRE(SUCCEEDED(context.PrepareTemporal(programs[0]->GetBufferPointer(),programs[0]->GetBufferSize(),programs[1]->GetBufferPointer(),programs[1]->GetBufferSize(),
        programs[2]->GetBufferPointer(),programs[2]->GetBufferSize(),programs[3]->GetBufferPointer(),programs[3]->GetBufferSize())));
    auto* native=context.NativeDevice();std::array<ComPtr<IDirect3DTexture9>,4> textures;std::array<ComPtr<IDirect3DSurface9>,4> surfaces;
    for(UINT n=0;n<4;++n){REQUIRE(SUCCEEDED(native->CreateTexture(w,h,1,D3DUSAGE_RENDERTARGET,n==3?D3DFMT_A32B32G32R32F:D3DFMT_R32F,D3DPOOL_DEFAULT,&textures[n],nullptr))
        &&SUCCEEDED(textures[n]->GetSurfaceLevel(0,&surfaces[n]))&&SUCCEEDED(native->ColorFill(surfaces[n].Get(),nullptr,n==0?0xff400000:n==3?0xff000040:0)));}
    const RECT unstable{static_cast<LONG>(w*3/4),0,static_cast<LONG>(w),static_cast<LONG>(h)};REQUIRE(SUCCEEDED(native->ColorFill(surfaces[2].Get(),&unstable,0xffff0000)));
    ComPtr<IDirect3DSurface9> baseline_target;REQUIRE(SUCCEEDED(native->CreateRenderTarget(32,32,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&baseline_target,nullptr)));
    On12Graphics::TemporalSceneSettings input;input.normalized_depth=surfaces[0].Get();input.static_confidence=surfaces[1].Get();input.reactive=surfaces[2].Get();input.geometry_motion=surfaces[3].Get();
    input.frame.enabled=true;input.frame.projection_epoch=7;input.frame.width=w;input.frame.height=h;input.frame.proofs=On12Graphics::Temporal::AllProofs;
    On12Graphics::Temporal::CameraMatrix camera{};camera[0]=1.5f;camera[5]=2;camera[10]=100.f/99.9f;camera[11]=1;camera[14]=-.1f*camera[10];
    SpatialSettings quality;quality.enabled=1;quality.antialiasing=0;UINT changed=0;
    for(UINT frame=100;frame<104;++frame){
        REQUIRE(SUCCEEDED(scene.BeginFrame())&&SUCCEEDED(scene.SetTarget(0,main)));ComPtr<IDirect3DSurface9> source,output;
        REQUIRE(SUCCEEDED(native->GetRenderTarget(0,&source))&&SUCCEEDED(native->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&output)));
        for(UINT y=0;y<h;++y)for(UINT x=0;x<w;++x){const RECT pixel{static_cast<LONG>(x),static_cast<LONG>(y),static_cast<LONG>(x+1),static_cast<LONG>(y+1)};
            REQUIRE(SUCCEEDED(native->ColorFill(source.Get(),&pixel,(x+y+frame)&1?0xffffffff:0xff000000)));}
        std::vector<DWORD> baseline,before_ui,after_ui;REQUIRE(context.Render(source.Get(),baseline_target.Get(),quality)==S_OK&&Read(native,baseline_target.Get(),32,32,baseline));
        input.frame.sequence=frame;input.geometry_motion_frame=frame;const auto jitter=On12Graphics::Temporal::Jitter(frame);input.frame.jitter_x=jitter[0];input.frame.jitter_y=jitter[1];
        REQUIRE(On12Graphics::Temporal::BuildCamera(camera,camera,1,w,h,jitter[0],jitter[1],0,input.camera));
        REQUIRE(SUCCEEDED(wrapped->BeginScene())&&scene.BeginUi(quality,&input)==S_OK&&Read(native,output.Get(),32,32,before_ui));
        if(frame>100)for(size_t n=0;n<baseline.size();++n)if(baseline[n]!=before_ui[n])++changed;
        const D3DRECT stroke{21,3,22,28};REQUIRE(SUCCEEDED(scene.Clear(1,&stroke,D3DCLEAR_TARGET,0xffffffff,1,0))&&SUCCEEDED(wrapped->EndScene())&&Read(native,output.Get(),32,32,after_ui));
        for(UINT y=0;y<32;++y)for(UINT x=0;x<32;++x)REQUIRE(after_ui[y*32+x]==(x==21&&y>=3&&y<28?0xffffffff:before_ui[y*32+x]));
    }
    REQUIRE(changed>100&&context.Stats().temporal_applied==4&&context.Stats().temporal_reused==3&&scene.Stats().temporal_frames==4);
    REQUIRE(SUCCEEDED(scene.BeginFrame())&&SUCCEEDED(scene.SetTarget(0,main))&&SUCCEEDED(scene.Clear(0,nullptr,D3DCLEAR_TARGET,0xff307020,1,0)));
    input.frame.proofs&=~On12Graphics::Temporal::DynamicMotionAndReactive;REQUIRE(scene.BeginUi(quality,&input)==S_OK&&scene.Safe()&&context.SafeForD3D9()
        &&scene.Stats().temporal_fallbacks==1&&scene.Stats().temporal_result==S_FALSE);
    // Missing scene inputs, rejected TAA proofs and an unavailable SDK all take
    // the spatial path. The source was still jittered: keep its screen position
    // fixed while retaining every history rejection and native-resolution UI.
    UINT fallback_checks=0;On12Graphics::ReconstructionSceneSettings unavailable;
    for(UINT mode=0;mode<3;++mode)for(UINT phase=1;phase<=8;++phase){
        REQUIRE(SUCCEEDED(scene.BeginFrame())&&SUCCEEDED(scene.SetTarget(0,main)));ComPtr<IDirect3DSurface9> source,output;
        REQUIRE(SUCCEEDED(native->GetRenderTarget(0,&source))&&SUCCEEDED(native->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&output)));
        const auto jitter=On12Graphics::Temporal::Jitter(phase);
        for(UINT y=0;y<h;++y)for(UINT x=0;x<w;++x){const DWORD value=static_cast<DWORD>(std::lround(16+4*x+3*y-4*jitter[0]-3*jitter[1]));
            const RECT pixel{static_cast<LONG>(x),static_cast<LONG>(y),static_cast<LONG>(x+1),static_cast<LONG>(y+1)};
            REQUIRE(SUCCEEDED(native->ColorFill(source.Get(),&pixel,0x4d000000|value*0x010101)));}
        const auto before=context.Stats();
        REQUIRE(SUCCEEDED(wrapped->BeginScene())&&scene.BeginUi(quality,mode==1?&input:nullptr,mode==2?&unavailable:nullptr,jitter[0],jitter[1])==S_OK);
        REQUIRE(context.Stats().temporal_applied==before.temporal_applied&&context.Stats().reconstruction_applied==before.reconstruction_applied);
        std::vector<DWORD> pixels,ui;REQUIRE(Read(native,output.Get(),32,32,pixels));
        for(UINT y=4;y<28;++y)for(UINT x=4;x<28;++x){const DWORD expected=static_cast<DWORD>(std::lround(16+4*((x+.5)*w/32-.5)+3*((y+.5)*h/32-.5)));
            REQUIRE(Color(pixels[y*32+x],0xff000000|expected*0x010101,2)&&((pixels[y*32+x]>>24)&255)==77);++fallback_checks;}
        const D3DRECT stroke{21,3,22,28};REQUIRE(SUCCEEDED(scene.Clear(1,&stroke,D3DCLEAR_TARGET,0xffffffff,1,0))&&SUCCEEDED(wrapped->EndScene())&&Read(native,output.Get(),32,32,ui));
        for(UINT y=0;y<32;++y)for(UINT x=0;x<32;++x)REQUIRE(ui[y*32+x]==(x==21&&y>=3&&y<28?0xffffffff:pixels[y*32+x]));
    }
    const auto checkouts=context.Stats().checkouts;
    REQUIRE(context.Render(main,baseline_target.Get(),quality,.51f,0)==E_INVALIDARG&&context.Stats().checkouts==checkouts);
    REQUIRE(context.Render(main,baseline_target.Get(),quality,0,std::numeric_limits<float>::quiet_NaN())==E_INVALIDARG&&context.Stats().checkouts==checkouts);
    REQUIRE(context.Stats().checkouts==context.Stats().returns&&!context.Stats().failed_returns);
    if(w==32){
        // Native AA preserves original offscreen resource identity and normal
        // D3D9 target/viewport semantics; only final scene/UI separation copies.
        ComPtr<IDirect3DTexture9> texture;ComPtr<IDirect3DSurface9> surface,depth,old_depth,bound,bound_depth;
        REQUIRE(SUCCEEDED(wrapped->CreateTexture(16,16,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&texture,nullptr))
            &&SUCCEEDED(texture->GetSurfaceLevel(0,&surface))&&SUCCEEDED(wrapped->CreateDepthStencilSurface(16,16,D3DFMT_D24S8,D3DMULTISAMPLE_NONE,0,TRUE,&depth,nullptr)));
        const auto references_before=surface->AddRef();surface->Release();
        REQUIRE(SUCCEEDED(scene.BeginFrame()));scene.GetDepth(&old_depth);
        REQUIRE(SUCCEEDED(scene.SetDepth(nullptr))&&SUCCEEDED(scene.SetTarget(0,surface.Get()))&&SUCCEEDED(scene.SetDepth(depth.Get())));
        constexpr GUID real{0x00000000,0x1c77,0x4d40,{0xb0,0xcf,0x98,0xfe,0xfd,0xff,0xff,0xff}};
        IDirect3DSurface9 *original=nullptr,*original_depth=nullptr;
        REQUIRE(SUCCEEDED(surface->QueryInterface(real,reinterpret_cast<void**>(&original)))&&original
            &&SUCCEEDED(depth->QueryInterface(real,reinterpret_cast<void**>(&original_depth)))&&original_depth);
        REQUIRE(SUCCEEDED(native->GetRenderTarget(0,&bound))&&SUCCEEDED(native->GetDepthStencilSurface(&bound_depth))
            &&bound.Get()==original&&bound_depth.Get()==original_depth);
        D3DVIEWPORT9 actual{};REQUIRE(SUCCEEDED(scene.GetViewport(&actual))&&actual.Width==16&&actual.Height==16
            &&scene.PhysicalViewport().Width==16&&scene.PhysicalViewport().Height==16);
        REQUIRE(SUCCEEDED(scene.SetDepth(old_depth.Get()))&&SUCCEEDED(scene.SetTarget(0,main))&&SUCCEEDED(scene.GetViewport(&actual))
            &&actual.Width==32&&actual.Height==32&&scene.PhysicalViewport().Width==32);
        bound.Reset();bound_depth.Reset();ComPtr<IDirect3DSurface9> staging;
        REQUIRE(SUCCEEDED(native->CreateOffscreenPlainSurface(16,16,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&staging,nullptr))
            &&SUCCEEDED(native->GetRenderTargetData(original,staging.Get())));
        const auto references_retained=surface->AddRef();surface->Release();REQUIRE(references_retained>references_before);
        std::fprintf(stderr,"native AA offscreen targets: original colour/depth identities and automatic viewport restoration preserved\n");
    }
    std::fprintf(stderr,"unjittered spatial fallback: %u ramp pixels, 8 phases, absent/rejected TAA and unavailable SDK; native UI exact\n",fallback_checks);
    std::fprintf(stderr,"scene temporal handoff: render=%u output=32 frames4 history_reuse3 changed_pixels=%u native UI exact and missing-proof fallback preserved\n",w,changed);return 0;
}
