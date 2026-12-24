// Opt-in laboratory host for native D3D12 AA and scene/UI separation.
#include "on12_worker_presentation.h"
#include "on12_frame_limiter.h"
#include "remaster_material.h"
#include "on12_frame_generation_wire.h"
#include "on12_presentation_control.h"
#include "on12_frame_context.h"
#include "on12_output_window.h"
#include "on12_scene_targets.h"
#include "on12_scene_extent.h"
#include "on12_scene_capture.h"
#include "on12_scene_boundary.h"
#include "on12_temporal_inputs.h"
#include "on12_depth_capture.h"
#include "on12_native_scope.h"
#include "on12_projection_jitter.h"
#include "on12_motion_pose.h"
#include "on12_doodad_lifetime.h"
#include "on12_motion_binding.h"
#include "on12_native_mailbox_link.h"
#include "on12_native_motion_client.h"
#include "on12_reactive_probe.h"
#include "on12_reactive_sources.h"
#include "water_on12_identity.h"
#include "windows_system_file.h"
#include "on12_spatial_shader.generated.h"
#include <d3dcompiler.h>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <optional>
#include <wrl/client.h>
#include <vector>
#include <sstream>
#include <iomanip>
#include <locale>
#include <atomic>

namespace {
using namespace WaterOn12Identity;
using Microsoft::WRL::ComPtr;
constexpr char GetterName[] = "?GetD3DDevice@VVideo@@SAPAUIDirect3DDevice9@@XZ";
struct Config { DWORD size, version, flags; wchar_t report[512]; };
struct UpscaleConfig { DWORD size, version, flags, sw, sh, ow, oh; wchar_t report[512]; };
static_assert(sizeof(Config) == 1036, "Spatial host ABI");
static_assert(sizeof(UpscaleConfig) == 1052, "Upscale host ABI");
using Getter = IDirect3DDevice9* (__cdecl*)();
using Present = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using Reset = HRESULT (STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using DeinitD3D = void (__cdecl*)();
using DeinitScreen = bool (__cdecl*)(void*);
struct Slot { void** address; void* original; void* replacement; };
Getter original_getter = nullptr;
Present original_present = nullptr; Reset original_reset = nullptr;
DeinitD3D original_deinit_d3d = nullptr; DeinitScreen original_deinit_screen = nullptr;
HMODULE wrapper = nullptr, apphelp = nullptr;
IDirect3DDevice9* admitted = nullptr; DWORD owner = 0;
// Process-lifetime host: never run a COM destructor after renderer DLL teardown.
On12Graphics::FrameContext* context = nullptr;
On12Graphics::SceneTargets* scene = nullptr;
On12Graphics::SceneBoundary* boundary = nullptr;
std::array<void*,119> scene_original{};
bool scene_mode = false;
std::uint64_t ui_draw_calls = 0, composite_draw_calls = 0;
On12Graphics::SpatialSettings settings;
On12Graphics::OutputWindow output_window;
// Explicit owner-thread release; no COM destructor during DLL teardown.
IDirect3DSwapChain9* output_chain = nullptr;
void DropOutput() { auto* previous = output_chain; output_chain = nullptr; if (previous) previous->Release(); }
UINT render_width = 0, render_height = 0, output_width = 0, output_height = 0;
bool stopped = false;
bool stopping = false, retired_valid = false;
On12Graphics::FrameStats retired_stats;
std::atomic_bool stop_pending{false};
std::atomic_uint render_calls{0};
bool InsideRender() { return render_calls.load(std::memory_order_acquire) != 0; }
bool Stop();
struct RenderCall { RenderCall() { ++render_calls; } ~RenderCall(); };
On12Graphics::FrameStats Stats() { return retired_valid ? retired_stats : context ? context->Stats() : On12Graphics::FrameStats{}; }
std::vector<Slot> getter_slots, device_slots;
std::wstring report_path, directory;
On12Graphics::TemporalInputProbe temporal_inputs;
On12Graphics::NativeTemporalLink* native_temporal=nullptr;
DWORD native_jitter_remaining=0;bool native_frame_ended=true;HRESULT native_jitter_hr=E_NOINTERFACE;
On12Graphics::ProjectionJitter* projection_jitter=nullptr;DWORD projection_jitter_remaining=0;HRESULT projection_jitter_hr=E_NOINTERFACE;
On12Graphics::MotionPoseProbe* motion_pose=nullptr;
On12Graphics::DoodadLifetimes* doodad_lifetimes=nullptr;
On12Graphics::MotionShaderBindings* motion_bindings=nullptr;
bool motion_binding_ready=false;DWORD motion_binding_sequence=0;HRESULT motion_binding_hr=S_FALSE;
std::string motion_assets_sha;
On12Graphics::NativeMailboxLink* native_mailbox=nullptr;
DWORD mailbox_sequence=0,mailbox_remaining=0,mailbox_frame_markers=0;HRESULT mailbox_hr=E_NOINTERFACE;
On12NativeMailbox::GeometryQuery mailbox_geometry;bool mailbox_geometry_observed=false;
On12Graphics::NativeMotionClient* automatic_motion=nullptr;
IDirect3DTexture9* automatic_texture=nullptr;IDirect3DSurface9* automatic_surface=nullptr;
DWORD automatic_sequence=0,automatic_remaining=0;bool automatic_queued=false;HRESULT automatic_hr=E_NOINTERFACE;
bool automatic_continuous=false,automatic_resume_pending=false,automatic_continuous_desired=false;
std::uint64_t automatic_epoch=0,automatic_ordered_frames=0,automatic_unpublished_frames=0,automatic_pixel_readbacks=0;
std::uint64_t frame_submitted_start=0,frame_applied_start=0,frame_restored_start=0,frame_rejected_start=0,frame_failures_start=0,frame_dropped_start=0;
bool AutomaticActive(){return automatic_remaining||automatic_continuous;}
HRESULT automatic_submission_hr=S_OK;
On12NativeMotion::Statistics automatic_stats;On12NativeMotion::HistoryStatistics automatic_history;
On12Graphics::ProjectionJitterStats automatic_projection_stats;
ComPtr<IDirect3DSurface9> automatic_depth,temporal_static_surface;
ComPtr<IDirect3DTexture9> temporal_static_texture;
On12Graphics::Temporal::CameraMatrix temporal_camera{},temporal_previous_camera{};
std::uint64_t temporal_camera_frame=0,temporal_previous_frame=0,temporal_ready_frame=0,temporal_skipped=0;
float temporal_depth_scale=0;bool temporal_camera_valid=false,temporal_requested=false,temporal_frame_active=false;
bool temporal_shaders_ready=false;
DWORD reconstruction_sequence=0;HRESULT reconstruction_hr=S_FALSE;bool reconstruction_pipes_consumed=false,reconstruction_desired=false;
bool reconstruction_config_complete=true;
std::uint64_t reconstruction_device_generation=1,reconstruction_command_generation=0;
DWORD reconstruction_accepted_sequence=0;bool reconstruction_device_ready=true,scene_extent_ready=true;
bool reconstruction_reset_pending=false;
On12Graphics::SceneExtent scene_extent_basis;
std::uint64_t reconstruction_ready_frame=0;
LONGLONG reconstruction_ui_tick=0;
float reconstruction_fallback_antialiasing=0;
std::uint64_t temporal_start_applied=0,temporal_start_reused=0;HRESULT temporal_hr=S_FALSE;
HRESULT scene_capture_hr=S_FALSE;
bool scene_sequence_capture=false;DWORD scene_captured_frames=0;
On12Graphics::SceneCaptureBurst scene_burst;
std::uint64_t native_aa_observed_draws=0,native_aa_last_frame=0,native_aa_sample_generation=0;
HRESULT native_aa_sample_hr=S_FALSE;float native_aa_kernel=0;UINT native_aa_width=0,native_aa_height=0;
On12Graphics::Temporal::CameraMatrix pacing_camera{};
std::uint64_t pacing_camera_frame=0,pacing_camera_changes=0,pacing_camera_invalid_frames=0;
bool pacing_camera_seen=false,pacing_camera_valid=false;
On12NativeMailbox::Query automatic_delivery;
On12Graphics::ReactiveProbe* reactive_probe=nullptr;
On12Graphics::ReactiveSources reactive_sources;On12Graphics::ReactiveSelection reactive_selection;
bool colour_motion_enabled=true;DWORD colour_motion_sequence=0;std::uint64_t colour_motion_submitted=0;HRESULT colour_motion_hr=S_FALSE;
// Static-blend sources (terrain layers, ground/building decals) blend onto
// static geometry whose motion is already written by the opaque base pass.
// They do not write the reactive mask; otherwise later opaque occluders (trees,
// fences) stay marked reactive because nothing clears the mask.
// Light constants of this frame (tap 4.1). A rejected block leaves the fields off.
On12Graphics::SceneLight scene_light;std::uint64_t scene_light_frame=0,scene_light_attempt=0,scene_light_frames=0,scene_light_rejects=0;DWORD scene_light_tries=0;std::uint32_t scene_light_result=0;
// Remaster passes in the worker (on12-remaster.private.command). Off by default.
DWORD remaster_sequence=0,remaster_enabled=0,remaster_view=0,remaster_look=0;std::uint64_t remaster_sent_frame=0;std::uint32_t remaster_accepted=0;bool remaster_pending=false;HRESULT remaster_hr=S_FALSE;
// Material replacements (remaster_material.h, on12-material.private.command: 1
// cliffs and mountains, 2 buildings). Off by default. Never destroyed: a static
// object would release Direct3D objects while Windows unloads this DLL.
RemasterMaterial::Materials& materials=*new RemasterMaterial::Materials;bool material_active=false,material_opened=false;DWORD material_sequence=0,material_groups=0;
// Rest hold of the upscaled picture (on12-rest-hold.private.command). On by default.
bool rest_hold_enabled=true;DWORD rest_hold_sequence=0;
bool static_blend_enabled=true;DWORD static_blend_sequence=0;std::uint64_t static_blend_skipped=0;
// 0 = binary reactive coverage; GradedReactive|water = alpha/additive-graded
// particles and a water value of water/255 (on12-reactive-grade.private.command).
DWORD reactive_grade=0,reactive_grade_sequence=0,temporal_reject_reason=0,reactive_selection_last_reason=0,reactive_selection_last_anchors=0,reactive_selection_last_mismatch=0,reactive_selection_last_selected=0,reactive_selection_last_missed=0;
// Consecutive rejected temporal frames; a long run stops the projection jitter
// (apart from short retry windows) so an unusable scene is not left shimmering.
std::uint64_t temporal_reject_run=0,jitter_suspended_frames=0;
// Static-view jitter hold: the phase advances only after a frame whose camera
// changed, so a still camera (e.g. paused game) feeds FSR identical samples
// and the image converges instead of shimmering with the phase cycle.
// The game camera eases out for ~2 s after a move; sub-pixel steps count as still.
constexpr float JitterHoldMotionPixels=1.0f;float pacing_camera_motion=0;
std::uint64_t jitter_sequence=0,jitter_held_frames=0;bool pacing_camera_still=false;
// Camera motion: static draws skip the per-draw motion pass; the reconstruction
// prepare pass reprojects their depth with the camera instead. Moving (skinned)
// draws and the first draw of each frame keep per-draw motion.
// Diagnostic: omit one pixel shader (executable key) from the reactive mask
// (on12-reactive-exclude.private.command) to attribute mask regions.
std::array<unsigned char,32> reactive_excluded_pixel{};bool reactive_exclude_active=false;DWORD reactive_exclude_sequence=0;std::uint64_t reactive_excluded_draws=0;
struct ReactiveShaderKeys{ComPtr<IDirect3DVertexShader9> vs;ComPtr<IDirect3DPixelShader9> ps;std::string vk,pk;std::array<unsigned char,32> vertex{},pixel{};DWORD role=0;};
std::map<std::pair<void*,void*>,ReactiveShaderKeys> reactive_key_cache;std::uint64_t reactive_key_inserts=0,reactive_key_clears=0;
// D3D9On12 telemetry exported by the patched runtime (0xffffffff if absent).
DWORD RuntimeQuery(std::uintptr_t which){using Query=DWORD(WINAPI*)(void*);static const auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12WaterQuery"));
    return query?query(reinterpret_cast<void*>(which)):0xffffffffu;}
// Worker presentation / frame generation (see FramePresent, on12_worker_presentation.h).
On12Graphics::WorkerPresentation presentation;DWORD fg_sequence=0,fg_queue=2,fg_swap_latency=0;
// Own frame limiter (v5 command): replaces dxwrapper's fixed cap, see on12_frame_limiter.h.
On12Graphics::Pacing::FrameLimiter frame_limiter;
// Frames shown without generation inputs, and the restarts of generation after them.
std::uint64_t fg_off_frames=0,fg_resets=0,fg_applied_seen=0;bool fg_continuous=false;
// Rejected reconstruction frames per condition bit of temporal_reject_reason.
std::array<std::uint64_t,10> temporal_reject_counts{};
ComPtr<IDirect3DSurface9> fg_surface,fg_hudless_surface;std::uint64_t fg_hudless_frame=0;LARGE_INTEGER fg_last_present{};
// Runtime external-presentation control; size 0 when the runtime lacks it.
On12PresentationControl::Packet PresentationQuery(HWND window=nullptr,int external=-1);
bool camera_motion_enabled=false;DWORD camera_motion_mode=0,camera_motion_sequence=0;std::uint64_t camera_motion_skipped=0,camera_motion_opened_frame=0;
// Diagnostic attribution: which executable shader pairs write the reactive
// mask, with their blend/alpha-test state. Read-only; no rendering change.
struct ReactiveAttribution{std::uint64_t draws=0;bool blend=false;DWORD src=0,dst=0,op=0,alpha_test=0,role=0;};
std::unordered_map<std::string,ReactiveAttribution> reactive_attribution;
IDirect3DTexture9* reactive_texture=nullptr;IDirect3DSurface9* reactive_surface=nullptr;IDirect3DSurface9* reactive_colour=nullptr;
ComPtr<IDirect3DTexture9> particle_before_texture,particle_after_texture;ComPtr<IDirect3DSurface9> particle_before_surface,particle_after_surface;
// Skinned draws whose world matrix and bone palette repeat a draw of the
// previous frame have no object motion: camera reprojection is exact for them
// (camera_motion_mode bit 5 = 32).
// Per-draw device state cache (camera_motion_mode bit 6 = 64). The hooks call
// D3D9 Get* through dxwrapper and the On12 runtime on every draw; the values
// only change through the hooked Set* calls, state-block Apply, Reset and
// Present, which bump these generations. Internal changes restore state.
std::uint64_t target_generation=1,view_generation=1,shader_generation=1;bool draw_cache_enabled=false;
struct DrawState{std::uint64_t target_generation=0,view_generation=0,shader_generation=0;IDirect3DSurface9* target=nullptr;D3DSURFACE_DESC desc{};HRESULT target_hr=E_FAIL;
    D3DVIEWPORT9 viewport{};HRESULT view_hr=E_FAIL;IDirect3DVertexShader9* vs=nullptr;IDirect3DPixelShader9* ps=nullptr;HRESULT shader_hr=E_FAIL;} draw_state;
std::uint64_t draw_cache_hits=0,draw_cache_misses=0;volatile long long particle_diff_ticks=0;
void InvalidateDrawState()noexcept{++target_generation;++view_generation;++shader_generation;}
bool CachedTarget(IDirect3DSurface9*& target,D3DSURFACE_DESC& desc)noexcept{auto* raw=context->NativeDevice();
    if(!draw_cache_enabled){ComPtr<IDirect3DSurface9> current;if(FAILED(raw->GetRenderTarget(0,&current))||!current||FAILED(current->GetDesc(&desc)))return false;target=current.Get();return true;}
    if(draw_state.target_generation!=target_generation){++draw_cache_misses;draw_state.target_generation=target_generation;ComPtr<IDirect3DSurface9> current;
        draw_state.target_hr=raw->GetRenderTarget(0,&current);if(SUCCEEDED(draw_state.target_hr)&&!current)draw_state.target_hr=E_FAIL;
        if(SUCCEEDED(draw_state.target_hr))draw_state.target_hr=current->GetDesc(&draw_state.desc);draw_state.target=SUCCEEDED(draw_state.target_hr)?current.Get():nullptr;}
    else ++draw_cache_hits;
    if(FAILED(draw_state.target_hr))return false;target=draw_state.target;desc=draw_state.desc;return true;}
bool CachedViewport(D3DVIEWPORT9& viewport)noexcept{auto* raw=context->NativeDevice();if(!draw_cache_enabled)return SUCCEEDED(raw->GetViewport(&viewport));
    if(draw_state.view_generation!=view_generation){draw_state.view_generation=view_generation;draw_state.view_hr=raw->GetViewport(&draw_state.viewport);}
    viewport=draw_state.viewport;return SUCCEEDED(draw_state.view_hr);}
// Bound objects stay referenced by the device for the duration of a draw, so
// the per-draw path uses unreferenced pointers instead of COM AddRef/Release.
template<class T> struct Bound{T* p=nullptr;T* Get()const noexcept{return p;}explicit operator bool()const noexcept{return p!=nullptr;}};
bool CachedShaders(IDirect3DDevice9* d,Bound<IDirect3DVertexShader9>& vs,Bound<IDirect3DPixelShader9>& ps)noexcept{
    if(!draw_cache_enabled){ComPtr<IDirect3DVertexShader9> v;ComPtr<IDirect3DPixelShader9> p;if(FAILED(d->GetVertexShader(&v))||FAILED(d->GetPixelShader(&p)))return false;vs.p=v.Get();ps.p=p.Get();return true;}
    if(draw_state.shader_generation!=shader_generation){draw_state.shader_generation=shader_generation;ComPtr<IDirect3DVertexShader9> v;ComPtr<IDirect3DPixelShader9> p;
        draw_state.shader_hr=SUCCEEDED(d->GetVertexShader(&v))&&SUCCEEDED(d->GetPixelShader(&p))?S_OK:E_FAIL;draw_state.vs=v.Get();draw_state.ps=p.Get();}
    if(FAILED(draw_state.shader_hr))return false;vs.p=draw_state.vs;ps.p=draw_state.ps;return true;}
std::unordered_set<std::uint64_t> skinned_previous,skinned_current;std::uint64_t skinned_pose_frame=0,skinned_static_skipped=0;
std::uint64_t PoseHash(const float* floats,const void* shader)noexcept{std::uint64_t value=14695981039346656037ull^reinterpret_cast<std::uintptr_t>(shader);
    auto mix=[&](const float* p,size_t count){const auto* w=reinterpret_cast<const std::uint64_t*>(p);for(size_t i=0;i<count/2;++i){value^=w[i];value*=1099511628211ull;value^=value>>29;}};
    mix(floats+68*4,4*4);mix(floats+80*4,150*4);return value;}
ComPtr<IDirect3DPixelShader9> particle_diff_shader;std::uint64_t particle_snapshot_frame=0,particle_diff_frames=0,particle_diff_draws=0,particle_snapshot_discards=0;HRESULT particle_diff_hr=S_FALSE;
bool reactive_enabled=false,reactive_initialized=false;
std::uint64_t reactive_submitted=0,reactive_pixels=0,reactive_bad_pixels=0,reactive_ready_frame=0;
HRESULT reactive_hr=S_FALSE;
std::uint64_t automatic_submitted=0,automatic_confidence_pixels=0,automatic_moving_pixels=0,automatic_bad_pixels=0;
std::uint64_t automatic_skinned_draws=0,automatic_object_tags=0,automatic_finished_frames=0,automatic_wind_draws=0;
std::uint64_t automatic_motion_capture_frame=0;
std::uint64_t automatic_world_upload=0;
std::vector<std::uint64_t> motion_lifetimes;
DWORD failure = 0, sequence = 0; HRESULT last_result = S_OK;
UINT width = 0, height = 0;
DWORD render_stage = 0, source_present_flags = 0; BOOL source_auto_depth = FALSE;
std::uint64_t presents = 0, resets = 0, errors = 0, original_calls = 0;
DWORD SceneCaptureSequence(){return scene_burst.Current(presents+1)?scene_burst.sequence:automatic_sequence;}
std::uint64_t output_calls = 0;
thread_local bool internal = false;
#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
bool (*validate_output)(IDirect3DDevice9*, IDirect3DSurface9*) = nullptr;
bool output_validated = false;
#endif
struct Scope {bool previous=internal;Scope(){internal=true;}~Scope(){internal=previous;}};

bool NativeFrameBalanced(){
    if(!automatic_continuous_desired)return automatic_stats.applied==automatic_stats.restored&&automatic_stats.applied==automatic_submitted+reactive_submitted&&!automatic_stats.rejected&&!automatic_stats.failures&&!automatic_delivery.dropped;
    const auto submitted=automatic_submitted+reactive_submitted;
    return submitted>=frame_submitted_start&&automatic_stats.applied>=frame_applied_start&&automatic_stats.restored>=frame_restored_start
        &&automatic_stats.applied-frame_applied_start==submitted-frame_submitted_start&&automatic_stats.restored-frame_restored_start==submitted-frame_submitted_start
        &&automatic_stats.rejected==frame_rejected_start&&automatic_stats.failures==frame_failures_start&&automatic_delivery.dropped==frame_dropped_start;
}

bool Patch(const Slot& s, bool forward) {
    DWORD previous = 0, unused = 0;
    if (!VirtualProtect(s.address, sizeof(void*), PAGE_READWRITE, &previous)) return false;
    void* before = forward ? s.original : s.replacement; void* after = forward ? s.replacement : s.original;
    const bool changed = InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(s.address), after, before) == before;
    const bool restored = VirtualProtect(s.address, sizeof(void*), previous, &unused) != FALSE;
    if (changed && !restored) { InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(s.address), before, after); VirtualProtect(s.address, sizeof(void*), previous, &unused); }
    return changed && restored;
}
std::string LimiterReport(){
    const auto l=frame_limiter.Report();std::ostringstream t;static constexpr const char* names[]={"inputs","camera","submission","history_missing","history_invalid","reactive_missing","unbalanced","bad_pixels","projection","projection_restore"};
    static_assert(std::size(names)==std::tuple_size_v<decltype(temporal_reject_counts)>);
    t<<",\"limiter_enabled\":"<<(frame_limiter.Enabled()?"true":"false")<<",\"limiter_cap\":"<<l.cap<<",\"limiter_refreshes\":"<<l.refreshes<<",\"limiter_generate\":"<<(frame_limiter.Current().generate?"true":"false")
        <<",\"limiter_refresh_hz\":"<<l.refresh<<",\"limiter_locked\":"<<(l.locked?"true":"false")<<",\"limiter_clock_error_us\":"<<l.clock_error_us<<",\"limiter_wait_ms\":"<<l.wait_ms
        <<",\"limiter_frames\":"<<l.frames<<",\"limiter_late\":"<<l.late<<",\"limiter_restarts\":"<<l.restarts<<",\"temporal_rejects\":{";
    for(size_t n=0;n<std::size(names);++n)t<<(n?",":"")<<'"'<<names[n]<<"\":"<<temporal_reject_counts[n];t<<'}';return t.str();}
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
    text << "{\"format\":\"s7-on12-spatial-live-v1\",\"failure\":" << failure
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
    {const auto passes=context?context->Passes():On12Graphics::Reconstruction::PassState{};
        text << ",\"material_sequence\":" << material_sequence << ",\"material_groups\":" << material_groups << ",\"material_active\":" << material_active << ",\"material_draws\":" << materials.counters.draws
            << ",\"material_pairs\":" << materials.counters.pairs << ",\"material_unknown_pairs\":" << materials.counters.unknown << ",\"material_programs\":" << materials.counters.programs << ",\"material_failed\":" << materials.counters.failed;
        text << ",\"rest_hold_enabled\":" << rest_hold_enabled << ",\"rest_hold_sequence\":" << rest_hold_sequence << ",\"rest_held_frames\":" << (context?context->ReconstructionStats().rest_held:0);
        text << ",\"remaster_supported\":true,\"remaster_sequence\":" << remaster_sequence << ",\"remaster_enabled\":" << passes.enabled << ",\"remaster_view\":" << passes.view << ",\"remaster_look\":" << passes.look
            << ",\"remaster_hr\":" << static_cast<long>(remaster_hr) << ",\"remaster_result\":" << static_cast<long>(passes.result) << ",\"remaster_reports\":" << passes.reports << ",\"remaster_ms\":{";
        bool first=true;if(passes.count==On12Graphics::Remaster::Timers)for(std::uint32_t n=0;n<passes.count;++n)if(passes.ran>>n&1){text << (first?"\"":",\"") << On12Graphics::Remaster::TimerNames[n] << "\":" << passes.milliseconds[n];first=false;}
        text << '}';}
    text << ",\"static_blend_enabled\":" << (static_blend_enabled?"true":"false") << ",\"static_blend_sequence\":" << static_blend_sequence
        << ",\"static_blend_skipped\":" << static_blend_skipped
        << ",\"reactive_grade\":" << reactive_grade << ",\"reactive_grade_sequence\":" << reactive_grade_sequence
        << ",\"invalid_line\":" << On12Graphics::on12_invalid_line << ",\"temporal_reject_reason\":" << temporal_reject_reason << ",\"reactive_selection_reason\":" << reactive_selection_last_reason << ",\"reactive_selection_anchors\":" << reactive_selection_last_anchors << ",\"reactive_selection_anchor_mismatch\":" << reactive_selection_last_mismatch << ",\"reactive_selection_selected\":" << reactive_selection_last_selected << ",\"reactive_selection_early_missed\":" << reactive_selection_last_missed << ",\"temporal_reject_run\":" << temporal_reject_run   << ",\"draw_cache_hits\":" << draw_cache_hits << ",\"draw_cache_misses\":" << draw_cache_misses << ",\"scene_render_ticks\":" << On12Graphics::on12_render_ticks << ",\"reconstruction_submit_ticks\":" << On12Graphics::on12_submit_ticks << ",\"particle_diff_ticks\":" << particle_diff_ticks << ",\"scene_unwrap_ticks\":" << On12Graphics::on12_unwrap_ticks << ",\"scene_return_ticks\":" << On12Graphics::on12_return_ticks << ",\"skinned_static_skipped\":" << skinned_static_skipped << ",\"particle_diff_frames\":" << particle_diff_frames << ",\"particle_diff_draws\":" << particle_diff_draws << ",\"particle_snapshot_discards\":" << particle_snapshot_discards << ",\"particle_diff_hr\":" << particle_diff_hr << ",\"reactive_exclude_sequence\":" << reactive_exclude_sequence << ",\"reactive_excluded_draws\":" << reactive_excluded_draws << ",\"jitter_suspended_frames\":" << jitter_suspended_frames << ",\"jitter_held_frames\":" << jitter_held_frames << ",\"jitter_sequence\":" << jitter_sequence << ",\"camera_motion_pixels\":" << (std::isfinite(pacing_camera_motion)?pacing_camera_motion:-1.f)
        << ",\"water_status\":" << RuntimeQuery(0) << ",\"water_gate\":" << RuntimeQuery(8) << ",\"water_zero_programs\":" << RuntimeQuery(9)
        << ",\"pso_cache\":" << RuntimeQuery(11) << ",\"pso_created\":" << RuntimeQuery(12) << ",\"pso_trimmed\":" << RuntimeQuery(13) << ",\"pso_limit_size\":" << RuntimeQuery(14) << ",\"pso_limit_age\":" << RuntimeQuery(15) << ",\"command_list_id\":" << RuntimeQuery(16) << ",\"pso_vs\":" << RuntimeQuery(17) << ",\"pso_ps\":" << RuntimeQuery(18) << ",\"pso_bias\":" << RuntimeQuery(19) << ",\"pso_state\":" << RuntimeQuery(20) << ",\"reactive_key_cache\":" << reactive_key_cache.size() << ",\"reactive_key_inserts\":" << reactive_key_inserts << ",\"reactive_key_clears\":" << reactive_key_clears << ",\"pose_shader_cache\":" << (motion_pose?motion_pose->CachedShaders():0u) << ",\"fg_mode\":" << presentation.Generation() << ",\"fg_state\":" << static_cast<int>(presentation.Current()) << ",\"fg_sequence\":" << fg_sequence << ",\"fg_queue\":" << fg_queue << ",\"fg_swap_latency\":" << fg_swap_latency << ",\"fg_ready\":" << (context&&context->FramePresentReady()?"true":"false") << ",\"fg_hr\":" << static_cast<long>(presentation.Report().result) << ",\"fg_presents\":" << presentation.Report().presents << ",\"fg_hudless_presents\":" << presentation.Report().hudless_presents << ",\"fg_timeouts\":" << presentation.Report().timeouts << ",\"fg_failures\":" << presentation.Report().failures << ",\"fg_binds\":" << presentation.Report().binds << ",\"fg_releases\":" << presentation.Report().releases << ",\"fg_reason\":" << presentation.Report().reason << ",\"fg_runtime_suppressed\":" << PresentationQuery().suppressed << ",\"fg_runtime_releases\":" << PresentationQuery().releases << ",\"fg_provider\":\"" << presentation.Provider().data() << "\""
        << ",\"fg_off_frames\":" << fg_off_frames << ",\"fg_resets\":" << fg_resets << LimiterReport()
        << ",\"camera_motion_enabled\":" << (camera_motion_enabled?"true":"false") << ",\"camera_motion_mode\":" << camera_motion_mode << ",\"camera_motion_sequence\":" << camera_motion_sequence << ",\"camera_motion_skipped\":" << camera_motion_skipped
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
        << ",\"automatic_skinned_draws\":" << automatic_skinned_draws << ",\"automatic_wind_draws\":" << automatic_wind_draws << ",\"automatic_object_tags\":" << automatic_object_tags << ",\"automatic_finished_frames\":" << automatic_finished_frames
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
void Command() {
    struct Value { DWORD size, version, sequence, enabled; } value{};
    HANDLE file = CreateFileW((directory + L"\\on12-spatial.private.command").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{}; BY_HANDLE_FILE_INFORMATION info{}; DWORD count = 0;
    const bool okay = GetFileInformationByHandle(file, &info) && !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
        && GetFileSizeEx(file, &size) && size.QuadPart == sizeof(value) && ReadFile(file, &value, sizeof(value), &count, nullptr) && count == sizeof(value);
    CloseHandle(file);
    if (!okay || value.size != sizeof(value) || value.version != 1 || !value.sequence || value.enabled > 1) { ++errors; return; }
    if (value.sequence > sequence) { sequence = value.sequence; settings.enabled = value.enabled; }
}

// Explicit, bounded, read-only observation. V1 is metadata only. V2 explicitly
// requests one synchronizing R32F readback; never use V2 for FPS measurements.
void TemporalInputCommand() noexcept {
    if(!scene_mode)return;
    try {
    Guard guard;
    HANDLE file=CreateFileW((directory+L"\\on12-temporal-inputs.private.command").c_str(),GENERIC_READ,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file==INVALID_HANDLE_VALUE)return;
    std::array<DWORD,6> words{};LARGE_INTEGER size{};BY_HANDLE_FILE_INFORMATION info{};DWORD count=0;
    const bool valid=GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)
        &&GetFileSizeEx(file,&size)&&(size.QuadPart==16||size.QuadPart==24)&&ReadFile(file,words.data(),static_cast<DWORD>(size.QuadPart),&count,nullptr)&&count==size.QuadPart;
    CloseHandle(file);
    if(valid&&words[2]!=temporal_inputs.Sequence()){
        if(size.QuadPart==16){On12Graphics::TemporalInputCommand value;std::memcpy(&value,words.data(),sizeof(value));if(temporal_inputs.Arm(value))native_jitter_remaining=projection_jitter_remaining=0;}
        else{On12Graphics::TemporalInputDepthCommand value;std::memcpy(&value,words.data(),sizeof(value));
            if(value.version==3&&(!native_temporal||!native_temporal->Scope().Ready())){native_jitter_hr=E_NOINTERFACE;return;}
            if(value.version==4&&(!projection_jitter||!projection_jitter->Ready()))return;
            if(temporal_inputs.Arm(value)){native_jitter_remaining=value.version==3?value.frames:0;projection_jitter_remaining=value.version==4?value.frames:0;}
        }
    }
    }catch(...){temporal_inputs.Invalidate();}
}
struct MotionAssetCommand {DWORD size=0,version=0,sequence=0,reserved=0;std::array<unsigned char,32> sha{};};
static_assert(sizeof(MotionAssetCommand)==48,"Private shader asset command ABI");
struct MotionAssetFile {HANDLE value=INVALID_HANDLE_VALUE;~MotionAssetFile(){if(value!=INVALID_HANDLE_VALUE)CloseHandle(value);}};
HRESULT LoadMotionAssets(const MotionAssetCommand& command){
    const char* digits="0123456789abcdef";std::string expected;for(const auto c:command.sha){expected+=digits[c>>4];expected+=digits[c&15];}
    if(motion_binding_ready)return expected==motion_assets_sha?S_OK:E_ACCESSDENIED;
    const auto path=directory+L"\\on12-motion-assets.private.bin";if(!Parents(path))return E_ACCESSDENIED;
    MotionAssetFile file;file.value=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return HRESULT_FROM_WIN32(GetLastError());
    BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)
        ||size.QuadPart<52||size.QuadPart>16*1024*1024)return On12Graphics::On12Invalid(900000+__LINE__);
    std::vector<unsigned char> bytes(static_cast<size_t>(size.QuadPart));DWORD read=0;
    if(!ReadFile(file.value,bytes.data(),static_cast<DWORD>(bytes.size()),&read,nullptr)||read!=bytes.size())return E_FAIL;
    std::string actual;if(!Hash(bytes.data(),static_cast<ULONG>(bytes.size()),actual)||actual!=expected)return E_ACCESSDENIED;
    if(!context||!context->NativeDevice())return E_UNEXPECTED;
    if(!motion_bindings)motion_bindings=new On12Graphics::MotionShaderBindings;
    const HRESULT hr=motion_bindings->Initialize(context->NativeDevice(),bytes.data(),bytes.size());
    if(SUCCEEDED(hr)){motion_binding_ready=true;motion_assets_sha=actual;}return hr;
}
void MotionBindingCommand()noexcept {
    try {
        MotionAssetCommand command;MotionAssetFile file;
        file.value=CreateFileW((directory+L"\\on12-motion-assets.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
        const bool valid=GetFileInformationByHandle(file.value,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&GetFileSizeEx(file.value,&size)&&size.QuadPart==sizeof(command)
            &&ReadFile(file.value,&command,sizeof(command),&read,nullptr)&&read==sizeof(command)&&command.size==sizeof(command)&&command.version==1&&!command.reserved;
        if(valid&&command.sequence>motion_binding_sequence){motion_binding_sequence=command.sequence;motion_binding_hr=LoadMotionAssets(command);}
    }catch(...){motion_binding_hr=E_OUTOFMEMORY;}
}
void NativeMailboxCommand()noexcept {
    try{
        On12Graphics::MotionPoseCommand command;MotionAssetFile file;
        file.value=CreateFileW((directory+L"\\on12-native-mailbox.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
        const bool valid=GetFileInformationByHandle(file.value,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&GetFileSizeEx(file.value,&size)&&size.QuadPart==sizeof(command)
            &&ReadFile(file.value,&command,sizeof(command),&read,nullptr)&&read==sizeof(command)&&command.size==16&&command.version==1&&command.frames>=2&&command.frames<=4;
        if(valid&&command.sequence>mailbox_sequence){mailbox_sequence=command.sequence;
            if(!native_mailbox)native_mailbox=new On12Graphics::NativeMailboxLink;
            if(!native_mailbox->Ready()){mailbox_geometry={};mailbox_geometry_observed=false;mailbox_hr=native_mailbox->Shutdown();if(SUCCEEDED(mailbox_hr))mailbox_hr=native_mailbox->Initialize(context->NativeDevice(),GetModuleHandleW(L"d3d9on12.dll"));}
            if(native_mailbox->Ready()){mailbox_remaining=command.frames;mailbox_hr=S_OK;}
        }
    }catch(...){mailbox_hr=E_OUTOFMEMORY;mailbox_remaining=0;}
}
HRESULT ReleaseAutomatic(){
    if(reactive_probe)reactive_probe->Stop();
    if(automatic_motion){const auto hr=automatic_motion->Shutdown();if(FAILED(hr))return hr;}
    if(motion_pose)motion_pose->Track(false);automatic_continuous=false;scene_sequence_capture=false;scene_burst.Cancel();
    automatic_depth.Reset();temporal_static_surface.Reset();temporal_static_texture.Reset();temporal_requested=temporal_frame_active=false;
    temporal_camera_frame=temporal_previous_frame=0;temporal_camera_valid=false;
    if(reactive_surface){reactive_surface->Release();reactive_surface=nullptr;}if(reactive_texture){reactive_texture->Release();reactive_texture=nullptr;}
    reactive_key_cache.clear();particle_before_surface.Reset();particle_after_surface.Reset();particle_before_texture.Reset();particle_after_texture.Reset();particle_diff_shader.Reset();particle_snapshot_frame=0;
    reactive_colour=nullptr;reactive_enabled=reactive_initialized=false;reactive_selection.Begin(0);reactive_sources.Load(nullptr,0);
    if(automatic_surface){automatic_surface->Release();automatic_surface=nullptr;}if(automatic_texture){automatic_texture->Release();automatic_texture=nullptr;}
    automatic_remaining=0;automatic_queued=false;return S_OK;
}
HRESULT PrepareGameTemporal(){
    if(temporal_shaders_ready)return S_OK;
    std::array<ComPtr<ID3DBlob>,4> shaders;ComPtr<ID3DBlob> compile_errors;
    const UINT flags=D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS|D3DCOMPILE_OPTIMIZATION_LEVEL3;
    for(UINT n=0;n<4;++n){const char* source=n<2?On12TemporalShader:On12TemporalCameraShader;compile_errors.Reset();
        const auto hr=D3DCompile(source,std::strlen(source),"on12-temporal-host",nullptr,nullptr,n%2?"PS":"VS",n%2?"ps_5_0":"vs_5_0",flags,0,&shaders[n],&compile_errors);
        if(FAILED(hr))return hr;}
    const auto hr=context->PrepareTemporal(shaders[0]->GetBufferPointer(),shaders[0]->GetBufferSize(),shaders[1]->GetBufferPointer(),shaders[1]->GetBufferSize(),
        shaders[2]->GetBufferPointer(),shaders[2]->GetBufferSize(),shaders[3]->GetBufferPointer(),shaders[3]->GetBufferSize());
    if(SUCCEEDED(hr))temporal_shaders_ready=true;return hr;
}
void ReconstructionCommand()noexcept {
    if(!scene_mode||!context||stopped||failure)return;
    try{On12Graphics::Reconstruction::ConnectionCommandV2 packet;auto& command=packet.command;MotionAssetFile file;
        file.value=CreateFileW((directory+L"\\on12-reconstruction.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER length{};DWORD read=0;
        if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&length)||(length.QuadPart!=sizeof(command)&&length.QuadPart!=sizeof(packet))
            ||!ReadFile(file.value,&packet,static_cast<DWORD>(length.QuadPart),&read,nullptr)||read!=length.QuadPart||command.size!=read
            ||!((command.version==1&&read==sizeof(command))||(command.version==2&&read==sizeof(packet)&&packet.device_generation))||!command.sequence||command.sequence<=reconstruction_sequence||command.enabled>1)return;
        struct Complete{Complete(){reconstruction_config_complete=false;}~Complete(){reconstruction_config_complete=true;}} complete;
        reconstruction_sequence=command.sequence;reconstruction_command_generation=command.version==1?1:packet.device_generation;reconstruction_pipes_consumed=false;
        if(reconstruction_command_generation!=reconstruction_device_generation){reconstruction_hr=HRESULT_FROM_WIN32(ERROR_RETRY);return;}
        if(command.enabled&&!reconstruction_device_ready){reconstruction_hr=DXGI_ERROR_WAS_STILL_DRAWING;return;}
        reconstruction_accepted_sequence=command.sequence;reconstruction_desired=command.enabled!=0;reconstruction_ui_tick=0;reconstruction_ready_frame=0;
        reconstruction_hr=context->Drain(5000);if(FAILED(reconstruction_hr))return;temporal_previous_frame=0;
        if(!command.enabled){reconstruction_hr=S_OK;return;}
        const auto& c=command.connection;
        if(c.width!=render_width||c.height!=render_height||c.output_width!=output_width||c.output_height!=output_height){reconstruction_hr=E_INVALIDARG;return;}
        std::array<ComPtr<ID3DBlob>,3> shaders;ComPtr<ID3DBlob> compile_errors;const char* entries[]{"VS","PreparePS","ComposePS"};
        const D3D_SHADER_MACRO macros[]{{"PREPARE","1"},{nullptr,nullptr}};
        for(UINT n=0;n<3;++n){compile_errors.Reset();reconstruction_hr=D3DCompile(On12ReconstructionResolveShader,std::strlen(On12ReconstructionResolveShader),"on12-reconstruction-host",n==1?macros:nullptr,nullptr,entries[n],n?"ps_5_0":"vs_5_0",
                D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&shaders[n],&compile_errors);if(FAILED(reconstruction_hr))return;}
        reconstruction_hr=context->PrepareReconstruction(c,shaders[0]->GetBufferPointer(),shaders[0]->GetBufferSize(),shaders[1]->GetBufferPointer(),shaders[1]->GetBufferSize(),shaders[2]->GetBufferPointer(),shaders[2]->GetBufferSize(),&reconstruction_pipes_consumed);if(FAILED(reconstruction_hr))return;
        for(UINT n=0;n<2;++n){shaders[n].Reset();compile_errors.Reset();reconstruction_hr=D3DCompile(On12RestHoldShader,std::strlen(On12RestHoldShader),"on12-rest-hold",nullptr,nullptr,n?"PS":"VS",n?"ps_5_0":"vs_5_0",
                D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&shaders[n],&compile_errors);if(FAILED(reconstruction_hr))return;}
        reconstruction_hr=context->PrepareRestHold(shaders[0]->GetBufferPointer(),shaders[0]->GetBufferSize(),shaders[1]->GetBufferPointer(),shaders[1]->GetBufferSize());context->SetRestHold(rest_hold_enabled);
    }catch(...){reconstruction_hr=E_OUTOFMEMORY;}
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
        automatic_skinned_draws=automatic_object_tags=automatic_finished_frames=automatic_wind_draws=0;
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
void ColourMotionCommand()noexcept {
    struct Command{DWORD size=16,version=1,sequence=0,enabled=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-colour-motion.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.enabled>1||command.sequence<=colour_motion_sequence)return;
    colour_motion_sequence=command.sequence;colour_motion_enabled=command.enabled!=0;
}
void RemasterCommand()noexcept {
    // Bits of `enabled`: On12Graphics::Remaster::SwitchNames; `view` 1..3 shows
    // occlusion, contact shadow or normals instead of the picture; `look` 0
    // default, 1 subtle, 2 strong.
    struct Command{DWORD size=24,version=1,sequence=0,enabled=0,view=0,look=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-remaster.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.look>=On12Graphics::Remaster::Wire::Looks
        ||command.enabled>On12Graphics::Remaster::AllSwitches||command.view>3||command.sequence<=remaster_sequence)return;
    remaster_sequence=command.sequence;remaster_enabled=command.enabled;remaster_view=command.view;remaster_look=command.look;remaster_pending=true;
}
// Hands a new choice to the worker, repeats it for a reconnected worker and
// reads the pass timers every 60 frames. Nothing is sent while all is off.
void RemasterPasses()noexcept {
    if(!context||!context->ReconstructionReady())return;
    if(remaster_accepted!=reconstruction_accepted_sequence){remaster_accepted=reconstruction_accepted_sequence;remaster_pending|=remaster_enabled!=0;}
    if(!remaster_pending&&(!remaster_enabled||presents<remaster_sent_frame+60))return;
    remaster_pending=false;remaster_sent_frame=presents;remaster_hr=context->ControlPasses(remaster_enabled,remaster_view,remaster_look);
}
void MaterialCommand()noexcept {
    if(stopped||stopping)return;  // Present goes on after Stop; its Direct3D objects stay released.
    struct Command{DWORD size=16,version=1,sequence=0,enabled=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-material.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.enabled>(RemasterMaterial::Rock|RemasterMaterial::Stone)||command.sequence<=material_sequence)return;
    material_sequence=command.sequence;material_groups=command.enabled;
    // The files are read when a group is switched on for the first time.
    if(material_groups&&!material_opened){material_opened=true;materials.Open(directory+L"\\on12-materials.private.bin",directory+L"\\on12-material-rock.private.bin",{});}
    RemasterMaterial::Settings wanted;wanted.groups=material_groups;wanted.mip_bias=render_width&&output_width?std::log2(static_cast<float>(render_width)/output_width):0.f;materials.Set(wanted);
    material_active=material_groups!=0&&materials.Ready();
}
void RestHoldCommand()noexcept {
    struct Command{DWORD size=16,version=1,sequence=0,enabled=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-rest-hold.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.enabled>1||command.sequence<=rest_hold_sequence)return;
    rest_hold_sequence=command.sequence;rest_hold_enabled=command.enabled!=0;if(context)context->SetRestHold(rest_hold_enabled);
}
void StaticBlendCommand()noexcept {
    struct Command{DWORD size=16,version=1,sequence=0,enabled=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-static-blend.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.enabled>1||command.sequence<=static_blend_sequence)return;
    static_blend_sequence=command.sequence;static_blend_enabled=command.enabled!=0;
}
void ReactiveGradeCommand()noexcept {
    struct Command{DWORD size=16,version=1,sequence=0,grade=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-reactive-grade.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1
        ||!On12NativeMotion::ValidGrade(command.grade)||command.sequence<=reactive_grade_sequence)return;
    reactive_grade_sequence=command.sequence;reactive_grade=command.grade;
}
// Frame generation (on12-frame-generation.private.command, v2: generation
// 0 off / 1 on / 2 automatic, hudless 0/1). While active, the SDK worker owns
// the only swap chain of the top-level game window and presents every finished
// frame plus generated frames; D3D9 keeps calling Present, which our runtime
// turns into a flush for that window (WePlayOn12PresentationControl).
On12PresentationControl::Packet PresentationQuery(HWND window,int external){
    using Control=DWORD(WINAPI*)(void*);static const auto control=reinterpret_cast<Control>(GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12PresentationControl"));
    On12PresentationControl::Packet p;if(external>=0){p.operation=On12PresentationControl::Set;p.window=static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(window));p.external=static_cast<std::uint32_t>(external);}
    if(!control){p.size=0;return p;}const auto status=control(&p);if(status!=On12PresentationControl::Accepted)p.size=0;return p;}
void FrameGenerationCommand()noexcept {
    // pacing: 0 SDK default, 1 hybrid sleep (recommended); debug: 1 present only generated frames.
    // v4 adds queue: frames the game may have in flight to the worker (1 or 2;
    // v3 keeps 2), and swap_latency: frames the worker's FFX swap chain may hold
    // (0 unbounded as in v3, 1 bounded by its frame latency waitable).
    // Pacing, debug, queue and swap_latency apply from the next binding.
    // v5 adds the host's frame limiter: limiter 0/1, preferred frames/s, and the
    // release point inside a refresh period in thousandths.
    struct Command{DWORD size=36,version=4,sequence=0,generation=0,hudless=1,pacing=1,debug=0,queue=2,swap_latency=0,limiter=0,preferred=60,phase=100;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-frame-generation.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||(size.QuadPart!=28&&size.QuadPart!=36&&size.QuadPart!=48)
        ||!ReadFile(file.value,&command,static_cast<DWORD>(size.QuadPart),&read,nullptr)||read!=size.QuadPart||command.size!=read||command.version!=(read==48?5u:read==36?4u:3u)
        ||command.generation>2||command.hudless>1||command.pacing>1||command.debug>1||command.queue<1||command.queue>On12Graphics::Reconstruction::PresentWire::Depth||command.swap_latency>1||command.limiter>1||command.preferred<20||command.preferred>240||command.phase>999||command.sequence<=fg_sequence)return;
    namespace P=On12Graphics::Reconstruction::PresentWire;
    fg_sequence=command.sequence;fg_queue=command.queue;fg_swap_latency=command.swap_latency;presentation.Configure(command.generation,command.hudless!=0,(command.pacing?P::HybridPacing:0u)|(command.debug?P::DebugGeneratedOnly:0u)|(command.swap_latency?P::FrameLatency:0u));
    frame_limiter.Configure(command.limiter!=0,command.generation,command.preferred,command.phase/1000.0);
}
// The device window must be the game's own top-level window, used windowed,
// and owned by this (the presenting) thread.
HWND FrameGenerationWindow(std::uint32_t& reason){
    ComPtr<IDirect3DSwapChain9> chain;D3DPRESENT_PARAMETERS pp{};D3DDEVICE_CREATION_PARAMETERS cp{};auto* raw=context->NativeDevice();reason=0;
    HWND window=nullptr;if(SUCCEEDED(raw->GetSwapChain(0,&chain))&&SUCCEEDED(chain->GetPresentParameters(&pp))){if(!pp.Windowed){reason=On12Graphics::WorkerPresentation::Fullscreen;return nullptr;}window=pp.hDeviceWindow;}
    if(!window&&SUCCEEDED(raw->GetCreationParameters(&cp)))window=cp.hFocusWindow;
    if(!window||!IsWindow(window)){reason=On12Graphics::WorkerPresentation::NoWindow;return nullptr;}
    if(GetAncestor(window,GA_ROOT)!=window||GetWindowThreadProcessId(window,nullptr)!=GetCurrentThreadId()){reason=On12Graphics::WorkerPresentation::NotTopLevel;return nullptr;}return window;
}
// D3D9 copy of a back-buffer-sized surface into a reusable A8R8G8B8 target
// (the back buffer is X8R8G8B8; the shared slots are B8G8R8A8).
HRESULT CopyFrame(IDirect3DSurface9* source,ComPtr<IDirect3DSurface9>& target){
    auto* raw=context->NativeDevice();D3DSURFACE_DESC desc{};auto hr=source->GetDesc(&desc);if(FAILED(hr))return hr;
    if(target){D3DSURFACE_DESC current{};target->GetDesc(&current);if(current.Width!=desc.Width||current.Height!=desc.Height)target.Reset();}
    if(!target){hr=raw->CreateRenderTarget(desc.Width,desc.Height,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&target,nullptr);if(FAILED(hr))return hr;}
    return raw->StretchRect(source,nullptr,target.Get(),nullptr,D3DTEXF_NONE);
}
// The copy surfaces belong to this process: the worker only reads the
// session's shared slots, so they can go whenever presentation stops, also
// when the stop itself failed. Kept past Stop(), they would be released by a
// static destructor during ExitProcess, where D3D9 waits for threads that are
// already gone (exit hang after a worker crash), and would block device Reset.
void DropFrameCopies()noexcept{fg_surface.Reset();fg_hudless_surface.Reset();fg_hudless_frame=0;}
// The policy's view of this process: frame context plus the runtime export.
class HostPresentation final:public On12Graphics::WorkerPresentationTarget {
public:
    bool SessionReady()override{return context&&context->ReconstructionReady();}
    bool Bound()override{return context&&context->FramePresentReady();}
    bool MarkExternal(HWND window,bool external)override{return PresentationQuery(window,external?1:0).size!=0;}
    std::uint32_t RuntimeReleases()override{return PresentationQuery().releases;}
    HRESULT Bind(HWND window,std::uint32_t generation,std::uint32_t flags,std::array<char,64>* provider)override{fg_last_present={};return context->InitializeFramePresent(window,generation,flags,fg_queue,provider);}
    HRESULT Control(std::uint32_t generation)override{return context->ControlFramePresent(generation);}
    HRESULT Present(float frame_ms,bool hudless)override{
        ComPtr<IDirect3DSurface9> back;auto hr=context->NativeDevice()->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back);if(SUCCEEDED(hr))hr=CopyFrame(back.Get(),fg_surface);if(FAILED(hr))return hr;
        return context->PresentCopy(fg_surface.Get(),hudless?fg_hudless_surface.Get():nullptr,frame_ms,250);}
    HRESULT Stop()override{const auto hr=context?context->StopFramePresent():S_OK;DropFrameCopies();return hr;}
    bool WorkerExited()override{return !context||context->FrameWorkerExited();}
};
HostPresentation host_presentation;
void ReleasePresentation()noexcept{presentation.Release(host_presentation);DropFrameCopies();}
// After the scene is composed, before the first UI draw: the HUD-less frame.
void CaptureHudless()noexcept{
    if(!presentation.WantsHudless()||!context)return;ComPtr<IDirect3DSurface9> back;
    if(SUCCEEDED(context->NativeDevice()->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back))&&SUCCEEDED(CopyFrame(back.Get(),fg_hudless_surface)))fg_hudless_frame=presents+1;
}
// Called on the owner thread inside Present after the UI, before D3D9 Present.
void FramePresent()noexcept{
    if(frame_limiter.Enabled()){std::uint32_t ignored=0;HWND window=context?FrameGenerationWindow(ignored):nullptr;frame_limiter.Wait(window);
        presentation.Resolve(frame_limiter.Current().refreshes!=0,frame_limiter.Current().generate);}
    else presentation.Resolve(false,false);
    const auto applied=Stats().reconstruction_applied;const bool inputs=applied!=fg_applied_seen;fg_applied_seen=applied;
    if(presentation.Active()){if(!inputs)++fg_off_frames;else if(!fg_continuous)++fg_resets;fg_continuous=inputs;}else fg_continuous=false;
    if(!presentation.Generation()&&presentation.Current()==On12Graphics::WorkerPresentation::State::Native)return;
    std::uint32_t reason=0;HWND window=context?FrameGenerationWindow(reason):nullptr;
    LARGE_INTEGER now{},frequency{};QueryPerformanceCounter(&now);QueryPerformanceFrequency(&frequency);
    const float frame_ms=fg_last_present.QuadPart&&frequency.QuadPart?static_cast<float>(1000.0*static_cast<double>(now.QuadPart-fg_last_present.QuadPart)/static_cast<double>(frequency.QuadPart)):16.7f;fg_last_present=now;
    presentation.Frame(host_presentation,window,reason,window&&IsIconic(window),frame_ms,fg_hudless_frame==presents);
}
void CameraMotionCommand()noexcept {
    struct Command{DWORD size=16,version=1,sequence=0,enabled=0;};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-camera-motion.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.enabled>4095||command.sequence<=camera_motion_sequence)return;
    // Bit 0 (1): skip static per-draw motion; bit 1 (2): camera motion in the
    // prepare pass; bit 2 (4): skip skinned per-draw motion too; bit 3 (8):
    // skip reactive and colour-motion draws (diagnostic); bit 4 (16): particle
    // difference mask; bit 5 (32): skip skinned draws with a repeated pose;
    // bit 6 (64): per-draw state cache; bit 7 (128): skip colour-motion draws;
    // bit 8 (256): no water coverage; bit 9 (512): keep per-draw motion for
    // wind-animated SpeedTree draws (their leaves move with a static camera);
    // bit 10 (1024): limit that to leaf-card programs; bit 11 (2048): reproject
    // far-plane (sky) pixels as directions instead of marking them current-only.
    // Play default: 471 (1|2|4|16|64|128|256).
    camera_motion_sequence=command.sequence;camera_motion_mode=command.enabled;draw_cache_enabled=(command.enabled&64)!=0;InvalidateDrawState();camera_motion_enabled=command.enabled==3;
}
void ReactiveExcludeCommand()noexcept {
    struct Command{DWORD size=48,version=1,sequence=0,enabled=0;std::array<unsigned char,32> pixel{};};Command command;
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\on12-reactive-exclude.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.size!=sizeof(command)||command.version!=1||command.enabled>1||command.sequence<=reactive_exclude_sequence)return;
    reactive_exclude_sequence=command.sequence;reactive_exclude_active=command.enabled!=0;reactive_excluded_pixel=command.pixel;
}
// Particle difference mask (camera_motion_mode bit 4 = 16): instead of one
// coverage re-render per particle draw, copy the main colour target at the
// first particle draw and again at the composite boundary, then write
// saturate(max|after-before| * gain) * particle_scale into the reactive mask
// (MAX blend) with one full-screen pass on the raw On12 device.
// "First particle draw" is the first unclassified blended draw after the last
// opaque one: blended ground decals outside the role table (Entity decals with
// bump or parallax mapping) come before all objects, and a snapshot kept from
// there marked everything drawn later as particles (45-61 % of some views).
HRESULT ParticleTargets(){
    if(particle_before_surface&&particle_after_surface&&particle_diff_shader)return S_OK;auto* raw=context->NativeDevice();
    auto hr=raw->CreateTexture(render_width,render_height,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&particle_before_texture,nullptr);
    if(SUCCEEDED(hr))hr=particle_before_texture->GetSurfaceLevel(0,&particle_before_surface);
    if(SUCCEEDED(hr))hr=raw->CreateTexture(render_width,render_height,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&particle_after_texture,nullptr);
    if(SUCCEEDED(hr))hr=particle_after_texture->GetSurfaceLevel(0,&particle_after_surface);
    if(SUCCEEDED(hr)){static const char source[]="sampler2D Before:register(s0);sampler2D After:register(s1);float4 P:register(c0);"
            "float4 main(float2 uv:TEXCOORD0):COLOR0{float3 d=abs(tex2D(After,uv).rgb-tex2D(Before,uv).rgb);return saturate(max(d.r,max(d.g,d.b))*P.x)*P.y;}";
        ComPtr<ID3DBlob> code,messages;hr=D3DCompile(source,sizeof(source)-1,"on12-particle-diff",nullptr,nullptr,"main","ps_3_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&messages);
        if(SUCCEEDED(hr))hr=raw->CreatePixelShader(static_cast<const DWORD*>(code->GetBufferPointer()),&particle_diff_shader);}
    if(FAILED(hr)){particle_before_surface.Reset();particle_after_surface.Reset();particle_before_texture.Reset();particle_after_texture.Reset();particle_diff_shader.Reset();}
    return hr;
}
void ParticleDiff()noexcept{
    if(particle_snapshot_frame!=presents+1||!reactive_colour||!reactive_surface)return;On12Graphics::On12Ticks particle_timer(particle_diff_ticks);
    try{auto* raw=context->NativeDevice();
        particle_diff_hr=raw->StretchRect(reactive_colour,nullptr,particle_after_surface.Get(),nullptr,D3DTEXF_NONE);if(FAILED(particle_diff_hr))return;
        // Save exactly the state this pass changes (a D3DSBT_ALL state block
        // copies the whole device state every frame).
        ComPtr<IDirect3DVertexShader9> saved_vs;ComPtr<IDirect3DPixelShader9> saved_ps;ComPtr<IDirect3DVertexDeclaration9> saved_declaration;DWORD saved_fvf=0;
        std::array<ComPtr<IDirect3DBaseTexture9>,2> saved_textures;std::array<std::array<DWORD,7>,2> saved_samplers{};float saved_constant[4]{};
        static constexpr D3DSAMPLERSTATETYPE sampler_states[7]{D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER,D3DSAMP_MIPFILTER,D3DSAMP_ADDRESSU,D3DSAMP_ADDRESSV,D3DSAMP_SRGBTEXTURE,D3DSAMP_ADDRESSW};
        ComPtr<IDirect3DVertexBuffer9> saved_stream;UINT saved_offset=0,saved_stride=0;raw->GetStreamSource(0,&saved_stream,&saved_offset,&saved_stride);
        raw->GetVertexShader(&saved_vs);raw->GetPixelShader(&saved_ps);raw->GetVertexDeclaration(&saved_declaration);raw->GetFVF(&saved_fvf);raw->GetPixelShaderConstantF(0,saved_constant,1);
        for(DWORD n=0;n<2;++n){raw->GetTexture(n,&saved_textures[n]);for(size_t k=0;k<7;++k)raw->GetSamplerState(n,sampler_states[k],&saved_samplers[n][k]);}
        std::array<ComPtr<IDirect3DSurface9>,4> targets;for(DWORD n=0;n<4;++n)raw->GetRenderTarget(n,&targets[n]);ComPtr<IDirect3DSurface9> depth;raw->GetDepthStencilSurface(&depth);D3DVIEWPORT9 viewport{};raw->GetViewport(&viewport);
        raw->SetRenderTarget(0,reactive_surface);for(DWORD n=1;n<4;++n)raw->SetRenderTarget(n,nullptr);raw->SetDepthStencilSurface(nullptr);
        D3DVIEWPORT9 full{0,0,render_width,render_height,0,1};raw->SetViewport(&full);
        raw->SetVertexShader(nullptr);raw->SetPixelShader(particle_diff_shader.Get());raw->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1);
        raw->SetTexture(0,particle_before_texture.Get());raw->SetTexture(1,particle_after_texture.Get());
        for(DWORD n=0;n<2;++n){raw->SetSamplerState(n,D3DSAMP_MINFILTER,D3DTEXF_POINT);raw->SetSamplerState(n,D3DSAMP_MAGFILTER,D3DTEXF_POINT);raw->SetSamplerState(n,D3DSAMP_MIPFILTER,D3DTEXF_NONE);
            raw->SetSamplerState(n,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);raw->SetSamplerState(n,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);raw->SetSamplerState(n,D3DSAMP_SRGBTEXTURE,FALSE);}
        const float scale=On12NativeMotion::GradeParticleScale(reactive_grade);const float parameters[4]{4.0f,scale,0,0};raw->SetPixelShaderConstantF(0,parameters,1);
        const std::pair<D3DRENDERSTATETYPE,DWORD> states[]{{D3DRS_ZENABLE,FALSE},{D3DRS_ZWRITEENABLE,FALSE},{D3DRS_ALPHATESTENABLE,FALSE},{D3DRS_CULLMODE,D3DCULL_NONE},{D3DRS_STENCILENABLE,FALSE},
            {D3DRS_SCISSORTESTENABLE,FALSE},{D3DRS_COLORWRITEENABLE,0xf},{D3DRS_ALPHABLENDENABLE,TRUE},{D3DRS_BLENDOP,D3DBLENDOP_MAX},{D3DRS_SRCBLEND,D3DBLEND_ONE},{D3DRS_DESTBLEND,D3DBLEND_ONE},
            {D3DRS_SEPARATEALPHABLENDENABLE,FALSE},{D3DRS_SRGBWRITEENABLE,FALSE},{D3DRS_FOGENABLE,FALSE},{D3DRS_CLIPPLANEENABLE,0}};
        std::array<DWORD,std::size(states)> saved_states{};for(size_t n=0;n<std::size(states);++n)raw->GetRenderState(states[n].first,&saved_states[n]);
        for(const auto& state:states)raw->SetRenderState(state.first,state.second);
        struct Vertex{float x,y,z,w,u,v;};const float w=static_cast<float>(render_width),h=static_cast<float>(render_height);
        const Vertex quad[4]{{-.5f,-.5f,0,1,0,0},{w-.5f,-.5f,0,1,1,0},{-.5f,h-.5f,0,1,0,1},{w-.5f,h-.5f,0,1,1,1}};
        particle_diff_hr=raw->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex));
        for(size_t n=0;n<std::size(states);++n)raw->SetRenderState(states[n].first,saved_states[n]);
        for(DWORD n=0;n<2;++n){raw->SetTexture(n,saved_textures[n].Get());for(size_t k=0;k<7;++k)raw->SetSamplerState(n,sampler_states[k],saved_samplers[n][k]);}
        raw->SetPixelShaderConstantF(0,saved_constant,1);raw->SetVertexShader(saved_vs.Get());raw->SetPixelShader(saved_ps.Get());
        if(saved_declaration)raw->SetVertexDeclaration(saved_declaration.Get());else raw->SetFVF(saved_fvf);
        raw->SetStreamSource(0,saved_stream.Get(),saved_offset,saved_stride);   // DrawPrimitiveUP resets stream 0
        for(DWORD n=0;n<4;++n)raw->SetRenderTarget(n,targets[n].Get());raw->SetDepthStencilSurface(depth.Get());raw->SetViewport(&viewport);
        if(SUCCEEDED(particle_diff_hr))++particle_diff_frames;
    }catch(...){particle_diff_hr=E_OUTOFMEMORY;}
}
void ReactiveAttributionReport()noexcept{
    if(reactive_attribution.empty())return;
    try{std::ostringstream text;text<<"{\"format\":\"s7-on12-reactive-attribution-v1\",\"presents\":"<<presents<<",\"pairs\":[";bool comma=false;
        for(const auto& [key,stat]:reactive_attribution){if(comma)text<<',';comma=true;
            text<<"{\"key\":\""<<key<<"\",\"draws\":"<<stat.draws<<",\"blend\":"<<(stat.blend?"true":"false")<<",\"src\":"<<stat.src<<",\"dst\":"<<stat.dst
                <<",\"op\":"<<stat.op<<",\"alpha_test\":"<<stat.alpha_test<<",\"role\":"<<stat.role<<"}";}
        text<<"]}\n";const auto bytes=text.str();const auto path=directory+L"\\on12-reactive-attribution.private.json",temporary=path+L".tmp";
        HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)return;
        DWORD written=0;const bool ok=WriteFile(file,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr)&&written==bytes.size();CloseHandle(file);
        if(ok)MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING);}catch(...){}
}
void SceneCaptureCommand()noexcept {
    if(!automatic_continuous||!automatic_continuous_desired||!context||!context->ReconstructionReady())return;
    On12Graphics::SceneCaptureCommand command;MotionAssetFile file;
    file.value=CreateFileW((directory+L"\\on12-scene-capture.private.command").c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    if(!GetFileInformationByHandle(file.value,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||!GetFileSizeEx(file.value,&size)||size.QuadPart!=sizeof(command)
        ||!ReadFile(file.value,&command,sizeof(command),&read,nullptr)||read!=sizeof(command)||command.sequence<=automatic_sequence)return;
    if(scene_burst.Arm(command,reconstruction_device_generation)){scene_captured_frames=0;scene_capture_hr=S_FALSE;}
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
void MotionPoseEnd() noexcept {
    if(!motion_pose||!motion_pose->End())return;
    try{const auto header=motion_pose->Header();const auto path=directory+L"\\on12-motion-pose-"+std::to_wstring(header.sequence)+L".private.bin",temporary=path+L".tmp";
        if(!Parents(temporary.c_str()))return;
        HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);if(file==INVALID_HANDLE_VALUE)return;
        BY_HANDLE_FILE_INFORMATION info{};DWORD bytes=0;const auto& records=motion_pose->Records();const auto data_bytes=static_cast<DWORD>(records.size()*sizeof(On12Graphics::MotionPoseRecord));
        const bool good=GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&WriteFile(file,&header,sizeof(header),&bytes,nullptr)&&bytes==sizeof(header)
            &&(!data_bytes||(WriteFile(file,records.data(),data_bytes,&bytes,nullptr)&&bytes==data_bytes));CloseHandle(file);
        if(good&&MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING)&&motion_lifetimes.size()==records.size()){
            const auto identities=directory+L"\\on12-motion-lifetimes-"+std::to_wstring(header.sequence)+L".private.bin",pending=identities+L".tmp";
            HANDLE output=CreateFileW(pending.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);if(output==INVALID_HANDLE_VALUE)return;
            const DWORD metadata[]={16,1,header.sequence,header.records};const auto token_bytes=static_cast<DWORD>(motion_lifetimes.size()*sizeof(std::uint64_t));
            const bool written=GetFileInformationByHandle(output,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&WriteFile(output,metadata,sizeof(metadata),&bytes,nullptr)&&bytes==sizeof(metadata)
                &&(!token_bytes||(WriteFile(output,motion_lifetimes.data(),token_bytes,&bytes,nullptr)&&bytes==token_bytes));CloseHandle(output);
            if(written)MoveFileExW(pending.c_str(),identities.c_str(),MOVEFILE_REPLACE_EXISTING);
        }
    }catch(...){motion_pose->Stop();}
}
void TemporalDepthCapture(){
    auto result=temporal_inputs.Depth();
    ComPtr<IDirect3DBaseTexture9> base;ComPtr<IDirect3DTexture9> texture;
    auto* native=context->NativeDevice();result.result=native->GetTexture(0,&base);
    if(SUCCEEDED(result.result))result.result=base?base.As(&texture):D3DERR_NOTFOUND;
    On12Graphics::R32DepthCapture pixels;
    if(SUCCEEDED(result.result))result.result=On12Graphics::ReadR32Depth(native,texture.Get(),pixels);
    if(SUCCEEDED(result.result)){
        result.width=pixels.width;result.height=pixels.height;result.finite=pixels.finite;result.interior=pixels.interior;result.minimum=pixels.minimum;result.maximum=pixels.maximum;
        On12Graphics::TemporalDepthHeader header;header.width=pixels.width;header.height=pixels.height;header.frame=result.frame;header.normalized_depth_scale=result.scale;
        const auto path=directory+L"\\on12-temporal-depth-"+std::to_wstring(temporal_inputs.Sequence())+L".private.bin";
        const bool parents=Parents(path.c_str());
        HANDLE file=parents?CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr):INVALID_HANDLE_VALUE;
        if(file==INVALID_HANDLE_VALUE)result.result=parents?HRESULT_FROM_WIN32(GetLastError()):E_ACCESSDENIED;
        else{DWORD bytes=0;const DWORD count=static_cast<DWORD>(pixels.pixels.size()*sizeof(float));
            const bool written=WriteFile(file,&header,sizeof(header),&bytes,nullptr)&&bytes==sizeof(header)&&WriteFile(file,pixels.pixels.data(),count,&bytes,nullptr)&&bytes==count;
            const DWORD error=GetLastError();CloseHandle(file);result.written=written;if(!written)result.result=HRESULT_FROM_WIN32(error?error:ERROR_WRITE_FAULT);
        }
    }
    temporal_inputs.DepthResult(result);
}
void TemporalInputCapture(IDirect3DDevice9* d,bool ui) noexcept {
    if(!temporal_inputs.Active())return;
    Guard guard;
    try {
        auto read=[&]{On12Graphics::TemporalBoundaryInputs value;value.logical=On12Graphics::ReadTemporalDeviceInputs(d);
            value.physical=On12Graphics::ReadTemporalDeviceInputs(context->NativeDevice());
            if(native_temporal&&native_temporal->Scope().Ready()){
                const auto& scope=native_temporal->Scope();const auto jitter=scope.Jitter();value.jitter_for_frame=scope.Enabled();value.jitter_x=jitter[0];value.jitter_y=jitter[1];
                On12NativeTemporal::Query q;value.native_query=scope.Snapshot(q);if(SUCCEEDED(value.native_query))value.native_shifted_resolves=q.shifted_resolves;
            }
            if(projection_jitter&&projection_jitter->Ready()){
                const auto jitter=projection_jitter->Jitter();const auto stats=projection_jitter->Stats();
                value.jitter_for_frame=projection_jitter->Enabled();value.jitter_x=jitter[0];value.jitter_y=jitter[1];
                value.projection_applies=stats.applied;value.projection_restores=stats.restored;
                value.projection_verified_frame=stats.verified_frame;value.projection_verified_banks=stats.verified_banks;value.projection_readback=stats.readback_result;
            }return value;};
        if(!ui){if(temporal_inputs.Composite(presents+1,read)&&temporal_inputs.BeginDepth(presents+1))TemporalDepthCapture();return;}
        if(!temporal_inputs.Ui(presents+1,read))return;
        std::ostringstream out;temporal_inputs.Json(out);const auto bytes=out.str();
        const auto path=directory+L"\\on12-temporal-inputs.private.json",temporary=path+L".tmp";
        if(!Parents(temporary.c_str()))return;
        HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file==INVALID_HANDLE_VALUE)return;
        BY_HANDLE_FILE_INFORMATION info{};DWORD count=0;
        const bool written=GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)
            &&bytes.size()<128*1024&&WriteFile(file,bytes.data(),static_cast<DWORD>(bytes.size()),&count,nullptr)&&count==bytes.size();CloseHandle(file);
        if(written)MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING);
    }catch(...){temporal_inputs.Invalidate();}
}
template<class T> T SceneOriginal(UINT slot){return reinterpret_cast<T>(scene_original[slot]);}
bool SceneOwn(IDirect3DDevice9* d){return scene&&d==admitted&&!internal&&!stopped&&GetCurrentThreadId()==owner;}
__declspec(noinline) void ObserveMotionPose(IDirect3DDevice9* d,const On12Graphics::MotionPoseKey& draw_key)noexcept{
    if(!motion_pose||!motion_pose->CanObserve()||!SceneOwn(d)||scene->Ui()||!boundary->Geometry())return;
    Guard guard;Scope scope;
    try{
        On12Graphics::MotionPoseRecord key;key.kind=draw_key.kind;key.primitive=draw_key.primitive;key.base_vertex=draw_key.base_vertex;
        key.minimum=draw_key.minimum;key.vertices=draw_key.vertices;key.start=draw_key.start;key.primitives=draw_key.primitives;
        auto* raw=context->NativeDevice();ComPtr<IDirect3DSurface9> target;D3DSURFACE_DESC desc{};
        if(!raw||FAILED(raw->GetRenderTarget(0,&target))||!target||FAILED(target->GetDesc(&desc))||desc.Format!=D3DFMT_R32F||desc.Width!=render_width||desc.Height!=render_height)return;
        ComPtr<IDirect3DVertexShader9> vs;ComPtr<IDirect3DPixelShader9> ps;
        if(FAILED(d->GetVertexShader(&vs))||!motion_pose->Skinning(vs.Get()))return;
        d->GetPixelShader(&ps);key.vertex_shader=reinterpret_cast<std::uintptr_t>(vs.Get());key.pixel_shader=reinterpret_cast<std::uintptr_t>(ps.Get());
        std::uint64_t lifetime=0;const bool observed=motion_pose->Observe(key,[&](On12Graphics::MotionPoseRecord& record){
            if(FAILED(projection_jitter->GetConstants(0,record.constants.data(),256))||FAILED(d->GetVertexShaderConstantI(0,record.integers.data(),16))
                ||FAILED(d->GetVertexShaderConstantB(0,record.booleans.data(),16)))return false;
            ComPtr<IDirect3DVertexBuffer9> vertices;ComPtr<IDirect3DIndexBuffer9> indices;UINT offset=0,stride=0,frequency=0;
            if(SUCCEEDED(d->GetStreamSource(0,&vertices,&offset,&stride))&&vertices){D3DVERTEXBUFFER_DESC info{};
                record.vertex_buffer=reinterpret_cast<std::uintptr_t>(vertices.Get());record.offset=offset;record.stride=stride;
                if(SUCCEEDED(vertices->GetDesc(&info))){record.vb_usage=info.Usage;record.vb_bytes=info.Size;}}
            if(SUCCEEDED(d->GetStreamSourceFreq(0,&frequency)))record.frequency=frequency;
            if(SUCCEEDED(d->GetIndices(&indices))&&indices){D3DINDEXBUFFER_DESC info{};record.index_buffer=reinterpret_cast<std::uintptr_t>(indices.Get());if(SUCCEEDED(indices->GetDesc(&info)))record.index_format=info.Format;}
            using Stack=void(WINAPI*)(PULONG_PTR,PULONG_PTR);const auto stack=reinterpret_cast<Stack>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"GetCurrentThreadStackLimits"));
            ULONG_PTR low=0,high=0;if(stack)stack(&low,&high);
            auto describe=[&](std::uint64_t source,std::uint32_t& type,std::uint32_t& local){if(!source)return;MEMORY_BASIC_INFORMATION info{};
                if(VirtualQuery(reinterpret_cast<void*>(static_cast<std::uintptr_t>(source)),&info,sizeof(info))==sizeof(info))type=info.Type;
                local=source>=low&&source<high?1u:0u;};
            describe(record.source,record.source_type,record.source_stack);describe(record.bone_source,record.bone_source_type,record.bone_source_stack);
            if(doodad_lifetimes)lifetime=doodad_lifetimes->Resolve(static_cast<std::uintptr_t>(record.source),record.constants.data()+68*4);
            if(motion_binding_ready&&motion_bindings){
                ComPtr<IDirect3DVertexShader9> physical_vertex;ComPtr<IDirect3DPixelShader9> physical_pixel;
                motion_binding_hr=raw->GetVertexShader(&physical_vertex);if(SUCCEEDED(motion_binding_hr))motion_binding_hr=raw->GetPixelShader(&physical_pixel);
                if(SUCCEEDED(motion_binding_hr)){const On12Graphics::MotionShaderBinding* candidate=nullptr;motion_binding_hr=motion_bindings->Resolve(physical_vertex.Get(),physical_pixel.Get(),candidate);}
            }
            return true;
        });
        if(observed)motion_lifetimes.push_back(lifetime);
    }catch(...){motion_pose->Stop();}
}
void ReactiveProbeEnd()noexcept {
    if(!reactive_probe||!reactive_probe->End())return;
    try{std::ostringstream report;reactive_probe->Json(report);const auto data=report.str();if(data.size()>On12Graphics::ReactiveProbe::MaxReportBytes)return;
        const auto path=directory+L"\\on12-reactive-inputs-"+std::to_wstring(reactive_probe->Sequence())+L".private.json",temporary=path+L".tmp";
        if(!Parents(temporary.c_str()))return;HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file==INVALID_HANDLE_VALUE)return;BY_HANDLE_FILE_INFORMATION info{};DWORD bytes=0;
        const bool valid=GetFileInformationByHandle(file,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)
            &&WriteFile(file,data.data(),static_cast<DWORD>(data.size()),&bytes,nullptr)&&bytes==data.size();CloseHandle(file);
        if(valid)MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING);
    }catch(...){reactive_probe->Stop();}
}
void ReactiveEnd()noexcept {
    reactive_ready_frame=reactive_pixels=reactive_bad_pixels=0;if(!reactive_enabled||!reactive_initialized||!reactive_texture)return;
    try {
        ++automatic_pixel_readbacks;On12Graphics::R32DepthCapture capture;reactive_hr=On12Graphics::ReadR32Depth(context->NativeDevice(),reactive_texture,capture);
        if(FAILED(reactive_hr))return;
        // Graded coverage legitimately writes values between 0 and 1.
        const bool graded=(reactive_grade&On12NativeMotion::GradedReactive)!=0;
        for(const auto value:capture.pixels){if(!std::isfinite(value)||value<0||value>1||(!graded&&value!=0&&value!=1))++reactive_bad_pixels;else if(value>0)++reactive_pixels;}
        struct Header {DWORD size=32,version=1,width=0,height=0;std::uint64_t frame=0;DWORD sequence=0,reserved=0;};static_assert(sizeof(Header)==32,"Reactive capture ABI");
        Header header;header.width=render_width;header.height=render_height;header.frame=presents+1;header.sequence=SceneCaptureSequence();
        const auto path=directory+L"\\on12-reactive-mask-"+std::to_wstring(header.sequence)+L"-"+std::to_wstring(header.frame)+L".private.bin";
        if(!Parents(path.c_str())){reactive_hr=E_ACCESSDENIED;return;}MotionAssetFile output;
        output.value=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);DWORD bytes=0;
        if(output.value==INVALID_HANDLE_VALUE||!WriteFile(output.value,&header,sizeof(header),&bytes,nullptr)||bytes!=sizeof(header)
            ||!WriteFile(output.value,capture.pixels.data(),static_cast<DWORD>(capture.pixels.size()*4),&bytes,nullptr)||bytes!=capture.pixels.size()*4){reactive_hr=E_FAIL;return;}
        if(reactive_selection.Selected()&&!reactive_bad_pixels&&automatic_history.frame_valid&&automatic_history.ready_frame==header.frame
            &&NativeFrameBalanced()&&automatic_delivery.queued==automatic_delivery.consumed)reactive_ready_frame=header.frame;
    }catch(...){reactive_hr=E_OUTOFMEMORY;reactive_selection.Invalidate();}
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
        reactive_selection_last_mismatch=reactive_selection.AnchorCameraMismatch();reactive_selection_last_selected=reactive_selection.Selected()?1:0;reactive_selection_last_missed=reactive_selection.EarlyMissed();reactive_selection.Begin(presents+1);reactive_ready_frame=0;
        if(reactive_surface){reactive_hr=context->NativeDevice()->ColorFill(reactive_surface,nullptr,0);if(FAILED(reactive_hr))reactive_selection.Invalidate();}}
    if(reactive_probe)reactive_probe->Begin(presents+1);
    if(motion_pose)motion_pose->Begin(presents+1);
    if(projection_jitter){const auto phases=context&&context->ReconstructionReady()?On12Graphics::Temporal::UpscaleJitterPhases(render_width,render_height,output_width,output_height):8u;
        const bool jitter_allowed=temporal_reject_run<120||(presents%240)<16;if(!jitter_allowed)++jitter_suspended_frames;
        const bool hold=pacing_camera_still&&jitter_sequence&&projection_jitter_remaining==0;pacing_camera_still=false;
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
template<class Call> HRESULT SceneAccess(Call call){Guard guard;Scope scope;try{return call();}catch(...){failure=403;return E_OUTOFMEMORY;}}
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
HRESULT STDMETHODCALLTYPE SceneVertex(IDirect3DDevice9* d,IDirect3DVertexShader9* shader){++shader_generation;const HRESULT hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DVertexShader9*)>(92)(d,shader);if(SUCCEEDED(hr)&&SceneOwn(d)&&!boundary->CachedVertex(shader))SceneAccess([&]{boundary->Vertex(shader);return S_OK;});return hr;}
HRESULT STDMETHODCALLTYPE ScenePixel(IDirect3DDevice9* d,IDirect3DPixelShader9* shader){++shader_generation;const HRESULT hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DPixelShader9*)>(107)(d,shader);if(SUCCEEDED(hr)&&SceneOwn(d)&&!boundary->CachedPixel(shader))SceneAccess([&]{boundary->Pixel(shader);return S_OK;});return hr;}
HRESULT STDMETHODCALLTYPE SceneSetConstants(IDirect3DDevice9* d,UINT first,const float* values,UINT count){
    const auto caller=reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    if(SceneOwn(d)&&projection_jitter)return SceneAccess([&]{const auto hr=projection_jitter->SetConstants(first,values,count,scene->Suspended());
        if(SUCCEEDED(hr)&&motion_pose&&motion_pose->Enabled()&&!scene->Suspended())motion_pose->Upload(first,values,count,caller);return hr;});
    if(d==admitted&&!internal&&projection_jitter&&GetCurrentThreadId()!=owner)projection_jitter->ForeignMutation();
    if(d==admitted&&!internal&&motion_pose&&GetCurrentThreadId()!=owner)motion_pose->ForeignUpdate();
    return SceneOriginal<On12Graphics::ProjectionJitter::Set>(94)(d,first,values,count);
}
HRESULT STDMETHODCALLTYPE SceneGetConstants(IDirect3DDevice9* d,UINT first,float* values,UINT count){
    if(SceneOwn(d)&&projection_jitter)return SceneAccess([&]{return projection_jitter->GetConstants(first,values,count);});
    return SceneOriginal<On12Graphics::ProjectionJitter::Get>(95)(d,first,values,count);
}
bool GameTemporalInput(On12Graphics::TemporalSceneSettings& input){
    const auto frame=presents+1;
    if(!temporal_frame_active)return false;
    const auto reject=[&]{++temporal_skipped;temporal_hr=S_FALSE;return false;};
    // Diagnostic: which input condition rejected the last temporal frame.
    temporal_reject_reason=(!automatic_depth||!temporal_static_surface||!reactive_surface||!automatic_surface?1u:0u)|(!temporal_camera_valid||temporal_camera_frame!=frame?2u:0u)
        |(FAILED(automatic_hr)||FAILED(reactive_hr)?4u:0u)|(automatic_history.ready_frame!=frame?8u:0u)|(!automatic_history.frame_valid?16u:0u)|(reactive_ready_frame!=frame?32u:0u)
        |(!NativeFrameBalanced()?64u:0u)|((!automatic_continuous_desired&&(automatic_bad_pixels||reactive_bad_pixels))||automatic_delivery.queued!=automatic_delivery.consumed?128u:0u)
        |(automatic_projection_stats.verified_frame!=frame||!(automatic_projection_stats.verified_banks&1)||automatic_projection_stats.readback_result!=S_OK?256u:0u)
        |(automatic_projection_stats.applied!=automatic_projection_stats.restored?512u:0u);
    if(temporal_reject_reason){for(size_t n=0;n<temporal_reject_counts.size();++n)if(temporal_reject_reason&(1u<<n))++temporal_reject_counts[n];++temporal_reject_run;return reject();}
    temporal_reject_run=0;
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
HRESULT CaptureSceneImage(IDirect3DSurface9* surface,const wchar_t* label){
    if(!surface)return E_POINTER;auto* native=context->NativeDevice();D3DSURFACE_DESC desc{};auto hr=surface->GetDesc(&desc);if(FAILED(hr))return hr;
    if((desc.Format!=D3DFMT_A8R8G8B8&&desc.Format!=D3DFMT_X8R8G8B8&&desc.Format!=D3DFMT_R32F)||!desc.Width||!desc.Height||desc.Width>4096||desc.Height>4096)return On12Graphics::On12Invalid(900000+__LINE__);
    ComPtr<IDirect3DSurface9> copy;hr=native->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr);if(FAILED(hr))return hr;
    ++automatic_pixel_readbacks;hr=native->GetRenderTargetData(surface,copy.Get());if(FAILED(hr))return hr;D3DLOCKED_RECT lock{};hr=copy->LockRect(&lock,nullptr,D3DLOCK_READONLY);if(FAILED(hr))return hr;
    std::vector<unsigned char> pixels;try{pixels.resize(static_cast<size_t>(desc.Width)*desc.Height*4);}catch(...){copy->UnlockRect();return E_OUTOFMEMORY;}
    if(!lock.pBits||lock.Pitch<static_cast<INT>(desc.Width*4)){copy->UnlockRect();return E_UNEXPECTED;}
    for(UINT y=0;y<desc.Height;++y)std::memcpy(pixels.data()+static_cast<size_t>(y)*desc.Width*4,static_cast<const unsigned char*>(lock.pBits)+static_cast<size_t>(y)*lock.Pitch,desc.Width*4);
    hr=copy->UnlockRect();if(FAILED(hr))return hr;
    struct Header{DWORD size=32,version=1,width=0,height=0;std::uint64_t frame=0;DWORD sequence=0,format=0;};static_assert(sizeof(Header)==32,"Scene colour capture ABI");
    Header header;header.width=desc.Width;header.height=desc.Height;header.frame=presents+1;header.sequence=SceneCaptureSequence();header.format=static_cast<DWORD>(desc.Format);
    const auto path=directory+L"\\"+label+L"-"+std::to_wstring(header.sequence)+L"-"+std::to_wstring(header.frame)+L".private.bin";
    if(!Parents(path.c_str()))return E_ACCESSDENIED;MotionAssetFile output;DWORD bytes=0;
    output.value=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    return output.value!=INVALID_HANDLE_VALUE&&WriteFile(output.value,&header,sizeof(header),&bytes,nullptr)&&bytes==sizeof(header)
        &&WriteFile(output.value,pixels.data(),static_cast<DWORD>(pixels.size()),&bytes,nullptr)&&bytes==pixels.size()?S_OK:E_FAIL;
}
HRESULT CaptureSceneMetadata(std::uint64_t previous_frame,bool applied,bool reused,bool sdk,unsigned phases,const std::array<float,2>& jitter,const On12Graphics::Temporal::Parameters& quality,bool current_source_captured,float reference_antialiasing){
    std::ostringstream text;text.imbue(std::locale::classic());text<<std::setprecision(9)
        <<"{\"format\":\"s7-on12-scene-frame-v"<<(sdk?2:1)<<"\",\"sequence\":"<<SceneCaptureSequence()<<",\"frame\":"<<presents+1
        <<",\"epoch\":"<<automatic_epoch<<",\"previous_frame\":"<<previous_frame<<",\"render_size\":["<<render_width<<","<<render_height
        <<"],\"output_size\":["<<output_width<<","<<output_height<<"],\"jitter\":["<<jitter[0]<<","<<jitter[1]
        <<"],\"output_unjittered\":true,\"current_source_captured\":"<<(current_source_captured?"true":"false")<<",\"spatial_reference_antialiasing\":"<<reference_antialiasing
        <<",\"taa_applied\":"<<(applied?"true":"false")<<",\"taa_reused\":"<<(reused?"true":"false")
        <<",\"depth_scale\":"<<temporal_depth_scale<<",\"depth_threshold\":["<<quality.depth_relative<<","<<quality.depth_absolute<<"],\"camera\":[";
    for(size_t n=0;n<temporal_camera.size();++n)text<<(n?",":"")<<temporal_camera[n];text<<"]";
    if(sdk){const auto stats=context->ReconstructionStats();text<<",\"sdk_applied\":true,\"sdk_submitted\":"<<stats.submitted
        <<",\"sdk_generation\":"<<reconstruction_device_generation<<",\"sdk_command_sequence\":"<<reconstruction_accepted_sequence
        <<",\"jitter_phases\":"<<phases<<",\"fallback_antialiasing\":"<<reconstruction_fallback_antialiasing<<",\"warmup_frames\":"<<(scene_burst.Current(presents+1)?scene_burst.warmup:0)<<",\"sdk_provider\":\"";
        for(char c:stats.provider){if(!c)break;if(c=='"'||c=='\\')text<<'\\';if(static_cast<unsigned char>(c)>=32)text<<c;}text<<"\"";}
    text<<",\"colour_motion_enabled\":"<<(colour_motion_enabled?"true":"false")<<",\"colour_motion_sequence\":"<<colour_motion_sequence<<",\"colour_motion_submitted\":"<<colour_motion_submitted;
    text<<",\"static_blend_enabled\":"<<(static_blend_enabled?"true":"false")<<",\"static_blend_sequence\":"<<static_blend_sequence;
    text<<",\"reactive_grade\":"<<reactive_grade;
    text<<"}\n";
    const auto bytes=text.str();const auto path=directory+L"\\on12-scene-frame-"+std::to_wstring(SceneCaptureSequence())+L"-"+std::to_wstring(presents+1)+L".private.json";
    if(!Parents(path.c_str()))return E_ACCESSDENIED;MotionAssetFile output;DWORD written=0;
    output.value=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    return output.value!=INVALID_HANDLE_VALUE&&WriteFile(output.value,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr)&&written==bytes.size()?S_OK:E_FAIL;
}
HRESULT SceneBeforeDraw(IDirect3DDevice9* d){
    if(!SceneOwn(d)||!scene->Active()||scene->Suspended())return S_OK;
    if(!scene->Safe()||!context->SafeForD3D9())return D3DERR_DEVICELOST;
    if(projection_jitter){
        const auto viewport=scene->PhysicalViewport();
        projection_jitter_hr=SceneAccess([&]{return projection_jitter->BeforeDraw(scene->Ui()?0:boundary->ProjectionRegister(),viewport.Width,viewport.Height);});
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
    if(role==On12Graphics::SceneBoundary::Role::Composite){SceneAccess([&]{ParticleDiff();return S_OK;});TemporalInputCapture(d,false);return S_OK;}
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
            if(scene_light_frame==presents+1)reconstructed.light=&scene_light;}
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
        HRESULT hr=scene->BeginUi(quality,use_temporal?&temporal:nullptr,use_reconstruction?&reconstructed:nullptr,spatial_jitter[0],spatial_jitter[1]);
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
void NativeMailboxBeforeDraw(IDirect3DDevice9* d)noexcept {
    if(AutomaticActive()||!mailbox_remaining||!native_mailbox||!native_mailbox->Ready()||!motion_pose||!motion_pose->Enabled()||!motion_pose->CanObserve()
        ||!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui()||!boundary->Geometry()||mailbox_frame_markers>=128)return;
    Guard guard;Scope scope;
    try{auto* raw=context->NativeDevice();ComPtr<IDirect3DSurface9> target;D3DSURFACE_DESC description{};ComPtr<IDirect3DVertexShader9> vertex;
        if(!raw||FAILED(raw->GetRenderTarget(0,&target))||!target||FAILED(target->GetDesc(&description))||description.Format!=D3DFMT_R32F||description.Width!=render_width||description.Height!=render_height
            ||FAILED(raw->GetVertexShader(&vertex))||!motion_pose->Skinning(vertex.Get()))return;
        mailbox_hr=native_mailbox->Mark(presents+1);++mailbox_frame_markers;
    }catch(...){mailbox_hr=E_OUTOFMEMORY;mailbox_remaining=0;}
}
// The per-draw hooks share one floating-point state save when any of them is
// active (each Guard saves and restores 512 bytes of FPU/SSE state).
bool draw_guarded=false;
void ReactiveProbeObserve(IDirect3DDevice9* d)noexcept;void AutomaticBeforeDraw(IDirect3DDevice9* d)noexcept;void ReactiveBeforeDraw(IDirect3DDevice9* d)noexcept;
void DrawHooks(IDirect3DDevice9* d)noexcept{
    if(AutomaticActive()&&automatic_motion){Guard guard;draw_guarded=true;ReactiveProbeObserve(d);AutomaticBeforeDraw(d);ReactiveBeforeDraw(d);draw_guarded=false;}
    else{ReactiveProbeObserve(d);AutomaticBeforeDraw(d);ReactiveBeforeDraw(d);}
}
void ReactiveProbeObserve(IDirect3DDevice9* d)noexcept {
    if(!reactive_probe||!reactive_probe->Active()||!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui())return;
    Guard guard;Scope scope;reactive_probe->Observe(d,context->NativeDevice(),boundary->Geometry(),boundary->ProjectionRegister());
}
void AutomaticBeforeDraw(IDirect3DDevice9* d)noexcept {
    if(!AutomaticActive()||!automatic_motion||!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui()||!boundary->Geometry())return;
    std::optional<Guard> guard;if(!draw_guarded)guard.emplace();Scope scope;
    try {IDirect3DSurface9* current_target=nullptr;D3DSURFACE_DESC desc{};
        if(!CachedTarget(current_target,desc)||desc.Format!=D3DFMT_R32F||desc.Width!=render_width||desc.Height!=render_height)return;
        const Bound<IDirect3DSurface9> target{current_target};
        On12Graphics::ShaderPose pose;std::uint64_t object=0;Bound<IDirect3DVertexShader9> shader;Bound<IDirect3DPixelShader9> unused_pixel;bool skinned=false;
        if(!projection_jitter){automatic_hr=E_FAIL;automatic_remaining=0;automatic_continuous=false;return;}
        // Object classification needs the application's CTAB metadata; the
        // physical runtime shader may retain only executable instructions.
        bool wind=false;
        if(motion_pose&&motion_pose->Enabled()&&doodad_lifetimes&&CachedShaders(d,shader,unused_pixel)){const auto kind=motion_pose->Classify(shader.Get());
            if(kind&1){++automatic_skinned_draws;skinned=true;}else if((kind&2)&&(camera_motion_mode&512)&&(!(camera_motion_mode&1024)||(kind&4))){++automatic_wind_draws;wind=true;}}
        // Static draws in camera-motion mode need only the camera (c12-c15) and
        // depth scale (c17); skip copying the full constant pose for them.
        const bool full_pose=!(camera_motion_mode&1)||(skinned&&!(camera_motion_mode&4))||wind||camera_motion_opened_frame!=presents+1;
        if(full_pose?(FAILED(projection_jitter->GetConstants(0,pose.floats.data(),256))||FAILED(d->GetVertexShaderConstantI(0,pose.integers.data(),16))||FAILED(d->GetVertexShaderConstantB(0,pose.booleans.data(),16)))
            :FAILED(projection_jitter->GetConstants(12,pose.floats.data()+48,6))){automatic_hr=E_FAIL;automatic_remaining=0;automatic_continuous=false;return;}
        if(skinned&&motion_pose->WorldUploadSerial()!=automatic_world_upload){automatic_world_upload=motion_pose->WorldUploadSerial();object=doodad_lifetimes->Resolve(motion_pose->WorldSource(),pose.floats.data()+68*4);}
        if(object)++automatic_object_tags;
        const auto jitter=projection_jitter->Enabled()?projection_jitter->Jitter():std::array<float,2>{0,0};
        if(automatic_continuous&&automatic_depth&&automatic_depth.Get()!=target.Get()&&temporal_camera_frame==0){++automatic_epoch;temporal_previous_frame=0;}
        bool per_draw=full_pose;
        if(per_draw&&skinned&&(camera_motion_mode&32)&&(camera_motion_mode&1)&&camera_motion_opened_frame==presents+1){
            if(skinned_pose_frame!=presents+1){if(skinned_pose_frame+1==presents+1)skinned_previous.swap(skinned_current);else skinned_previous.clear();skinned_current.clear();skinned_pose_frame=presents+1;}
            const auto hash=PoseHash(pose.floats.data(),shader.Get());if(skinned_current.size()<65536)skinned_current.insert(hash);
            if(skinned_previous.count(hash)){per_draw=false;++skinned_static_skipped;}}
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
                std::memcpy(camera.data(),pose.floats.data()+12*4,sizeof(camera));reactive_selection.Depth(camera);}
        }else {automatic_remaining=0;automatic_continuous=false;}
    }catch(...){automatic_hr=E_OUTOFMEMORY;automatic_remaining=0;automatic_continuous=false;}
}
void ReactiveBeforeDraw(IDirect3DDevice9* d)noexcept {
    if(!reactive_enabled||!AutomaticActive()||!automatic_motion||!reactive_probe||!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui())return;
    std::optional<Guard> guard;if(!draw_guarded)guard.emplace();Scope scope;
    try {
        IDirect3DSurface9* current_target=nullptr;D3DSURFACE_DESC desc{};D3DVIEWPORT9 viewport{};
        if(!CachedTarget(current_target,desc)||!CachedViewport(viewport)){reactive_selection.Invalidate();return;}
        if((desc.Format!=D3DFMT_A8R8G8B8&&desc.Format!=D3DFMT_X8R8G8B8)||desc.Width!=render_width||desc.Height!=render_height
            ||desc.MultiSampleType!=D3DMULTISAMPLE_NONE||viewport.X||viewport.Y||viewport.Width!=render_width||viewport.Height!=render_height)return;
        // Per shader pair: executable keys, decoded key bytes and source role,
        // cached by the (referenced) shader objects instead of recomputed per draw.
        Bound<IDirect3DVertexShader9> current_vs;Bound<IDirect3DPixelShader9> current_ps;
        if(!CachedShaders(d,current_vs,current_ps)||!current_vs||!current_ps){reactive_selection.Invalidate();return;}
        const Bound<IDirect3DSurface9> target{current_target};
        const auto cache_key=std::make_pair(static_cast<void*>(current_vs.Get()),static_cast<void*>(current_ps.Get()));
        auto cached=reactive_key_cache.find(cache_key);
        if(cached==reactive_key_cache.end()){
            ReactiveShaderKeys entry;if(!reactive_probe->Keys(d,entry.vk,entry.pk)){reactive_selection.Invalidate();return;}
            const auto key=[](const std::string& text){std::array<unsigned char,32> out{};const auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
                for(size_t n=0;n<32;++n)out[n]=static_cast<unsigned char>(digit(text[n*2])*16+digit(text[n*2+1]));return out;};
            entry.vs=current_vs.Get();entry.ps=current_ps.Get();entry.vertex=key(entry.vk);entry.pixel=key(entry.pk);entry.role=reactive_sources.Find(entry.vertex,entry.pixel);
            if(reactive_key_cache.size()>=4096){reactive_key_cache.clear();++reactive_key_clears;}
            cached=reactive_key_cache.emplace(cache_key,std::move(entry)).first;++reactive_key_inserts;}
        const std::string& vk=cached->second.vk;const std::string& pk=cached->second.pk;
        const auto& vertex=cached->second.vertex;const auto& pixel=cached->second.pixel;
        DWORD blend=0;if(FAILED(d->GetRenderState(D3DRS_ALPHABLENDENABLE,&blend))){reactive_selection.Invalidate();return;}
        On12Graphics::ReactiveSelection::Draw draw;draw.resource=reinterpret_cast<std::uintptr_t>(target.Get());draw.role=cached->second.role;
        draw.full=true;draw.geometry=boundary->Geometry();draw.blend=blend!=0;
        if(draw.geometry&&boundary->ProjectionRegister()==12&&projection_jitter){draw.camera_known=SUCCEEDED(projection_jitter->GetConstants(12,draw.camera.data(),4));}
        const bool candidate=reactive_selection.Observe(draw);
        // The first terrain base draw of the main view carries the game's light.
        // A few more draws may retry it; after that the frame goes without.
        if(draw.role==On12Graphics::ReactiveSources::MainColourAnchor&&scene_light_frame!=presents+1&&draw.camera_known&&context->ReconstructionReady()&&reactive_selection.MainCamera(draw.camera)){
            if(scene_light_attempt!=presents+1){scene_light_attempt=presents+1;scene_light_tries=0;}
            if(scene_light_tries<4){++scene_light_tries;On12Graphics::SceneLight::Block block{};
                if(SUCCEEDED(d->GetPixelShaderConstantF(0,block[0].data(),static_cast<UINT>(block.size())))){scene_light_result=On12Graphics::SceneLight::Read(block,draw.camera,scene_light);
                    if(scene_light_result==On12Graphics::SceneLight::Accepted){scene_light_frame=presents+1;++scene_light_frames;}else ++scene_light_rejects;}}}
        if(reactive_selection.TakeReset()&&reactive_surface&&FAILED(context->NativeDevice()->ColorFill(reactive_surface,nullptr,0))){reactive_selection.Invalidate();return;}
        if(reactive_selection.Engaged()&&!reactive_initialized&&reactive_selection.Target()==reinterpret_cast<std::uintptr_t>(target.Get())){
            reactive_hr=automatic_motion->InitializeReactive(reactive_surface,target.Get());
            if(FAILED(reactive_hr)){reactive_selection.Invalidate();automatic_remaining=0;automatic_continuous=false;return;}
            reactive_colour=target.Get();reactive_initialized=true;
        }
        if(reactive_selection.Engaged()&&reactive_initialized&&reactive_colour!=target.Get()&&reactive_selection.Target()==reinterpret_cast<std::uintptr_t>(target.Get())){
            if(!automatic_continuous){reactive_selection.Invalidate();return;}
            reactive_hr=automatic_motion->BindReactiveColour(target.Get());if(FAILED(reactive_hr)){reactive_selection.Invalidate();automatic_continuous=false;return;}reactive_colour=target.Get();temporal_previous_frame=0;}
        // An opaque scene draw makes an earlier particle snapshot worthless (see ParticleTargets).
        if(!draw.blend&&particle_snapshot_frame==presents+1&&reactive_colour==target.Get()){particle_snapshot_frame=0;++particle_snapshot_discards;}
        if(!candidate||!reactive_initialized)return;
        if((reactive_exclude_active&&pixel==reactive_excluded_pixel)||(camera_motion_mode&8)){++reactive_excluded_draws;return;}
        if(draw.role==On12Graphics::ReactiveSources::ColourMotion&&colour_motion_enabled&&!(camera_motion_mode&128)&&automatic_motion->SupportsColour()&&draw.geometry&&draw.camera_known&&reactive_selection.MainCamera(draw.camera)){
            On12Graphics::ShaderPose pose;
            if(!projection_jitter||FAILED(projection_jitter->GetConstants(0,pose.floats.data(),256))||FAILED(d->GetVertexShaderConstantI(0,pose.integers.data(),16))||FAILED(d->GetVertexShaderConstantB(0,pose.booleans.data(),16))){colour_motion_hr=E_FAIL;reactive_selection.Invalidate();automatic_continuous=false;return;}
            const auto jitter=projection_jitter->Enabled()?projection_jitter->Jitter():std::array<float,2>{0,0};
            colour_motion_hr=automatic_motion->ColourDraw(presents+1,automatic_epoch,pose,jitter[0],jitter[1],vertex,pixel);
            if(SUCCEEDED(colour_motion_hr)){++automatic_submitted;++colour_motion_submitted;automatic_queued=true;}
            else{reactive_selection.Invalidate();automatic_remaining=0;automatic_continuous=false;}
            return;
        }
        if(presents%60==0){   // One attribution row per shader pair and blend state (sampled frames).
            DWORD src=0,dst=0,op=0,test=0;d->GetRenderState(D3DRS_SRCBLEND,&src);d->GetRenderState(D3DRS_DESTBLEND,&dst);
            d->GetRenderState(D3DRS_BLENDOP,&op);d->GetRenderState(D3DRS_ALPHATESTENABLE,&test);
            const auto attribution_key=vk+":"+pk+":"+std::to_string(draw.blend?1:0)+"-"+std::to_string(src)+"-"+std::to_string(dst)+"-"+std::to_string(op);
            if(reactive_attribution.size()<512||reactive_attribution.count(attribution_key)){
                auto& stat=reactive_attribution[attribution_key];++stat.draws;stat.blend=draw.blend;stat.src=src;stat.dst=dst;stat.op=op;stat.alpha_test=test;stat.role=draw.role;}}
        if(draw.role==On12Graphics::ReactiveSources::StaticBlend&&static_blend_enabled){++static_blend_skipped;return;}
        // Blended tree billboards outside the colour-motion path are opaque in
        // their interior; marking them reactive removed all history from trees.
        if(draw.role==On12Graphics::ReactiveSources::ColourMotion&&draw.blend&&(reactive_grade&On12NativeMotion::GradedReactive)){++static_blend_skipped;return;}
        // Bit 8 (256): no water coverage. FSR keeps water history; measured calmer
        // shores on Whitewater Falls and one re-rendered draw less per water tile.
        if((camera_motion_mode&256)&&draw.role==On12Graphics::ReactiveSources::Water){++reactive_excluded_draws;return;}
        if((camera_motion_mode&16)&&(reactive_grade&On12NativeMotion::GradedReactive)&&draw.role==On12Graphics::ReactiveSources::Unknown&&draw.blend){
            if(particle_snapshot_frame!=presents+1){particle_diff_hr=ParticleTargets();
                if(SUCCEEDED(particle_diff_hr))particle_diff_hr=context->NativeDevice()->StretchRect(target.Get(),nullptr,particle_before_surface.Get(),nullptr,D3DTEXF_NONE);
                if(SUCCEEDED(particle_diff_hr))particle_snapshot_frame=presents+1;}
            if(particle_snapshot_frame==presents+1){++particle_diff_draws;return;}}
        reactive_hr=automatic_motion->ReactiveDraw(presents+1,automatic_epoch,vertex,pixel,draw.role==On12Graphics::ReactiveSources::Water||(draw.role==On12Graphics::ReactiveSources::ColourMotion&&!draw.blend),reactive_grade);
        if(SUCCEEDED(reactive_hr))++reactive_submitted;else{reactive_selection.Invalidate();automatic_remaining=0;automatic_continuous=false;}
    }catch(...){reactive_hr=E_OUTOFMEMORY;reactive_selection.Invalidate();automatic_remaining=0;automatic_continuous=false;}
}
// Replaces the pixel program of one opaque scene draw and puts the game's back.
// Runs after the draw hooks: they find their roles by the original program.
struct MaterialDraw {
    bool replaced=false;
    explicit MaterialDraw(IDirect3DDevice9* d)noexcept{if(material_active)Begin(d);}
    ~MaterialDraw(){if(replaced){Guard guard;Scope scope;materials.End(context->NativeDevice());}}
    MaterialDraw(const MaterialDraw&)=delete;MaterialDraw& operator=(const MaterialDraw&)=delete;
private:
    void Begin(IDirect3DDevice9* d)noexcept{
        // SceneOwn is false inside a Scope: check it first.
        if(!SceneOwn(d)||!scene->Active()||scene->Suspended()||scene->Ui()||!boundary->Geometry())return;
        try{Guard guard;Scope scope;IDirect3DSurface9* target=nullptr;D3DSURFACE_DESC desc{};
            if(!CachedTarget(target,desc)||(desc.Format!=D3DFMT_A8R8G8B8&&desc.Format!=D3DFMT_X8R8G8B8)||desc.Width!=render_width||desc.Height!=render_height)return;
            Bound<IDirect3DVertexShader9> vs;Bound<IDirect3DPixelShader9> ps;if(!CachedShaders(d,vs,ps)||!vs||!ps)return;
            replaced=materials.Begin(context->NativeDevice(),vs.Get(),ps.Get());
        }catch(...){material_active=false;}
    }
};
HRESULT STDMETHODCALLTYPE SceneDraw(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,UINT first,UINT count){const HRESULT before=SceneBeforeDraw(d);if(FAILED(before))return before;
    if(count){DrawHooks(d);}
    NativeMailboxBeforeDraw(d);
    HRESULT hr;{const MaterialDraw material(d);hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,UINT,UINT)>(81)(d,t,first,count);}
    if(SUCCEEDED(hr)&&motion_pose&&motion_pose->Enabled()&&SceneOwn(d)&&motion_pose->CanObserve()){On12Graphics::MotionPoseKey key;key.kind=1;key.primitive=t;key.start=first;key.primitives=count;ObserveMotionPose(d,key);}return hr;}
