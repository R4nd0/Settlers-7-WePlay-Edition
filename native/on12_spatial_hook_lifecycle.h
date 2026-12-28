// Part of on12_spatial_hook.cpp: Present, Reset and stop. Direct3D objects of all
// modules are released here, never by a static destructor.
#pragma once

namespace {
HRESULT STDMETHODCALLTYPE HookPresent(IDirect3DDevice9* d, const RECT* a, const RECT* b, HWND window, const RGNDATA* region) {
    InvalidateDrawState();
    RenderCall render_call; bool use_output = false;
    if (!internal && d == admitted && GetCurrentThreadId() == owner) {
        {
            Guard guard; Scope scope; ++presents;StartFrame(composite_draw_calls);const StartScope time(StartPart::Frame);Features::Rebind();
            try {
    if (presents == 1 || presents % 10 == 0) {Command();TemporalInputCommand();MotionPoseCommand();ReconstructionCommand();ColourMotionCommand();StaticBlendCommand();RestHoldCommand();ReactiveGradeCommand();CameraMotionCommand();FrameGenerationCommand();ReactiveExcludeCommand();SceneCaptureCommand();Features::Command();if(presents%600==0)ReactiveAttributionReport();}
                if(scene_mode&&scene&&scene_extent_ready&&!stopped&&!failure){
                    if(scene->Active()&&!scene->Ui()){auto quality=settings;quality.enabled=1;quality.antialiasing=settings.enabled?1.0f:0.0f;last_result=NativeUi();if(SUCCEEDED(last_result)){const StartScope pass(StartPart::Scene);last_result=scene->BeginUi(quality);}if(SUCCEEDED(last_result))CaptureHudless();if(FAILED(last_result))failure=406;}
                    width=output_width;height=output_height;
                    const StartScope worker(StartPart::Worker);FramePresent();
                } else if (!scene_mode && context && !stopped && !failure && (settings.enabled || output_width)) {
                    ComPtr<IDirect3DSurface9> backbuffer;
                    render_stage = 1;
                    last_result = context->NativeDevice()->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backbuffer);
                    if (SUCCEEDED(last_result)) {
                        render_stage = 2;
                        D3DSURFACE_DESC desc{}; last_result = backbuffer->GetDesc(&desc);
                        if (SUCCEEDED(last_result)) {
                            width = desc.Width; height = desc.Height;
                            if (output_width) {
                                if (a || b || window || region || width != render_width || height != render_height) last_result = E_INVALIDARG;
                                else if (output_window.Ready()) {
                                    if (!output_chain) {
                                        ComPtr<IDirect3DSwapChain9> original; D3DPRESENT_PARAMETERS source_pp{}, pp{};
                                        render_stage = 3;
                                        last_result = context->NativeDevice()->GetSwapChain(0, &original);
                                        if (SUCCEEDED(last_result)) { render_stage = 4; last_result = original->GetPresentParameters(&source_pp); }
                                        if (SUCCEEDED(last_result)) {
                                            source_present_flags = source_pp.Flags; source_auto_depth = source_pp.EnableAutoDepthStencil;
                                            // The additional color-only chain must not inherit primary
                                            // depth-stencil/discard/fullscreen flags from the game.
                                            pp.Windowed = TRUE; pp.hDeviceWindow = source_pp.hDeviceWindow; pp.BackBufferFormat = desc.Format;
                                            pp.BackBufferWidth = output_width; pp.BackBufferHeight = output_height; pp.BackBufferCount = 1;
                                            pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
                                            render_stage = 5;
                                            last_result = context->NativeDevice()->CreateAdditionalSwapChain(&pp, &output_chain);
                                        }
                                    }
                                    if (SUCCEEDED(last_result) && output_chain) {
                                        render_stage = 6;
                                        ComPtr<IDirect3DSurface9> target; last_result = output_chain->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &target);
                                        auto pass_settings = settings; pass_settings.enabled = 1; pass_settings.antialiasing = settings.enabled ? 1.0f : 0.0f;
                                        if (SUCCEEDED(last_result)) { render_stage = 7; last_result = context->Render(backbuffer.Get(), target.Get(), pass_settings); }
                                        use_output = last_result == S_OK;
#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
                                        if (use_output && validate_output) {
                                            output_validated = validate_output(context->NativeDevice(), target.Get());
                                            if (!output_validated) { last_result = E_FAIL; use_output = false; }
                                            // Reproduce engine teardown requested while Present is
                                            // still active. Release must happen after that call.
                                            else Stop();
                                        }
#endif
                                    }
                                }
                            } else last_result = context->Render(backbuffer.Get(), backbuffer.Get(), settings);
                        }
                    }
                    if (FAILED(last_result)) { ++errors; failure = 301; }
                }
            } catch (...) { ++errors; failure = 302; }
            // Never let D3D9 touch a resource still checked out after a device
            // or fence failure. A safe optional-pass failure retains Present.
            if (context && !context->SafeForD3D9()) { Live(); return D3DERR_DEVICELOST; }
            if (use_output) ++output_calls; else ++original_calls;
            if (presents == 1 || presents % 20 == 0 || failure) Live();
        }
    }
    // Exactly one presentation per frame, including fallback when the native
    // queue's optional slot is busy. Never present a stale output texture.
    // While the SDK worker owns the window, the runtime turns this into a flush.
    HRESULT presented=S_OK;{const StartScope time(StartPart::Present);presented=use_output?output_chain->Present(nullptr,nullptr,nullptr,nullptr,0):original_present(d,a,b,window,region);}
    if(!internal&&d==admitted&&GetCurrentThreadId()==owner&&context&&!stopped&&!use_output&&!a&&!b&&!window&&!region){Guard guard;Scope scope;presented=PresentRefused(presented);}
    if(SUCCEEDED(presented)&&SceneOwn(d)&&scene_extent_ready&&!failure)SceneAccess([&]{last_result=scene->BeginFrame();if(SUCCEEDED(last_result))last_result=NativeBegin();if(FAILED(last_result))failure=407;
        else if(reconstruction_reset_pending){reconstruction_reset_pending=false;reconstruction_device_ready=true;Live();}return last_result;});
    return presented;
}
HRESULT STDMETHODCALLTYPE HookReset(IDirect3DDevice9* d, D3DPRESENT_PARAMETERS* parameters) {
    InvalidateDrawState();
    RenderCall render_call;
    if (!internal && d == admitted) {
        Guard guard; Scope scope;
        if (GetCurrentThreadId() != owner) return D3DERR_INVALIDCALL;
        if(context)Features::Release(context->NativeDevice());
        reconstruction_device_ready=false;
        // The worker presentation is rebound with the new device generation.
        ReleasePresentation();
        // A Reset the game asked for and this host refuses is fatal for the game ("Could not reset Direct3D Device").
        // Every refusal therefore leaves its stage (failure 601..606) and result in the live report.
        const auto refuse=[&](DWORD stage,HRESULT hr){++errors;failure=stage;last_result=hr;Live();return D3DERR_DEVICELOST;};
        if (context) { const HRESULT drained = context->Drain(5000); if (FAILED(drained)) return refuse(601,drained); }
        ++reconstruction_device_generation;reconstruction_reset_pending=true;reconstruction_ready_frame=0;reconstruction_ui_tick=0;
        native_jitter_remaining=projection_jitter_remaining=0;
        automatic_hr=ReleaseAutomatic();if(FAILED(automatic_hr))return refuse(602,automatic_hr);
        if(motion_pose){motion_pose->Stop();motion_pose->InvalidateSource();}
        if(native_mailbox){mailbox_hr=native_mailbox->Shutdown();if(FAILED(mailbox_hr))return refuse(603,mailbox_hr);}mailbox_remaining=0;
        if(projection_jitter){const HRESULT jitter_stopped=projection_jitter->Stop();if(FAILED(jitter_stopped))return refuse(604,jitter_stopped);}
        if(native_temporal){const HRESULT scope_stopped=native_temporal->Scope().Stop();if(FAILED(scope_stopped))return refuse(605,scope_stopped);}
        temporal_inputs.Invalidate();
        if(scene){HRESULT released=scene->ReleaseForReset();if(FAILED(released))return refuse(606,released);boundary->Reset();}
        DropOutput();
        ++resets;
    }
    const HRESULT result=original_reset(d,parameters);if(SUCCEEDED(result)&&d==admitted)block_recording=false;
    if(SUCCEEDED(result)&&SceneOwn(d))SceneAccess([&]{if(projection_jitter)projection_jitter->Resume();scene->ResetSucceeded();boundary->Refresh(d);
        ComPtr<IDirect3DSurface9> buffer;D3DSURFACE_DESC desc{};auto extent=context->NativeDevice()->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&buffer);
        if(SUCCEEDED(extent))extent=buffer->GetDesc(&desc);
        On12Graphics::SceneExtent resized;scene_extent_ready=SUCCEEDED(extent)&&On12Graphics::ResizeSceneExtent(scene_extent_basis,desc.Width,desc.Height,resized);
        if(scene_extent_ready){extent=scene->ResizeAfterReset(resized.render_width,resized.render_height,resized.output_width,resized.output_height);scene_extent_ready=SUCCEEDED(extent);}
        if(SUCCEEDED(extent)){output_width=desc.Width;output_height=desc.Height;}
        if(scene_extent_ready){render_width=resized.render_width;render_height=resized.render_height;}else render_width=render_height=0;
        reconstruction_device_ready=false;automatic_resume_pending=automatic_continuous_desired&&scene_extent_ready;
        failure=0;last_result=scene_extent_ready?S_OK:DXGI_ERROR_UNSUPPORTED;return S_OK;});
    if(!internal&&d==admitted&&GetCurrentThreadId()==owner){Guard guard;if(FAILED(result)){++errors;failure=607;last_result=result;}Live();}
    return result;
}
bool Stop() {
    if (stopped || !context) return true;
    if (InsideRender() || GetCurrentThreadId() != owner || stopping) { stop_pending.store(true, std::memory_order_release); return true; }
    struct Stopping { Stopping() { stopping = true; } ~Stopping() { stopping = false; } } stopping_scope;
    ReleasePresentation();frame_limiter.Stop();
    if (FAILED(context->Drain(5000))) { failure = 501; Live(); return false; }
    retired_stats = context->Stats(); retired_valid = true;
    native_jitter_remaining=projection_jitter_remaining=0;
    automatic_continuous_desired=automatic_resume_pending=false;
    Features::Stop(context->NativeDevice());
    automatic_hr=ReleaseAutomatic();if(FAILED(automatic_hr)){failure=509;Live();return false;}
    if(motion_pose)motion_pose->Stop();
    if(native_mailbox){mailbox_hr=native_mailbox->Shutdown();if(FAILED(mailbox_hr)){failure=508;Live();return false;}}mailbox_remaining=0;
    if(motion_bindings){if(FAILED(motion_bindings->Shutdown())){failure=507;Live();return false;}motion_binding_ready=false;}
    if(projection_jitter&&FAILED(projection_jitter->Stop())){failure=506;Live();return false;}
    if(native_temporal&&FAILED(native_temporal->Shutdown())){failure=505;Live();return false;}
    if(scene&&FAILED(scene->Shutdown())){failure=504;Live();return false;}
    temporal_inputs.Invalidate();if(boundary)boundary->Reset();
    DropOutput();
    if (context && FAILED(context->Shutdown(5000))) { failure = 502; Live(); return false; }
    temporal_shaders_ready=false;
    if (output_width&&!scene_mode && FAILED(output_window.Shutdown())) { failure = 503; Live(); return false; }
    stopped = true; stop_pending.store(false, std::memory_order_release); Live(); return true;
}
RenderCall::~RenderCall() {
    if (--render_calls == 0 && stop_pending.load(std::memory_order_acquire) && GetCurrentThreadId() == owner) {
        Guard guard; Stop(); // Preserve the just-returned original API's state.
    }
}
void __cdecl HookDeinitD3D() { { Guard guard; if (!Stop()) return; } original_deinit_d3d(); }
bool __cdecl HookDeinitScreen(void* config) { { Guard guard; if (!Stop()) return false; } return original_deinit_screen(config); }
}
