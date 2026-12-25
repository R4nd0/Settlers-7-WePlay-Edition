// The effects class on a given D3D9On12 runtime, over an own plane and own textures (docs/REMASTER-EFFECTS.md).
//   effects_fixture.exe <runtime folder or -> <prepared folder>
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include "remaster_fx.h"
#include <d3d9on12.h>
#include "fixture_card.h"
#pragma comment(lib, "user32.lib")
using namespace RemasterFx;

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
    Effects* effects = nullptr; IDirect3DDevice9* device;
    Draw(Effects* f, IDirect3DDevice9* d, IDirect3DVertexShader9* v, IDirect3DPixelShader9* p) : device(d) { if (f && f->Begin(d, v, p)) effects = f; }
    ~Draw() { if (effects) effects->End(device); }
};

struct Stage {
    ComPtr<IDirect3D9> api; ComPtr<IDirect3DDevice9> d; ComPtr<IDirect3DSurface9> target, copy; ComPtr<IDirect3DTexture9> noise; ComPtr<IDirect3DVertexDeclaration9> layout;
    ComPtr<IDirect3DQuery9> done; D3DPRESENT_PARAMETERS pp{};
    std::vector<Pair> pairs;
    bool added = false, dim = false;

    bool Create(const wchar_t* runtime, const std::wstring& folder) {
        FixtureCard::Runtime(runtime);
        const HMODULE system = LoadLibraryExW(L"d3d9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        using Entry = IDirect3D9* (WINAPI*)(UINT, D3D9ON12_ARGS*, UINT);
        const auto create = system ? reinterpret_cast<Entry>(GetProcAddress(system, "Direct3DCreate9On12")) : nullptr;
        if (!create) return false;
        D3D9ON12_ARGS args{}; args.Enable9On12 = TRUE;
        api.Attach(create(D3D_SDK_VERSION, &args, 1));
        WNDCLASSW type{}; type.lpfnWndProc = DefWindowProcW; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"RemasterFx";
        RegisterClassW(&type);
        const HWND window = CreateWindowExW(0, type.lpszClassName, L"Remaster effects fixture", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, type.hInstance, nullptr);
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
        for (DWORD s = 0; s < 6; ++s) {
            d->SetTexture(s, noise.Get());
            for (const auto& v : {std::pair{D3DSAMP_ADDRESSU, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_ADDRESSV, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_MINFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MAGFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MIPFILTER, DWORD(D3DTEXF_LINEAR)}}) d->SetSamplerState(s, v.first, v.second);
        }
        float c[81][4]{};
        for (auto& r : c) for (float& v : r) v = .5f;
        const float set[][5] = {{5, -.542f, -.542f, .643f, 0}, {6, .4f, .7f, .3f, 1}, {8, .15f, .2f, .3f, 0}, {10, -.5f, -.6f, .62f, 0}, {34, .8f, .9f, 0, 0}, {39, 8, .5f, 2, .4f}};
        // A clear day (luminance 1.04, warm). dim: the blue light of a covered sky, where smoke and sky keep the mood of the map.
        const float day[][5] = {{6, 1.15f, 1.03f, .8f, 1}, {8, .34f, .33f, .32f, 0}};
        for (const auto& s : set) std::memcpy(c[static_cast<int>(s[0])], s + 1, 16);
        if (!dim) for (const auto& s : day) std::memcpy(c[static_cast<int>(s[0])], s + 1, 16);
        d->SetPixelShaderConstantF(0, c[0], 81);
        // A camera that looks north and down, one picture per texture, blended or added.
        const float view[4][4] = {{1, 0, 0, 0}, {0, .6f, .8f, .8f}, {0, .8f, -.6f, -.6f}, {0, 0, 0, 100}}, frame[2][4] = {{1, 1, 0, 0}, {0, 0, 0, 0}};
        d->SetVertexShaderConstantF(12, view[0], 4); d->SetVertexShaderConstantF(40, frame[0], 2);
        d->SetRenderState(D3DRS_DESTBLEND, added ? D3DBLEND_ONE : D3DBLEND_INVSRCALPHA);
    }
    void Plane() { const float v[] = {-1, -1, 1, -1, -1, 1, 1, 1}; d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, 8); }
    bool Render(const Pair& p, Effects* m, Picture& out) {
        bool replaced = false;
        if (m) m->Frame();
        Bind(p);
        d->BeginScene(); d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff8a6a4a, 1, 0);
        { Draw draw(m, d.Get(), p.vertex.Get(), p.pixel.Get()); replaced = draw.effects != nullptr; Plane(); }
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
    const std::wstring table = folder + L"\\effects.bin";
    Settings on; on.enabled = true;
    Effects f;
    if (!Check(f.Open(table, on), "effects file opened")) return 1;
    Picture a, b, c;
    for (const Pair& p : g.pairs) {
        std::printf("  %s\n", p.name.c_str());
        g.Render(p, nullptr, a); const bool first = g.Render(p, &f, b), second = g.Render(p, &f, c);
        Check(first && second && (Difference(a, b)[0] > 8 || Difference(a, b)[1] > 8), "replaced, another picture"); if (Difference(a, b)[0] <= 8) std::printf("  differs by %d, alpha %d\n", Difference(a, b)[0], Difference(a, b)[1]); Check(b == c, "same input, same picture");
        if (p.name.find("Particle") != std::string::npos || p.name == "PSCloudCoverMain") {
            // Smoke and sky hold back on purpose under weak blue light (swamp haze, night): changed, but only a little.
            g.dim = true; g.Render(p, nullptr, a); g.Render(p, &f, c); const auto less = Difference(a, c); g.dim = false;
            std::printf("  weak blue light: differs by %d, alpha %d\n", less[0], less[1]); Check(a != c && less[0] <= 12 && less[1] <= 12, "weak blue light: the mood of the map stays");
            g.Render(p, nullptr, a);
        }
        ComPtr<IDirect3DPixelShader9> bound; g.d->GetPixelShader(&bound); Check(bound == p.pixel, "original program bound again");
        Settings none; none.smoke = none.fire = none.sky = none.lightning = none.rain = 0; none.enabled = true; f.Set(none); const bool drawn = g.Render(p, &f, c); const auto rest = Difference(a, c);
        std::printf("  strength 0: colour differs by at most %d of 255\n", rest[0]); Check(drawn && rest[0] <= 1 && rest[1] <= 1, "strength 0: the original picture");
        Settings light = on; light.full = false; f.Set(light); Check(g.Render(p, &f, c), "light level draws");
        Settings off; f.Set(off); Check(!g.Render(p, &f, c) && c == a, "off: byte-identical to the original"); f.Set(on);
    }
    const Pair& p = g.pairs.front();
    { g.added = true; g.Render(p, nullptr, a); Check(g.Render(p, &f, b) && a != b, "added to the scene: flame colours"); g.added = false; }
    { const float camera[4][4] = {{2, 0, 0, 0}, {0, 0, 0, 5}, {0, 3, 0, 0}, {0, 0, 0, 0}}, sun[4] = {0, -.6f, .8f, 0}, wrong[4] = {0, 0, .5f, 0}; float seen[3]{};
      Check(SunInView(camera, sun, seen) && seen[0] == 0 && std::fabs(seen[1] - .8f) < 1e-6f && std::fabs(seen[2] - .6f) < 1e-6f, "sun behind the camera and above"); Check(!SunInView(camera, wrong, seen), "no unit vector: no sun"); }
    { Pair mixed = p; mixed.vertex = g.pairs.back().vertex; Check(mixed.vertex != p.vertex && !f.Foreign(mixed.vertex.Get(), p.pixel.Get()) && !g.Render(mixed, &f, b), "known pixel program with another vertex program: original");
      Check(f.Foreign(mixed.vertex.Get(), p.pixel.Get()) && !f.Foreign(p.vertex.Get(), p.pixel.Get()), "foreign pair remembered, effect pair not"); }
    { float slot[4]{}; ComPtr<IDirect3DBaseTexture9> t; ComPtr<IDirect3DSurface9> rt; g.Render(p, &f, b); g.d->GetTexture(4, &t); g.d->GetPixelShaderConstantF(6, slot, 1); g.d->GetRenderTarget(0, &rt);
      Check(t.Get() == g.noise.Get() && slot[1] == 1.03f && rt == g.target, "the game's texture, constants and target untouched"); }
    auto raw = File(table);
    const auto damaged = [&](size_t at, size_t keep, const char* what) {
        auto bytes = raw; if (at < bytes.size()) bytes[at] ^= 1; bytes.resize(std::min(bytes.size(), keep));
        const std::wstring path = folder + L"\\damaged.bin"; std::ofstream(path.c_str(), std::ios::binary).write(bytes.data(), bytes.size());
        Effects bad; Check(!bad.Open(path, on) && !g.Render(p, &bad, b), what);
    };
    damaged(60, raw.size(), "damaged table refused"); damaged(raw.size() - 9, raw.size(), "damaged program refused"); damaged(raw.size(), raw.size() / 2, "short file refused");
    { Effects none; Check(!none.Open(folder + L"\\missing", on) && !g.Render(p, &none, b), "missing file: original"); }
    g.Render(p, &f, a); f.Release();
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
    f.Close();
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