HRESULT STDMETHODCALLTYPE SceneDrawIndexed(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,INT base,UINT minimum,UINT vertices,UINT first,UINT count){const HRESULT before=SceneBeforeDraw(d);if(FAILED(before))return before;
    if(count&&vertices){DrawHooks(d);}
    NativeMailboxBeforeDraw(d);
    HRESULT hr;{const MaterialDraw material(d);hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,INT,UINT,UINT,UINT,UINT)>(82)(d,t,base,minimum,vertices,first,count);}
    if(SUCCEEDED(hr)&&motion_pose&&motion_pose->Enabled()&&SceneOwn(d)&&motion_pose->CanObserve()){On12Graphics::MotionPoseKey key;key.kind=2;key.primitive=t;key.base_vertex=base;key.minimum=minimum;key.vertices=vertices;key.start=first;key.primitives=count;ObserveMotionPose(d,key);}
    if(SUCCEEDED(hr)&&SceneOwn(d)&&boundary->Current()==On12Graphics::SceneBoundary::Role::Composite)++composite_draw_calls;return hr;}
HRESULT STDMETHODCALLTYPE SceneDrawUp(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,UINT n,const void* data,UINT stride){const HRESULT before=SceneBeforeDraw(d);if(FAILED(before))return before;
    if(n){DrawHooks(d);}
    const HRESULT hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,UINT,const void*,UINT)>(83)(d,t,n,data,stride);
    return hr;}
