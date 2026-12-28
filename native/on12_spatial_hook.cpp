// Opt-in laboratory host for native D3D12 AA and scene/UI separation.
// The host is one translation unit made of the modules below, in this order
// (docs/ON12-HOOK-MODULES.md): each may use the ones above it.
#include "on12_worker_presentation.h"
#include "on12_own_present.h"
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
#include "on12_wrapper_teardown.h"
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
#pragma warning(push)
#pragma warning(disable:4793)
inline unsigned short X87Control()noexcept{unsigned short value;__asm{fnstcw value} return value;}
inline unsigned short X87Status()noexcept{unsigned short value;__asm{fnstsw value} return value;}
inline void X87SetControl(unsigned short value)noexcept{__asm{fldcw value}}
inline void X87SetStatus(unsigned short flags)noexcept{unsigned char environment[28];__asm{fnstenv environment}
    unsigned short now;std::memcpy(&now,environment+4,2);now=static_cast<unsigned short>((now&~0x00ffu)|flags);std::memcpy(environment+4,&now,2);__asm{fldenv environment}}
#pragma warning(pop)
// The Guard of this translation unit; it hides WaterOn12Identity::Guard for the modules below. Every
// function here is entered by an ordinary x86 call: the caller keeps nothing in x87 or SSE registers
// across it, only the control words, the sticky exception flags and the last error. Saving just those
// costs a third of FXSAVE and FXRSTOR (20 ns, not 61), and a frame passes a Guard more than ten thousand times
// (docs/ON12-HOOK-CPU.md). The exports below are entered from foreign code and keep the full Guard.
struct Guard {
    unsigned short control=X87Control(),status=X87Status();unsigned simd=_mm_getcsr();DWORD error=GetLastError();
    Guard()noexcept{if((control&0x0c3f)!=0x003f||(simd&0x7f80)!=0x1f80){unsigned ignored=0;_controlfp_s(&ignored,_MCW_EM|_RC_NEAR,_MCW_EM|_MCW_RC);}}
    ~Guard(){const unsigned short now=X87Status();if((now^status)&0x00ff)X87SetStatus(static_cast<unsigned short>(status&0x00ff));
        if(X87Control()!=control)X87SetControl(control);if(_mm_getcsr()!=simd)_mm_setcsr(simd);if(GetLastError()!=error)SetLastError(error);}
    Guard(const Guard&)=delete;Guard& operator=(const Guard&)=delete;
};
}
#include "on12_spatial_hook_host.h"
#include "on12_spatial_hook_scene.h"
#include "on12_spatial_hook_start.h"
#include "on12_spatial_hook_presentation.h"
#include "on12_spatial_hook_temporal.h"
#include "on12_spatial_hook_reconstruction.h"
#include "on12_spatial_hook_motion.h"
#include "on12_spatial_hook_reactive.h"
#include "on12_spatial_hook_capture.h"
#include "on12_spatial_hook_frame.h"
#include "on12_spatial_hook_features.h"
#include "on12_spatial_hook_device.h"
#include "on12_spatial_hook_report.h"
#include "on12_spatial_hook_lifecycle.h"
#include "on12_spatial_hook_install.h"

// The adapter asks for this block (docs/REMASTER-LOD.md, section 2).
extern "C" WePlayLodDissolve* __cdecl WePlayLodDissolveState() { return &dissolve_block; }

extern "C" DWORD WINAPI WePlayOn12SpatialInitialize(void* opaque) {
    WaterOn12Identity::Guard guard;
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
    WaterOn12Identity::Guard guard; UpscaleConfig c{}; SIZE_T read = 0;
    if (original_getter || !opaque || !ReadProcessMemory(GetCurrentProcess(), opaque, &c, sizeof(c), &read) || read != sizeof(c)
        || c.size != sizeof(c) || c.version != 2 || c.flags != 2 || c.sw < 640 || c.sh < 360 || c.ow <= c.sw || c.oh <= c.sh
        || c.ow > 4096 || c.oh > 4096 || c.ow > c.sw * 2 || c.oh > c.sh * 2
        || static_cast<UINT64>(c.sw) * c.oh != static_cast<UINT64>(c.sh) * c.ow) return 0;
    render_width = c.sw; render_height = c.sh; output_width = c.ow; output_height = c.oh;
    Config legacy{sizeof(Config), 1, 1, {}}; memcpy(legacy.report, c.report, sizeof(c.report));
    return WePlayOn12SpatialInitialize(&legacy);
}

