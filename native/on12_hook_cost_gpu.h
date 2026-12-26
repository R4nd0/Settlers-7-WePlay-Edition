// Part of on12_spatial_hook.cpp in the GPU fixture build only, on the real wrapper and D3D9On12 runtime
// (docs/ON12-HOOK-CPU.md): Trace proves that what the hook remembers is what the device says; Cost measures one
// call of the game with the installed hooks, only with S7_ON12_HOOK_COST set.
#pragma once

namespace {
namespace FeatureHoldGpu {
#ifndef S7_ON12_HOOK_COST_ONLY
// Random calls of the game, blocks and draws to three kinds of target. After each of them the remembered programs, their
// roles, the camera rows and the constants are compared with the device and with a model of what the game has set.
template<class Frame,class End> int Trace(Stage& g,Frame&& frame,End&& end){
    auto* const d=g.d;const auto mode=camera_motion_mode;ComPtr<IDirect3DTexture9> textures[2];ComPtr<IDirect3DSurface9> targets[3];
    S7_HOLD(SUCCEEDED(d->CreateTexture(output_width,output_height,1,D3DUSAGE_RENDERTARGET,D3DFMT_R32F,D3DPOOL_DEFAULT,&textures[0],nullptr))&&SUCCEEDED(textures[0]->GetSurfaceLevel(0,&targets[1])));
    S7_HOLD(SUCCEEDED(d->CreateTexture(64,64,1,D3DUSAGE_RENDERTARGET,D3DFMT_G16R16F,D3DPOOL_DEFAULT,&textures[1],nullptr))&&SUCCEEDED(textures[1]->GetSurfaceLevel(0,&targets[2])));
    ComPtr<IDirect3DVertexShader9> vertices[4];vertices[0]=g.vertex;const char* const names[]{"","g_View2ClipTM:register(c64)","g_VSDecalViewProjMatrix:register(c72)","other:register(c12)"};
    for(int n=1;n<4;++n){const std::string full=names[n],name=full.substr(0,full.find(':'));const auto v=Compile("float4x4 "+full+";struct O{float4 p:POSITION;float2 t:TEXCOORD0;};O VS(float3 p:POSITION,float2 t:TEXCOORD0){O o;o.p=mul("+name+",float4(p,1));o.t=t;return o;}","VS","vs_3_0");
        S7_HOLD(v&&SUCCEEDED(d->CreateVertexShader(static_cast<const DWORD*>(v->GetBufferPointer()),&vertices[n])));}
    std::uint32_t random=7;const auto next=[&](unsigned n){random=random*1664525u+1013904223u;return (random>>8)%n;};
    unsigned known=0,rows=0,other=0,depth_draws=0;std::array<float,1024> model{};
    auto* const client=automatic_motion;if(!client)automatic_motion=new On12Graphics::NativeMotionClient;if(!reactive_probe)reactive_probe=new On12Graphics::ReactiveProbe;
    for(int round=0;round<12;++round){
        automatic_continuous=true;S7_HOLD(frame());camera_motion_mode=8151;camera_motion_opened_frame=presents+1;reactive_enabled=true;reactive_selection.Begin(presents+1);S7_HOLD(motion_pose->Track(true));
        S7_HOLD(SUCCEEDED(d->GetRenderTarget(0,&targets[0]))&&g.Bind(5));for(auto& v:model)v=static_cast<float>(next(100))*.01f;S7_HOLD(SUCCEEDED(d->SetVertexShaderConstantF(0,model.data(),256)));
        ComPtr<IDirect3DStateBlock9> all;std::array<float,1024> kept{};bool recording=false;int target=0;
        for(int n=0;n<1500;++n){const unsigned kind=next(100);
            if(kind<20)S7_HOLD(SUCCEEDED(d->SetVertexShader(next(9)?vertices[next(4)].Get():nullptr)));
            else if(kind<40)S7_HOLD(SUCCEEDED(d->SetPixelShader(next(9)?g.game[next(6)].Get():nullptr)));
            else if(kind<65){const unsigned first=next(90),count=1+next(12);std::array<float,48> values{};for(auto& v:values)v=static_cast<float>(next(1000))*.01f;
                S7_HOLD(SUCCEEDED(d->SetVertexShaderConstantF(first,values.data(),count)));if(!recording)std::memcpy(model.data()+first*4,values.data(),count*16);}
            else if(kind<68&&!recording){target=static_cast<int>(next(3));S7_HOLD(SUCCEEDED(d->SetRenderTarget(0,targets[target].Get())));}
            else if(kind==68&&!recording){S7_HOLD(SUCCEEDED(d->BeginStateBlock()));recording=true;}
            else if(kind<72&&recording){ComPtr<IDirect3DStateBlock9> recorded;S7_HOLD(SUCCEEDED(d->EndStateBlock(&recorded)));recording=false;
                if(next(2)){S7_HOLD(SUCCEEDED(recorded->Apply()));S7_HOLD(SUCCEEDED(d->GetVertexShaderConstantF(0,model.data(),256)));}}
            else if(kind==73&&!recording){
                // CreateStateBlock would keep the shifted camera of the applied bank (it always did): not what is tested here.
                S7_HOLD(SUCCEEDED(SceneAccess([&]{return NativeSuspend();}))&&SUCCEEDED(d->CreateStateBlock(D3DSBT_ALL,&all))&&SUCCEEDED(SceneAccess([&]{return NativeResume();})));kept=model;}
            else if(kind==74&&!recording&&all){S7_HOLD(SUCCEEDED(all->Apply()));model=kept;
                // A block of everything does not bring back c128 to c255 on this runtime, with or without the hook.
                S7_HOLD(SUCCEEDED(d->GetVertexShaderConstantF(128,model.data()+512,128)));}
            else if(!recording){ComPtr<IDirect3DVertexShader9> v;S7_HOLD(SUCCEEDED(d->GetVertexShader(&v)));if(!v)S7_HOLD(SUCCEEDED(d->SetVertexShader(vertices[0].Get())));
                const auto calls=camera_motion_skipped;const bool skips=OtherTarget();const bool geometry=boundary->Geometry();
                // Drawn or not, the hooks classify it. The draw itself goes through where the pair can draw.
                S7_HOLD(SUCCEEDED(SceneBeforeDraw(d)));DrawHooks(d);{const Features::Draw features(d);}
                S7_HOLD(!skips||target==2);other+=skips;S7_HOLD(camera_motion_skipped==calls+(target==1&&geometry?1:0));depth_draws+=target==1&&geometry;S7_HOLD(SUCCEEDED(automatic_hr));}
            if(recording)continue;
            // Programs, roles, camera rows and constants against the device.
            if(draw_state.shader_generation==shader_generation&&SUCCEEDED(draw_state.shader_hr)){++known;Features::Restore();ComPtr<IDirect3DVertexShader9> v;ComPtr<IDirect3DPixelShader9> p;
                S7_HOLD(SUCCEEDED(d->GetVertexShader(&v))&&SUCCEEDED(d->GetPixelShader(&p))&&draw_state.vs==v.Get()&&draw_state.ps==p.Get());
                static On12Graphics::SceneBoundary& fresh=*new On12Graphics::SceneBoundary;fresh.Reset();fresh.Refresh(d);S7_HOLD(fresh.Current()==boundary->Current()&&fresh.Geometry()==boundary->Geometry()&&fresh.ProjectionRegister()==boundary->ProjectionRegister());}
            std::array<float,1024> seen{};S7_HOLD(SUCCEEDED(d->GetVertexShaderConstantF(0,seen.data(),256))&&seen==model);
            if(camera_rows_known){++rows;S7_HOLD(!std::memcmp(camera_rows.data(),model.data()+48,sizeof(camera_rows)));}
        }
        if(recording){ComPtr<IDirect3DStateBlock9> recorded;S7_HOLD(SUCCEEDED(d->EndStateBlock(&recorded)));}
        S7_HOLD(projection_jitter->Stats().applied&&projection_jitter->Stats().readback_result==S_OK);
        automatic_continuous=reactive_enabled=false;camera_motion_mode=mode;motion_pose->Track(false);ClearReactiveKeys();
        S7_HOLD(SUCCEEDED(d->SetRenderTarget(0,targets[0].Get())));targets[0].Reset();S7_HOLD(g.Bind(5)&&end());}
    if(!client){delete automatic_motion;automatic_motion=nullptr;}
    std::fprintf(stderr,"hook trace: 18000 calls, programs known %u, camera rows known %u, other targets %u, depth draws %u\n",known,rows,other,depth_draws);
    S7_HOLD(known>2000&&rows>100&&other>100&&depth_draws>300);return 0;
}
#endif
// Best of several batches, thread cycles in ns: "main" is this thread, "rest" every other thread of the process.
template<class Call> bool Measure(Stage& g,const char* name,Call&& call,int count=2000){
    ComPtr<IDirect3DQuery9> query;if(FAILED(g.raw->CreateQuery(D3DQUERYTYPE_EVENT,&query)))return false;
    const auto finish=[&]{query->Issue(D3DISSUE_END);BOOL done=FALSE;while(query->GetData(&done,sizeof done,D3DGETDATA_FLUSH)==S_FALSE)Sleep(0);Sleep(2);};
    static const double ns=[]{ULONG64 a=0,b=0;LARGE_INTEGER s,e,f;QueryPerformanceFrequency(&f);QueryThreadCycleTime(GetCurrentThread(),&a);QueryPerformanceCounter(&s);do QueryPerformanceCounter(&e);while(e.QuadPart-s.QuadPart<f.QuadPart/20);
        QueryThreadCycleTime(GetCurrentThread(),&b);return 1e9*double(e.QuadPart-s.QuadPart)/double(f.QuadPart)/double(b-a);}();
    std::vector<double> main,rest;
    for(int batch=0;batch<15;++batch){finish();ULONG64 m0=0,m1=0,m2=0,p0=0,p1=0;QueryProcessCycleTime(GetCurrentProcess(),&p0);QueryThreadCycleTime(GetCurrentThread(),&m0);
        for(int n=0;n<count;++n)if(!call(n)){std::fprintf(stderr,"hook cost: %s failed at %d\n",name,n);return false;}
        QueryThreadCycleTime(GetCurrentThread(),&m1);finish();QueryThreadCycleTime(GetCurrentThread(),&m2);QueryProcessCycleTime(GetCurrentProcess(),&p1);
        main.push_back(double(m1-m0)*ns/count);rest.push_back((double(p1-p0)-double(m2-m0))*ns/count);}
    std::sort(main.begin(),main.end());std::sort(rest.begin(),rest.end());
    std::fprintf(stderr,"hook cost: %-42s main %7.1f ns (median %7.1f)  rest %7.1f ns (median %7.1f)\n",name,main.front(),main[main.size()/2],rest.front(),rest[rest.size()/2]);return true;
}
// The state of a game frame with the product's switches, without a motion client: static draws never call it.
template<class Frame,class End> int Cost(Stage& g,Frame&& frame,End&& end){
    auto* const d=g.d;const auto mode=camera_motion_mode;
    using Constants=On12Graphics::ProjectionJitter::Set;const auto plain=SceneOriginal<Constants>(94);
    ComPtr<IDirect3DTexture9> depth_texture,shadow_texture;ComPtr<IDirect3DSurface9> depth,shadow,main;
    S7_HOLD(SUCCEEDED(d->CreateTexture(output_width,output_height,1,D3DUSAGE_RENDERTARGET,D3DFMT_R32F,D3DPOOL_DEFAULT,&depth_texture,nullptr))&&SUCCEEDED(depth_texture->GetSurfaceLevel(0,&depth)));
    S7_HOLD(SUCCEEDED(d->CreateTexture(64,64,1,D3DUSAGE_RENDERTARGET,D3DFMT_G16R16F,D3DPOOL_DEFAULT,&shadow_texture,nullptr))&&SUCCEEDED(shadow_texture->GetSurfaceLevel(0,&shadow)));
    // The game has some hundred programs; the ones of a frame stand anywhere among them.
    std::array<ComPtr<IDirect3DVertexShader9>,160> vertices;std::array<ComPtr<IDirect3DPixelShader9>,160> pixels;
    for(size_t n=0;n<vertices.size();++n){const auto k=std::to_string(n+1);
        const auto v=Compile("float4x4 g_VSMainViewProjectionMatrix:register(c12);struct O{float4 p:POSITION;float2 t:TEXCOORD0;};O VS(float3 p:POSITION,float2 t:TEXCOORD0){O o;o.p=mul(g_VSMainViewProjectionMatrix,float4(p,1));o.t=t*"+k+";return o;}","VS","vs_3_0");
        const auto p=Compile("sampler s:register(s0);float4 PS(float2 t:TEXCOORD0):COLOR{return tex2D(s,t)*"+k+";}","PS","ps_3_0");
        S7_HOLD(v&&p&&SUCCEEDED(d->CreateVertexShader(static_cast<const DWORD*>(v->GetBufferPointer()),&vertices[n]))&&SUCCEEDED(d->CreatePixelShader(static_cast<const DWORD*>(p->GetBufferPointer()),&pixels[n])));}
    automatic_continuous=true;S7_HOLD(frame());
    if(!reactive_probe)reactive_probe=new On12Graphics::ReactiveProbe;auto* const client=automatic_motion;if(!client)automatic_motion=new On12Graphics::NativeMotionClient;
    camera_motion_mode=8151;camera_motion_opened_frame=presents+1;reactive_enabled=true;reactive_selection.Begin(presents+1);
    S7_HOLD(motion_pose->Track(true));for(auto& v:vertices)S7_HOLD(SUCCEEDED(d->SetVertexShader(v.Get())));for(auto& p:pixels)S7_HOLD(SUCCEEDED(d->SetPixelShader(p.Get())));
    S7_HOLD(g.Clear()&&g.Bind(5)&&g.Draw(0)&&projection_jitter->Enabled()&&projection_jitter->Stats().applied);
    float world[16]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1},bones[57*4]{};const float camera[24]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    S7_HOLD(Measure(g,"world matrix, without hook",[&](int n){world[3]=float(n)*1e-9f;return SUCCEEDED(plain(d,68,world,4));}));
    S7_HOLD(Measure(g,"world matrix",[&](int n){world[3]=float(n)*1e-9f;return SUCCEEDED(d->SetVertexShaderConstantF(68,world,4));}));
    S7_HOLD(Measure(g,"bones",[&](int n){bones[3]=float(n)*1e-9f;return SUCCEEDED(d->SetVertexShaderConstantF(80,bones,57));}));
    S7_HOLD(Measure(g,"camera, without hook",[&](int){return SUCCEEDED(plain(d,12,camera,6));}));
    S7_HOLD(Measure(g,"camera",[&](int){return SUCCEEDED(d->SetVertexShaderConstantF(12,camera,6));}));
    const auto setv=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DVertexShader9*)>(92);const auto setp=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DPixelShader9*)>(107);
    S7_HOLD(Measure(g,"program pair, without hook",[&](int n){return SUCCEEDED(setv(d,vertices[n*37%160].Get()))&&SUCCEEDED(setp(d,pixels[n*37%160].Get()));}));
    S7_HOLD(Measure(g,"program pair",[&](int n){return SUCCEEDED(d->SetVertexShader(vertices[n*37%160].Get()))&&SUCCEEDED(d->SetPixelShader(pixels[n*37%160].Get()));}));
    using Prim=HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,UINT,UINT);const auto draw=SceneOriginal<Prim>(81);
    S7_HOLD(g.Bind(0)&&g.Draw(0));S7_HOLD(Measure(g,"draw, without hook",[&](int){return SUCCEEDED(draw(d,D3DPT_TRIANGLESTRIP,0,2));}));
    S7_HOLD(Measure(g,"colour draw, held",[&](int){return SUCCEEDED(d->DrawPrimitive(D3DPT_TRIANGLESTRIP,0,2));}));
    S7_HOLD(Measure(g,"draw, without hook, again",[&](int){return SUCCEEDED(draw(d,D3DPT_TRIANGLESTRIP,0,2));}));
    S7_HOLD(Measure(g,"part: before the draw",[&](int){return SUCCEEDED(SceneBeforeDraw(d));}));
    S7_HOLD(Measure(g,"part: motion and mask",[&](int){DrawHooks(d);return true;}));
    S7_HOLD(Measure(g,"part: features",[&](int){const Features::Draw features(d);return true;}));
    S7_HOLD(Measure(g,"part: Guard",[&](int){Guard guard;Scope scope;return true;}));
    S7_HOLD(Measure(g,"part: blend state",[&](int){DWORD blend=0;return SUCCEEDED(d->GetRenderState(D3DRS_ALPHABLENDENABLE,&blend));}));
    S7_HOLD(Measure(g,"Guard and draw, without hook",[&](int){{Guard guard;Scope scope;}return SUCCEEDED(draw(d,D3DPT_TRIANGLESTRIP,0,2));}));
    S7_HOLD(g.Bind(5)&&Measure(g,"colour draw, game's program",[&](int){return SUCCEEDED(d->DrawPrimitive(D3DPT_TRIANGLESTRIP,0,2));}));
    S7_HOLD(Measure(g,"world matrix, pair and colour draw",[&](int n){return SUCCEEDED(d->SetVertexShaderConstantF(68,world,4))&&SUCCEEDED(d->SetVertexShader(vertices[n*37%160].Get()))&&SUCCEEDED(d->SetPixelShader(pixels[n*37%160].Get()))&&SUCCEEDED(d->DrawPrimitive(D3DPT_TRIANGLESTRIP,0,2));}));
    S7_HOLD(SUCCEEDED(d->GetRenderTarget(0,&main))&&SUCCEEDED(d->SetRenderTarget(0,depth.Get()))&&g.Bind(5));const auto skipped=camera_motion_skipped;
    S7_HOLD(Measure(g,"depth draw",[&](int){return SUCCEEDED(d->DrawPrimitive(D3DPT_TRIANGLESTRIP,0,2));}));S7_HOLD(camera_motion_skipped>=skipped+30000&&SUCCEEDED(automatic_hr));
    S7_HOLD(Measure(g,"world matrix and depth draw",[&](int n){world[3]=float(n)*1e-9f;return SUCCEEDED(d->SetVertexShaderConstantF(68,world,4))&&SUCCEEDED(d->DrawPrimitive(D3DPT_TRIANGLESTRIP,0,2));}));
    S7_HOLD(SUCCEEDED(d->SetRenderTarget(0,shadow.Get())));const D3DVIEWPORT9 whole{0,0,64,64,0,1};S7_HOLD(SUCCEEDED(d->SetViewport(&whole))&&SUCCEEDED(d->DrawPrimitive(D3DPT_TRIANGLESTRIP,0,2)));
    S7_HOLD(Measure(g,"shadow draw",[&](int){return SUCCEEDED(d->DrawPrimitive(D3DPT_TRIANGLESTRIP,0,2));}));
    S7_HOLD(SUCCEEDED(d->SetRenderTarget(0,main.Get())));std::array<ComPtr<IDirect3DTexture9>,24> many;
    for(auto& t:many){ComPtr<IDirect3DSurface9> level;S7_HOLD(SUCCEEDED(d->CreateTexture(output_width/2,output_height/2,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&t,nullptr))&&SUCCEEDED(t->GetSurfaceLevel(0,&level))&&SUCCEEDED(d->SetRenderTarget(0,level.Get())));}
    S7_HOLD(SUCCEEDED(d->SetRenderTarget(0,main.Get())));
    S7_HOLD(Measure(g,"texture, 24 scene targets",[&](int n){return SUCCEEDED(d->SetTexture(0,g.pictures[n&1].Get()));}));
    S7_HOLD(Measure(g,"texture, without hook",[&](int n){return SUCCEEDED(SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,DWORD,IDirect3DBaseTexture9*)>(65)(d,0,g.pictures[n&1].Get()));}));
    S7_HOLD(Measure(g,"target, smaller scene",[&](int n){return SUCCEEDED(d->SetRenderTarget(0,n&1?depth.Get():main.Get()));},500));
    S7_HOLD(Measure(g,"target, without hook",[&](int n){return SUCCEEDED(SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,DWORD,IDirect3DSurface9*)>(37)(d,0,n&1?shadow.Get():main.Get()));},500));
    S7_HOLD(SUCCEEDED(d->SetRenderTarget(0,main.Get())));ComPtr<IDirect3DSurface9> stencil;d->GetDepthStencilSurface(&stencil);
    S7_HOLD(Measure(g,"depth buffer, smaller scene",[&](int){return SUCCEEDED(d->SetDepthStencilSurface(stencil.Get()));},500));
    automatic_continuous=reactive_enabled=false;camera_motion_mode=mode;motion_pose->Track(false);ClearReactiveKeys();if(!client){delete automatic_motion;automatic_motion=nullptr;}
    S7_HOLD(SUCCEEDED(d->SetRenderTarget(0,main.Get()))&&g.Bind(5)&&end());return 0;
}
}
}
#undef S7_HOLD
