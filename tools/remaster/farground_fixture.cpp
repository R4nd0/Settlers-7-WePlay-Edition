// The far ground class on a given D3D9On12 runtime, over an own plane and own textures (docs/REMASTER-FARGROUND.md).
//   farground_fixture.exe <runtime folder or -> <prepared folder>
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include "remaster_farground.h"
#include <d3d9on12.h>
#pragma comment(lib, "user32.lib")
using namespace RemasterFarGround;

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
    FarGround* ground = nullptr; IDirect3DDevice9* device;
    Draw(FarGround* f, IDirect3DDevice9* d, IDirect3DVertexShader9* v, IDirect3DPixelShader9* p) : device(d) { if (f && f->Begin(d, v, p)) ground = f; }
    ~Draw() { if (ground) ground->End(device); }
};

struct Stage {
    ComPtr<IDirect3D9> api; ComPtr<IDirect3DDevice9> d; ComPtr<IDirect3DSurface9> target, copy; ComPtr<IDirect3DTexture9> noise, halves; ComPtr<IDirect3DVertexShader9> edge; ComPtr<IDirect3DVertexDeclaration9> layout;
    ComPtr<IDirect3DQuery9> done; D3DPRESENT_PARAMETERS pp{};
    std::vector<Pair> pairs;

    bool Create(const wchar_t* runtime, const std::wstring& folder) {
        if (wcscmp(runtime, L"-") && !LoadLibraryExW((std::wstring(runtime) + L"\\d3d9on12.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) return false;
        const HMODULE system = LoadLibraryExW(L"d3d9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        using Entry = IDirect3D9* (WINAPI*)(UINT, D3D9ON12_ARGS*, UINT);
        const auto create = system ? reinterpret_cast<Entry>(GetProcAddress(system, "Direct3DCreate9On12")) : nullptr;
        if (!create) return false;
        D3D9ON12_ARGS args{}; args.Enable9On12 = TRUE;
        api.Attach(create(D3D_SDK_VERSION, &args, 1));
        WNDCLASSW type{}; type.lpfnWndProc = DefWindowProcW; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"RemasterFarGround";
        RegisterClassW(&type);
        const HWND window = CreateWindowExW(0, type.lpszClassName, L"Remaster far ground fixture", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, type.hInstance, nullptr);
        pp.Windowed = TRUE; pp.BackBufferWidth = pp.BackBufferHeight = 64; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = window; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        if (!api || FAILED(api->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &pp, &d))) return false;
        const D3DVERTEXELEMENT9 parts[] = {{0, 0, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()};
        if (FAILED(d->CreateVertexDeclaration(parts, &layout)) || !Targets()) return false;
        const auto image = File(folder + L"\\noise.bin");
        if (FAILED(d->CreateTexture(1024, 1024, 11, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &noise, nullptr)) || image.size() < 16 + 1024 * 1024 * 4) return false;
        const char* at = image.data() + 16;
        for (UINT n = 0; n < 11; ++n) { D3DLOCKED_RECT r{}; noise->LockRect(n, &r, nullptr, 0); for (UINT y = 0; y < 1024u >> n; ++y, at += (1024 >> n) * 4) std::memcpy(static_cast<char*>(r.pBits) + size_t(y) * r.Pitch, at, (1024 >> n) * 4); noise->UnlockRect(n); }
        // Two colours side by side, one normal: at the edge of the map each side must keep its own.
        if (FAILED(d->CreateTexture(1024, 1024, 0, D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &halves, nullptr))) return false;
        { D3DLOCKED_RECT r{}; halves->LockRect(0, &r, nullptr, 0); for (UINT y = 0; y < 1024; ++y) for (UINT x = 0; x < 1024; ++x) reinterpret_cast<DWORD*>(static_cast<char*>(r.pBits) + size_t(y) * r.Pitch)[x] = x < 512 ? 0x80308060 : 0x80b08020; halves->UnlockRect(0); }
        const auto whole = File(folder + L"\\edge.own");
        if (whole.empty() || FAILED(d->CreateVertexShader(reinterpret_cast<const DWORD*>(whole.data()), &edge))) return false;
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
        for (DWORD s = 0; s < 9; ++s) {
            d->SetTexture(s, noise.Get());
            for (const auto& v : {std::pair{D3DSAMP_ADDRESSU, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_ADDRESSV, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_MINFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MAGFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MIPFILTER, DWORD(D3DTEXF_LINEAR)}}) d->SetSamplerState(s, v.first, v.second);
        }
        float c[81][4]{};
        for (auto& r : c) for (float& v : r) v = .5f;
        const float set[][5] = {{5, -.542f, -.542f, .643f, 0}, {6, 1, .95f, .85f, 1}, {2, 0, 0, 0, 0}, {32, 0, 0, 0, 1}, {34, 1, 1, 1, 0}};
        for (const auto& s : set) std::memcpy(c[static_cast<int>(s[0])], s + 1, 16);
        d->SetPixelShaderConstantF(0, c[0], 81);
    }
    void Plane() { const float v[] = {-1, -1, 1, -1, -1, 1, 1, 1}; d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, 8); }
    bool Render(const Pair& p, FarGround* m, Picture& out) {
        bool replaced = false;
        if (m) m->Frame();
        Bind(p);
        d->BeginScene(); d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff8a6a4a, 1, 0);
        { Draw draw(m, d.Get(), p.vertex.Get(), p.pixel.Get()); replaced = draw.ground != nullptr; Plane(); }
        d->EndScene();
        D3DLOCKED_RECT r{};
        if (FAILED(d->GetRenderTargetData(target.Get(), copy.Get())) || FAILED(copy->LockRect(&r, nullptr, D3DLOCK_READONLY))) return false;
        out.resize(W * H);
        for (UINT y = 0; y < H; ++y) std::memcpy(&out[y * W], static_cast<char*>(r.pBits) + size_t(y) * r.Pitch, W * 4);
        copy->UnlockRect();
        return replaced;
    }
    void Wait() { done->Issue(D3DISSUE_END); while (done->GetData(nullptr, 0, D3DGETDATA_FLUSH) == S_FALSE) {} }
};

// Largest difference of colour, of alpha.
std::array<int, 2> Difference(const Picture& a, const Picture& b) {
    std::array<int, 2> most{};
    for (size_t n = 0; n < a.size(); ++n) for (int s = 0; s < 32; s += 8) { int& m = most[s == 24]; m = std::max(m, std::abs(int(a[n] >> s & 255) - int(b[n] >> s & 255))); }
    return most;
}

int Run(Stage& g, const std::wstring& folder) {
    const std::wstring table = folder + L"\\farground.bin", land = folder + L"\\land.bin";
    Settings on; on.level = Full; Settings light; light.level = Light;
    FarGround f;
    if (!Check(f.Open(table, land, on), "far ground files opened")) return 1;
    Picture a, b, c;
    for (const Pair& p : g.pairs) {
        std::printf("  %s\n", p.name.c_str());
        g.Render(p, nullptr, a); const bool first = g.Render(p, &f, b), second = g.Render(p, &f, c);
        Check(first && second && Difference(a, b)[0] > 8, "replaced, another picture"); Check(b == c, "same input, same picture");
        Check(Difference(a, b)[1] == 0, "alpha untouched");
        ComPtr<IDirect3DPixelShader9> bound; g.d->GetPixelShader(&bound); Check(bound == p.pixel, "original program bound again");
        Settings none = on; for (float* v : {none.form, none.tone, none.edge}) std::fill(v, v + 4, 0.f); f.Set(none); const bool drawn = g.Render(p, &f, c); const auto rest = Difference(a, c);
        std::printf("  strength 0: colour differs by at most %d of 255\n", rest[0]); Check(drawn && rest[0] <= 1 && !rest[1], "strength 0: the original picture");
        Settings off; f.Set(off); Check(!g.Render(p, &f, c) && c == a, "off: byte-identical to the original");
        f.Set(light); Check(g.Render(p, &f, c) && Difference(a, c)[0] > 8 && !Difference(a, c)[1], "light form: replaced, alpha untouched"); f.Set(on);
    }
    { Pair rim = g.pairs.back(); rim.own = g.edge; std::swap(g.noise, g.halves);
      Settings only = on; for (float* v : {only.form, only.tone, only.edge}) std::fill(v, v + 4, 0.f); only.edge[0] = .001f; f.Set(only);
      const bool drawn = g.Render(rim, &f, b); g.Render(rim, nullptr, a); std::swap(g.noise, g.halves); f.Set(on);
      const auto step = [](const Picture& i, UINT x, UINT y) { int most = 0; for (int s = 0; s < 24; s += 8) most = std::max(most, std::abs(int(i[size_t(H / 2) * W + x] >> s & 255) - int(i[size_t(H / 2) * W + y] >> s & 255))); return most; };
      std::printf("  %s, edge of the map: opposite colour %d and %d of 255, before %d and %d\n", rim.name.c_str(), step(b, 0, 40), step(b, W - 1, W - 41), step(a, 0, 40), step(a, W - 1, W - 41));
      Check(rim.name == "PSBorderMain" && drawn && step(a, 0, 40) > 8 && step(b, 0, 40) <= 2 && step(b, W - 1, W - 41) <= 2, "no colour of the opposite side at the map's edge"); }
    const Pair& p = g.pairs.front();
    { Pair mixed = p; mixed.vertex = g.pairs[1].vertex; Check(mixed.vertex != p.vertex && !f.Foreign(mixed.vertex.Get(), p.pixel.Get()) && !g.Render(mixed, &f, b), "known pixel program with another vertex program: original");
      Check(f.Foreign(mixed.vertex.Get(), p.pixel.Get()) && !f.Foreign(p.vertex.Get(), p.pixel.Get()), "foreign pair remembered, ground pair not"); }
    { float slot[4]{}; ComPtr<IDirect3DBaseTexture9> t; ComPtr<IDirect3DSurface9> rt; g.Render(p, &f, b); g.d->GetTexture(1, &t); g.d->GetPixelShaderConstantF(6, slot, 1); g.d->GetRenderTarget(0, &rt);
      Check(t.Get() == g.noise.Get() && slot[1] == .95f && rt == g.target, "the game's texture, constants and target untouched"); }
    auto raw = File(table);
    const auto damaged = [&](size_t at, size_t keep, const char* what) {
        auto bytes = raw; if (at < bytes.size()) bytes[at] ^= 1; bytes.resize(std::min(bytes.size(), keep));
        const std::wstring path = folder + L"\\damaged.bin"; std::ofstream(path.c_str(), std::ios::binary).write(bytes.data(), bytes.size());
        FarGround bad; Check(!bad.Open(path, land, on) && !g.Render(p, &bad, b), what);
    };
    damaged(60, raw.size(), "damaged table refused"); damaged(raw.size() - 9, raw.size(), "damaged program refused"); damaged(raw.size(), raw.size() / 2, "short file refused");
    { FarGround none; Check(!none.Open(folder + L"\\missing", land, on) && !g.Render(p, &none, b), "missing file: original"); }
    { FarGround none; Check(!none.Open(table, folder + L"\\missing", on) && !g.Render(p, &none, b), "missing picture: original"); }
    g.Render(p, &f, a); f.Release(g.d.Get());
    g.target.Reset(); g.copy.Reset(); g.done.Reset();
    { ComPtr<IDirect3DSurface9> back; g.d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back); g.d->SetRenderTarget(0, back.Get()); }
    Check(SUCCEEDED(g.d->Reset(&g.pp)) && g.Targets(), "device reset succeeds");
    Check(g.Render(p, &f, b) && a == b, "same picture after the reset");
    { const std::wstring away = land + L".away"; const unsigned before = f.counters.failed; f.Release(g.d.Get());
      Check(MoveFileExW(land.c_str(), away.c_str(), MOVEFILE_REPLACE_EXISTING) && !g.Render(p, &f, b) && !g.Render(p, &f, c) && f.counters.failed == before + 1, "picture gone after a release: original, tried once");
      Check(MoveFileExW(away.c_str(), land.c_str(), 0) && !g.Render(p, &f, b), "not tried again on the next draw"); f.Release(g.d.Get());
      Check(g.Render(p, &f, b) && a == b, "read again after the next release, same picture"); Check(f.counters.failed == before + 1, "the failure stays counted once"); }
    for (const Pair& q : g.pairs) {
        std::array<std::vector<double>, 3> times;  // original, light, full
        for (int n = 0; n < 48; ++n) {
            if (n % 3) f.Set(n % 3 == 1 ? light : on);
            g.Bind(q); g.d->BeginScene(); { Draw warm(n % 3 ? &f : nullptr, g.d.Get(), q.vertex.Get(), q.pixel.Get()); g.Plane(); } g.Wait(); const double t = Now();
            for (int i = 0; i < 40; ++i) { Draw draw(n % 3 ? &f : nullptr, g.d.Get(), q.vertex.Get(), q.pixel.Get()); g.Plane(); }
            g.Wait(); if (n > 2) times[n % 3].push_back((Now() - t) / 40); g.d->EndScene();
        }
        for (auto& t : times) std::sort(t.begin(), t.end());
        std::printf("  %-20s full picture %.3f, light %.3f, full %.3f ms\n", q.name.c_str(), times[0][7], times[1][7], times[2][7]);
    }
    { g.Bind(p); const double t = Now(); for (int n = 0; n < 20000; ++n) Draw draw(&f, g.d.Get(), p.vertex.Get(), p.pixel.Get()); std::printf("  processor: %.2f us per replaced draw\n", (Now() - t) / 20); }
    f.Close(g.d.Get());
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