HRESULT STDMETHODCALLTYPE SceneDrawIndexedUp(IDirect3DDevice9* d,D3DPRIMITIVETYPE t,UINT minimum,UINT vertices,UINT n,const void* indices,D3DFORMAT format,const void* data,UINT stride){const HRESULT before=SceneBeforeDraw(d);if(FAILED(before))return before;
    if(n&&vertices){DrawHooks(d);}
    const HRESULT hr=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,D3DPRIMITIVETYPE,UINT,UINT,UINT,const void*,D3DFORMAT,const void*,UINT)>(84)(d,t,minimum,vertices,n,indices,format,data,stride);
    return hr;}
using BlockCall=HRESULT(STDMETHODCALLTYPE*)(IDirect3DStateBlock9*);
BlockCall block_capture=nullptr,block_apply=nullptr;
bool SceneBlockOwn(IDirect3DStateBlock9* block){if(!scene||internal||stopped||GetCurrentThreadId()!=owner)return false;
    Guard guard;ComPtr<IDirect3DDevice9> device;return SUCCEEDED(block->GetDevice(&device))&&device.Get()==admitted;}
HRESULT STDMETHODCALLTYPE SceneCapture(IDirect3DStateBlock9* block){
    if(!SceneBlockOwn(block))return block_capture(block);
    HRESULT before=SceneAccess([&]{auto hr=NativeSuspend();return FAILED(hr)?hr:scene->BeforeCapture();});if(FAILED(before))return before;
    const HRESULT hr=block_capture(block);HRESULT after=SceneAccess([&]{auto result=scene->AfterCapture();return FAILED(result)?result:NativeResume();});return FAILED(after)?after:hr;
}
HRESULT STDMETHODCALLTYPE SceneApply(IDirect3DStateBlock9* block){
    InvalidateDrawState();if(material_active)materials.Frame();
    const bool own=SceneBlockOwn(block);
    if(own){const auto before=SceneAccess([&]{return NativeSuspend();});if(FAILED(before))return before;}
    const HRESULT hr=block_apply(block);
    if(own){HRESULT after=SceneAccess([&]{boundary->Refresh(admitted);auto result=SUCCEEDED(hr)?scene->AfterApply():S_OK;return FAILED(result)?result:NativeResume();});if(FAILED(after))return after;}return hr;}
