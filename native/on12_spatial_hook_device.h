// Part of on12_spatial_hook.cpp: replaced device functions of the scene, among
// them every draw and the change from scene to UI. Owns the state block functions.
#pragma once

namespace {
HRESULT STDMETHODCALLTYPE SceneSetTarget(IDirect3DDevice9* d,DWORD i,IDirect3DSurface9* s){++target_generation;++view_generation;return SceneOwn(d)?SceneAccess([&]{return scene->SetTarget(i,s);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,DWORD,IDirect3DSurface9*)>(37)(d,i,s);}
HRESULT STDMETHODCALLTYPE SceneGetTarget(IDirect3DDevice9* d,DWORD i,IDirect3DSurface9** s){return SceneOwn(d)?SceneAccess([&]{return scene->GetTarget(i,s);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,DWORD,IDirect3DSurface9**)>(38)(d,i,s);}
HRESULT STDMETHODCALLTYPE SceneSetDepth(IDirect3DDevice9* d,IDirect3DSurface9* s){++target_generation;return SceneOwn(d)?SceneAccess([&]{return scene->SetDepth(s);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DSurface9*)>(39)(d,s);}
HRESULT STDMETHODCALLTYPE SceneGetDepth(IDirect3DDevice9* d,IDirect3DSurface9** s){return SceneOwn(d)?SceneAccess([&]{return scene->GetDepth(s);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DSurface9**)>(40)(d,s);}
HRESULT STDMETHODCALLTYPE SceneSetViewport(IDirect3DDevice9* d,const D3DVIEWPORT9* v){++view_generation;return SceneOwn(d)?SceneAccess([&]{return scene->SetViewport(v);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,const D3DVIEWPORT9*)>(47)(d,v);}
HRESULT STDMETHODCALLTYPE SceneGetViewport(IDirect3DDevice9* d,D3DVIEWPORT9* v){return SceneOwn(d)?SceneAccess([&]{return scene->GetViewport(v);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DVIEWPORT9*)>(48)(d,v);}
HRESULT STDMETHODCALLTYPE SceneSetTexture(IDirect3DDevice9* d,DWORD i,IDirect3DBaseTexture9* t){return SceneOwn(d)&&scene->MapsTexture(t)?SceneAccess([&]{return scene->SetTexture(i,t);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,DWORD,IDirect3DBaseTexture9*)>(65)(d,i,t);}
HRESULT STDMETHODCALLTYPE SceneGetTexture(IDirect3DDevice9* d,DWORD i,IDirect3DBaseTexture9** t){return SceneOwn(d)?SceneAccess([&]{return scene->GetTexture(i,t);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,DWORD,IDirect3DBaseTexture9**)>(64)(d,i,t);}
HRESULT STDMETHODCALLTYPE SceneSetScissor(IDirect3DDevice9* d,const RECT* r){return SceneOwn(d)?SceneAccess([&]{return scene->SetScissor(r);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,const RECT*)>(75)(d,r);}
HRESULT STDMETHODCALLTYPE SceneGetScissor(IDirect3DDevice9* d,RECT* r){return SceneOwn(d)?SceneAccess([&]{return scene->GetScissor(r);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,RECT*)>(76)(d,r);}
HRESULT STDMETHODCALLTYPE SceneStretch(IDirect3DDevice9* d,IDirect3DSurface9* s,const RECT* sr,IDirect3DSurface9* t,const RECT* tr,D3DTEXTUREFILTERTYPE f){return SceneOwn(d)?SceneAccess([&]{return scene->Stretch(s,sr,t,tr,f);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DSurface9*,const RECT*,IDirect3DSurface9*,const RECT*,D3DTEXTUREFILTERTYPE)>(34)(d,s,sr,t,tr,f);}
HRESULT STDMETHODCALLTYPE SceneFill(IDirect3DDevice9* d,IDirect3DSurface9* s,const RECT* r,D3DCOLOR c){return SceneOwn(d)?SceneAccess([&]{return scene->Fill(s,r,c);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DSurface9*,const RECT*,D3DCOLOR)>(35)(d,s,r,c);}
HRESULT STDMETHODCALLTYPE SceneClear(IDirect3DDevice9* d,DWORD n,const D3DRECT* r,DWORD flags,D3DCOLOR c,float z,DWORD stencil){return SceneOwn(d)?SceneAccess([&]{return scene->Clear(n,r,flags,c,z,stencil);}):SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,DWORD,const D3DRECT*,DWORD,D3DCOLOR,float,DWORD)>(43)(d,n,r,flags,c,z,stencil);}
// The pair CachedShaders gives follows the game's own binds, so the next draw need not ask the device. Only from a known
// pair, and only for a program the boundary holds a reference to; everything else is asked as before. Another bind in
// between, from any thread, leaves the generations apart and the device is asked too.
bool ShadersKnown()noexcept{return draw_cache_enabled&&!block_recording&&draw_state.shader_generation==shader_generation&&SUCCEEDED(draw_state.shader_hr);}
HRESULT STDMETHODCALLTYPE SceneVertex(IDirect3DDevice9* d,IDirect3DVertexShader9* shader){Features::Restore();const bool known=ShadersKnown();const auto bound=draw_state.shader_generation+1;++shader_generation;const HRESULT hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DVertexShader9*)>(92)(d,shader);
    if(SUCCEEDED(hr)&&SceneOwn(d)){++program_binds;bool held=boundary->CachedVertex(shader);if(!held){SceneAccess([&]{boundary->Vertex(shader);return S_OK;});held=boundary->CachedVertex(shader);}
        if(known&&held&&!scene->Suspended()){draw_state.vs=shader;draw_state.shader_generation=bound;}}
    return hr;}
HRESULT STDMETHODCALLTYPE ScenePixel(IDirect3DDevice9* d,IDirect3DPixelShader9* shader){const bool known=ShadersKnown();const auto bound=draw_state.shader_generation+1;++shader_generation;const HRESULT hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DPixelShader9*)>(107)(d,shader);if(d==admitted){if(SUCCEEDED(hr))Features::Overwritten();else Features::Restore();}
    if(SUCCEEDED(hr)&&SceneOwn(d)){++program_binds;bool held=boundary->CachedPixel(shader);if(!held){SceneAccess([&]{boundary->Pixel(shader);return S_OK;});held=boundary->CachedPixel(shader);}
        if(known&&held&&!scene->Suspended()){draw_state.ps=shader;draw_state.shader_generation=bound;}}
    return hr;}
HRESULT STDMETHODCALLTYPE SceneGetPixel(IDirect3DDevice9* d,IDirect3DPixelShader9** shader){if(!internal)Features::Restore();return SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DPixelShader9**)>(108)(d,shader);}
HRESULT STDMETHODCALLTYPE SceneCreateBlock(IDirect3DDevice9* d,D3DSTATEBLOCKTYPE type,IDirect3DStateBlock9** block){Features::Restore();return SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DSTATEBLOCKTYPE,IDirect3DStateBlock9**)>(59)(d,type,block);}
HRESULT STDMETHODCALLTYPE SceneSetConstants(IDirect3DDevice9* d,UINT first,const float* values,UINT count){
    const auto caller=reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    if(first<18&&(first>=12||count>12-first))camera_rows_known=false;
    if(SceneOwn(d)&&projection_jitter){++constant_sets;
        const auto set=[&]{const auto hr=projection_jitter->SetConstants(first,values,count,scene->Suspended());
            // Only the world matrix (c68) and the bones (c80 to c229) are followed.
            if(SUCCEEDED(hr)&&first<230&&count>0&&first+count>68&&motion_pose&&motion_pose->Enabled()&&!scene->Suspended())motion_pose->Upload(first,values,count,caller);return hr;};
        // Nearly every set: handed on as it is. Nothing in between computes or can fail, so it needs no Guard.
        if(projection_jitter->Untouched(first,count)){Scope scope;return set();}
        return SceneAccess(set);}
    if(d==admitted&&!internal&&projection_jitter&&GetCurrentThreadId()!=owner)projection_jitter->ForeignMutation();
    if(d==admitted&&!internal&&motion_pose&&GetCurrentThreadId()!=owner)motion_pose->ForeignUpdate();
    const HRESULT hr=SceneOriginal<On12Graphics::ProjectionJitter::Set>(94)(d,first,values,count);
    camera_rows_known=false;return hr;
}
HRESULT STDMETHODCALLTYPE SceneGetConstants(IDirect3DDevice9* d,UINT first,float* values,UINT count){
    if(SceneOwn(d)&&projection_jitter)return SceneAccess([&]{return projection_jitter->GetConstants(first,values,count);});
    return SceneOriginal<On12Graphics::ProjectionJitter::Get>(95)(d,first,values,count);
}
HRESULT SceneBeforeDraw(IDirect3DDevice9* d){
    if(!SceneOwn(d)||!scene->Active()||scene->Suspended())return S_OK;
    if(!scene->Safe()||!context->SafeForD3D9())return D3DERR_DEVICELOST;
    if(projection_jitter){
        const auto viewport=scene->PhysicalViewport();const UINT projection=scene->Ui()?0:boundary->ProjectionRegister();
        projection_jitter_hr=projection_jitter->Settled(projection,viewport.Width,viewport.Height)?S_OK:SceneAccess([&]{return projection_jitter->BeforeDraw(projection,viewport.Width,viewport.Height);});
        if(FAILED(projection_jitter_hr)){failure=409;return D3DERR_DEVICELOST;}
    }
    if(native_temporal&&native_temporal->Scope().Enabled()){
        Guard guard;native_jitter_hr=native_temporal->Scope().Geometry(!scene->Ui()&&boundary->Geometry());
        if(FAILED(native_jitter_hr)){failure=408;return D3DERR_DEVICELOST;}
    }
    const auto role=boundary->Current();
    if(role==On12Graphics::SceneBoundary::Role::NativeAntialiasing&&!scene->Ui()){
        ++native_aa_observed_draws;native_aa_last_frame=presents+1;
        if(native_aa_sample_generation!=reconstruction_device_generation){native_aa_sample_generation=reconstruction_device_generation;
            std::array<float,4> kernel{};auto* raw=context->NativeDevice();native_aa_sample_hr=raw->GetPixelShaderConstantF(34,kernel.data(),1);
            if(SUCCEEDED(native_aa_sample_hr)){if(std::isfinite(kernel[0]))native_aa_kernel=kernel[0];else native_aa_sample_hr=E_UNEXPECTED;}
            ComPtr<IDirect3DSurface9> target;D3DSURFACE_DESC desc{};if(SUCCEEDED(raw->GetRenderTarget(0,&target))&&SUCCEEDED(target->GetDesc(&desc))){native_aa_width=desc.Width;native_aa_height=desc.Height;}}
        return S_OK;}
    if(role==On12Graphics::SceneBoundary::Role::Composite){SceneAccess([&]{ParticleDiff();FinishCover();return S_OK;});TemporalInputCapture(d,false);return S_OK;}
    if(role!=On12Graphics::SceneBoundary::Role::Ui)return S_OK;
    if(scene->Ui()){++ui_draw_calls;return S_OK;}
    const HRESULT result=SceneAccess([&]{if(!boundary->NativeUi(d,output_width,output_height)){failure=404;return D3DERR_INVALIDCALL;}
        if(FAILED(NativeUi())){failure=408;return D3DERR_DEVICELOST;}
        ++ui_draw_calls;auto quality=settings;quality.enabled=1;quality.antialiasing=settings.enabled?1.0f:0.0f;
        On12Graphics::TemporalSceneSettings temporal;const bool use_temporal=GameTemporalInput(temporal);
        const bool burst=scene_burst.Current(presents+1);
        const bool capture=automatic_history.completed_frame==presents+1&&(burst||(!automatic_continuous_desired&&automatic_finished_frames&&automatic_finished_frames<=4&&(!automatic_remaining||scene_sequence_capture)));
        ComPtr<IDirect3DSurface9> scene_source;if(capture)context->NativeDevice()->GetRenderTarget(0,&scene_source);
        const auto previous_frame=temporal_previous_frame;const auto previous_reuses=context->Stats().temporal_reused;
        On12Graphics::ReconstructionSceneSettings reconstructed;LARGE_INTEGER now{},frequency{};QueryPerformanceCounter(&now);QueryPerformanceFrequency(&frequency);
        const double frame_ms=reconstruction_ui_tick&&frequency.QuadPart>0?1000.0*static_cast<double>(now.QuadPart-reconstruction_ui_tick)/static_cast<double>(frequency.QuadPart):0;
        reconstruction_ui_tick=now.QuadPart;
        const bool use_reconstruction=use_temporal&&context->ReconstructionReady()&&frame_ms>0&&frame_ms<=10000
            &&temporal.frame.jitter_phases>=On12Graphics::Temporal::UpscaleJitterPhases(render_width,render_height,output_width,output_height);
        if(use_reconstruction){reconstructed.normalized_depth=temporal.normalized_depth;reconstructed.reactive=temporal.reactive;reconstructed.geometry_motion=temporal.geometry_motion;
            reconstructed.geometry_motion_frame=temporal.geometry_motion_frame;reconstructed.frame=temporal.frame;reconstructed.camera=temporal_camera;reconstructed.depth_scale=temporal_depth_scale;reconstructed.frame_ms=static_cast<float>(frame_ms);
            reconstructed.fallback_antialiasing=native_aa_last_frame==presents+1?0.f:quality.antialiasing;
            reconstructed.camera_motion=(camera_motion_mode&2)!=0;reconstructed.sky_motion=(camera_motion_mode&2048)!=0;reconstructed.motion_camera=temporal.camera;
            if(scene_light_frame==presents+1)reconstructed.light=&scene_light;Features::Scene(reconstructed);}
        reconstruction_fallback_antialiasing=reconstructed.fallback_antialiasing;
        // Projection provenance is independent of motion/reactive eligibility.
        // A spatial fallback must remove the same shift even when those inputs
        // are unavailable; it must never reuse their rejected temporal history.
        std::array<float,2> spatial_jitter{};
        if(projection_jitter&&projection_jitter->Enabled()){
            const auto proof=projection_jitter->Stats();
            if(proof.verified_frame==presents+1&&(proof.verified_banks&1)&&proof.readback_result==S_OK&&proof.applied==proof.restored)
                spatial_jitter=projection_jitter->Jitter();}
        // The spatial pass can remove the jitter shift or anti-alias, not both;
        // a rejected temporal frame with jitter falls back without spatial AA.
        if(!use_temporal&&(spatial_jitter[0]!=0||spatial_jitter[1]!=0))quality.antialiasing=0;
        const StartScope time(StartPart::Scene);HRESULT hr=scene->BeginUi(quality,use_temporal?&temporal:nullptr,use_reconstruction?&reconstructed:nullptr,spatial_jitter[0],spatial_jitter[1]);
        if(SUCCEEDED(hr))CaptureHudless();
        if(use_temporal){temporal_hr=scene->Stats().temporal_result;
            if(temporal_hr==S_OK||(use_reconstruction&&scene->Stats().reconstruction_result==S_OK)){
                if(temporal_hr==S_OK)temporal_ready_frame=presents+1;else reconstruction_ready_frame=presents+1;
                temporal_previous_camera=temporal_camera;temporal_previous_frame=presents+1;}
            else {++temporal_skipped;temporal_previous_frame=0;}}
        if(SUCCEEDED(hr)&&capture){ComPtr<IDirect3DSurface9> output;scene_capture_hr=context->NativeDevice()->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&output);
            if(SUCCEEDED(scene_capture_hr))scene_capture_hr=CaptureSceneImage(output.Get(),L"on12-scene-output");
            const bool sdk_applied=use_reconstruction&&scene->Stats().reconstruction_result==S_OK;
            bool current_source_captured=false;
            if(scene_capture_hr==S_OK&&scene_source){scene_capture_hr=CaptureSceneImage(scene_source.Get(),L"on12-scene-current-source");current_source_captured=scene_capture_hr==S_OK;}
            if(use_temporal&&(temporal_hr==S_OK||sdk_applied)&&scene_source){ComPtr<IDirect3DSurface9> reference;
                auto result=context->NativeDevice()->CreateRenderTarget(output_width,output_height,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&reference,nullptr);
                if(SUCCEEDED(result))result=context->Render(scene_source.Get(),reference.Get(),quality);
                if(result==S_FALSE){result=context->WaitForIdle(5000);if(SUCCEEDED(result))result=context->Render(scene_source.Get(),reference.Get(),quality);}
                if(result==S_OK)result=CaptureSceneImage(reference.Get(),L"on12-scene-spatial-reference");
                if(SUCCEEDED(scene_capture_hr)&&result!=S_OK)scene_capture_hr=result;}
            if((scene_sequence_capture||burst)&&scene_capture_hr==S_OK){scene_capture_hr=CaptureSceneImage(automatic_depth.Get(),L"on12-scene-depth");
                if(scene_capture_hr==S_OK)scene_capture_hr=CaptureSceneMetadata(previous_frame,use_temporal&&temporal_hr==S_OK,context->Stats().temporal_reused>previous_reuses,sdk_applied,temporal.frame.jitter_phases,projection_jitter->Jitter(),temporal.quality,current_source_captured,quality.antialiasing);
                if(scene_capture_hr==S_OK)++scene_captured_frames;}}
        if(burst)scene_burst.Complete(presents+1);
        if(FAILED(hr)){last_result=hr;failure=405;}return hr;});
    // Outside SceneAccess's internal scope so wrapped getters retain the
    // engine's virtual native view. Physical getters use the raw On12 device.
    if(SUCCEEDED(result))TemporalInputCapture(d,true);return result;
}
// Neither the depth pass nor the scene's colour (shadow maps, reflection, small pictures): both hooks below leave at their
// first test, which needs the target and the viewport only. False while one of the two is not known.
bool OtherTarget()noexcept{
    const auto& s=draw_state;return draw_cache_enabled&&s.target_generation==target_generation&&SUCCEEDED(s.target_hr)&&s.view_generation==view_generation&&SUCCEEDED(s.view_hr)
        &&!ColourTarget(s.desc)&&!(s.desc.Format==D3DFMT_R32F&&s.desc.Width==render_width&&s.desc.Height==render_height);
}
void DrawHooks(IDirect3DDevice9* d)noexcept{
    const bool probing=reactive_probe&&reactive_probe->Active();
    if(probing)Features::Restore();  // the diagnostic reads the bound programs
    else if(OtherTarget())return;
    if(AutomaticActive()&&automatic_motion){Guard guard;draw_guarded=true;ReactiveProbeObserve(d);AutomaticBeforeDraw(d);ReactiveBeforeDraw(d);draw_guarded=false;}
    else{ReactiveProbeObserve(d);AutomaticBeforeDraw(d);ReactiveBeforeDraw(d);}
}
HRESULT STDMETHODCALLTYPE SceneDraw(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,UINT first,UINT count){const StartScope time(StartPart::Draw);const HRESULT before=SceneBeforeDraw(d);if(FAILED(before))return before;
    if(count){draw_vertices=0;DrawHooks(d);}
    NativeMailboxBeforeDraw(d);if(t==D3DPT_TRIANGLELIST)WorldMarks(d,first,count);
    HRESULT hr;{const CardsDraw card(d);const Features::Draw features(d);const FogDraw fog(d);const StartScope inner(StartPart::DrawD3d);hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,UINT,UINT)>(81)(d,t,first,count);}
    if(SUCCEEDED(hr))CoverMist(d,[&](IDirect3DDevice9* raw){return raw->DrawPrimitive(t,first,count);});
    if(SUCCEEDED(hr)&&motion_pose&&motion_pose->Enabled()&&SceneOwn(d)&&motion_pose->CanObserve()){Features::Restore();On12Graphics::MotionPoseKey key;key.kind=1;key.primitive=t;key.start=first;key.primitives=count;ObserveMotionPose(d,key);}return hr;}
HRESULT STDMETHODCALLTYPE SceneDrawIndexed(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,INT base,UINT minimum,UINT vertices,UINT first,UINT count){const StartScope time(StartPart::Draw);const HRESULT before=SceneBeforeDraw(d);if(FAILED(before))return before;
    if(count&&vertices){draw_vertices=vertices;DrawHooks(d);}
    NativeMailboxBeforeDraw(d);
    HRESULT hr;{const CardsDraw card(d);const GeometryDraw mesh(d,t,base,minimum,vertices,first,count);{const Features::Draw features(d);const FogDraw fog(d);const StartScope inner(StartPart::DrawD3d);hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,INT,UINT,UINT,UINT,UINT)>(82)(d,t,base,minimum,mesh.vertices,mesh.first,mesh.count);}}
    if(SUCCEEDED(hr))CardsDrew(d,[&](IDirect3DDevice9* raw){return raw->DrawIndexedPrimitive(t,base,minimum,vertices,first,count);});
    if(SUCCEEDED(hr))CoverMist(d,[&](IDirect3DDevice9* raw){return raw->DrawIndexedPrimitive(t,base,minimum,vertices,first,count);});
    if(SUCCEEDED(hr)&&motion_pose&&motion_pose->Enabled()&&SceneOwn(d)&&motion_pose->CanObserve()){Features::Restore();On12Graphics::MotionPoseKey key;key.kind=2;key.primitive=t;key.base_vertex=base;key.minimum=minimum;key.vertices=vertices;key.start=first;key.primitives=count;ObserveMotionPose(d,key);}
    if(SUCCEEDED(hr)&&SceneOwn(d)&&boundary->Current()==On12Graphics::SceneBoundary::Role::Composite)++composite_draw_calls;return hr;}
HRESULT STDMETHODCALLTYPE SceneDrawUp(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,UINT n,const void* data,UINT stride){const StartScope time(StartPart::Draw);Features::Restore();const HRESULT before=SceneBeforeDraw(d);if(FAILED(before))return before;
    if(n){DrawHooks(d);}
    HRESULT hr;{const FogDraw fog(d);const StartScope inner(StartPart::DrawD3d);hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,UINT,const void*,UINT)>(83)(d,t,n,data,stride);}
    if(SUCCEEDED(hr))CoverMist(d,[&](IDirect3DDevice9* raw){return raw->DrawPrimitiveUP(t,n,data,stride);});
    return hr;}
HRESULT STDMETHODCALLTYPE SceneDrawIndexedUp(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,UINT minimum,UINT vertices,UINT n,const void* indices,D3DFORMAT format,const void* data,UINT stride){const StartScope time(StartPart::Draw);Features::Restore();const HRESULT before=SceneBeforeDraw(d);if(FAILED(before))return before;
    if(n&&vertices){DrawHooks(d);}
    HRESULT hr;{const FogDraw fog(d);const StartScope inner(StartPart::DrawD3d);hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,UINT,UINT,UINT,const void*,D3DFORMAT,const void*,UINT)>(84)(d,t,minimum,vertices,n,indices,format,data,stride);}
    return hr;}
using BlockCall=HRESULT(STDMETHODCALLTYPE*)(IDirect3DStateBlock9*);
BlockCall block_capture=nullptr,block_apply=nullptr;
bool SceneBlockOwn(IDirect3DStateBlock9* block){if(!scene||internal||stopped||GetCurrentThreadId()!=owner)return false;
    Guard guard;ComPtr<IDirect3DDevice9> device;return SUCCEEDED(block->GetDevice(&device))&&device.Get()==admitted;}
HRESULT STDMETHODCALLTYPE SceneCapture(IDirect3DStateBlock9* block){Features::Restore();
    if(!SceneBlockOwn(block))return block_capture(block);
    HRESULT before=SceneAccess([&]{auto hr=NativeSuspend();return FAILED(hr)?hr:scene->BeforeCapture();});if(FAILED(before))return before;
    const HRESULT hr=block_capture(block);HRESULT after=SceneAccess([&]{auto result=scene->AfterCapture();return FAILED(result)?result:NativeResume();});return FAILED(after)?after:hr;
}
HRESULT STDMETHODCALLTYPE SceneApply(IDirect3DStateBlock9* block){
    InvalidateDrawState();Features::Rebind();
    const bool own=SceneBlockOwn(block);
    if(own){const auto before=SceneAccess([&]{return NativeSuspend();});if(FAILED(before))return before;}
    const HRESULT hr=block_apply(block);
    if(own){HRESULT after=SceneAccess([&]{boundary->Refresh(admitted);auto result=SUCCEEDED(hr)?scene->AfterApply():S_OK;return FAILED(result)?result:NativeResume();});if(FAILED(after))return after;}return hr;}
HRESULT STDMETHODCALLTYPE SceneBeginBlock(IDirect3DDevice9* d){Features::Restore();
    using Call=HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*);if(!SceneOwn(d)||!scene->Active()){const HRESULT plain=SceneOriginal<Call>(60)(d);if(SUCCEEDED(plain))block_recording=true;return plain;}
    HRESULT hr=SceneAccess([&]{auto result=NativeSuspend();return FAILED(result)?result:scene->BeforeCapture();});if(FAILED(hr))return hr;const HRESULT original=SceneOriginal<Call>(60)(d);
    if(SUCCEEDED(original))block_recording=true;
    if(FAILED(original))SceneAccess([&]{auto result=scene->AfterCapture();return FAILED(result)?result:NativeResume();});return original;
}
HRESULT STDMETHODCALLTYPE SceneEndBlock(IDirect3DDevice9* d,IDirect3DStateBlock9** block){
    const HRESULT original=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DStateBlock9**)>(61)(d,block);
    if(SUCCEEDED(original))block_recording=false;
    if(SceneOwn(d)&&scene->Suspended()){HRESULT after=SceneAccess([&]{boundary->Refresh(d);auto result=scene->AfterCapture();return FAILED(result)?result:NativeResume();});if(FAILED(after))return after;}return original;
}
}
