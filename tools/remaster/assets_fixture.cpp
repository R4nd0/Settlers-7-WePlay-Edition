// Stand-alone proof of the texture overrides and their memory cost (docs/REMASTER-ASSETS.md).
//   assets_fixture.exe <runtime folder or -> <pack folder> override|memory|formats
// x86 like the game; loads a given D3D9On12 runtime like native/on12_compat_probe.cpp.
#include <algorithm>
#include "assets_override.h"
#include <d3d9on12.h>
#include <dxgi1_4.h>
#include <psapi.h>
#include <cstdio>
#include <functional>
#include <wrl/client.h>
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "user32.lib")
using Microsoft::WRL::ComPtr;
using namespace RemasterAssets;

namespace {
int failures = 0;
bool Check(bool good, const char* what) { if (!good) ++failures; std::printf("  %s %s\n", good ? "ok  " : "FAIL", what); std::fflush(stdout); return good; }
double Now() { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return 1000.0 * t.QuadPart / f.QuadPart; }

struct Space { double used, largest, commit, video, shared; };
struct Device {
    ComPtr<IDirect3D9> api; ComPtr<IDirect3DDevice9> d; ComPtr<IDirect3DSurface9> target, copy; ComPtr<IDXGIAdapter3> adapter;
    D3DPRESENT_PARAMETERS pp{}; HWND window = nullptr;

    bool Create(const wchar_t* runtime) {
        if (wcscmp(runtime, L"-")) {
            const HMODULE local = LoadLibraryExW((std::wstring(runtime) + L"\\d3d9on12.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
            if (!local) return false;
        }
        const HMODULE system = LoadLibraryExW(L"d3d9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        using Entry = IDirect3D9* (WINAPI*)(UINT, D3D9ON12_ARGS*, UINT);
        const auto create = system ? reinterpret_cast<Entry>(GetProcAddress(system, "Direct3DCreate9On12")) : nullptr;
        if (!create) return false;
        D3D9ON12_ARGS args{}; args.Enable9On12 = TRUE;
        api.Attach(create(D3D_SDK_VERSION, &args, 1));
        WNDCLASSW type{}; type.lpfnWndProc = DefWindowProcW; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"RemasterAssets";
        RegisterClassW(&type);
        window = CreateWindowExW(0, type.lpszClassName, L"Remaster assets fixture", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, type.hInstance, nullptr);
        pp.Windowed = TRUE; pp.BackBufferWidth = pp.BackBufferHeight = 64; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
        pp.hDeviceWindow = window; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        if (!api || FAILED(api->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &pp, &d))) return false;
        ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter> first;
        if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumAdapters(0, &first))) first.As(&adapter);
        return Targets();
    }
    bool Targets() {
        return SUCCEEDED(d->CreateRenderTarget(8, 8, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr))
            && SUCCEEDED(d->CreateOffscreenPlainSurface(8, 8, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr));
    }
    // One pixel of a full-target quad; mip bias picks a level.
    DWORD Draw(IDirect3DTexture9* texture, float bias = 0, bool read = true) {
        struct Vertex { float x, y, z, w, u, v; } quad[] = {{-.5f, -.5f, 0, 1, 0, 0}, {7.5f, -.5f, 0, 1, 1, 0}, {-.5f, 7.5f, 0, 1, 0, 1}, {7.5f, 7.5f, 0, 1, 1, 1}};
        d->SetRenderTarget(0, target.Get()); d->SetRenderState(D3DRS_ZENABLE, FALSE); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); d->SetRenderState(D3DRS_LIGHTING, FALSE);
        d->SetTexture(0, texture); d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1); d->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_POINT); d->SetSamplerState(0, D3DSAMP_MIPMAPLODBIAS, *reinterpret_cast<DWORD*>(&bias));
        d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
        d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff123456, 1, 0);
        if (FAILED(d->BeginScene()) || FAILED(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex))) || FAILED(d->EndScene())) return 0;
        d->SetTexture(0, nullptr);
        DWORD pixel = 0; D3DLOCKED_RECT lock{};
        if (read && SUCCEEDED(d->GetRenderTargetData(target.Get(), copy.Get())) && SUCCEEDED(copy->LockRect(&lock, nullptr, D3DLOCK_READONLY))) {
            std::memcpy(&pixel, static_cast<char*>(lock.pBits) + 4 * lock.Pitch + 16, 4); copy->UnlockRect();
        }
        return pixel;
    }
    void Frames(int count) { for (int n = 0; n < count; ++n) { ComPtr<IDirect3DSurface9> back; d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back); d->SetRenderTarget(0, back.Get()); d->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1, 0); d->Present(nullptr, nullptr, nullptr, nullptr); } }
    Space Measure() {
        Space s{}; MEMORY_BASIC_INFORMATION m{};
        for (char* at = nullptr; VirtualQuery(at, &m, sizeof m); at = static_cast<char*>(m.BaseAddress) + m.RegionSize) {
            if (m.State == MEM_FREE) s.largest = std::max(s.largest, m.RegionSize / 1048576.0); else s.used += m.RegionSize / 1048576.0;
            if (reinterpret_cast<uintptr_t>(m.BaseAddress) + m.RegionSize < reinterpret_cast<uintptr_t>(m.BaseAddress)) break;
        }
        PROCESS_MEMORY_COUNTERS_EX p{}; GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&p), sizeof p); s.commit = p.PrivateUsage / 1048576.0;
        DXGI_QUERY_VIDEO_MEMORY_INFO v{};
        if (adapter && SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &v))) s.video = v.CurrentUsage / 1048576.0;
        if (adapter && SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &v))) s.shared = v.CurrentUsage / 1048576.0;
        return s;
    }
};

