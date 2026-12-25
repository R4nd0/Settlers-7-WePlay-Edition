// The far ground class on a given D3D9On12 runtime, over an own plane and own textures (docs/REMASTER-FARGROUND.md).
//   farground_fixture.exe <runtime folder or -> <prepared folder>
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include "remaster_farground.h"
#include <d3d9on12.h>
#include "fixture_card.h"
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
    ComPtr<IDirect3D9> api; ComPtr<IDirect3DDevice9> d; ComPtr<IDirect3DSurface9> target, copy; ComPtr<IDirect3DTexture9> noise, halves, partly, even; ComPtr<IDirect3DVertexShader9> edge, smaller, base; ComPtr<IDirect3DVertexDeclaration9> layout;
    ComPtr<IDirect3DQuery9> done; D3DPRESENT_PARAMETERS pp{};
    std::vector<Pair> pairs;

    bool Create(const wchar_t* runtime, const std::wstring& folder) {
        FixtureCard::Runtime(runtime);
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
        if (!api || FAILED(FixtureCard::Create(api.Get(), window, &pp, &d))) return false;
        const D3DVERTEXELEMENT9 parts[] = {{0, 0, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()};
        if (FAILED(d->CreateVertexDeclaration(parts, &layout)) || !Targets()) return false;
        const auto image = File(folder + L"\\noise.bin");
        if (FAILED(d->CreateTexture(1024, 1024, 11, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &noise, nullptr)) || image.size() < 16 + 1024 * 1024 * 4) return false;
        const char* at = image.data() + 16;
        for (UINT n = 0; n < 11; ++n) { D3DLOCKED_RECT r{}; noise->LockRect(n, &r, nullptr, 0); for (UINT y = 0; y < 1024u >> n; ++y, at += (1024 >> n) * 4) std::memcpy(static_cast<char*>(r.pBits) + size_t(y) * r.Pitch, at, (1024 >> n) * 4); noise->UnlockRect(n); }
        // Two colours side by side, one normal: at the edge of the map each side must keep its own.
        if (FAILED(d->CreateTexture(1024, 1024, 0, D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &halves, nullptr))) return false;
        { D3DLOCKED_RECT r{}; halves->LockRect(0, &r, nullptr, 0); for (UINT y = 0; y < 1024; ++y) for (UINT x = 0; x < 1024; ++x) reinterpret_cast<DWORD*>(static_cast<char*>(r.pBits) + size_t(y) * r.Pitch)[x] = x < 512 ? 0x80308060 : 0x80b08020; halves->UnlockRect(0); }
        // A map that takes 7/8 of its textures, as most maps of the game do; behind it is another colour.
        if (FAILED(d->CreateTexture(1024, 1024, 0, D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &partly, nullptr))) return false;
        { D3DLOCKED_RECT r{}; partly->LockRect(0, &r, nullptr, 0); for (UINT y = 0; y < 1024; ++y) for (UINT x = 0; x < 1024; ++x) reinterpret_cast<DWORD*>(static_cast<char*>(r.pBits) + size_t(y) * r.Pitch)[x] = x < 896 && y < 896 ? 0x80b08060 : 0x8020e010; partly->UnlockRect(0); }
        if (FAILED(d->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &even, nullptr))) return false;
        { D3DLOCKED_RECT r{}; even->LockRect(0, &r, nullptr, 0); *static_cast<DWORD*>(r.pBits) = 0x80b08060; even->UnlockRect(0); }
        for (const auto& own : {std::pair{L"\\edge.own", edge.GetAddressOf()}, {L"\\part.own", smaller.GetAddressOf()}, {L"\\base.own", base.GetAddressOf()}}) {
            const auto code = File(folder + own.first);
            if (code.empty() || FAILED(d->CreateVertexShader(reinterpret_cast<const DWORD*>(code.data()), own.second))) return false;
        }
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
    IDirect3DTexture9* whole = nullptr;
    float region[3][4] = {{64, 64, 3200, 3200}, {1 / 64.f, 1 / 64.f, 0, 0}, {3200, 6400, 1 / 64.f, 2 / 64.f}};  // c66, c68, c72 of the game
    void Bind(const Pair& p) {
        d->SetRenderTarget(0, target.Get()); d->SetRenderState(D3DRS_ZENABLE, FALSE); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d->SetVertexDeclaration(layout.Get()); d->SetVertexShader(p.own.Get()); d->SetPixelShader(p.pixel.Get());
        for (DWORD s = 0; s < 9; ++s) {
            d->SetTexture(s, s < 2 && whole ? whole : noise.Get());  // 0 and 1: the pictures of the whole map
            for (const auto& v : {std::pair{D3DSAMP_ADDRESSU, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_ADDRESSV, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_MINFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MAGFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MIPFILTER, DWORD(D3DTEXF_LINEAR)}}) d->SetSamplerState(s, v.first, v.second);
        }
        float c[81][4]{};
        for (auto& r : c) for (float& v : r) v = .5f;
        const float set[][5] = {{5, -.542f, -.542f, .643f, 0}, {6, 1, .95f, .85f, 1}, {2, 0, 0, 0, 0}, {32, 0, 0, 0, 1}, {34, 1, 1, 1, 0}};
        for (const auto& s : set) std::memcpy(c[static_cast<int>(s[0])], s + 1, 16);
        d->SetPixelShaderConstantF(0, c[0], 81);
        d->SetVertexShaderConstantF(66, region[0], 1); d->SetVertexShaderConstantF(68, region[1], 1); d->SetVertexShaderConstantF(72, region[2], 1);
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
    void Wait() { FixtureCard::Wait(done.Get()); }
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
    { Settings only = on; for (float* v : {only.form, only.tone, only.edge}) std::fill(v, v + 4, 0.f); only.edge[0] = .001f; f.Set(only); g.whole = g.partly.Get();
      // The last rows and columns of the picture are the map's edge. There the ground must be as if the texture went on.
      Picture same; const auto step = [&](const Picture& i) { int most = 0; for (const size_t at : {size_t(H / 2) * W + W - 1, size_t(W / 2), size_t(H - 1) * W + W / 2, size_t(40) * W + W / 2})
          for (int s = 0; s < 24; s += 8) most = std::max(most, std::abs(int(i[at] >> s & 255) - int(same[at] >> s & 255))); return most; };
      for (const auto& own : {std::pair{std::string("PSBorderMain"), g.smaller}, {std::string("PSMainBase"), g.base}}) {
          Pair rim = *std::find_if(g.pairs.begin(), g.pairs.end(), [&](const Pair& q) { return q.name == own.first; }); rim.own = own.second;
          g.whole = g.even.Get(); g.Render(rim, nullptr, same); g.whole = g.partly.Get();
          g.region[0][0] = 56; const bool drawn = g.Render(rim, &f, b); g.region[0][0] = 64; const bool wrong = g.Render(rim, &f, c); g.Render(rim, nullptr, a);
          std::printf("  %s, edge of a map that takes 7/8 of its textures: foreign colour %d of 255, before %d, with the texture's edge taken for the map's %d\n", rim.name.c_str(), step(b), step(a), step(c));
          Check(drawn && wrong && step(a) > 8 && step(b) <= 2 && step(c) > 8, "nothing from behind the edge of a map that does not fill its textures"); }
      Check(f.counters.map.share == 1 && f.counters.map.metres == 2048, "size of the map read"); g.whole = nullptr; f.Set(on); }
    const Pair& p = g.pairs.front();
    { float good[3][4]; std::memcpy(good, g.region, sizeof good); g.Render(p, nullptr, a);
      const struct { int row, column; float value; const char* what; } wrong[] = {{0, 0, 0, "no map: original"}, {0, 0, 55.5f, "size that is no whole number: original"}, {0, 0, 65, "map larger than its textures: original"}, {1, 0, .02f, "numbers that do not belong together: original"}, {2, 1, 300000, "region outside the map: original"}, {0, 3, 1600, "region that is not square: original"}, {0, 0, NAN, "no number: original"}};
      for (const auto& w : wrong) { g.region[w.row][w.column] = w.value; Check(!g.Render(p, &f, b) && a == b, w.what); std::memcpy(g.region, good, sizeof good); }
      Check(g.Render(p, &f, b) && a != b, "size valid again: replaced"); }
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