HRESULT STDMETHODCALLTYPE SceneBeginBlock(IDirect3DDevice9* d){
    using Call=HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*);if(!SceneOwn(d)||!scene->Active())return SceneOriginal<Call>(60)(d);
    HRESULT hr=SceneAccess([&]{auto result=NativeSuspend();return FAILED(result)?result:scene->BeforeCapture();});if(FAILED(hr))return hr;const HRESULT original=SceneOriginal<Call>(60)(d);
    if(FAILED(original))SceneAccess([&]{auto result=scene->AfterCapture();return FAILED(result)?result:NativeResume();});return original;
}
HRESULT STDMETHODCALLTYPE SceneEndBlock(IDirect3DDevice9* d,IDirect3DStateBlock9** block){
    const HRESULT original=SceneOriginal<HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*,IDirect3DStateBlock9**)>(61)(d,block);
    if(SceneOwn(d)&&scene->Suspended()){HRESULT after=SceneAccess([&]{boundary->Refresh(d);auto result=scene->AfterCapture();return FAILED(result)?result:NativeResume();});if(FAILED(after))return after;}return original;
}
HRESULT STDMETHODCALLTYPE HookPresent(IDirect3DDevice9* d, const RECT* a, const RECT* b, HWND window, const RGNDATA* region) {
    InvalidateDrawState();
    RenderCall render_call; bool use_output = false;
    if (!internal && d == admitted && GetCurrentThreadId() == owner) {
        {
            Guard guard; Scope scope; ++presents;if(material_active)materials.Frame();
            try {
    if (presents == 1 || presents % 10 == 0) {Command();TemporalInputCommand();MotionPoseCommand();ReconstructionCommand();ColourMotionCommand();StaticBlendCommand();RestHoldCommand();MaterialCommand();ReactiveGradeCommand();CameraMotionCommand();FrameGenerationCommand();ReactiveExcludeCommand();SceneCaptureCommand();RemasterCommand();RemasterPasses();if(presents%600==0)ReactiveAttributionReport();}
                if(scene_mode&&scene&&scene_extent_ready&&!stopped&&!failure){
                    if(scene->Active()&&!scene->Ui()){auto quality=settings;quality.enabled=1;quality.antialiasing=settings.enabled?1.0f:0.0f;last_result=NativeUi();if(SUCCEEDED(last_result))last_result=scene->BeginUi(quality);if(SUCCEEDED(last_result))CaptureHudless();if(FAILED(last_result))failure=406;}
                    width=output_width;height=output_height;
                    FramePresent();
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
    const HRESULT presented=use_output?output_chain->Present(nullptr,nullptr,nullptr,nullptr,0):original_present(d,a,b,window,region);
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
        if(material_opened&&context)materials.Release(context->NativeDevice());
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
    const HRESULT result=original_reset(d,parameters);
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
    material_active=false;if(material_opened)materials.Release(context->NativeDevice());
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
HRESULT Attach(IDirect3DDevice9* device) {
    if (!device || admitted || failure || !Range(device, sizeof(void*))) return E_UNEXPECTED;
    auto** table = *reinterpret_cast<void***>(device);
    if (!Range(table, 119 * sizeof(void*)) || !Belongs(table, wrapper)) return E_NOINTERFACE;
    // The water snapshot must have detached first. No chaining an unknown
    // hook, foreign renderer, modified table, or unqualified apphelp shim.
    for (size_t i = 0; i < 119; ++i) {
        MEMORY_BASIC_INFORMATION memory{};
        if (!table[i] || VirtualQuery(table[i], &memory, sizeof(memory)) != sizeof(memory) || memory.Type != MEM_IMAGE || memory.State != MEM_COMMIT
            || (memory.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || !(memory.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))
            || (memory.AllocationBase != wrapper && !(apphelp && memory.AllocationBase == apphelp && (i == 0 || i == 2 || i == 13 || i == 16)))) return E_NOINTERFACE;
    }
    if (!Module(GetModuleHandleW(L"d3d9on12.dll"), "24aceac4aa280d09f1ec2c4c9a2b3d784bf158fe1f0f23292ab1072db9187364")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "e314a71581177c648ce62fae8a199781ef36d9fe6644831f37b6a801e1174342")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "849a0a511392347a410be37af00868f65b41df42bf0d0c416a05bc0bb6a3a042")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "d6466759495af6d2468783e266b5434c384d2deee06248f1d96034b0425ebf37")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "079dc9a9d0896713b61d62d460b50aa143c2ee717cbb32f454177ad16512879d")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "05f9a4983573df3e2007ebb0009e3326f26b1c1bc718c6b5e3c433cde3a42172")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "fe79ae1df33d3776031a866fe65b371e25476aeef2bb03a70be4a84a6247cdc5")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "f813e8d9d1dcb9002b305bb491372c0d223c846d28de5d7ed68b49e4fcd2e797")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "7b6d79c57cf74c9efa2bd45af00b210c7c6bc7a669db865457dd93b0fa7f662f")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "48eafb25697b29cc809eb62f93b43dd9c4f5131fc531cd851c798317d29d23bb")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "5d4aded05a3196629f2a89c4e90eede673fbfd4acadc0870cef04d5a3664fa59")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "0f636db927e3ba40d09f5d72258245b8e170fd6f2adac58adbb0cc00000b3669")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "9ce32ac13b57a390c1010ab1ca922ecb17fdb6d21089e6d6962569356c9168a1")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "d46a69c2a3849a932154209f7b052a1172e29c81716ad3702f0d0c87eabb7abc")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "e1a7b49c3374f19413975d8cbe235b6b8a9587fc61519387df147e092c3eb506")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "0a9c86933860618b8c0a9f349ff007b1dd47476148a5e1ec59b23f43917a16e0")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "812585ba584bde4bdb1b5a527e4bfd2f83852daac6ed52534e2f436a417a1cc8")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "ead5e7b1296061f27294db9a01ae752ea45baafc4e0b339c772a7706dfc71774")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "8417ad5b57473e3510aebc3fe74e5381d8debbf9c2b4713a0080f0e4c69fe272")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "4eea29aafb14b173c9190565754264cf92f98943dada37a560bb45588e08f4c0")
            && !Module(GetModuleHandleW(L"d3d9on12.dll"), "2b60bfad8ab70db15108859cd0f4e52efae234cb29273e1a977e93d29723d3c2")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "3554f58722ef9b77dcf93eca4c2c0b793aedd2f9435a157924bf1265f01d3bbb")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "4d705276c4a2395f76ac89087c36d1c9b7f39a7d7a65185cd52b80885912d8be")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "02cbf232bb4e063f9913df62258daeaa284ee3ea1d072fd1f852d5da1cf6c58d")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "f13c43e3de444c68b094d8c6cf632d463a110e266b64f31ce15956d1bff40996")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "b10628513bc721aa300cc5e6d482c4bd5491ca164a959312ca2e36a0ef5810ce")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "12bfa205dd20c96e75708b0e2ac35ae33fd101609ec6e7f81d0c69ff72741d5f")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "d504b50a1e5d76225c6326af5fcdb1d8bd5ce2b840a8c605918e167797a405ce")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "5d690ac92a8719cf46c89ffd0ac4b581f4db2ce27e8e6dd864c319ce1951ed64")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "8f710c4eb7e406c6ba58812860a59041f8ddc6d7d20975a9e7316a2bdf1a5562")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "68ac452ec02ff6df18a0e66ea5760652ed447c0b4a7847e910410a41532f67a3")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "3f70bf4040040b2f5d23c8da1a22f3db06b0f2a7d85f462617a76c1d2bb1781e")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "bc698179d6fa76a9ee38bd419914d5610749dc908e0b11539dbb3b6b43e2ff35")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "f6aa0b85884c64d51a9c85ba9a4c559876c52151942673aceb14e21d48d32ec5")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "736ffa354e2645a20866730a1fe4d3335324dde0b2425540eff05b8e6139ca01")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "0ba3e2b414992084f3709f5ad5db766e479ed3e6699fb854d901611d23188469")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "612fb94f95ea4bb0c85b9bb03f1adb47bd7ed5101b6623c8e97f2f27b4e8695f")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "1d5eca0ca723df1c6aa27771bc5ebcb84c282f1a9b21beaa518dadadd0ba9ece")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "d97847dfa757485ee3f3d61da6b48cbf513152517a6683af82d8df6bb8ba2307")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "278bcdc39decc8a47cfbcc527acd334b616286bc87dce0ac7dc404cdc34a91e3")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "e2fdbc0bd82c2ee0e53ac58165937d942f98e0085040807e4d271a35b79c9c22")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "c30cc81b432c9ad5efa03147b8913ff7f88ceb7d77c9817f1c35dcaae70be1e3")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "92e35a81c6328ce174f93bdbbb638d4fbdb72a598a3b064458a3658cf70f90c1")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "d2e9c5e28d0ddd42dbdf650ec76b9935ddb69b756c4e6a301272169fac0d465e")
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "8d79e366f97ea0236e57b3d597626c7072b67adc182a9780548e9e3926aaff9a")
        // WePlay product runtime (on12_runtime_build --variant product).
        && !Module(GetModuleHandleW(L"d3d9on12.dll"), "82229291e02e1897738031d7dc07d65e6d26d0f78742436ea327d7334094da8e")) return E_NOINTERFACE;
    ComPtr<ID3DBlob> vs, ps, compiler_error;
    constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_WARNINGS_ARE_ERRORS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    HRESULT hr = D3DCompile(On12SpatialShader, sizeof(On12SpatialShader) - 1, "on12_spatial_pass.hlsl", nullptr, nullptr, "VS", "vs_5_0", flags, 0, &vs, &compiler_error);
    if (FAILED(hr)) return hr;
    compiler_error.Reset(); hr = D3DCompile(On12SpatialShader, sizeof(On12SpatialShader) - 1, "on12_spatial_pass.hlsl", nullptr, nullptr, "PS", "ps_5_0", flags, 0, &ps, &compiler_error);
    if (FAILED(hr)) return hr;
    auto candidate = std::unique_ptr<On12Graphics::FrameContext>(new (std::nothrow) On12Graphics::FrameContext); if (!candidate) return E_OUTOFMEMORY;
    hr = candidate->Initialize(device, vs->GetBufferPointer(), vs->GetBufferSize(), ps->GetBufferPointer(), ps->GetBufferSize()); if (FAILED(hr)) return hr;
    device_slots.reserve(24);
    std::unique_ptr<On12Graphics::SceneTargets> next_scene;
    std::unique_ptr<On12Graphics::SceneBoundary> next_boundary;
    if(scene_mode){
        std::memcpy(scene_original.data(),table,sizeof(scene_original));
        next_scene=std::make_unique<On12Graphics::SceneTargets>();next_boundary=std::make_unique<On12Graphics::SceneBoundary>();
        hr=next_scene->Initialize(device,candidate.get(),scene_original,render_width,render_height,output_width,output_height);if(FAILED(hr))return hr;
        next_boundary->Refresh(device);
    }
    if (output_width&&!scene_mode) {
        ComPtr<IDirect3DSwapChain9> chain; D3DPRESENT_PARAMETERS pp{};
        hr = candidate->NativeDevice()->GetSwapChain(0, &chain); if (FAILED(hr)) return hr;
        hr = chain->GetPresentParameters(&pp); if (FAILED(hr)) return hr;
        if (!pp.Windowed || pp.BackBufferWidth != render_width || pp.BackBufferHeight != render_height) return On12Graphics::On12Invalid(900000+__LINE__);
        HMODULE modules[]{GetModuleHandleW(nullptr), GetModuleHandleW(L"vbase90.dll"), GetModuleHandleW(L"vision90.dll")};
        hr = output_window.Initialize(pp.hDeviceWindow, render_width, render_height, output_width, output_height, modules,
#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
            1,
#else
            3,
#endif
            InsideRender);
#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
        if (FAILED(hr)) std::fprintf(stderr, "output window initialize=%08lx\n", hr);
#endif
        if (FAILED(hr)) return hr;
    }
    device_slots = {{&table[17], table[17], reinterpret_cast<void*>(HookPresent)}, {&table[16], table[16], reinterpret_cast<void*>(HookReset)}};
    if(scene_mode){
        const std::pair<UINT,void*> hooks[]{
            {34,reinterpret_cast<void*>(SceneStretch)},{35,reinterpret_cast<void*>(SceneFill)},
            {37,reinterpret_cast<void*>(SceneSetTarget)},{38,reinterpret_cast<void*>(SceneGetTarget)},
            {39,reinterpret_cast<void*>(SceneSetDepth)},{40,reinterpret_cast<void*>(SceneGetDepth)},
            {43,reinterpret_cast<void*>(SceneClear)},{47,reinterpret_cast<void*>(SceneSetViewport)},{48,reinterpret_cast<void*>(SceneGetViewport)},
            {60,reinterpret_cast<void*>(SceneBeginBlock)},{61,reinterpret_cast<void*>(SceneEndBlock)},
            {65,reinterpret_cast<void*>(SceneSetTexture)},{64,reinterpret_cast<void*>(SceneGetTexture)},
            {75,reinterpret_cast<void*>(SceneSetScissor)},{76,reinterpret_cast<void*>(SceneGetScissor)},
            {81,reinterpret_cast<void*>(SceneDraw)},{82,reinterpret_cast<void*>(SceneDrawIndexed)},
            {83,reinterpret_cast<void*>(SceneDrawUp)},{84,reinterpret_cast<void*>(SceneDrawIndexedUp)},
            {92,reinterpret_cast<void*>(SceneVertex)},{94,reinterpret_cast<void*>(SceneSetConstants)},
            {95,reinterpret_cast<void*>(SceneGetConstants)},{107,reinterpret_cast<void*>(ScenePixel)}};
        for(const auto& hook:hooks)device_slots.push_back({&table[hook.first],table[hook.first],hook.second});
        ComPtr<IDirect3DStateBlock9> block;hr=device->CreateStateBlock(D3DSBT_ALL,&block);if(FAILED(hr))return hr;
        auto** block_table=*reinterpret_cast<void***>(block.Get());
        if(!Range(block_table,6*sizeof(void*))||!Belongs(block_table,wrapper))return E_NOINTERFACE;
        for(UINT i=0;i<6;++i)if(!Belongs(block_table[i],wrapper))return E_NOINTERFACE;
        block_capture=reinterpret_cast<BlockCall>(block_table[4]);block_apply=reinterpret_cast<BlockCall>(block_table[5]);
        device_slots.push_back({&block_table[4],block_table[4],reinterpret_cast<void*>(SceneCapture)});
        device_slots.push_back({&block_table[5],block_table[5],reinterpret_cast<void*>(SceneApply)});
    }
    original_present = reinterpret_cast<Present>(table[17]); original_reset = reinterpret_cast<Reset>(table[16]);
    size_t patched = 0;
    for (const auto& slot : device_slots) { if (!Patch(slot, true)) { while (patched) Patch(device_slots[--patched], false); device_slots.clear(); if (output_width&&!scene_mode) output_window.Shutdown(); return E_FAIL; } ++patched; }
    admitted = device; owner = GetCurrentThreadId(); context = candidate.release(); settings.enabled = 1;reconstruction_device_ready=scene_extent_ready=true;
    scene=next_scene.release();boundary=next_boundary.release();
    if(scene_mode){native_temporal=new On12Graphics::NativeTemporalLink;native_jitter_hr=native_temporal->Initialize(context->NativeDevice(),GetModuleHandleW(L"d3d9on12.dll"));
        projection_jitter=new On12Graphics::ProjectionJitter;projection_jitter_hr=projection_jitter->Initialize(admitted,SceneOriginal<On12Graphics::ProjectionJitter::Set>(94),SceneOriginal<On12Graphics::ProjectionJitter::Get>(95));
        motion_pose=new On12Graphics::MotionPoseProbe;motion_pose->Initialize();}
    for (auto it = getter_slots.rbegin(); it != getter_slots.rend(); ++it) if (!Patch(*it, false)) { failure = 203; return E_FAIL; }
    Live(); return S_OK;
}
IDirect3DDevice9* __cdecl HookGetter() {
    IDirect3DDevice9* device = original_getter();
    if (!internal && !admitted && !failure) {
        Guard guard; Scope scope;
        try { last_result = Attach(device); if (FAILED(last_result)) failure = 201; Live(); }
        catch (...) { failure = 202; Live(); }
    }
    return device;
}
bool Import(HMODULE module, std::vector<Slot>& slots, const char* requested, void* original, void* replacement) {
    auto* image = reinterpret_cast<unsigned char*>(module); const auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(image);
    if (!Range(dos, sizeof(*dos)) || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 64 || dos->e_lfanew > 4096) return false;
    const auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(image + dos->e_lfanew);
    if (!Range(nt, sizeof(*nt)) || nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) return false;
    const DWORD size = nt->OptionalHeader.SizeOfImage;
    auto valid = [&](DWORD rva, size_t bytes) { return rva < size && bytes <= size - rva && Range(image + rva, bytes); };
    const auto imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; if (!valid(imports.VirtualAddress, imports.Size)) return false;
    auto* entries = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(image + imports.VirtualAddress);
    for (size_t n = 0; n < imports.Size / sizeof(*entries) && entries[n].Name; ++n) {
        const auto& e = entries[n]; if (!valid(e.Name, 12)) return false;
        if (_stricmp(reinterpret_cast<char*>(image + e.Name), "vbase90.dll")) continue;
        if (!e.OriginalFirstThunk) return false;
        for (DWORD i = 0; ; ++i) {
            const DWORD offset = i * sizeof(IMAGE_THUNK_DATA32);
            if (!valid(e.OriginalFirstThunk + offset, 4) || !valid(e.FirstThunk + offset, 4)) return false;
            const DWORD thunk = reinterpret_cast<IMAGE_THUNK_DATA32*>(image + e.OriginalFirstThunk + offset)->u1.AddressOfData;
            if (!thunk) break; if (IMAGE_SNAP_BY_ORDINAL32(thunk)) continue;
            if (!valid(thunk, sizeof(WORD) + strlen(requested) + 1)) return false;
            const auto* name = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(image + thunk);
            if (std::memcmp(name->Name, requested, strlen(requested) + 1)) continue;
            auto** slot = reinterpret_cast<void**>(image + e.FirstThunk + offset);
            if (*slot != original) return false;
            slots.push_back({slot, *slot, replacement});
        }
    }
    return true;
}
}