// Solid DXT1 texture in the managed pool, filled the way the engine does it: lock each level and copy.
ComPtr<IDirect3DTexture9> Original(IDirect3DDevice9* d, UINT size, UINT levels, WORD colour, D3DPOOL pool = D3DPOOL_MANAGED, D3DFORMAT format = D3DFMT_DXT1) {
    ComPtr<IDirect3DTexture9> t, staging;
    if (FAILED(d->CreateTexture(size, size, levels, 0, format, pool, &t, nullptr))) return nullptr;
    if (pool == D3DPOOL_DEFAULT && FAILED(d->CreateTexture(size, size, levels, 0, format, D3DPOOL_SYSTEMMEM, &staging, nullptr))) return nullptr;
    IDirect3DTexture9* fill = staging ? staging.Get() : t.Get();
    for (UINT n = 0; n < fill->GetLevelCount(); ++n) {
        const Layout l = Level(format, std::max(1u, size >> n), std::max(1u, size >> n)); D3DLOCKED_RECT lock{};
        if (FAILED(fill->LockRect(n, &lock, nullptr, 0))) return nullptr;
        for (UINT y = 0; y < l.rows; ++y) for (UINT x = 0; x < l.row; x += 8) { const WORD block[4] = {colour, colour, 0, 0}; std::memcpy(static_cast<char*>(lock.pBits) + y * lock.Pitch + x, block, 8); }
        fill->UnlockRect(n);
    }
    if (staging && FAILED(d->UpdateTexture(staging.Get(), t.Get()))) return nullptr;
    return t;
}

bool Close(DWORD a, DWORD b) { for (int s = 0; s < 32; s += 8) if (std::abs(static_cast<int>(a >> s & 255) - static_cast<int>(b >> s & 255)) > 9) return false; return true; }

// Stands for the engine's texture object: it owns the original, the shown pointer is what gets bound.
struct Owner { ComPtr<IDirect3DTexture9> original; IDirect3DTexture9* shown = nullptr; };

