// Part of on12_spatial_hook.cpp: live report. Reads every module, owns nothing.
#pragma once

namespace {
std::string LimiterReport(){
    const auto l=frame_limiter.Report();std::ostringstream t;static constexpr const char* names[]={"inputs","camera","submission","history_missing","history_invalid","reactive_missing","unbalanced","bad_pixels","projection","projection_restore"};
    static_assert(std::size(names)==std::tuple_size_v<decltype(temporal_reject_counts)>);
    t<<",\"limiter_enabled\":"<<(frame_limiter.Enabled()?"true":"false")<<",\"limiter_cap\":"<<l.cap<<",\"limiter_refreshes\":"<<l.refreshes<<",\"limiter_generate\":"<<(frame_limiter.Current().generate?"true":"false")
        <<",\"limiter_refresh_hz\":"<<l.refresh<<",\"limiter_locked\":"<<(l.locked?"true":"false")<<",\"limiter_clock_error_us\":"<<l.clock_error_us<<",\"limiter_wait_ms\":"<<l.wait_ms
        <<",\"limiter_frames\":"<<l.frames<<",\"limiter_late\":"<<l.late<<",\"limiter_phase\":"<<l.phase<<",\"limiter_uneven\":"<<l.uneven<<",\"limiter_phase_moves\":"<<l.phase_moves<<",\"limiter_restarts\":"<<l.restarts<<",\"limiter_fps\":"<<l.fps<<",\"limiter_held\":"<<(l.held?"true":"false")<<",\"limiter_holds\":"<<l.holds<<",\"temporal_rejects\":{";
    for(size_t n=0;n<std::size(names);++n)t<<(n?",":"")<<'"'<<names[n]<<"\":"<<temporal_reject_counts[n];t<<'}';
    const auto a=LoadingAids();t<<",\"loading_supported\":"<<(a.size?"true":"false")<<",\"loading_flags\":"<<a.flags<<",\"loading_heaps\":"<<a.heaps<<",\"loading_clean\":"<<a.clean<<",\"loading_placed\":"<<a.placed<<",\"loading_live\":"<<a.live
        <<",\"loading_missed\":"<<a.missed<<",\"loading_buffer_failures\":"<<a.buffer_failures<<",\"loading_fresh_locks\":"<<a.fresh_locks<<",\"loading_known\":"<<a.loaded<<",\"loading_ready\":"<<a.ready<<",\"loading_served\":"<<a.served<<",\"loading_waited\":"<<a.waited
        <<",\"loading_new\":"<<a.fresh<<",\"loading_failed\":"<<a.failed<<",\"loading_dropped\":"<<a.dropped<<",\"loading_saved\":"<<a.saved<<",\"loading_ahead_ms\":"<<a.ahead_us/1000<<",\"loading_own_ms\":"<<a.own_us/1000<<",\"loading_waited_ms\":"<<a.waited_us/1000<<",\"draw_flags\":"<<DrawAids();
    return t.str();}
void Live() noexcept {
    try {
    if (report_path.empty()) return;
    const auto stats = Stats();
    const auto reconstruction=context?context->ReconstructionStats():On12Graphics::Reconstruction::SessionStats{};
    const auto binding_stats=motion_bindings?motion_bindings->Stats():On12Graphics::MotionBindingStats{};
    const auto missing=motion_bindings?motion_bindings->LastMissingPair():On12Graphics::MotionShaderPairKey{};
    if(native_mailbox&&native_mailbox->Ready())native_mailbox->Snapshot();
    const auto mailbox=native_mailbox?native_mailbox->Last():On12NativeMailbox::Query{};
    if(native_mailbox&&native_mailbox->Ready()&&mailbox.last_sequence){
        using Query=DWORD(WINAPI*)(void*);const auto runtime=GetModuleHandleW(L"d3d9on12.dll");
        const auto query=reinterpret_cast<Query>(GetProcAddress(runtime,"WePlayOn12MailboxGeometry"));
        On12NativeMailbox::GeometryQuery value;value.device12=mailbox.device12;value.resource12=mailbox.resource12;value.cookie=mailbox.cookie;value.sequence=mailbox.last_sequence;
        if(query&&WaterOn12Identity::Belongs(reinterpret_cast<void*>(query),runtime)&&query(&value)==1){mailbox_geometry=value;mailbox_geometry_observed=true;}
    }
    std::ostringstream text;
    text << "{\"format\":\"s7-on12-spatial-live-v1\",\"failure\":" << failure << ",\"wrapper_teardown\":" << (wrapper_teardown?1:0)
        << ",\"initialized\":" << (context ? "true" : "false") << ",\"stopped\":" << (stopped ? "true" : "false") << ",\"enabled\":" << settings.enabled
        << ",\"sequence\":" << sequence << ",\"width\":" << width << ",\"height\":" << height
        << ",\"presents\":" << presents << ",\"original_present_calls\":" << original_calls
        << ",\"output_present_calls\":" << output_calls << ",\"output_width\":" << output_width << ",\"output_height\":" << output_height
        << ",\"resets\":" << resets << ",\"errors\":" << errors << ",\"last_hr\":" << static_cast<long>(last_result)
        << ",\"render_stage\":" << render_stage << ",\"source_present_flags\":" << source_present_flags << ",\"source_auto_depth\":" << (source_auto_depth ? "true" : "false")
        << ",\"scene_only\":" << (scene_mode ? "true" : "false") << ",\"scene_width\":" << render_width << ",\"scene_height\":" << render_height
        << ",\"ui_draw_calls\":" << ui_draw_calls << ",\"composite_draw_calls\":" << composite_draw_calls
        << ",\"native_ui_width\":" << (scene&&scene_extent_ready?scene->Stats().ui_width:0) << ",\"native_ui_height\":" << (scene&&scene_extent_ready?scene->Stats().ui_height:0)
        << ",\"scene_extent_ready\":" << (scene_extent_ready?"true":"false")
        << ",\"scene_resources\":" << (scene?scene->Stats().resources:0) << ",\"scene_failure\":" << static_cast<long>(scene?scene->Stats().failure:S_OK)
        << ",\"native_retained_resources\":" << (scene?scene->Stats().retained_native_resources:0)
        << ",\"reconstruction_sequence\":" << reconstruction_sequence << ",\"reconstruction_hr\":" << static_cast<long>(reconstruction_hr)
        << ",\"reconstruction_config_complete\":" << (reconstruction_config_complete?"true":"false")
        << ",\"reconstruction_reconnect_supported\":true,\"reconstruction_device_generation\":" << reconstruction_device_generation
        << ",\"reconstruction_command_generation\":" << reconstruction_command_generation << ",\"reconstruction_accepted_sequence\":" << reconstruction_accepted_sequence
        << ",\"reconstruction_device_ready\":" << (reconstruction_device_ready?"true":"false")
        << ",\"reconstruction_fallback_antialiasing\":" << reconstruction_fallback_antialiasing
        << ",\"reconstruction_pipes_consumed\":" << (reconstruction_pipes_consumed?"true":"false") << ",\"reconstruction_desired\":" << (reconstruction_desired?"true":"false")
        << ",\"reconstruction_ready\":" << (context&&context->ReconstructionReady()?"true":"false")
        << ",\"reconstruction_provider\":\"" << reconstruction.provider.data() << "\",\"reconstruction_submitted\":" << reconstruction.submitted
        << ",\"reconstruction_applied\":" << stats.reconstruction_applied << ",\"reconstruction_fallbacks\":" << stats.reconstruction_fallbacks
        << ",\"reconstruction_failed\":" << reconstruction.failed << ",\"reconstruction_last_hr\":" << static_cast<long>(reconstruction.result)
        << ",\"reconstruction_ready_frame\":" << reconstruction_ready_frame
        << ",\"native_jitter_hr\":" << static_cast<long>(native_jitter_hr) << ",\"native_jitter_remaining\":" << native_jitter_remaining
        << ",\"native_jitter_status\":" << (native_temporal?native_temporal->Scope().LastStatus():0)
        << ",\"projection_jitter_hr\":" << static_cast<long>(projection_jitter_hr) << ",\"projection_jitter_remaining\":" << projection_jitter_remaining
        << ",\"projection_jitter_phases\":" << (projection_jitter?projection_jitter->Phases():0)
        << ",\"motion_pose_ready\":" << (motion_pose?"true":"false") << ",\"motion_pose_sequence\":" << (motion_pose?motion_pose->Sequence():0)
        << ",\"motion_pose_command_version\":" << (motion_pose?2:0)
        << ",\"motion_binding_supported\":" << (motion_pose?"true":"false") << ",\"motion_binding_ready\":" << (motion_binding_ready?"true":"false")
        << ",\"motion_binding_sequence\":" << motion_binding_sequence << ",\"motion_binding_hr\":" << static_cast<long>(motion_binding_hr)
        << ",\"motion_binding_assets_sha256\":\"" << motion_assets_sha << "\",\"motion_binding_pairs\":" << binding_stats.created_pairs
        << ",\"motion_binding_lookups\":" << binding_stats.lookups << ",\"motion_binding_misses\":" << binding_stats.misses
        << ",\"motion_binding_missing_vertex\":\"" << missing.vertex << "\",\"motion_binding_missing_pixel\":\"" << missing.pixel << "\""
        << ",\"native_mailbox_supported\":" << (GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12MailboxRegister")?"true":"false")
        << ",\"native_mailbox_hr\":" << static_cast<long>(mailbox_hr) << ",\"native_mailbox_remaining\":" << mailbox_remaining
        << ",\"native_mailbox_queued\":" << mailbox.queued << ",\"native_mailbox_received\":" << mailbox.received << ",\"native_mailbox_consumed\":" << mailbox.consumed
        << ",\"native_mailbox_dropped\":" << mailbox.dropped << ",\"native_mailbox_last_frame\":" << mailbox.last_frame << ",\"native_mailbox_last_tag\":" << mailbox.last_object
        << ",\"native_mailbox_producer\":" << mailbox.producer << ",\"native_mailbox_consumer\":" << mailbox.consumer << ",\"native_mailbox_rendering\":" << mailbox.rendering_enabled
        << ",\"native_mailbox_receiver\":" << mailbox.receiver
        << ",\"automatic_supported\":" << (GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12MotionAutomatic")?"true":"false")
        << ",\"colour_motion_supported\":" << (GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12MotionColour")?"true":"false")
        << ",\"colour_motion_enabled\":" << (colour_motion_enabled?"true":"false") << ",\"colour_motion_sequence\":" << colour_motion_sequence
        << ",\"colour_motion_submitted\":" << colour_motion_submitted << ",\"colour_motion_hr\":" << static_cast<long>(colour_motion_hr)
        << ",\"scene_light_frames\":" << scene_light_frames << ",\"scene_light_rejects\":" << scene_light_rejects << ",\"scene_light_result\":" << scene_light_result
        << ",\"scene_light_fields\":" << reconstruction.light_fields << ",\"scene_light_sent\":" << reconstruction.lit;
    const auto light=[&](const char* name,const std::array<float,4>& v){text << ",\"" << name << "\":[" << v[0] << ',' << v[1] << ',' << v[2] << ',' << v[3] << ']';};
    if(scene_light.fields){light("sun_direction",scene_light.sun_direction);light("sun_diffuse",scene_light.sun_diffuse);light("sun_specular",scene_light.sun_specular);light("sky",scene_light.sky);
        light("fog",scene_light.fog);light("fog_colour",scene_light.fog_colour);light("shadow_factor",scene_light.shadow_factor);for(unsigned n=0;n<6;++n)light(("ambient_"+std::to_string(n)).c_str(),scene_light.ambient[n]);}
    text << ",\"rest_hold_enabled\":" << (rest_hold_mode!=0) << ",\"rest_hold_mode\":" << rest_hold_mode << ",\"rest_cycles\":" << StillViewCycles() << ",\"rest_hold_sequence\":" << rest_hold_sequence << ",\"rest_held_frames\":" << (context?context->ReconstructionStats().rest_held:0);
    Features::Report(text);
    text << ",\"static_blend_enabled\":" << (static_blend_enabled?"true":"false") << ",\"static_blend_sequence\":" << static_blend_sequence
        << ",\"static_blend_skipped\":" << static_blend_skipped
        << ",\"reactive_grade\":" << reactive_grade << ",\"reactive_grade_sequence\":" << reactive_grade_sequence
        << ",\"invalid_line\":" << On12Graphics::on12_invalid_line << ",\"temporal_reject_reason\":" << temporal_reject_reason << ",\"reactive_selection_reason\":" << reactive_selection_last_reason << ",\"reactive_selection_anchors\":" << reactive_selection_last_anchors << ",\"reactive_selection_anchor_mismatch\":" << reactive_selection_last_mismatch << ",\"reactive_selection_selected\":" << reactive_selection_last_selected << ",\"reactive_selection_early_missed\":" << reactive_selection_last_missed << ",\"temporal_reject_run\":" << rejected_scene.Run()   << ",\"draw_cache_hits\":" << draw_cache_hits << ",\"draw_cache_misses\":" << draw_cache_misses << ",\"constant_sets\":" << constant_sets << ",\"constant_translations\":" << (projection_jitter?projection_jitter->Stats().translated_sets:0) << ",\"program_binds\":" << program_binds << ",\"program_objects\":" << (boundary?boundary->Programs():0) << ",\"scene_render_ticks\":" << On12Graphics::on12_render_ticks << ",\"reconstruction_submit_ticks\":" << On12Graphics::on12_submit_ticks << ",\"particle_diff_ticks\":" << particle_diff_ticks << ",\"scene_unwrap_ticks\":" << On12Graphics::on12_unwrap_ticks << ",\"scene_return_ticks\":" << On12Graphics::on12_return_ticks << ",\"skinned_static_skipped\":" << skinned_static_skipped << ",\"particle_diff_frames\":" << particle_diff_frames << ",\"particle_diff_draws\":" << particle_diff_draws << ",\"particle_snapshot_discards\":" << particle_snapshot_discards << ",\"particle_diff_hr\":" << particle_diff_hr << ",\"reactive_exclude_sequence\":" << reactive_exclude_sequence << ",\"reactive_excluded_draws\":" << reactive_excluded_draws << ",\"jitter_suspended_frames\":" << jitter_suspended_frames << ",\"jitter_held_frames\":" << jitter_held_frames << ",\"jitter_sequence\":" << jitter_sequence << ",\"camera_motion_pixels\":" << (std::isfinite(pacing_camera_motion)?pacing_camera_motion:-1.f)
        << ",\"water_status\":" << RuntimeQuery(0) << ",\"water_gate\":" << RuntimeQuery(8) << ",\"water_zero_programs\":" << RuntimeQuery(9)
        << ",\"pso_cache\":" << RuntimeQuery(11) << ",\"pso_created\":" << RuntimeQuery(12) << ",\"pso_trimmed\":" << RuntimeQuery(13) << ",\"pso_limit_size\":" << RuntimeQuery(14) << ",\"pso_limit_age\":" << RuntimeQuery(15) << ",\"command_list_id\":" << RuntimeQuery(16) << ",\"pso_vs\":" << RuntimeQuery(17) << ",\"pso_ps\":" << RuntimeQuery(18) << ",\"pso_bias\":" << RuntimeQuery(19) << ",\"pso_state\":" << RuntimeQuery(20) << ",\"reactive_key_cache\":" << reactive_key_cache.size() << ",\"reactive_key_inserts\":" << reactive_key_inserts << ",\"reactive_key_clears\":" << reactive_key_clears << ",\"pose_shader_cache\":" << (motion_pose?motion_pose->CachedShaders():0u) << ",\"own_present\":" << (own_present.Active()?"true":"false") << ",\"own_present_refused\":" << (runtime_refused?"true":"false") << ",\"own_presents\":" << own_present.Report().presents << ",\"own_present_failures\":" << own_present.Report().failures << ",\"own_present_hr\":" << static_cast<long>(own_present.Report().result) << ",\"fg_mode\":" << presentation.Generation() << ",\"fg_state\":" << static_cast<int>(presentation.Current()) << ",\"fg_sequence\":" << fg_sequence << ",\"fg_queue\":" << fg_queue << ",\"fg_swap_latency\":" << fg_swap_latency << ",\"fg_ready\":" << (context&&context->FramePresentReady()?"true":"false") << ",\"fg_hr\":" << static_cast<long>(presentation.Report().result) << ",\"fg_presents\":" << presentation.Report().presents << ",\"fg_hudless_presents\":" << presentation.Report().hudless_presents << ",\"fg_timeouts\":" << presentation.Report().timeouts << ",\"fg_failures\":" << presentation.Report().failures << ",\"fg_binds\":" << presentation.Report().binds << ",\"fg_releases\":" << presentation.Report().releases << ",\"fg_reason\":" << presentation.Report().reason << ",\"fg_runtime_suppressed\":" << PresentationQuery().suppressed << ",\"fg_runtime_releases\":" << PresentationQuery().releases << ",\"fg_provider\":\"" << presentation.Provider().data() << "\""
        << ",\"fg_off_frames\":" << fg_off_frames << ",\"fg_resets\":" << fg_resets << LimiterReport()
        << ",\"camera_motion_enabled\":" << (camera_motion_enabled?"true":"false") << ",\"camera_motion_mode\":" << camera_motion_mode << ",\"camera_motion_sequence\":" << camera_motion_sequence << ",\"camera_motion_skipped\":" << camera_motion_skipped << ",\"machine_checked\":" << machine_checked << ",\"machine_moving\":" << machine_moving << ",\"machine_ticks\":" << machine_ticks
        << ",\"taa_supported\":" << (context&&GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12MotionReactive")?"true":"false")
        << ",\"reactive_supported\":" << (GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12MotionReactive")?"true":"false")
        << ",\"reactive_enabled\":" << (reactive_enabled?"true":"false") << ",\"reactive_hr\":" << static_cast<long>(reactive_hr)
        << ",\"reactive_submitted\":" << reactive_submitted << ",\"reactive_pixels\":" << reactive_pixels << ",\"reactive_bad_pixels\":" << reactive_bad_pixels
        << ",\"reactive_ready_frame\":" << reactive_ready_frame << ",\"reactive_qualified\":false"
        << ",\"automatic_sequence\":" << automatic_sequence << ",\"automatic_remaining\":" << automatic_remaining << ",\"automatic_hr\":" << static_cast<long>(automatic_hr)
        << ",\"automatic_continuous\":" << (automatic_continuous?"true":"false") << ",\"automatic_epoch\":" << automatic_epoch
        << ",\"automatic_ordered_frames\":" << automatic_ordered_frames << ",\"automatic_unpublished_frames\":" << automatic_unpublished_frames
        << ",\"automatic_pixel_readbacks\":" << automatic_pixel_readbacks
        << ",\"diagnostic_pixels_observed\":" << (automatic_pixel_readbacks?"true":"false")
        << ",\"continuous_taa_supported\":" << (context&&GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12MotionReactive")?"true":"false")
        << ",\"automatic_submitted\":" << automatic_submitted << ",\"automatic_applied\":" << automatic_stats.applied << ",\"automatic_restored\":" << automatic_stats.restored
        << ",\"automatic_skinned_draws\":" << automatic_skinned_draws << ",\"automatic_wind_draws\":" << automatic_wind_draws << ",\"automatic_dissolving_draws\":" << automatic_dissolving_draws << ",\"automatic_object_tags\":" << automatic_object_tags << ",\"automatic_finished_frames\":" << automatic_finished_frames
        << ",\"automatic_motion_capture_frame\":" << automatic_motion_capture_frame
        << ",\"taa_requested\":" << (temporal_requested?"true":"false") << ",\"taa_applied_frames\":" << (stats.temporal_applied>=temporal_start_applied?stats.temporal_applied-temporal_start_applied:0)
        << ",\"taa_reused_frames\":" << (stats.temporal_reused>=temporal_start_reused?stats.temporal_reused-temporal_start_reused:0) << ",\"taa_skipped_frames\":" << temporal_skipped
        << ",\"taa_ready_frame\":" << temporal_ready_frame << ",\"taa_hr\":" << static_cast<long>(temporal_hr)
        << ",\"scene_capture_hr\":" << static_cast<long>(scene_capture_hr)
        << ",\"scene_sequence_capture_supported\":true,\"scene_sequence_capture\":" << (scene_sequence_capture?"true":"false") << ",\"scene_captured_frames\":" << scene_captured_frames
        << ",\"sdk_warm_capture_supported\":true,\"scene_capture_sequence\":" << scene_burst.sequence << ",\"scene_capture_remaining\":" << scene_burst.remaining << ",\"scene_capture_warmup\":" << scene_burst.warmup
        << ",\"native_aa_observed_draws\":" << native_aa_observed_draws << ",\"native_aa_last_frame\":" << native_aa_last_frame << ",\"native_aa_sample_hr\":" << static_cast<long>(native_aa_sample_hr)
        << ",\"native_aa_kernel\":" << native_aa_kernel << ",\"native_aa_width\":" << native_aa_width << ",\"native_aa_height\":" << native_aa_height
        << ",\"pacing_camera_frame\":" << pacing_camera_frame << ",\"pacing_camera_changes\":" << pacing_camera_changes << ",\"pacing_camera_invalid_frames\":" << pacing_camera_invalid_frames << ",\"pacing_camera_valid\":" << (pacing_camera_valid?"true":"false")
        << ",\"automatic_submission_hr\":" << static_cast<long>(automatic_submission_hr)
        << ",\"automatic_projection_applied\":" << automatic_projection_stats.applied << ",\"automatic_projection_restored\":" << automatic_projection_stats.restored
        << ",\"automatic_projection_frame\":" << automatic_projection_stats.verified_frame << ",\"automatic_projection_banks\":" << automatic_projection_stats.verified_banks
        << ",\"automatic_projection_hr\":" << static_cast<long>(automatic_projection_stats.readback_result)
        << ",\"automatic_submission_status\":" << (automatic_motion?automatic_motion->LastSubmissionStatus():On12NativeMailbox::NoMessage)
        << ",\"automatic_submission_stalls\":" << (automatic_motion?automatic_motion->SubmissionStalls():0)
        << ",\"automatic_submission_wait_ms\":" << (automatic_motion?automatic_motion->SubmissionWaitMilliseconds():0)
        << ",\"automatic_queued\":" << automatic_delivery.queued << ",\"automatic_received\":" << automatic_delivery.received << ",\"automatic_consumed\":" << automatic_delivery.consumed << ",\"automatic_dropped\":" << automatic_delivery.dropped
        << ",\"automatic_producer\":" << automatic_delivery.producer << ",\"automatic_receiver\":" << automatic_delivery.receiver << ",\"automatic_consumer\":" << automatic_delivery.consumer << ",\"automatic_last_sequence\":" << automatic_delivery.last_sequence
        << ",\"automatic_rejected\":" << automatic_stats.rejected << ",\"automatic_failures\":" << automatic_stats.failures
        << ",\"automatic_first\":" << automatic_history.first << ",\"automatic_previous\":" << automatic_history.previous << ",\"automatic_unsupported\":" << automatic_history.unsupported
        << ",\"automatic_conflicts\":" << automatic_history.conflicts << ",\"automatic_committed\":" << automatic_history.committed << ",\"automatic_aborted\":" << automatic_history.aborted
        << ",\"automatic_ready_frame\":" << automatic_history.ready_frame << ",\"automatic_frame_valid\":" << automatic_history.frame_valid << ",\"automatic_history_hr\":" << static_cast<long>(automatic_history.result)
        << ",\"automatic_completed_sequence\":" << automatic_history.completed_sequence << ",\"automatic_completed_frame\":" << automatic_history.completed_frame
        << ",\"automatic_pose_uploads\":" << automatic_history.pose_uploads << ",\"automatic_pose_upload_reuses\":" << automatic_history.pose_upload_reuses
        << ",\"automatic_pose_upload_ticks\":" << automatic_history.pose_upload_ticks << ",\"automatic_motion_ticks\":" << automatic_history.motion_ticks
        << ",\"automatic_reactive_ticks\":" << automatic_history.reactive_ticks << ",\"automatic_resolve_ticks\":" << automatic_history.resolve_ticks
        << ",\"automatic_restore_ticks\":" << automatic_history.restore_ticks << ",\"automatic_qpc_frequency\":" << automatic_history.qpc_frequency
        << ",\"automatic_missing_vertex\":\"" << automatic_history.missing_vertex.data() << "\",\"automatic_missing_pixel\":\"" << automatic_history.missing_pixel.data() << "\""
        << ",\"automatic_confidence_pixels\":" << automatic_confidence_pixels << ",\"automatic_moving_pixels\":" << automatic_moving_pixels << ",\"automatic_bad_pixels\":" << automatic_bad_pixels
        << ",\"native_geometry\":{\"observed\":" << (mailbox_geometry_observed?"true":"false") << ",\"motion_qualified\":false,\"sequence\":" << mailbox_geometry.sequence
        << ",\"frame\":" << mailbox_geometry.frame << ",\"diagnostic_tag\":" << mailbox_geometry.object << ",\"streams\":" << mailbox_geometry.geometry.streams
        << ",\"used_mask\":" << mailbox_geometry.geometry.used_mask << ",\"instance_mask\":" << mailbox_geometry.geometry.instance_mask
        << ",\"layout\":" << mailbox_geometry.geometry.layout
        << ",\"unsupported\":" << mailbox_geometry.geometry.unsupported << ",\"draw\":{\"vertex_units\":" << mailbox_geometry.geometry.draw.vertex_units
        << ",\"vertex_offset\":" << mailbox_geometry.geometry.draw.vertex_offset << ",\"vertices\":" << mailbox_geometry.geometry.draw.vertices
        << ",\"index_units\":" << mailbox_geometry.geometry.draw.index_units << ",\"index_offset\":" << mailbox_geometry.geometry.draw.index_offset
        << ",\"indices\":" << mailbox_geometry.geometry.draw.indices << ",\"primitive\":" << mailbox_geometry.geometry.draw.primitive << ",\"instances\":" << mailbox_geometry.geometry.draw.instances << "},\"vertices\":[";
    const auto buffer=[&](const On12NativeMailbox::BufferStamp& value){text<<"{\"lifetime\":"<<value.lifetime<<",\"version\":"<<value.version<<",\"bytes\":"<<value.bytes
        <<",\"offset\":"<<value.offset<<",\"stride\":"<<value.stride<<",\"unsupported\":"<<value.unsupported<<'}';};
    for(UINT n=0;n<mailbox_geometry.geometry.streams&&n<16;++n){if(n)text<<',';buffer(mailbox_geometry.geometry.vertices[n]);}
    text << "],\"index\":";buffer(mailbox_geometry.geometry.index);text << ",\"instance_step_rates\":[";
    for(UINT n=0;n<16;++n){if(n)text<<',';text<<mailbox_geometry.geometry.instance_step_rates[n];}
    text << "],\"stream_element_bytes\":[";for(UINT n=0;n<16;++n){if(n)text<<',';text<<mailbox_geometry.geometry.stream_element_bytes[n];}text << "]}";
    text << ",\"automatic_instance_layout_available\":" << (automatic_history.completed_sequence&&automatic_history.version>=5?"true":"false");
    text << ",\"automatic_instance_content_available\":" << (automatic_history.completed_sequence&&automatic_history.version>=6?"true":"false")
        << ",\"automatic_instance_capture_attempts\":" << automatic_history.instance_capture_attempts << ",\"automatic_instance_capture_bytes\":" << automatic_history.instance_capture_bytes
        << ",\"automatic_instance_capture_ticks\":" << automatic_history.instance_capture_ticks << ",\"automatic_instance_cache_hits\":" << automatic_history.instance_cache_hits;
    text << ",\"automatic_unsupported_reasons_available\":" << (automatic_history.completed_sequence&&automatic_history.version>=4?"true":"false") << ",\"automatic_unsupported_reasons\":{";
    const char* reason_names[]{"geometry_buffers","instancing","vertex_textures","pixel_pose","pixel_textures","placement","identity_capacity","history_rejected"};
    static_assert(sizeof(reason_names)/sizeof(*reason_names)==static_cast<UINT>(On12NativeMotion::UnsupportedReason::Count),"Rejection reason names");
    for(UINT n=0;n<automatic_history.unsupported_reasons.size();++n){if(n)text<<',';text<<'"'<<reason_names[n]<<"\":"<<automatic_history.unsupported_reasons[n];}
    const auto& sample=automatic_history.unsupported_sample;const auto& geometry=sample.geometry;
    text << "},\"automatic_unsupported_sample\":{\"reasons\":" << sample.reasons << ",\"pose_status\":" << sample.pose_status << ",\"frame\":" << sample.frame
        << ",\"vertex\":\"" << sample.vertex.data() << "\",\"pixel\":\"" << sample.pixel.data() << "\",\"vertex_samplers\":" << sample.vertex_samplers << ",\"pixel_samplers\":" << sample.pixel_samplers
        << ",\"streams\":" << geometry.streams << ",\"used_mask\":" << geometry.used_mask << ",\"instance_mask\":" << geometry.instance_mask << ",\"layout\":" << geometry.layout
        << ",\"unsupported\":" << geometry.unsupported << ",\"draw\":{\"vertex_units\":" << geometry.draw.vertex_units << ",\"vertex_offset\":" << geometry.draw.vertex_offset
        << ",\"vertices\":" << geometry.draw.vertices << ",\"index_units\":" << geometry.draw.index_units << ",\"index_offset\":" << geometry.draw.index_offset
        << ",\"indices\":" << geometry.draw.indices << ",\"primitive\":" << geometry.draw.primitive << ",\"instances\":" << geometry.draw.instances << "},\"vertices\":[";
    for(UINT n=0;n<geometry.streams&&n<16;++n){if(n)text<<',';buffer(geometry.vertices[n]);}
    text << "],\"index\":";buffer(geometry.index);text << ",\"instance_step_rates\":[";
    for(UINT n=0;n<16;++n){if(n)text<<',';text<<geometry.instance_step_rates[n];}
    text << "],\"stream_element_bytes\":[";for(UINT n=0;n<16;++n){if(n)text<<',';text<<geometry.stream_element_bytes[n];}text << "],\"instance_contents\":[";
    for(UINT n=0;n<16;++n){if(n)text<<',';text<<geometry.instance_contents[n];}text << "]}"
        << ",\"motion_pose_captured\":" << (motion_pose?motion_pose->Captured():0) << ",\"motion_pose_requested\":" << (motion_pose?motion_pose->Requested():0)
        << ",\"doodad_lifetime_ready\":" << (doodad_lifetimes&&doodad_lifetimes->Healthy()?"true":"false")
        << ",\"doodad_constructions\":" << (doodad_lifetimes?doodad_lifetimes->Constructions():0)
        << ",\"building_constructions\":" << (doodad_lifetimes?doodad_lifetimes->BuildingConstructions():0)
        << ",\"applied\":" << stats.applied << ",\"busy\":" << stats.busy
        << ",\"checkouts\":" << stats.checkouts << ",\"returns\":" << stats.returns
        << ",\"failed_returns\":" << stats.failed_returns << ",\"safe_for_d3d9\":" << (!context || context->SafeForD3D9() ? "true" : "false") << "}";
    const auto bytes = text.str(); const auto temporary = report_path + L".tmp";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD count = 0; const bool okay = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) && count == bytes.size(); CloseHandle(file);
    if (okay) MoveFileExW(temporary.c_str(), report_path.c_str(), MOVEFILE_REPLACE_EXISTING);
    } catch (...) { /* Optional telemetry must never escape into the game. */ }
}
}