extern "C" DWORD WINAPI WePlayOn12SpatialInitialize(void* opaque) {
    Guard guard;
    try {
        Config c{}; SIZE_T read = 0;
        if (!opaque || !ReadProcessMemory(GetCurrentProcess(), opaque, &c, sizeof(c), &read) || read != sizeof(c)
            || c.size != sizeof(c) || c.version != 1 || c.flags != 1) return 0;
        const size_t length = wcsnlen_s(c.report, 512); constexpr wchar_t suffix[] = L"\\on12-spatial-live.private.json";
        if (length < 40 || length >= 512 || c.report[1] != L':' || c.report[2] != L'\\'
            || std::wstring(c.report).find(L"\\..") != std::wstring::npos || std::wstring(c.report).find(L"\\.\\") != std::wstring::npos
            || length < wcslen(suffix) || wcscmp(c.report + length - wcslen(suffix), suffix) || !Parents(c.report)
            || GetFileAttributesW(c.report) != INVALID_FILE_ATTRIBUTES) return 101;
        if (original_getter || !GameModule(GetModuleHandleW(nullptr)) || !Module(GetModuleHandleW(L"vbase90.dll"), Base)
            || !Module(GetModuleHandleW(L"vision90.dll"), Vision)) return 102;
        wchar_t image[512]{}; const DWORD count = GetModuleFileNameW(nullptr, image, 512); if (!count || count >= 512) return 103;
        const auto split = std::wstring(image).find_last_of(L'\\'); if (split == std::wstring::npos) return 103;
        const auto bin = std::wstring(image).substr(0, split);
        wrapper = GetModuleHandleW((bin + L"\\dxwrapper.dll").c_str());
        if (!Module(wrapper, Wrapper) || !Module(GetModuleHandleW((bin + L"\\d3d9.dll").c_str()), Stub)) return 104;
        apphelp = GetModuleHandleW(L"apphelp.dll");
        // apphelp.dll is a Windows component that servicing replaces: accept it as this Windows installation's
        // catalog-signed system file (windows_system_file.h) instead of one hash per Windows build.
        if (apphelp && !WindowsSystemFile::Module(apphelp, L"apphelp.dll")) return 105;
        original_getter = reinterpret_cast<Getter>(GetProcAddress(GetModuleHandleW(L"vbase90.dll"), GetterName)); if (!original_getter) return 106;
        std::vector<Slot> slots;
        if (!Import(GetModuleHandleW(nullptr), slots, GetterName, reinterpret_cast<void*>(original_getter), reinterpret_cast<void*>(HookGetter))
            || !Import(GetModuleHandleW(L"vision90.dll"), slots, GetterName, reinterpret_cast<void*>(original_getter), reinterpret_cast<void*>(HookGetter)) || slots.empty()) return 107;
        getter_slots = slots;
        constexpr char deinit_d3d[] = "?DeInitializeD3D@VVideo@@SAXXZ";
        constexpr char deinit_screen[] = "?DeInitializeScreen@VVideo@@SA_NAAVVVideoConfig@@@Z";
        original_deinit_d3d = reinterpret_cast<DeinitD3D>(GetProcAddress(GetModuleHandleW(L"vbase90.dll"), deinit_d3d));
        original_deinit_screen = reinterpret_cast<DeinitScreen>(GetProcAddress(GetModuleHandleW(L"vbase90.dll"), deinit_screen));
        if (!original_deinit_d3d || !original_deinit_screen
            || !Import(GetModuleHandleW(L"vision90.dll"), slots, deinit_d3d, reinterpret_cast<void*>(original_deinit_d3d), reinterpret_cast<void*>(HookDeinitD3D))
            || !Import(GetModuleHandleW(L"vision90.dll"), slots, deinit_screen, reinterpret_cast<void*>(original_deinit_screen), reinterpret_cast<void*>(HookDeinitScreen))) return 111;
        HMODULE self = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<const wchar_t*>(WePlayOn12SpatialInitialize), &self)) return 108;
        report_path = c.report; directory = report_path.substr(0, report_path.find_last_of(L'\\'));
        size_t patched = 0;
        for (const auto& slot : slots) { if (!Patch(slot, true)) { while (patched) Patch(slots[--patched], false); return 109; } ++patched; }
        return 1; // Only the owner thread publishes live renderer state.
    } catch (...) { return 110; }
}

