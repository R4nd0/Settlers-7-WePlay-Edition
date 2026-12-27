// Part of on12_spatial_hook.cpp (docs/ON12-HOOK-MODULES.md): process and device.
// Owns: admitted device and owner thread, frame context, sizes, failure and
// counters, hook slots, stop state, and the per-draw cache of the device state.
#pragma once

namespace {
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
bool wrapper_teardown = false; // on12_wrapper_teardown.h: dxwrapper's write after free is left out.
IDirect3DDevice9* admitted = nullptr; DWORD owner = 0;
// Process-lifetime host: never run a COM destructor after renderer DLL teardown.
On12Graphics::FrameContext* context = nullptr;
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
DWORD failure = 0, sequence = 0; HRESULT last_result = S_OK;
UINT width = 0, height = 0;
DWORD render_stage = 0, source_present_flags = 0; BOOL source_auto_depth = FALSE;
std::uint64_t presents = 0, resets = 0, errors = 0, original_calls = 0;
std::uint64_t output_calls = 0;
thread_local bool internal = false;
#ifdef S7_ON12_SPATIAL_GPU_FIXTURE
bool (*validate_output)(IDirect3DDevice9*, IDirect3DSurface9*) = nullptr;
bool output_validated = false;
#endif
struct Scope {bool previous=internal;Scope(){internal=true;}~Scope(){internal=previous;}};
// The per-draw hooks share one floating-point state save when any of them is
// active (each Guard saves and restores 512 bytes of FPU/SSE state).
bool draw_guarded=false;
struct MotionAssetFile {HANDLE value=INVALID_HANDLE_VALUE;~MotionAssetFile(){if(value!=INVALID_HANDLE_VALUE)CloseHandle(value);}};
// D3D9On12 telemetry exported by the patched runtime (0xffffffff if absent).
DWORD RuntimeQuery(std::uintptr_t which){using Query=DWORD(WINAPI*)(void*);static const auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"d3d9on12.dll"),"WePlayOn12WaterQuery"));
    return query?query(reinterpret_cast<void*>(which)):0xffffffffu;}

// Per-draw device state cache (camera_motion_mode bit 6 = 64). The hooks call
// D3D9 Get* through dxwrapper and the On12 runtime on every draw; the values
// only change through the hooked Set* calls, state-block Apply, Reset and
// Present, which bump these generations. Internal changes restore state.
std::uint64_t target_generation=1,view_generation=1,shader_generation=1;bool draw_cache_enabled=false;
struct DrawState{std::uint64_t target_generation=0,view_generation=0,shader_generation=0;IDirect3DSurface9* target=nullptr;D3DSURFACE_DESC desc{};HRESULT target_hr=E_FAIL;
    D3DVIEWPORT9 viewport{};HRESULT view_hr=E_FAIL;IDirect3DVertexShader9* vs=nullptr;IDirect3DPixelShader9* ps=nullptr;HRESULT shader_hr=E_FAIL;} draw_state;
std::uint64_t draw_cache_hits=0,draw_cache_misses=0;
// c12 to c17, the camera and depth scale of the depth pass, as the game has set them. Any set that touches one of them,
// a state block, Present and Reset end it.
std::atomic_bool camera_rows_known{false};std::array<float,24> camera_rows{};
void InvalidateDrawState()noexcept{++target_generation;++view_generation;++shader_generation;camera_rows_known=false;}
// While the game records a block its sets do not reach the device.
bool block_recording=false;
// How often the game does it (live report): sets of vertex constants, and binds of programs.
std::uint64_t constant_sets=0,program_binds=0;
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
// Reads a switch file of one fixed packet that starts with its size, version 1
// and a sequence. The caller checks its values and that the sequence is new.
template<class Packet> bool ReadCommand(const wchar_t* name,Packet& command){
    MotionAssetFile file;file.value=CreateFileW((directory+L"\\"+name).c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file.value==INVALID_HANDLE_VALUE)return false;BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER size{};DWORD read=0;
    return GetFileInformationByHandle(file.value,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&GetFileSizeEx(file.value,&size)&&size.QuadPart==sizeof(command)
        &&ReadFile(file.value,&command,sizeof(command),&read,nullptr)&&read==sizeof(command)&&command.size==sizeof(command)&&command.version==1;
}
}
