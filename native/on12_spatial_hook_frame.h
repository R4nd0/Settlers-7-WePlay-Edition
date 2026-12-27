// Part of on12_spatial_hook.cpp: one tracked frame across motion, reactive mask,
// jitter and capture: start, depth draws, end, release. Owns no state; it is the
// one place that writes the state of several of these modules.
#pragma once

namespace {
HRESULT ReleaseAutomatic(){
    if(reactive_probe)reactive_probe->Stop();
    if(automatic_motion){const auto hr=automatic_motion->Shutdown();if(FAILED(hr))return hr;}
    if(motion_pose)motion_pose->Track(false);automatic_continuous=false;scene_sequence_capture=false;scene_burst.Cancel();
    automatic_depth.Reset();temporal_static_surface.Reset();temporal_static_texture.Reset();temporal_requested=temporal_frame_active=false;
    temporal_camera_frame=temporal_previous_frame=0;temporal_camera_valid=false;
    if(reactive_surface){reactive_surface->Release();reactive_surface=nullptr;}if(reactive_texture){reactive_texture->Release();reactive_texture=nullptr;}
    ClearReactiveKeys();particle_before_surface.Reset();particle_after_surface.Reset();particle_before_texture.Reset();particle_after_texture.Reset();particle_diff_shader.Reset();particle_snapshot_frame=0;
    reactive_colour=nullptr;reactive_enabled=reactive_initialized=false;reactive_selection.Begin(0);reactive_depth_frame=0;reactive_sources.Load(nullptr,0);
    if(automatic_surface){automatic_surface->Release();automatic_surface=nullptr;}if(automatic_texture){automatic_texture->Release();automatic_texture=nullptr;}
    automatic_remaining=0;automatic_queued=false;return S_OK;
}
void AutomaticCommand()noexcept {
    struct Command {DWORD size=88,version=3,sequence=0,frames=0;std::array<unsigned char,32> hash{},reactive_hash{};DWORD flags=0,reserved=0;};
    static_assert(sizeof(Command)==88,"Joint history/jitter command ABI");
    try{Command command;MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-auto-motion.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
        if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||(size.QuadPart!=48&&size.QuadPart!=80&&size.QuadPart!=88)
            ||!ReadFile(file.value,&command,static_cast<DWORD>(size.QuadPart),&read,nullptr)||read!=size.QuadPart||command.size!=read
            ||!((command.size==48&&command.version==1)||(command.size==80&&command.version==2)||(command.size==88&&(command.version>=3&&command.version<=6)))
            ||command.reserved||!command.sequence)return;
        const bool sustained=command.version==5;
        if(sustained?(command.frames!=0||(command.flags!=0&&command.flags!=7)):(command.frames<2||command.frames>4||(command.version==6?command.flags!=11:command.version<4?command.flags>1:command.flags!=3)))return;
        const bool resume=automatic_resume_pending&&sustained&&command.flags==7&&command.sequence==automatic_sequence;
        if(command.sequence<=automatic_sequence&&!resume)return;automatic_resume_pending=false;
        automatic_sequence=command.sequence;automatic_hr=ReleaseAutomatic();if(FAILED(automatic_hr))return;
        automatic_continuous_desired=sustained&&command.flags==7;
        if(sustained&&!command.flags){projection_jitter_remaining=0;automatic_hr=projection_jitter?projection_jitter->Stop():S_OK;return;}
        if(command.flags&&(!projection_jitter||!projection_jitter->Ready()||native_jitter_remaining)){automatic_hr=E_UNEXPECTED;return;}
        if(command.flags&2){automatic_hr=PrepareGameTemporal();if(FAILED(automatic_hr))return;
            automatic_hr=context->NativeDevice()->CreateTexture(render_width,render_height,1,D3DUSAGE_RENDERTARGET,D3DFMT_R32F,D3DPOOL_DEFAULT,&temporal_static_texture,nullptr);
            if(SUCCEEDED(automatic_hr))automatic_hr=temporal_static_texture->GetSurfaceLevel(0,&temporal_static_surface);
            if(SUCCEEDED(automatic_hr))automatic_hr=context->NativeDevice()->ColorFill(temporal_static_surface.Get(),nullptr,0);
            if(FAILED(automatic_hr))return;temporal_requested=true;temporal_ready_frame=temporal_skipped=0;temporal_hr=S_OK;
            temporal_start_applied=context->Stats().temporal_applied;temporal_start_reused=context->Stats().temporal_reused;
            temporal_inputs.Invalidate();}
        const char* digits="0123456789abcdef";std::string expected;for(const auto c:command.hash){expected+=digits[c>>4];expected+=digits[c&15];}
        MotionAssetFile assets;assets.value=CreateFileW((directory+L"\\on12-motion-native-assets.private.bin").c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(assets.value==INVALID_HANDLE_VALUE||!GetFileInformationByHandle(assets.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(assets.value,&size)||size.QuadPart<52||size.QuadPart>16*1024*1024){automatic_hr=E_INVALIDARG;return;}
        std::vector<unsigned char> raw(static_cast<size_t>(size.QuadPart));std::string actual;
        if(!ReadFile(assets.value,raw.data(),static_cast<DWORD>(raw.size()),&read,nullptr)||read!=raw.size()||!Hash(raw.data(),static_cast<ULONG>(raw.size()),actual)||actual!=expected){automatic_hr=E_ACCESSDENIED;return;}
        On12Graphics::MotionShaderAssets assets_description;if(!assets_description.Load(raw.data(),raw.size())){automatic_hr=E_ACCESSDENIED;return;}
        if(command.version>=2){
            MotionAssetFile roles;roles.value=CreateFileW((directory+L"\\on12-reactive-sources.private.bin").c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
            if(roles.value==INVALID_HANDLE_VALUE||!GetFileInformationByHandle(roles.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)
                ||!GetFileSizeEx(roles.value,&size)||size.QuadPart<52||size.QuadPart>52+1024*68){automatic_hr=E_INVALIDARG;return;}
            std::vector<unsigned char> payload(static_cast<size_t>(size.QuadPart));std::string wanted;
            for(const auto c:command.reactive_hash){wanted+=digits[c>>4];wanted+=digits[c&15];}
            if(!ReadFile(roles.value,payload.data(),static_cast<DWORD>(payload.size()),&read,nullptr)||read!=payload.size()
                ||!Hash(payload.data(),static_cast<ULONG>(payload.size()),actual)||actual!=wanted||!reactive_sources.Load(payload.data(),payload.size())
                ||!reactive_sources.Has(On12Graphics::ReactiveSources::Water)||!reactive_sources.Has(On12Graphics::ReactiveSources::MainColourAnchor)){automatic_hr=E_ACCESSDENIED;return;}
            if((assets_description.ColourSize()!=0)!=reactive_sources.Has(On12Graphics::ReactiveSources::ColourMotion)){automatic_hr=E_INVALIDARG;return;}
            ComPtr<IDirect3DTexture9> mask;ComPtr<IDirect3DSurface9> mask_surface;
            automatic_hr=context->NativeDevice()->CreateTexture(render_width,render_height,1,D3DUSAGE_RENDERTARGET,D3DFMT_R32F,D3DPOOL_DEFAULT,&mask,nullptr);
            if(SUCCEEDED(automatic_hr))automatic_hr=mask->GetSurfaceLevel(0,&mask_surface);if(FAILED(automatic_hr))return;
            reactive_texture=mask.Detach();reactive_surface=mask_surface.Detach();reactive_enabled=true;
        }
        ComPtr<IDirect3DTexture9> texture;ComPtr<IDirect3DSurface9> surface;
        automatic_hr=context->NativeDevice()->CreateTexture(render_width,render_height,1,D3DUSAGE_RENDERTARGET,D3DFMT_A32B32G32R32F,D3DPOOL_DEFAULT,&texture,nullptr);
        if(SUCCEEDED(automatic_hr))automatic_hr=texture->GetSurfaceLevel(0,&surface);if(FAILED(automatic_hr))return;
        if(!automatic_motion)automatic_motion=new On12Graphics::NativeMotionClient;
        automatic_hr=automatic_motion->Initialize(context->NativeDevice(),GetModuleHandleW(L"d3d9on12.dll"),raw.data(),raw.size(),surface.Get());
        if(FAILED(automatic_hr))return;automatic_texture=texture.Detach();automatic_surface=surface.Detach();
        if(assets_description.ColourSize()&&!automatic_motion->SupportsColour()){automatic_hr=E_NOINTERFACE;return;}
        On12Graphics::MotionPoseCommand capture;capture.version=2;capture.sequence=command.sequence;capture.frames=command.frames;
        if(sustained&&motion_pose)motion_pose->Stop();
        if(!motion_pose||(sustained?!motion_pose->Track(true):!motion_pose->Arm(capture))){automatic_hr=E_INVALIDARG;return;}
        motion_lifetimes.clear();motion_lifetimes.reserve(command.frames*128);
        if(!doodad_lifetimes){doodad_lifetimes=new On12Graphics::DoodadLifetimes;doodad_lifetimes->Install();}
        automatic_remaining=command.frames;automatic_continuous=sustained;++automatic_epoch;
        if(command.flags&1)projection_jitter_remaining=command.frames;
        if(!reactive_probe)reactive_probe=new On12Graphics::ReactiveProbe;
        if(!sustained&&!reactive_probe->Arm(command.sequence,command.frames)){automatic_hr=E_INVALIDARG;automatic_remaining=0;return;}
        automatic_submitted=automatic_confidence_pixels=automatic_moving_pixels=automatic_bad_pixels=0;automatic_world_upload=0;automatic_stats={};automatic_history={};
        automatic_skinned_draws=automatic_object_tags=automatic_finished_frames=automatic_wind_draws=automatic_dissolving_draws=0;
        automatic_motion_capture_frame=0;
        scene_sequence_capture=command.version==6;scene_captured_frames=0;scene_capture_hr=S_FALSE;
        automatic_delivery={};
        automatic_submission_hr=S_OK;
        automatic_ordered_frames=automatic_unpublished_frames=automatic_pixel_readbacks=0;
        automatic_projection_stats={};
        reactive_submitted=reactive_pixels=reactive_bad_pixels=reactive_ready_frame=0;reactive_hr=reactive_enabled?S_OK:S_FALSE;
        colour_motion_submitted=0;colour_motion_hr=assets_description.ColourSize()?S_OK:S_FALSE;
    }catch(...){automatic_hr=E_OUTOFMEMORY;automatic_remaining=0;automatic_continuous=false;}
}
void MotionPoseCommand() noexcept {
    if(!motion_pose||stopped||failure)return;
    MotionBindingCommand();
    NativeMailboxCommand();
    AutomaticCommand();
    try{On12Graphics::MotionPoseCommand command{};
        HANDLE file=CreateFileW((directory+L"\\on12-motion-pose.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD count=0;
        const bool valid=GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&GetFileSizeEx(file,&size)&&size.QuadPart==sizeof(command)
            &&ReadFile(file,&command,sizeof(command),&count,nullptr)&&count==sizeof(command);CloseHandle(file);
        if(valid&&command.sequence>motion_pose->Sequence()){
            // A newly published pose command may arrive after the first asset
            // check in this Present; re-read before arming the short capture.
            MotionBindingCommand();NativeMailboxCommand();AutomaticCommand();if(!motion_pose->Arm(command))return;
            motion_lifetimes.clear();motion_lifetimes.reserve(command.frames*128);
            if(command.version==2&&!doodad_lifetimes){doodad_lifetimes=new On12Graphics::DoodadLifetimes;doodad_lifetimes->Install();}
        }
    }catch(...){motion_pose->Stop();}
}
void AutomaticEnd()noexcept {
    if(!automatic_motion||!automatic_queued||!automatic_surface)return;automatic_queued=false;
    try {
        const bool burst=scene_burst.remaining&&scene_burst.Begin(presents+1,reconstruction_device_generation,context->ReconstructionStats().submitted);
        if(automatic_continuous_desired&&!burst){automatic_hr=automatic_motion->FinishOrdered(presents+1,automatic_epoch,automatic_history);
            if(FAILED(automatic_hr)){automatic_continuous=false;return;}
            if(automatic_hr!=S_OK){++automatic_unpublished_frames;reactive_ready_frame=0;return;}
            ++automatic_ordered_frames;++automatic_finished_frames;
            const auto delivery=automatic_motion->Delivery(automatic_delivery),stats=automatic_motion->Snapshot(automatic_stats);
            if(FAILED(delivery)||FAILED(stats)){automatic_hr=FAILED(delivery)?delivery:stats;automatic_continuous=false;return;}
            reactive_ready_frame=0;
            if(reactive_selection.Selected()&&automatic_history.frame_valid&&automatic_history.ready_frame==presents+1
                &&NativeFrameBalanced()
                &&automatic_delivery.queued==automatic_delivery.consumed)reactive_ready_frame=presents+1;
            return;}
        automatic_hr=automatic_motion->Finish(presents+1,automatic_epoch);
        if(SUCCEEDED(automatic_hr))automatic_hr=automatic_motion->WaitHistory(automatic_history);
        const auto delivered=automatic_motion->Delivery(automatic_delivery),native=automatic_motion->Snapshot(automatic_stats);
        if(SUCCEEDED(automatic_hr)&&FAILED(delivered))automatic_hr=delivered;
        if(SUCCEEDED(automatic_hr)&&FAILED(native))automatic_hr=native;
        if(FAILED(automatic_hr)){automatic_remaining=0;return;}
        ++automatic_finished_frames;
        ++automatic_pixel_readbacks;
        ComPtr<IDirect3DSurface9> copy;auto* raw=context->NativeDevice();
        HRESULT read=raw->CreateOffscreenPlainSurface(render_width,render_height,D3DFMT_A32B32G32R32F,D3DPOOL_SYSTEMMEM,&copy,nullptr);
        if(SUCCEEDED(read))read=raw->GetRenderTargetData(automatic_surface,copy.Get());
        automatic_confidence_pixels=automatic_moving_pixels=automatic_bad_pixels=0;
        std::vector<unsigned char> captured;if(automatic_remaining==1||scene_sequence_capture||burst)captured.resize(static_cast<size_t>(render_width)*render_height*16);
        if(SUCCEEDED(read)){D3DLOCKED_RECT lock{};read=copy->LockRect(&lock,nullptr,D3DLOCK_READONLY);
            if(SUCCEEDED(read)){for(UINT y=0;y<render_height;++y){
                if(!captured.empty())std::memcpy(captured.data()+static_cast<size_t>(y)*render_width*16,static_cast<const unsigned char*>(lock.pBits)+static_cast<size_t>(y)*lock.Pitch,render_width*16);
                for(UINT x=0;x<render_width;++x){std::array<float,4> value{};
                std::memcpy(value.data(),static_cast<const unsigned char*>(lock.pBits)+static_cast<size_t>(y)*lock.Pitch+x*16,16);
                if(!std::all_of(value.begin(),value.end(),[](float n){return std::isfinite(n);}))++automatic_bad_pixels;
                else if(value[3]>0){++automatic_confidence_pixels;if(std::fabs(value[0])>.0001f||std::fabs(value[1])>.0001f)++automatic_moving_pixels;}}}
                read=copy->UnlockRect();}}
        if(SUCCEEDED(read)&&!captured.empty()){
            struct Header{DWORD size=32,version=1,width=0,height=0;std::uint64_t frame=0;DWORD sequence=0,format=static_cast<DWORD>(D3DFMT_A32B32G32R32F);};static_assert(sizeof(Header)==32,"Automatic motion capture ABI");
            Header header;header.width=render_width;header.height=render_height;header.frame=presents+1;header.sequence=SceneCaptureSequence();
            const auto path=directory+L"\\on12-geometry-motion-"+std::to_wstring(header.sequence)+L"-"+std::to_wstring(header.frame)+L".private.bin";
            if(!Parents(path.c_str()))read=E_ACCESSDENIED;else{MotionAssetFile output;DWORD bytes=0;
                output.value=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
                if(output.value==INVALID_HANDLE_VALUE||!WriteFile(output.value,&header,sizeof(header),&bytes,nullptr)||bytes!=sizeof(header)
                    ||!WriteFile(output.value,captured.data(),static_cast<DWORD>(captured.size()),&bytes,nullptr)||bytes!=captured.size())read=E_FAIL;
                else automatic_motion_capture_frame=header.frame;}
        }
        if(FAILED(read))automatic_hr=read;
        const auto stats=automatic_motion->Snapshot(automatic_stats),history=automatic_motion->History(automatic_history);
        if(FAILED(stats))automatic_hr=stats;if(FAILED(history))automatic_hr=history;
        ReactiveEnd();
    }catch(...){automatic_hr=E_OUTOFMEMORY;automatic_remaining=0;automatic_continuous=false;}
}
HRESULT NativeUi(){
    ReactiveProbeEnd();
    AutomaticEnd();
    MotionPoseEnd();
    if(pacing_camera_frame!=presents+1){pacing_camera_frame=presents+1;pacing_camera_valid=temporal_camera_valid&&temporal_camera_frame==presents+1;
        pacing_camera_motion=!pacing_camera_valid||!pacing_camera_seen?(std::numeric_limits<float>::infinity)():pacing_camera==temporal_camera?0.f
            :On12Graphics::Temporal::CameraPixelMotion(temporal_camera,pacing_camera,temporal_depth_scale,render_width,render_height);
        pacing_camera_still=pacing_camera_motion<JitterHoldMotionPixels;
        if(pacing_camera_valid){if(pacing_camera_seen&&pacing_camera!=temporal_camera)++pacing_camera_changes;pacing_camera=temporal_camera;pacing_camera_seen=true;}
        else ++pacing_camera_invalid_frames;}
    HRESULT hr=S_OK;
    if(projection_jitter){projection_jitter_hr=projection_jitter->Ui();if(FAILED(projection_jitter_hr))return projection_jitter_hr;}
    if(projection_jitter&&automatic_history.completed_frame==presents+1)automatic_projection_stats=projection_jitter->Stats();
    if(native_temporal&&native_temporal->Scope().Ready()){hr=native_temporal->Scope().Ui();native_jitter_hr=hr;}
    if(!native_frame_ended){native_frame_ended=true;if(native_jitter_remaining)--native_jitter_remaining;if(projection_jitter_remaining)--projection_jitter_remaining;if(mailbox_remaining)--mailbox_remaining;if(automatic_remaining)--automatic_remaining;}
    return hr;
}
HRESULT NativeBegin(){
    native_frame_ended=false;
    mailbox_frame_markers=0;
    automatic_queued=false;
    frame_submitted_start=automatic_submitted+reactive_submitted;frame_applied_start=automatic_stats.applied;frame_restored_start=automatic_stats.restored;
    frame_rejected_start=automatic_stats.rejected;frame_failures_start=automatic_stats.failures;frame_dropped_start=automatic_delivery.dropped;
    temporal_frame_active=temporal_requested&&AutomaticActive();temporal_camera_frame=0;temporal_camera_valid=false;
    if(reactive_enabled&&AutomaticActive()){reactive_selection_last_reason=reactive_selection.Reason();reactive_selection_last_anchors=reactive_selection.Anchors();
        reactive_selection_last_mismatch=reactive_selection.AnchorCameraMismatch();reactive_selection_last_selected=reactive_selection.Selected()?1:0;reactive_selection_last_missed=reactive_selection.EarlyMissed();reactive_selection.Begin(presents+1);reactive_depth_frame=0;reactive_ready_frame=0;
        if(reactive_surface){reactive_hr=context->NativeDevice()->ColorFill(reactive_surface,nullptr,0);if(FAILED(reactive_hr))reactive_selection.Invalidate();}}
    if(reactive_probe)reactive_probe->Begin(presents+1);
    if(motion_pose)motion_pose->Begin(presents+1);
    if(projection_jitter){const auto phases=context&&context->ReconstructionReady()?On12Graphics::Temporal::UpscaleJitterPhases(render_width,render_height,output_width,output_height):8u;
        const bool jitter_allowed=rejected_scene.Jitter(presents);if(!jitter_allowed)++jitter_suspended_frames;
        const bool hold=pacing_camera_still&&jitter_sequence&&projection_jitter_remaining==0&&!StillViewCycles();pacing_camera_still=false;
        if(hold)++jitter_held_frames;else ++jitter_sequence;
        projection_jitter_hr=projection_jitter->Begin(presents+1,render_width,render_height,(automatic_continuous&&jitter_allowed)||projection_jitter_remaining!=0,phases,jitter_sequence);if(FAILED(projection_jitter_hr))return projection_jitter_hr;}
    if(!native_temporal||!native_temporal->Scope().Ready())return S_OK;
    native_jitter_hr=native_temporal->Scope().Begin(presents+1,render_width,render_height,native_jitter_remaining!=0);return native_jitter_hr;
}
HRESULT NativeSuspend(){
    if(projection_jitter){const auto hr=projection_jitter->Suspend();if(FAILED(hr))return hr;}
    return native_temporal&&native_temporal->Scope().Ready()?native_temporal->Scope().Suspend():S_OK;
}
HRESULT NativeResume(){
    if(motion_pose)motion_pose->InvalidateSource();
    if(projection_jitter){const auto hr=projection_jitter->Resume();if(FAILED(hr))return hr;}
    if(!native_temporal||!native_temporal->Scope().Ready())return S_OK;
    auto hr=native_temporal->Scope().Geometry(!scene->Ui()&&boundary->Geometry());if(SUCCEEDED(hr))hr=native_temporal->Scope().Resume();return hr;
}
bool GameTemporalInput(On12Graphics::TemporalSceneSettings& input){
    const auto frame=presents+1;
    if(!temporal_frame_active)return false;
    const auto reject=[&]{++temporal_skipped;temporal_hr=S_FALSE;return false;};
    // The composite closes every picture of the world and comes before the first interface draw.
    const bool scene_drawn=composite_draw_calls!=temporal_composites||temporal_camera_frame==frame;temporal_composites=composite_draw_calls;
    // Diagnostic: which input condition rejected the last temporal frame.
    temporal_reject_reason=(!automatic_depth||!temporal_static_surface||!reactive_surface||!automatic_surface?1u:0u)|(!temporal_camera_valid||temporal_camera_frame!=frame?2u:0u)
        |(FAILED(automatic_hr)||FAILED(reactive_hr)?4u:0u)|(automatic_history.ready_frame!=frame?8u:0u)|(!automatic_history.frame_valid?16u:0u)|(reactive_ready_frame!=frame?32u:0u)
        |(!NativeFrameBalanced()?64u:0u)|((!automatic_continuous_desired&&(automatic_bad_pixels||reactive_bad_pixels))||automatic_delivery.queued!=automatic_delivery.consumed?128u:0u)
        |(automatic_projection_stats.verified_frame!=frame||!(automatic_projection_stats.verified_banks&1)||automatic_projection_stats.readback_result!=S_OK?256u:0u)
        |(automatic_projection_stats.applied!=automatic_projection_stats.restored?512u:0u);
    if(temporal_reject_reason){for(size_t n=0;n<temporal_reject_counts.size();++n)if(temporal_reject_reason&(1u<<n))++temporal_reject_counts[n];rejected_scene.Rejected(scene_drawn);return reject();}
    rejected_scene.Accepted();
    const auto jitter=projection_jitter->Jitter();const bool consecutive=temporal_previous_frame+1==frame;
    if(!On12Graphics::Temporal::BuildCamera(temporal_camera,consecutive?temporal_previous_camera:temporal_camera,temporal_depth_scale,
        render_width,render_height,jitter[0],jitter[1],0,input.camera))return reject();
    input.normalized_depth=automatic_depth.Get();input.static_confidence=temporal_static_surface.Get();input.reactive=reactive_surface;input.geometry_motion=automatic_surface;
    input.geometry_motion_frame=frame;input.frame.sequence=frame;input.frame.projection_epoch=automatic_epoch;input.frame.width=render_width;input.frame.height=render_height;
    input.frame.jitter_phases=projection_jitter->Phases();input.frame.jitter_sequence=projection_jitter->JitterSequence();
    // Unknown geometry explicitly has zero confidence. No camera-static motion
    // is manufactured for it; temporal history is rejected at those pixels.
    input.frame.proofs=On12Graphics::Temporal::AllProofs;input.frame.enabled=true;input.frame.camera_cut=!consecutive;
    input.frame.jitter_x=jitter[0];input.frame.jitter_y=jitter[1];
    // The input is the game's displayed LDR composite, including its colour
    // correction LUT. Do not guess an additional sRGB transfer function.
    input.quality.color_srgb=0;return true;
}
// Remembers the pose for the next frame; true if the previous frame drew the same one.
bool PoseRepeated(std::uint64_t hash){
    if(skinned_pose_frame!=presents+1){if(skinned_pose_frame+1==presents+1)skinned_previous.swap(skinned_current);else skinned_previous.clear();skinned_current.clear();skinned_pose_frame=presents+1;}
    if(skinned_current.size()<65536)skinned_current.insert(hash);
    return skinned_previous.count(hash)!=0;
}
// One draw's constants, on the owner thread only. Not cleared per draw (4.4 KB): each path below
// reads just the registers it has loaded.
On12Graphics::ShaderPose draw_pose;
bool DepthDrawDissolves()noexcept;  // on12_spatial_hook_dissolve.h
// c12 to c17 as the game has set them, from the device once and then from here until something may have changed them.
bool CameraRows(float* rows)noexcept{
    if(!draw_cache_enabled||!camera_rows_known){if(FAILED(projection_jitter->GetConstants(12,camera_rows.data(),6)))return false;camera_rows_known=draw_cache_enabled;}
    std::memcpy(rows,camera_rows.data(),sizeof(camera_rows));return true;
}
void AutomaticBeforeDraw(IDirect3DDevice9* d)noexcept {
    if(!AutomaticActive()||!automatic_motion||!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui()||!boundary->Geometry())return;
    std::optional<Guard> guard;if(!draw_guarded)guard.emplace();Scope scope;
    try {IDirect3DSurface9* current_target=nullptr;D3DSURFACE_DESC desc{};
        if(!CachedTarget(current_target,desc)||desc.Format!=D3DFMT_R32F||desc.Width!=render_width||desc.Height!=render_height)return;
        const Bound<IDirect3DSurface9> target{current_target};
        auto& pose=draw_pose;std::uint64_t object=0;Bound<IDirect3DVertexShader9> shader;Bound<IDirect3DPixelShader9> unused_pixel;bool skinned=false;
        if(!projection_jitter){automatic_hr=E_FAIL;automatic_remaining=0;automatic_continuous=false;return;}
        // Object classification needs the application's CTAB metadata; the
        // physical runtime shader may retain only executable instructions.
        // An object that changes its version draws with a program that keeps a part of its pixels. The motion
        // assets do not know it: an own motion for the draw is refused, and one refused draw spoils the whole
        // frame (NativeFrameBalanced). The object moves with the camera while it dissolves, as static ones do.
        const bool dissolving=(camera_motion_mode&1)&&DepthDrawDissolves();if(dissolving)++automatic_dissolving_draws;
        bool wind=false;
        if(!dissolving&&motion_pose&&motion_pose->Enabled()&&doodad_lifetimes&&CachedShaders(d,shader,unused_pixel)){const auto kind=motion_pose->Classify(shader.Get());
            if(kind&1){++automatic_skinned_draws;skinned=true;}else if((kind&2)&&(camera_motion_mode&512)&&(!(camera_motion_mode&1024)||(kind&4))){++automatic_wind_draws;wind=true;}}
        // Static draws in camera-motion mode need only the camera (c12-c15) and
        // depth scale (c17); skip copying the full constant pose for them.
        bool machine=false,world_loaded=false;
        if(skinned&&(camera_motion_mode&4100)==4100&&draw_vertices>=machine_vertices){const UINT bones=motion_pose->BoneConstants();
            if(bones&&bones<=machine_bone_constants){On12Graphics::On12Ticks timer(machine_ticks);++machine_checked;
                if(FAILED(projection_jitter->GetConstants(68,pose.floats.data()+68*4,12+bones))){automatic_hr=E_FAIL;automatic_remaining=0;automatic_continuous=false;return;}
                world_loaded=true;machine=!PoseRepeated(PoseHash(pose.floats.data(),shader.Get(),bones));if(machine)++machine_moving;}}
        const bool full_pose=!(camera_motion_mode&1)||(!dissolving&&((skinned&&!(camera_motion_mode&4))||machine||wind||camera_motion_opened_frame!=presents+1));
        if(full_pose?(FAILED(projection_jitter->GetConstants(0,pose.floats.data(),256))||FAILED(d->GetVertexShaderConstantI(0,pose.integers.data(),16))||FAILED(d->GetVertexShaderConstantB(0,pose.booleans.data(),16)))
            :!CameraRows(pose.floats.data()+48)){automatic_hr=E_FAIL;automatic_remaining=0;automatic_continuous=false;return;}
        // Without the world matrix (c68) no object can match; Resolve costs several system calls.
        if(skinned&&motion_pose->WorldUploadSerial()!=automatic_world_upload){automatic_world_upload=motion_pose->WorldUploadSerial();if(full_pose||world_loaded)object=doodad_lifetimes->Resolve(motion_pose->WorldSource(),pose.floats.data()+68*4);}
        if(object)++automatic_object_tags;
        const auto jitter=projection_jitter->Enabled()?projection_jitter->Jitter():std::array<float,2>{0,0};
        if(automatic_continuous&&automatic_depth&&automatic_depth.Get()!=target.Get()&&temporal_camera_frame==0){++automatic_epoch;temporal_previous_frame=0;}
        bool per_draw=full_pose;
        if(per_draw&&skinned&&(camera_motion_mode&32)&&(camera_motion_mode&1)&&camera_motion_opened_frame==presents+1){
            if(PoseRepeated(PoseHash(pose.floats.data(),shader.Get()))){per_draw=false;++skinned_static_skipped;}}
        if(per_draw){automatic_hr=automatic_motion->Current(presents+1,automatic_epoch,object,pose,boundary->ProjectionRegister(),jitter[0],jitter[1],1,(camera_motion_mode&1)!=0);
            if(SUCCEEDED(automatic_hr))camera_motion_opened_frame=presents+1;}
        else{++camera_motion_skipped;automatic_hr=S_OK;}
        if(FAILED(automatic_hr))automatic_submission_hr=automatic_hr;
        if(SUCCEEDED(automatic_hr)){if(per_draw){automatic_queued=true;++automatic_submitted;}
            if(temporal_frame_active&&boundary->ProjectionRegister()==12){On12Graphics::Temporal::CameraMatrix camera;std::memcpy(camera.data(),pose.floats.data()+48,sizeof(camera));
                const float scale=pose.floats[17*4+3];
                if(!temporal_camera_frame){temporal_camera_frame=presents+1;temporal_camera=camera;temporal_depth_scale=scale;automatic_depth=target.Get();
                    On12Graphics::Temporal::CameraParameters checked;temporal_camera_valid=On12Graphics::Temporal::BuildCamera(camera,camera,scale,render_width,render_height,jitter[0],jitter[1],0,checked);}
                else if(automatic_depth.Get()!=target.Get()||std::memcmp(temporal_camera.data(),camera.data(),sizeof(camera))||temporal_depth_scale!=scale)temporal_camera_valid=false;}
            if(reactive_enabled&&boundary->ProjectionRegister()==12){On12Graphics::ReactiveSelection::Camera camera;
                std::memcpy(camera.data(),pose.floats.data()+12*4,sizeof(camera));
                // The same camera again changes nothing in the selection.
                if(reactive_depth_frame!=presents+1||std::memcmp(reactive_depth_camera.data(),camera.data(),sizeof(camera))){
                    reactive_depth_frame=reactive_selection.Depth(camera)?presents+1:0;reactive_depth_camera=camera;}}
        }else {automatic_remaining=0;automatic_continuous=false;}
    }catch(...){automatic_hr=E_OUTOFMEMORY;automatic_remaining=0;automatic_continuous=false;}
}
}
