// The roads class on a given D3D9On12 runtime, over an own plane and own textures (docs/REMASTER-ROADS.md).
//   roads_fixture.exe <runtime folder or -> <prepared folder>
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include "remaster_roads.h"
#include <d3d9on12.h>
#include "fixture_card.h"
#pragma comment(lib, "user32.lib")
using namespace RemasterRoads;

namespace {
int failures = 0;
bool Check(bool good, const char* what) { if (!good) ++failures; std::printf("  %s %s\n", good ? "ok  " : "FAIL", what); std::fflush(stdout); return good; }
double Now() { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return 1000.0 * t.QuadPart / f.QuadPart; }
constexpr UINT W = 1707, H = 960;
using Picture = std::vector<DWORD>;

std::vector<char> File(const std::wstring& path) {
    std::ifstream in(path.c_str(), std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

struct Pair { std::string name; ComPtr<IDirect3DVertexShader9> vertex, own; ComPtr<IDirect3DPixelShader9> pixel; };

struct Draw {
    Roads* roads = nullptr; IDirect3DDevice9* device;
    Draw(Roads* f, IDirect3DDevice9* d, IDirect3DVertexShader9* v, IDirect3DPixelShader9* p) : device(d) { if (f && f->Begin(d, v, p)) roads = f; }
    ~Draw() { if (roads) roads->End(device); }
};

struct Stage {
    ComPtr<IDirect3D9> api; ComPtr<IDirect3DDevice9> d; ComPtr<IDirect3DSurface9> target, copy; ComPtr<IDirect3DTexture9> noise; ComPtr<IDirect3DVertexDeclaration9> layout;
    ComPtr<IDirect3DQuery9> done; D3DPRESENT_PARAMETERS pp{};
    std::vector<Pair> pairs; float mark = 0, depth = 0;  // c69: colour of a marked road; view depth in cm

    bool Create(const wchar_t* runtime, const std::wstring& folder) {
        FixtureCard::Runtime(runtime);
        const HMODULE system = LoadLibraryExW(L"d3d9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        using Entry = IDirect3D9* (WINAPI*)(UINT, D3D9ON12_ARGS*, UINT);
        const auto create = system ? reinterpret_cast<Entry>(GetProcAddress(system, "Direct3DCreate9On12")) : nullptr;
        if (!create) return false;
        D3D9ON12_ARGS args{}; args.Enable9On12 = TRUE;
        api.Attach(create(D3D_SDK_VERSION, &args, 1));
        WNDCLASSW type{}; type.lpfnWndProc = DefWindowProcW; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"RemasterRoads";
        RegisterClassW(&type);
        const HWND window = CreateWindowExW(0, type.lpszClassName, L"Remaster roads fixture", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, type.hInstance, nullptr);
        pp.Windowed = TRUE; pp.BackBufferWidth = pp.BackBufferHeight = 64; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = window; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        if (!api || FAILED(FixtureCard::Create(api.Get(), window, &pp, &d))) return false;
        const D3DVERTEXELEMENT9 parts[] = {{0, 0, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()};
        if (FAILED(d->CreateVertexDeclaration(parts, &layout)) || !Targets()) return false;
        const auto image = File(folder + L"\\noise.bin");
        if (FAILED(d->CreateTexture(1024, 1024, 11, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &noise, nullptr)) || image.size() < 16 + 1024 * 1024 * 4) return false;
        const char* at = image.data() + 16;
        for (UINT n = 0; n < 11; ++n) { D3DLOCKED_RECT r{}; noise->LockRect(n, &r, nullptr, 0); for (UINT y = 0; y < 1024u >> n; ++y, at += (1024 >> n) * 4) std::memcpy(static_cast<char*>(r.pBits) + size_t(y) * r.Pitch, at, (1024 >> n) * 4); noise->UnlockRect(n); }
        std::ifstream list((folder + L"\\list.txt").c_str());
        Pair p;
        for (int n = 0; list >> p.name; ++n) {
            const auto part = [&](const wchar_t* suffix) { return File(folder + L"\\" + std::to_wstring(n) + suffix); };
            const auto vs = part(L".vs"), ps = part(L".ps"), own = part(L".own");
            if (vs.empty() || ps.empty() || own.empty() || FAILED(d->CreateVertexShader(reinterpret_cast<const DWORD*>(vs.data()), p.vertex.ReleaseAndGetAddressOf())) || FAILED(d->CreatePixelShader(reinterpret_cast<const DWORD*>(ps.data()), p.pixel.ReleaseAndGetAddressOf()))
                || FAILED(d->CreateVertexShader(reinterpret_cast<const DWORD*>(own.data()), p.own.ReleaseAndGetAddressOf()))) return false;
            pairs.push_back(p);
        }
        return !pairs.empty();
    }
    bool Targets() {
        return SUCCEEDED(d->CreateRenderTarget(W, H, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr)) && SUCCEEDED(d->CreateOffscreenPlainSurface(W, H, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr))
            && SUCCEEDED(d->CreateQuery(D3DQUERYTYPE_EVENT, &done));
    }
    void Bind(const Pair& p) {
        d->SetRenderTarget(0, target.Get()); d->SetRenderState(D3DRS_ZENABLE, FALSE); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d->SetVertexDeclaration(layout.Get()); d->SetVertexShader(p.own.Get()); d->SetPixelShader(p.pixel.Get());
        for (DWORD s = 0; s < 11; ++s) {
            d->SetTexture(s, noise.Get());
            for (const auto& v : {std::pair{D3DSAMP_ADDRESSU, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_ADDRESSV, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_MINFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MAGFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MIPFILTER, DWORD(D3DTEXF_LINEAR)}}) d->SetSamplerState(s, v.first, v.second);
        }
        float c[200][4]{};
        for (auto& r : c) for (float& v : r) v = .5f;
        const float set[][5] = {{5, -.54f, -.54f, .64f, 0}, {6, 1, .95f, .85f, 1}, {69, mark, 0, 0, 0}};
        for (const auto& s : set) std::memcpy(c[static_cast<int>(s[0])], s + 1, 16);
        d->SetPixelShaderConstantF(0, c[0], 200);
        const float far_[4] = {depth}; d->SetVertexShaderConstantF(250, far_, 1);
    }
    void Plane() { const float v[] = {-1, -1, 1, -1, -1, 1, 1, 1}; d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, 8); }
    bool Render(const Pair& p, Roads* m, Picture& out) {
        bool replaced = false;
        if (m) m->Frame();
        Bind(p);
        d->BeginScene(); d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff8a6a4a, 1, 0);
        { Draw draw(m, d.Get(), p.vertex.Get(), p.pixel.Get()); replaced = draw.roads != nullptr; Plane(); }
        d->EndScene();
        D3DLOCKED_RECT r{};
        if (FAILED(d->GetRenderTargetData(target.Get(), copy.Get())) || FAILED(copy->LockRect(&r, nullptr, D3DLOCK_READONLY))) return false;
        out.resize(W * H);
        for (UINT y = 0; y < H; ++y) std::memcpy(&out[y * W], static_cast<char*>(r.pBits) + size_t(y) * r.Pitch, W * 4);
        copy->UnlockRect();
        return replaced;
    }
    void Wait() { FixtureCard::Wait(done.Get()); }
};

// Largest difference of colour, of alpha.
std::array<int, 2> Difference(const Picture& a, const Picture& b) {
    std::array<int, 2> most{};
    for (size_t n = 0; n < a.size(); ++n) for (int s = 0; s < 32; s += 8) { int& m = most[s == 24]; m = std::max(m, std::abs(int(a[n] >> s & 255) - int(b[n] >> s & 255))); }
    return most;
}

int Run(Stage& g, const std::wstring& folder) {
    const std::wstring table = folder + L"\\roads.bin", picture = folder + L"\\roads-detail.bin";
    Settings on; on.enabled = true; on.edge[2] = 1;
    Roads f;
    if (!Check(f.Open(table, picture, on), "roads file opened")) return 1;
    Picture a, b, c;
    for (const Pair& p : g.pairs) {
        std::printf("  %s\n", p.name.c_str());
        g.Render(p, nullptr, a); const bool first = g.Render(p, &f, b), second = g.Render(p, &f, c);
        Check(first && second && Difference(a, b)[0] > 8, "replaced, another picture"); Check(b == c, "same input, same picture");
        if (p.name.find("Detail") != std::string::npos) Check(Difference(a, b)[1] == 0, "alpha untouched");
        ComPtr<IDirect3DPixelShader9> bound; g.d->GetPixelShader(&bound); Check(bound == p.pixel, "original program bound again");
        Settings none{{0, 0, 0, 0}, {0, 0, 1, 0}, {0, 0, 1, 0}, .2f, true}; f.Set(none); const bool drawn = g.Render(p, &f, c); const auto rest = Difference(a, c);
        std::printf("  strength 0: colour differs by at most %d of 255\n", rest[0]); Check(drawn && rest[0] <= 1 && !rest[1], "strength 0: the original picture");
        Settings off; f.Set(off); Check(!g.Render(p, &f, c) && c == a, "off: byte-identical to the original"); f.Set(on);
        Settings light = on; light.edge[2] = 0; f.Set(light); Check(g.Render(p, &f, c) && Difference(a, c)[0] > 8, "light level: another picture"); f.Set(on);
        if (p.name.find("PS_Main") == 0) { g.mark = .4f; Picture m; g.Render(p, nullptr, m); const bool on_mark = g.Render(p, &f, c); g.mark = 0; const auto d = Difference(m, c);
            std::printf("  marked road: differs by at most %d of 255\n", std::max(d[0], d[1])); Check(on_mark && m != a && d[0] <= 1 && d[1] <= 1, "marked road: the original picture"); }
    }
    // A map without grass colour for the road: its own picture is the map, brighter light on the ground.
    for (int n = 0; n < 2; ++n) {
        const Pair& p = g.pairs[n]; Check(p.name.find("PS_Main") == 0, "a road program");
        RemasterSlots::ground_light[0] = 1.3f; RemasterSlots::ground_light[1] = .8f;
        const float part[4] = {.5f, .5f, .4f, .4f}; std::memcpy(RemasterSlots::landscape_place[1], part, 16);  // the places run from -1 to 1
        const auto show = [&](bool map, float depth, Picture& out) { RemasterSlots::landscape = map ? g.noise.Get() : nullptr; g.depth = depth; const bool drawn = g.Render(p, &f, out); g.depth = 0; RemasterSlots::landscape = nullptr; return drawn; };
        const auto alpha = [](const Picture& a) { double sum = 0; for (DWORD v : a) sum += v >> 24; return sum / a.size(); };
        Check(show(false, 0, a) && show(true, 2000, b) && show(false, 2000, c) && b == c && Difference(a, c)[1] == 0, "near: the map changes nothing");
        Check(show(true, 14900, b) && show(false, 14900, c) && Difference(b, c)[0] > 8 && !Difference(b, c)[1], "far: colour of the map, same border");
        { const float beyond[4] = {2, 2, .1f, .1f}; std::memcpy(RemasterSlots::landscape_place[1], beyond, 16); Check(show(true, 14900, b) && show(false, 14900, c) && b == c, "beyond the part of the map the picture shows: as without it"); std::memcpy(RemasterSlots::landscape_place[1], part, 16); }
        std::printf("  mean alpha at 150, 200, 246 m:"); double last = 1e9; bool falls = true;
        for (float depth : {14900.f, 20000.f, 24600.f}) { show(true, depth, b); const double now = alpha(b); std::printf(" %.1f", now); falls &= now < last; last = now; }
        std::printf("\n"); Check(falls && last < .01, "the road ends before the game's end");
        g.mark = .4f; Picture m; g.depth = 20000; g.Render(p, nullptr, m); g.depth = 0; Check(show(true, 20000, c) && Difference(m, c)[0] <= 1 && Difference(m, c)[1] <= 1, "marked road: the original picture far away too"); g.mark = 0;
        RemasterSlots::ground_light[0] = RemasterSlots::ground_light[1] = 1;
    }
    const Pair& p = g.pairs.front();
    { Pair mixed = p; mixed.vertex = g.pairs[2].vertex; Check(mixed.vertex != p.vertex && !f.Foreign(mixed.vertex.Get(), p.pixel.Get()) && !g.Render(mixed, &f, b), "known pixel program with another vertex program: original");
      Check(f.Foreign(mixed.vertex.Get(), p.pixel.Get()) && !f.Foreign(p.vertex.Get(), p.pixel.Get()), "foreign pair remembered, road pair not"); }
    { float slot[4]{}; ComPtr<IDirect3DBaseTexture9> t; ComPtr<IDirect3DSurface9> rt; g.Render(p, &f, b); g.d->GetTexture(4, &t); g.d->GetPixelShaderConstantF(6, slot, 1); g.d->GetRenderTarget(0, &rt);
      Check(t.Get() == g.noise.Get() && slot[1] == .95f && rt == g.target, "the game's texture, constants and target untouched"); }
    auto raw = File(table);
    const auto damaged = [&](size_t at, size_t keep, const char* what) {
        auto bytes = raw; if (at < bytes.size()) bytes[at] ^= 1; bytes.resize(std::min(bytes.size(), keep));
        const std::wstring path = folder + L"\\damaged.bin"; std::ofstream(path.c_str(), std::ios::binary).write(bytes.data(), bytes.size());
        Roads bad; Check(!bad.Open(path, picture, on) && !g.Render(p, &bad, b), what);
    };
    damaged(60, raw.size(), "damaged table refused"); damaged(raw.size() - 9, raw.size(), "damaged program refused"); damaged(raw.size(), raw.size() / 2, "short file refused");
    { Roads none; Check(!none.Open(folder + L"\\missing", picture, on) && !g.Render(p, &none, b), "missing file: original");
      Check(!none.Open(table, folder + L"\\missing", on) && !g.Render(p, &none, b), "missing picture: original"); }
    g.Render(p, &f, a); f.Release(g.d.Get());
    g.target.Reset(); g.copy.Reset(); g.done.Reset();
    { ComPtr<IDirect3DSurface9> back; g.d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back); g.d->SetRenderTarget(0, back.Get()); }
    Check(SUCCEEDED(g.d->Reset(&g.pp)) && g.Targets(), "device reset succeeds");
    Check(g.Render(p, &f, b) && a == b, "same picture after the reset");
    for (const Pair& q : g.pairs) {
        std::array<std::vector<double>, 2> times;
        for (int n = 0; n < 32; ++n) {
            g.Bind(q); g.d->BeginScene(); g.Wait(); const double t = Now();
            for (int i = 0; i < 40; ++i) { Draw draw(n % 2 ? &f : nullptr, g.d.Get(), q.vertex.Get(), q.pixel.Get()); g.Plane(); }
            g.Wait(); if (n > 1) times[n % 2].push_back((Now() - t) / 40); g.d->EndScene();
        }
        for (auto& t : times) std::sort(t.begin(), t.end());
        std::printf("  %-24s full picture %.3f -> %.3f ms\n", q.name.c_str(), times[0][7], times[1][7]);
    }
    { g.Bind(p); const double t = Now(); for (int n = 0; n < 20000; ++n) Draw draw(&f, g.d.Get(), p.vertex.Get(), p.pixel.Get()); std::printf("  processor: %.2f us per replaced draw\n", (Now() - t) / 20); }
    f.Release(g.d.Get()); f.Close();
    return failures != 0;
}
}

int wmain(int count, wchar_t** values) {
    if (count != 3) return 2;
    Stage g;
    if (!g.Create(values[1], values[2])) { std::printf("  no device or files\n"); return 3; }
    const int result = Run(g, values[2]);
    std::printf("%s\n", result ? "FAILED" : "passed");
    return result;
}
