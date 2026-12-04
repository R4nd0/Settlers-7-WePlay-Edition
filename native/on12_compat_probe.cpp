// On12 compatibility probe (x86). The launcher runs it before every game start
// with "On12 (experimental)" selected; see docs/ON12-PRODUCT-INTEGRATION.md.
//
//   on12_compat_probe.exe <game Bin directory> <expected d3d9on12.dll SHA-256>
//
// It preloads the WePlay D3D9On12 runtime from the game directory, creates a
// D3D9On12 device through the Windows d3d9.dll (the same private interface the
// game uses through dxwrapper), draws with the fixed-function pipeline (which
// D3D9On12 converts into signed DXBC shaders), reads the result back and
// presents once. Exit code 0 and one JSON line mean
// the runtime works with this Windows build; any other code means: start the
// game with DXVK. The probe writes no files.
#include <windows.h>
#include <d3d9.h>
#include <cstdio>
#include <string>
#include "water_on12_identity.h"

namespace {
struct D3D9On12Args {
    BOOL Enable9On12;
    IUnknown* pD3D12Device;
    IUnknown* ppD3D12Queues[2];
    UINT NumQueues;
    UINT NodeMask;
};
using Create9On12 = IDirect3D9*(WINAPI*)(UINT, D3D9On12Args*, UINT);

int Fail(int code, const char* stage, HRESULT hr = S_OK) {
    std::printf("{\"ok\":false,\"code\":%d,\"stage\":\"%s\",\"hr\":%ld}\n", code, stage, static_cast<long>(hr));
    return code;
}

struct Vertex { float x, y, z, rhw; DWORD colour; };
constexpr UINT Size = 64;
constexpr DWORD Red = 0xffff0000u, Green = 0xff00ff00u;
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3 || wcslen(argv[2]) != 64) return Fail(2, "arguments");
    char expected[65]{};
    for (int i = 0; i < 64; ++i) {
        const wchar_t c = argv[2][i];
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f'))) return Fail(2, "arguments");
        expected[i] = static_cast<char>(c);
    }
    const std::wstring runtime = std::wstring(argv[1]) + L"\\d3d9on12.dll";
    if (!WaterOn12Identity::Pin(runtime.c_str(), expected)) return Fail(3, "runtime_identity");
    // Loaded by full path first: the OS d3d9.dll then finds this module by name.
    const HMODULE local = LoadLibraryExW(runtime.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!local) return Fail(4, "runtime_load", HRESULT_FROM_WIN32(GetLastError()));
    if (!GetProcAddress(local, "WePlayOn12PresentationControl")) return Fail(5, "runtime_exports");
    const HMODULE system = LoadLibraryExW(L"d3d9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!system) return Fail(10, "system_d3d9", HRESULT_FROM_WIN32(GetLastError()));
    const auto create = reinterpret_cast<Create9On12>(GetProcAddress(system, "Direct3DCreate9On12"));
    if (!create) return Fail(11, "no_d3d9on12_entry");
    D3D9On12Args args{TRUE, nullptr, {nullptr, nullptr}, 0, 0};
    IDirect3D9* d3d = create(D3D_SDK_VERSION, &args, 1);
    if (!d3d) return Fail(12, "create_d3d9on12");
    if (GetModuleHandleW(L"d3d9on12.dll") != local) { d3d->Release(); return Fail(13, "foreign_runtime"); }

    WNDCLASSW type{}; type.lpfnWndProc = DefWindowProcW; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"WePlayOn12Probe";
    RegisterClassW(&type);
    const HWND window = CreateWindowExW(0, type.lpszClassName, L"WePlay On12 probe", WS_POPUP, 0, 0, Size, Size, nullptr, nullptr, type.hInstance, nullptr);
    if (!window) { d3d->Release(); return Fail(14, "window"); }
    D3DPRESENT_PARAMETERS pp{};
    pp.BackBufferWidth = Size; pp.BackBufferHeight = Size; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.BackBufferCount = 1;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = window; pp.Windowed = TRUE;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9* device = nullptr;
    HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
        D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &pp, &device);
    int result = 0;
    IDirect3DSurface9 *target = nullptr, *copy = nullptr;
    if (FAILED(hr)) result = Fail(20, "create_device", hr);
    if (!result) {
        const Vertex quad[4]{{0, 0, 0.5f, 1, Green}, {Size, 0, 0.5f, 1, Green}, {0, Size, 0.5f, 1, Green}, {Size, Size, 0.5f, 1, Green}};
        if (FAILED(hr = device->Clear(0, nullptr, D3DCLEAR_TARGET, Red, 1.0f, 0))) result = Fail(21, "clear", hr);
        else if (FAILED(hr = device->BeginScene())) result = Fail(22, "begin_scene", hr);
        else {
            device->SetRenderState(D3DRS_LIGHTING, FALSE);
            device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            device->SetRenderState(D3DRS_ZENABLE, FALSE);
            device->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
            if (FAILED(hr = device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex)))) result = Fail(23, "draw", hr);
            device->EndScene();
        }
    }
    if (!result && FAILED(hr = device->GetRenderTarget(0, &target))) result = Fail(24, "render_target", hr);
    if (!result && FAILED(hr = device->CreateOffscreenPlainSurface(Size, Size, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr))) result = Fail(25, "readback_surface", hr);
    if (!result && FAILED(hr = device->GetRenderTargetData(target, copy))) result = Fail(26, "readback", hr);
    if (!result) {
        D3DLOCKED_RECT locked{};
        if (FAILED(hr = copy->LockRect(&locked, nullptr, D3DLOCK_READONLY))) result = Fail(27, "lock", hr);
        else {
            const auto* row = static_cast<const BYTE*>(locked.pBits) + locked.Pitch * (Size / 2);
            const DWORD pixel = reinterpret_cast<const DWORD*>(row)[Size / 2] | 0xff000000u;
            copy->UnlockRect();
            // Red means the converted shaders never ran (for example unsigned DXBC).
            if (pixel != Green) result = Fail(28, "shader_output", static_cast<HRESULT>(pixel));
        }
    }
    if (!result && FAILED(hr = device->Present(nullptr, nullptr, nullptr, nullptr))) result = Fail(29, "present", hr);
    if (copy) copy->Release();
    if (target) target->Release();
    if (device) device->Release();
    d3d->Release();
    DestroyWindow(window);
    if (!result) std::printf("{\"ok\":true,\"code\":0}\n");
    return result;
}