extern "C" DWORD WINAPI WePlayOn12SceneInitialize(void* opaque) {
    WaterOn12Identity::Guard guard; UpscaleConfig c{}; SIZE_T read=0;
    if(original_getter||!opaque||!ReadProcessMemory(GetCurrentProcess(),opaque,&c,sizeof(c),&read)||read!=sizeof(c)
        ||c.size!=sizeof(c)||c.version!=3||c.flags!=3||c.sw<640||c.sh<360||c.ow<c.sw||c.oh<c.sh
        ||c.ow>4096||c.oh>4096||c.ow>c.sw*2||c.oh>c.sh*2||static_cast<UINT64>(c.sw)*c.oh!=static_cast<UINT64>(c.sh)*c.ow)return 0;
    scene_mode=true;render_width=c.sw;render_height=c.sh;output_width=c.ow;output_height=c.oh;scene_extent_basis={c.sw,c.sh,c.ow,c.oh};
    Config legacy{sizeof(Config),1,1,{}};memcpy(legacy.report,c.report,sizeof(c.report));return WePlayOn12SpatialInitialize(&legacy);
}

#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
extern "C" HRESULT On12SpatialFixtureAttach(IDirect3DDevice9* device) {
    WaterOn12Identity::Guard guard; wrapper = GetModuleHandleW(L"dxwrapper.dll");
    if (!Module(wrapper, Wrapper)) return E_NOINTERFACE;
    apphelp = GetModuleHandleW(L"apphelp.dll"); return Attach(device);
}
#include "on12_feature_hold_gpu.h"
#include "on12_hook_cost_gpu.h"
extern "C" int On12SpatialFixtureHold(IDirect3DDevice9* device,D3DPRESENT_PARAMETERS* pp,IDirect3DVertexShader9* v,IDirect3DPixelShader9* p,unsigned* checks){
    errors=0;const int line=!scene_mode||!context?-1:FeatureHoldGpu::Run(device,*pp,v,p);*checks=FeatureHoldGpu::checks;return line;}
static bool FixtureEnd();
extern "C" bool On12SpatialFixtureClose() {
    WaterOn12Identity::Guard guard; const UINT64 expected_presents=scene_mode?4u:1u,expected_resets=scene_mode?4u:1u,expected_applied=scene_mode?3u:1u;
    const UINT64 expected_errors=scene_mode?1u:0u; // The scene test provokes one refused Reset; HookReset counts it.
    if(scene_mode)std::fprintf(stderr,"scene close: presents=%llu original=%llu output=%llu resets=%llu failure=%lu errors=%llu applied=%llu ui_calls=%llu upscaled=%llu ui_width=%u scene_hr=%08lx\n",
        presents,original_calls,output_calls,resets,failure,errors,Stats().applied,ui_draw_calls,scene?scene->Stats().upscaled:0,scene?scene->Stats().ui_width:0,scene?scene->Stats().failure:E_FAIL);
    if (!context || presents != expected_presents || original_calls + output_calls != expected_presents || resets != expected_resets || failure || errors != expected_errors || Stats().applied != expected_applied
        || (output_width&&!scene_mode && (output_calls != 1 || !output_validated))
        || (scene_mode&&(!scene||scene->Stats().upscaled!=3||scene->Stats().ui_width!=32||ui_draw_calls!=3))) return false;
    return FixtureEnd();
}
extern "C" bool On12SpatialFixtureHoldClose(){WaterOn12Identity::Guard guard;const bool good=context&&!failure&&!errors&&FixtureEnd();if(!good)std::fprintf(stderr,"feature hold close: failure %lu errors %llu last %08lx\n",failure,errors,last_result);return good;}
static bool FixtureEnd() {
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
    WaterOn12Identity::Guard guard; render_width = render_height = 32; output_width = output_height = 64; validate_output = validate;
    return Attach(device);
}
extern "C" HRESULT On12SpatialFixtureSceneAttach(IDirect3DDevice9* device,IDirect3DVertexShader9* v,IDirect3DPixelShader9* p){
    WaterOn12Identity::Guard guard;scene_mode=true;render_width=render_height=16;output_width=output_height=32;scene_extent_basis={16,16,32,32};
    const HRESULT hr=Attach(device);if(SUCCEEDED(hr))boundary->FixtureUi(v,p);return hr;
}
extern "C" bool On12SpatialFixtureTemporalRead(bool ui){
    if(!scene||!context||!SceneOwn(admitted)||scene->Ui()!=ui)return false;
    WaterOn12Identity::Guard guard;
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