extern "C" DWORD WINAPI WePlayOn12UpscaleInitialize(void* opaque) {
    Guard guard; UpscaleConfig c{}; SIZE_T read = 0;
    if (original_getter || !opaque || !ReadProcessMemory(GetCurrentProcess(), opaque, &c, sizeof(c), &read) || read != sizeof(c)
        || c.size != sizeof(c) || c.version != 2 || c.flags != 2 || c.sw < 640 || c.sh < 360 || c.ow <= c.sw || c.oh <= c.sh
        || c.ow > 4096 || c.oh > 4096 || c.ow > c.sw * 2 || c.oh > c.sh * 2
        || static_cast<UINT64>(c.sw) * c.oh != static_cast<UINT64>(c.sh) * c.ow) return 0;
    render_width = c.sw; render_height = c.sh; output_width = c.ow; output_height = c.oh;
    Config legacy{sizeof(Config), 1, 1, {}}; memcpy(legacy.report, c.report, sizeof(c.report));
    return WePlayOn12SpatialInitialize(&legacy);
}

extern "C" DWORD WINAPI WePlayOn12SceneInitialize(void* opaque) {
    Guard guard; UpscaleConfig c{}; SIZE_T read=0;
    if(original_getter||!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&c,sizeof(c),&read)||read!=sizeof(c)
        ||c.size!=sizeof(c)||c.version!=3||c.flags!=3||c.sw<640||c.sh<360||c.ow<c.sw||c.oh<c.sh
        ||c.ow>4096||c.oh>4096||c.ow>c.sw*2||c.oh>c.sh*2||static_cast<UINT64>(c.sw)*c.oh!=static_cast<UINT64>(c.sh)*c.ow)return 0;
    scene_mode=true;render_width=c.sw;render_height=c.sh;output_width=c.ow;output_height=c.oh;scene_extent_basis={c.sw,c.sh,c.ow,c.oh};
    Config legacy{sizeof(Config),1,1,{}};memcpy(legacy.report,c.report,sizeof(c.report));return WePlayOn12SpatialInitialize(&legacy);
}