int RunOverride(Device& g, const wchar_t* pack) {
    constexpr DWORD Red = 0xffff0000, Green = 0xff00ff00, Blue = 0xff0000ff;
    const WORD colours[] = {0xf800, 0xf81f, 0xffe0, 0x07ff, 0xffff, 0x8410};  // red, magenta, yellow, cyan, white, grey
    const auto swap = [](void* owner, IDirect3DTexture9* t) { static_cast<Owner*>(owner)->shown = t; };
    const auto restore = [](void* owner) { auto* o = static_cast<Owner*>(owner); o->shown = o->original.Get(); };
    Owner owners[6];
    for (int n = 0; n < 6; ++n) { owners[n].original = Original(g.d.Get(), 64, 3, colours[n]); owners[n].shown = owners[n].original.Get(); }
    const auto pump = [&](Overrides& o, unsigned until) { for (int n = 0; n < 400 && o.counters.applied + o.counters.failed < until; ++n) { o.Pump(g.d.Get(), swap); Sleep(5); } };

    { Overrides none; Check(!none.Open(std::wstring(pack) + L"\\missing"), "a missing pack leaves overrides off"); Check(!none.Request(&owners[0], owners[0].original.Get()), "requests without a pack do nothing"); }
    Limits limits; limits.free_address_bytes = 64u << 20;
    Overrides o;
    if (!Check(o.Open(pack, limits), "pack opened")) return 1;
    Check(o.counters.rejected == 1, "entry with impossible size dropped, the rest kept");
    Check(Close(g.Draw(owners[0].shown), Red), "original drawn before the override");
    Check(o.Request(&owners[0], owners[0].original.Get()), "red original found by content");
    Check(Close(g.Draw(owners[0].shown), Red), "original still drawn while loading");
    Check(o.Request(&owners[1], owners[1].original.Get()), "magenta original found (pack data damaged)");
    { WORD block[4] = {colours[0], colours[0], 0, 0}; std::vector<char> raw; for (int n = 0; n < 256; ++n) raw.insert(raw.end(), reinterpret_cast<char*>(block), reinterpret_cast<char*>(block) + 8);
      Key a{}, b{}; Check(Identity(64, 64, D3DFMT_DXT1, raw.data(), a) && Identity(owners[0].original.Get(), b) && a == b, "identity of the upload source equals that of the texture"); }
    Check(!o.Request(&owners[3], owners[3].original.Get()) && o.counters.misses == 1, "unknown content is a miss");
    pump(o, 2);
    Check(o.counters.applied == 1 && o.counters.failed == 1, "one applied, damaged one refused");
    Check(Close(g.Draw(owners[0].shown, -10), Green), "replacement drawn");
    Check(Close(g.Draw(owners[0].shown), Blue), "small mips of the replacement drawn");
    Check(Close(g.Draw(owners[1].shown), 0xffff00ff), "damaged replacement: original drawn");
    if (SUCCEEDED(g.api->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, Bc7))) {
        o.Request(&owners[4], owners[4].original.Get()); pump(o, 3);
        Check(o.counters.applied == 2 && Close(g.Draw(owners[4].shown), 0xff2080c0), "BC7 replacement drawn");
    } else {
        o.Request(&owners[4], owners[4].original.Get()); pump(o, 3);
        Check(o.counters.failed == 2 && Close(g.Draw(owners[4].shown), 0xffffffff), "BC7 not offered by this runtime: original drawn");
    }
    { Limits tight; tight.video_bytes = 1024; tight.free_address_bytes = 0; Overrides strict; strict.Open(pack, tight); Check(!strict.Request(&owners[0], owners[0].original.Get()), "video budget refuses a replacement");
      tight.video_bytes = 1u << 30; tight.free_address_bytes = ~SIZE_T{0}; Check(strict.Open(pack, tight) && !strict.Request(&owners[0], owners[0].original.Get()), "low address space refuses a replacement"); }
    // Device reset, as on a resolution change.
    o.Lost(restore); g.target.Reset(); g.copy.Reset(); g.d->SetTexture(0, nullptr);
    { ComPtr<IDirect3DSurface9> back; g.d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back); g.d->SetRenderTarget(0, back.Get()); }
    Check(SUCCEEDED(g.d->Reset(&g.pp)) && g.Targets(), "device reset succeeds");
    Check(Close(g.Draw(owners[0].shown), Red), "original drawn after the reset");
    const unsigned done = o.counters.applied + o.counters.failed;
    o.Request(&owners[0], owners[0].original.Get()); pump(o, done + 1);
    Check(Close(g.Draw(owners[0].shown, -10), Green), "replacement back after the reset");
    // The owner is refilled with other content while its replacement is loading.
    o.Request(&owners[0], owners[0].original.Get()); restore(&owners[0]); o.Forget(&owners[0]); Sleep(200); while (o.Pump(g.d.Get(), swap)) {}
    Check(owners[0].shown == owners[0].original.Get() && Close(g.Draw(owners[0].shown), Red), "forgotten request never swaps");
    Check(o.counters.video_bytes == (o.Replacement(&owners[4]) ? 87376u : 0u), "video memory accounting returns");
    return failures != 0;
}

void Row(const char* name, const Space& a, const Space& b, double texture) {
    std::printf("{\"case\":\"%s\",\"texture_mib\":%.1f,\"address_mib\":%.1f,\"commit_mib\":%.1f,\"video_mib\":%.1f,\"shared_mib\":%.1f}\n", name, texture, b.used - a.used, b.commit - a.commit, b.video - a.video, b.shared - a.shared);
    std::fflush(stdout);
}

int RunMemory(Device& g) {
    g.Draw(Original(g.d.Get(), 64, 0, 0xf800).Get()); g.Frames(120);
    const Space start = g.Measure();
    std::printf("{\"case\":\"device\",\"address_mib\":%.1f,\"largest_free_mib\":%.1f,\"commit_mib\":%.1f}\n", start.used, start.largest, start.commit);
    struct Case { const char* name; D3DPOOL pool; D3DFORMAT format; UINT size, count; double bytes; };
    for (const Case& c : {Case{"managed 2048 DXT1", D3DPOOL_MANAGED, D3DFMT_DXT1, 2048, 64, 0}, Case{"default 2048 DXT1", D3DPOOL_DEFAULT, D3DFMT_DXT1, 2048, 64, 0}, Case{"default 4096 DXT1", D3DPOOL_DEFAULT, D3DFMT_DXT1, 4096, 32, 0},
                          Case{"default 4096 DXT5", D3DPOOL_DEFAULT, D3DFMT_DXT5, 4096, 32, 0}, Case{"default 2048 DXT1 again", D3DPOOL_DEFAULT, D3DFMT_DXT1, 2048, 64, 0}, Case{"default 1024 DXT1", D3DPOOL_DEFAULT, D3DFMT_DXT1, 1024, 256, 0}}) {
        const Space before = g.Measure();
        std::vector<ComPtr<IDirect3DTexture9>> kept; double bytes = 0, slowest = 0; const double t = Now();
        for (UINT n = 0; n < c.count; ++n) {
            const double one = Now();
            auto x = Original(g.d.Get(), c.size, 0, static_cast<WORD>(n * 997), c.pool, c.format);
            if (!x) { std::printf("{\"case\":\"%s\",\"failed_at\":%u}\n", c.name, n); ++failures; break; }
            g.Draw(x.Get(), 0, false); g.Frames(1); slowest = std::max(slowest, Now() - one);
            for (UINT s = c.size; s; s >>= 1) { const Layout l = Level(c.format, s, s); bytes += static_cast<double>(l.row) * l.rows; }
            kept.push_back(std::move(x));
        }
        const double spent = Now() - t;
        const Space loaded = g.Measure(); g.Frames(300); Sleep(500); const Space settled = g.Measure();
        Row((std::string(c.name) + " after load").c_str(), before, loaded, bytes / 1048576); Row((std::string(c.name) + " settled").c_str(), before, settled, bytes / 1048576);
        std::printf("{\"case\":\"%s time\",\"ms_per_texture\":%.2f,\"slowest_ms\":%.2f}\n", c.name, spent / c.count, slowest);
        kept.clear(); g.Frames(300); Sleep(500);
        Row((std::string(c.name) + " released").c_str(), before, g.Measure(), bytes / 1048576);
    }
    auto big = Original(g.d.Get(), 2048, 3, 0x1234); Key key{}; double best = 1e9;
    for (int n = 0; n < 20; ++n) { const double t = Now(); Identity(big.Get(), key); best = std::min(best, Now() - t); }
    std::printf("{\"case\":\"identity 2048 DXT1\",\"ms\":%.2f,\"mib_per_s\":%.0f}\n", best, 2.0 / best * 1000);
    return failures != 0;
}

int RunFormats(Device& g) {
    D3DCAPS9 caps{}; g.d->GetDeviceCaps(&caps);
    std::printf("{\"max_texture\":%lu,\"driver_managed\":%s", caps.MaxTextureWidth, caps.Caps2 & D3DCAPS2_CANMANAGERESOURCE ? "true" : "false");
    const struct { const char* name; D3DFORMAT format; } list[] = {{"DXT1", D3DFMT_DXT1}, {"DXT5", D3DFMT_DXT5}, {"ATI1", static_cast<D3DFORMAT>(MAKEFOURCC('A', 'T', 'I', '1'))}, {"ATI2", Ati2}, {"BC7", Bc7}, {"DX10", static_cast<D3DFORMAT>(MAKEFOURCC('D', 'X', '1', '0'))}};
    for (const auto& f : list) {
        ComPtr<IDirect3DTexture9> t;
        std::printf(",\"%s\":[%s,%s]", f.name, SUCCEEDED(g.api->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, f.format)) ? "true" : "false",
                    SUCCEEDED(g.d->CreateTexture(256, 256, 1, 0, f.format, D3DPOOL_DEFAULT, &t, nullptr)) ? "true" : "false");
    }
    std::printf("}\n");
    return 0;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) return 2;
    Device g;
    if (!g.Create(argv[1])) { std::printf("No D3D9On12 device.\n"); return 3; }
    const std::wstring mode = argv[3];
    const int code = mode == L"override" ? RunOverride(g, argv[2]) : mode == L"memory" ? RunMemory(g) : mode == L"formats" ? RunFormats(g) : 2;
    std::printf("%s\n", code ? "FAILED" : "PASSED");
    return code;
}