#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
extern "C" HRESULT On12SpatialFixtureAttach(IDirect3DDevice9* device) {
    Guard guard; wrapper = GetModuleHandleW(L"dxwrapper.dll");
    if (!Module(wrapper, Wrapper)) return E_NOINTERFACE;
    apphelp = GetModuleHandleW(L"apphelp.dll"); return Attach(device);
}
extern "C" bool On12SpatialFixtureClose() {
    Guard guard; const UINT64 expected_presents=scene_mode?4u:1u,expected_resets=scene_mode?4u:1u,expected_applied=scene_mode?3u:1u;
    if(scene_mode)std::fprintf(stderr,"scene close: presents=%llu original=%llu output=%llu resets=%llu failure=%lu errors=%llu applied=%llu ui_calls=%llu upscaled=%llu ui_width=%u scene_hr=%08lx\n",
        presents,original_calls,output_calls,resets,failure,errors,Stats().applied,ui_draw_calls,scene?scene->Stats().upscaled:0,scene?scene->Stats().ui_width:0,scene?scene->Stats().failure:E_FAIL);
    if (!context || presents != expected_presents || original_calls + output_calls != expected_presents || resets != expected_resets || failure || errors || Stats().applied != expected_applied
        || (output_width&&!scene_mode && (output_calls != 1 || !output_validated))
        || (scene_mode&&(!scene||scene->Stats().upscaled!=3||scene->Stats().ui_width!=32||ui_draw_calls!=3))) return false;
    if (!Stop()) return false;
    for (auto it = device_slots.rbegin(); it != device_slots.rend(); ++it) if (!Patch(*it, false)) return false;
    delete context; context = nullptr; admitted = nullptr; owner = 0; presents = original_calls = output_calls = resets = 0; stopped = false;
    delete scene;scene=nullptr;delete boundary;boundary=nullptr;delete native_temporal;native_temporal=nullptr;
    delete projection_jitter;projection_jitter=nullptr;projection_jitter_remaining=0;scene_mode=false;ui_draw_calls=composite_draw_calls=0;
    delete motion_pose;motion_pose=nullptr;
    delete motion_bindings;motion_bindings=nullptr;motion_binding_ready=false;motion_binding_sequence=0;motion_binding_hr=S_FALSE;motion_assets_sha.clear();
    delete native_mailbox;native_mailbox=nullptr;mailbox_sequence=mailbox_remaining=mailbox_frame_markers=0;mailbox_hr=E_NOINTERFACE;
    mailbox_geometry={};mailbox_geometry_observed=false;
    delete automatic_motion;automatic_motion=nullptr;automatic_sequence=automatic_remaining=0;automatic_queued=false;automatic_hr=E_NOINTERFACE;automatic_stats={};automatic_history={};
    delete reactive_probe;reactive_probe=nullptr;
    automatic_submitted=automatic_confidence_pixels=automatic_moving_pixels=automatic_bad_pixels=automatic_world_upload=0;
    automatic_skinned_draws=automatic_object_tags=automatic_finished_frames=automatic_wind_draws=0;
    automatic_delivery={};
    automatic_submission_hr=S_OK;
    retired_valid = false; retired_stats = {}; stop_pending = false;
    render_width = render_height = output_width = output_height = 0;scene_extent_basis={};scene_extent_ready=reconstruction_device_ready=true;
    reconstruction_device_generation=1;reconstruction_command_generation=0;reconstruction_sequence=reconstruction_accepted_sequence=0;reconstruction_desired=reconstruction_pipes_consumed=reconstruction_reset_pending=false;scene_burst={};
    native_aa_observed_draws=native_aa_last_frame=native_aa_sample_generation=0;native_aa_sample_hr=S_FALSE;native_aa_kernel=0;native_aa_width=native_aa_height=0;
    pacing_camera={};pacing_camera_frame=pacing_camera_changes=pacing_camera_invalid_frames=0;pacing_camera_seen=pacing_camera_valid=false;return true;
}
extern "C" HRESULT On12SpatialFixtureUpscaleAttach(IDirect3DDevice9* device, bool (*validate)(IDirect3DDevice9*, IDirect3DSurface9*)) {
    Guard guard; render_width = render_height = 32; output_width = output_height = 64; validate_output = validate;
    return Attach(device);
}
extern "C" HRESULT On12SpatialFixtureSceneAttach(IDirect3DDevice9* device,IDirect3DVertexShader9* v,IDirect3DPixelShader9* p){
    Guard guard;scene_mode=true;render_width=render_height=16;output_width=output_height=32;scene_extent_basis={16,16,32,32};
    const HRESULT hr=Attach(device);if(SUCCEEDED(hr))boundary->FixtureUi(v,p);return hr;
}
extern "C" bool On12SpatialFixtureTemporalRead(bool ui){
    if(!scene||!context||!SceneOwn(admitted)||scene->Ui()!=ui)return false;
    Guard guard;
    const auto logical=On12Graphics::ReadTemporalDeviceInputs(admitted);
    const auto physical=On12Graphics::ReadTemporalDeviceInputs(context->NativeDevice());
    const UINT expected=ui?output_width:render_width;
    return SUCCEEDED(logical.viewport_result)&&SUCCEEDED(physical.viewport_result)
        &&logical.viewport.Width==output_width&&physical.viewport.Width==expected
        &&SUCCEEDED(logical.targets[0].result)&&SUCCEEDED(physical.targets[0].result)
        &&logical.targets[0].width==output_width&&physical.targets[0].width==expected;
}
extern "C" bool On12SpatialFixtureSdkDeviceState(std::uint64_t* generation,bool* ready){
    if(!generation||!ready||GetCurrentThreadId()!=owner)return false;*generation=reconstruction_device_generation;*ready=reconstruction_device_ready;return true;
}
#endif
