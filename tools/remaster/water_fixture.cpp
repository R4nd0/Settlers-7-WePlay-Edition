// The water class on a given D3D9On12 runtime, over an own plane and own textures (docs/REMASTER-WATER.md).
//   water_fixture.exe <runtime folder or -> <prepared folder>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>
#include "remaster_water.h"
#include <d3d9on12.h>
#include "fixture_card.h"
#pragma comment(lib, "user32.lib")
using namespace RemasterWater;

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

struct Pair { std::string name; ComPtr<IDirect3DVertexShader9> vertex, own; ComPtr<IDirect3DPixelShader9> pixel; DWORD depth = 4; bool more = false, flat = false; };  // depth: sampler of the scene distance; more: an addition

struct Stage {
    ComPtr<IDirect3D9> api; ComPtr<IDirect3DDevice9> d; ComPtr<IDirect3DSurface9> target, copy; ComPtr<IDirect3DTexture9> noise, depth; ComPtr<IDirect3DVertexDeclaration9> layout;
    ComPtr<IDirect3DQuery9> done; D3DPRESENT_PARAMETERS pp{};
    std::vector<Pair> pairs;
    bool lend = true;
    // Camera 40 m above the plane, looking 45 degrees down along y.
    float eye[4] = {0, -4000, 4000, 1}, matrix[16]{};
    // Another view: own corners of the plane, own distances, sky and light, colours painted as rectangles.
    struct Patch { D3DRECT place; D3DCOLOR colour; };
    std::vector<float> plane; std::vector<Patch> painted; ComPtr<IDirect3DTexture9> view_depth; float sun = .5f;

    bool Create(const wchar_t* runtime, const std::wstring& folder) {
        FixtureCard::Runtime(runtime);
        const HMODULE system = LoadLibraryExW(L"d3d9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        using Entry = IDirect3D9* (WINAPI*)(UINT, D3D9ON12_ARGS*, UINT);
        const auto create = system ? reinterpret_cast<Entry>(GetProcAddress(system, "Direct3DCreate9On12")) : nullptr;
        if (!create) return false;
        D3D9ON12_ARGS args{}; args.Enable9On12 = TRUE;
        api.Attach(create(D3D_SDK_VERSION, &args, 1));
        WNDCLASSW type{}; type.lpfnWndProc = DefWindowProcW; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"RemasterWater";
        RegisterClassW(&type);
        const HWND window = CreateWindowExW(0, type.lpszClassName, L"Remaster water fixture", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, type.hInstance, nullptr);
        pp.Windowed = TRUE; pp.BackBufferWidth = pp.BackBufferHeight = 64; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = window; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        if (!api || FAILED(FixtureCard::Create(api.Get(), window, &pp, &d))) return false;
        const D3DVERTEXELEMENT9 parts[] = {{0, 0, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()};
        if (FAILED(d->CreateVertexDeclaration(parts, &layout)) || !Targets()) return false;
        // Columns: x' = 1.2 x, y' = (y + z) / sqrt 2 scaled, w = distance along the axis.
        const float s = .70710678f, a = float(W) / H;
        const float rows[3][4] = {{1.6f / a, 0, 0, 0}, {0, 1.6f * s, 1.6f * s, 0}, {0, s, -s, 8000 * s}};
        for (int c = 0; c < 4; ++c) { matrix[c * 4] = rows[0][c]; matrix[c * 4 + 1] = rows[1][c]; matrix[c * 4 + 3] = rows[2][c]; matrix[c * 4 + 2] = rows[2][c] * .5f; }
        const auto image = File(folder + L"\\noise.bin");
        if (FAILED(d->CreateTexture(1024, 1024, 11, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &noise, nullptr)) || image.size() < 16 + 1024 * 1024 * 4) return false;
        const char* at = image.data() + 16;
        for (UINT n = 0; n < 11; ++n) { D3DLOCKED_RECT r{}; noise->LockRect(n, &r, nullptr, 0); for (UINT y = 0; y < 1024u >> n; ++y, at += (1024 >> n) * 4) std::memcpy(static_cast<char*>(r.pBits) + size_t(y) * r.Pitch, at, (1024 >> n) * 4); noise->UnlockRect(n); }
        // Distance to a bed that rises from -300 to +40 across the picture.
        if (FAILED(d->CreateTexture(W, H, 1, 0, D3DFMT_R32F, D3DPOOL_MANAGED, &depth, nullptr))) return false;
        D3DLOCKED_RECT r{}; depth->LockRect(0, &r, nullptr, 0);
        for (UINT y = 0; y < H; ++y) for (UINT x = 0; x < W; ++x) {
            const float bed = -300 + 340.f * x / W, v = (1 - 2.f * y / H) / 1.6f;      // per unit of axis distance: dz = s * (v - 1)
            reinterpret_cast<float*>(static_cast<char*>(r.pBits) + size_t(y) * r.Pitch)[x] = (bed - eye[2]) / (s * (v - 1)) / 1e6f;
        }
        depth->UnlockRect(0);
        std::ifstream list((folder + L"\\list.txt").c_str());
        Pair p;
        for (int n = 0; list >> p.name; ++n) {
            const auto part = [&](const wchar_t* suffix) { return File(folder + L"\\" + std::to_wstring(n) + suffix); };
            const auto vs = part(L".vs"), ps = part(L".ps"), own = part(L".own");
            if (vs.empty() || ps.empty() || own.empty() || FAILED(d->CreateVertexShader(reinterpret_cast<const DWORD*>(vs.data()), p.vertex.ReleaseAndGetAddressOf())) || FAILED(d->CreatePixelShader(reinterpret_cast<const DWORD*>(ps.data()), p.pixel.ReleaseAndGetAddressOf()))
                || FAILED(d->CreateVertexShader(reinterpret_cast<const DWORD*>(own.data()), p.own.ReleaseAndGetAddressOf()))) return false;
            p.more = p.name[0] == 'O' || p.name[0] == 'W' || p.name[0] == 'L';
            p.flat = p.name[0] == 'O' && p.name.find("Medium") != std::string::npos;
            p.depth = p.flat ? 16u : p.name[0] == 'O' ? 0u : p.name[0] == 'W' ? 2u : p.name[0] == 'L' ? 16u : 4u;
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
        d->SetVertexShaderConstantF(12, matrix, 4); d->SetVertexShaderConstantF(16, eye, 1);
        const float seconds[4] = {10.826f, 0, 0, 0}; d->SetVertexShaderConstantF(63, seconds, 1);
        for (DWORD s = 0; s < 12; ++s) {
            d->SetTexture(s, s == p.depth ? Distance() : s == (p.more ? 7u : 5u) ? nullptr : noise.Get());
            const DWORD wrap = s == p.depth || s == 1 && !p.more ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP, filter = s == p.depth ? D3DTEXF_POINT : D3DTEXF_LINEAR;
            for (const auto& v : {std::pair{D3DSAMP_ADDRESSU, wrap}, {D3DSAMP_ADDRESSV, wrap}, {D3DSAMP_MINFILTER, filter}, {D3DSAMP_MAGFILTER, filter}, {D3DSAMP_MIPFILTER, s == p.depth ? DWORD(D3DTEXF_NONE) : filter}}) d->SetSamplerState(s, v.first, v.second);
        }
        float c[108][4]{};
        for (auto& r : c) for (float& v : r) v = .5f;
        const float set[][5] = {{0, 1, 1, 10, 1e6f}, {1, float(W), float(H), 1.f / W, 1.f / H}, {3, eye[0], eye[1], eye[2], 1}, {5, -.542f, -.542f, .643f, 0}, {7, 1, .95f, .85f, 1}, {16, .5f, .55f, .65f, 1}, {22, .6f, .7f, .8f, 1},
            {32, 0, .64f, .83f, 0}, {33, .42f, .55f, .67f, 1}, {34, 1, 1, 0, 0}, {38, 10.826f, 0, 0, 0}, {46, .009f, .026f, .02f, .0933f}, {47, 0, 0, 1, 0}, {51, 0, 0, 0, 1}, {64, 0, 0, 0, 0}, {75, 100000, 100000, 1, 1}, {80, 10826, 10826, 10826, 10826}};
        for (const auto& s : set) std::memcpy(c[static_cast<int>(s[0])], s + 1, 16);
        for (int k = 0; k < 3; ++k) c[6][k] = sun;
        d->SetPixelShaderConstantF(0, c[0], 108);
    }
    IDirect3DTexture9* Distance() { return view_depth ? view_depth.Get() : depth.Get(); }
    void Plane() { if (!plane.empty()) { d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, plane.data(), 8); return; } const float v[] = {-9000, -3000, 9000, -3000, -9000, 30000, 9000, 30000}; d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, 8); }
    bool Render(const Pair& p, Water* m, Picture& out) {
        bool replaced = false;
        if (m) m->Frame();
        Bind(p);
        d->BeginScene(); d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff8a6a4a, 1, 0);
        for (const Patch& c : painted) d->Clear(1, &c.place, D3DCLEAR_TARGET, c.colour, 1, 0);
        { Draw draw(m, d.Get(), p.vertex.Get(), p.pixel.Get(), lend ? Distance() : nullptr); replaced = draw.water != nullptr; Plane(); }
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

// A fall model of own making, once by its matrix and twice as copies: the river below finds the place.
void Falls(Stage& g, Water& w, const Settings& more, const Settings& on) {
    const Pair* fall = nullptr; for (const Pair& q : g.pairs) if (q.name.find("Waterfall") == 0) fall = &q;
    if (!Check(fall != nullptr, "a pair of falling water")) return;
    const auto half = [](float v) { if (v == 0) return std::uint16_t(0); int e = 0; const float m = std::frexp(std::fabs(v), &e); return std::uint16_t((v < 0 ? 0x8000 : 0) | (e + 14) << 10 | (int(m * 2048) & 1023)); };
    Check(Feet::Half(half(-1024)) == -1024 && Feet::Half(half(96)) == 96 && Feet::Half(0) == 0, "half floats read");
    ComPtr<IDirect3DVertexBuffer9> shape, places; ComPtr<IDirect3DVertexDeclaration9> layout; void* data = nullptr;
    const float points[6][3] = {{-512, 0, -256}, {512, 0, -256}, {0, 0, -256}, {-512, 64, 1024}, {512, 64, 1024}, {0, 64, 1024}};
    g.d->CreateVertexBuffer(4096, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &shape, nullptr); shape->Lock(0, 0, &data, 0); std::memset(data, 0, 4096);
    for (int n = 0; n < 6; ++n) { auto* v = reinterpret_cast<std::uint16_t*>(static_cast<char*>(data) + n * 24); for (int k = 0; k < 3; ++k) v[k] = half(points[n][k]); v[10] = 0xffff; }
    shape->Unlock();
    // Turned by a quarter: x becomes y.
    float world[2][17] = {{0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 2000, 3000, 100, 1}, {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 9000, 3000, 100, 1}};
    g.d->CreateVertexBuffer(4096, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &places, nullptr); places->Lock(0, 0, &data, 0); std::memcpy(data, world, sizeof world); places->Unlock();
    const D3DVERTEXELEMENT9 parts[] = {{0, 0, D3DDECLTYPE_FLOAT16_4, 0, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()}; g.d->CreateVertexDeclaration(parts, &layout);
    w.Release(g.d.Get()); w.Set(more);
    const auto look = [&](bool copies) {
        for (int n = 0; n < 2 * int(Feet::Every); ++n) {
            w.Frame(); g.Bind(*fall); g.d->SetVertexDeclaration(layout.Get()); g.d->SetStreamSource(0, shape.Get(), 0, 24); g.d->SetVertexShaderConstantF(68, world[0], 4);
            if (copies) { g.d->SetStreamSource(1, places.Get(), 0, 68); g.d->SetStreamSourceFreq(0, D3DSTREAMSOURCE_INDEXEDDATA | 2u); g.d->SetStreamSourceFreq(1, D3DSTREAMSOURCE_INSTANCEDATA | 1u); }
            { Draw draw(&w, g.d.Get(), fall->vertex.Get(), fall->pixel.Get()); Draw layer(&w, g.d.Get(), fall->vertex.Get(), fall->pixel.Get()); }
            g.d->SetStreamSourceFreq(0, 1); g.d->SetStreamSourceFreq(1, 1);
        }
        return w.counters.feet;
    };
    const Pair& river = g.pairs.front(); Picture a, b;
    g.Render(river, &w, a);
    Check(look(false) == 1, "one fall found, its second layer joined");
    float row[8]{}; w.Frame(); { Draw draw(&w, g.d.Get(), river.vertex.Get(), river.pixel.Get()); g.d->GetPixelShaderConstantF(Feet::First, row, 2); }
    const auto close = [](float p, float q) { return std::fabs(p - q) < 2; };
    Check(close(row[0], 2000) && close(row[2], 2000) && close(std::min(row[1], row[3]), 2488) && close(std::max(row[1], row[3]), 3512) && close(row[4], -156) && close(row[5], 1124), "its lowest edge in the world");
    Check(g.Render(river, &w, b) && a != b, "the river below is churned");
    Check(look(true) == 2, "two copies: two falls");
    for (int n = 0; n < 2 * int(Feet::Every); ++n) w.Frame();
    Check(!w.counters.feet && g.Render(river, &w, b) && a == b, "no fall in view: the river as before");
    w.Release(g.d.Get()); w.Set(on);
}

// Level view over the open sea to the edge of the game's grid, a third of a degree below the horizon.
// Left: free sky. Middle: an island up to the top of the picture. Right: a low island.
void Horizon(Stage& g, Water& w, const Settings& more, const Settings& on) {
    float old_matrix[16], old_eye[4]; std::memcpy(old_matrix, g.matrix, sizeof old_matrix); std::memcpy(old_eye, g.eye, sizeof old_eye);
    const float fy = 2.6f, fx = fy * H / W;
    float height = 0, tilt = 0, Edge = 0;  // Edge: where the sea ends, by the grid or by the far plane
    const auto row = [&](float slope) { return LONG((1 - (tilt - slope * fy)) * .5f * H); };  // slope: height over distance, below the horizon
    const auto aim = [&](float eye, float up) {
        height = eye; tilt = up; Edge = (std::max)(.0060f, eye / .98e6f);
        const float at[4] = {0, 0, eye, 1}, rows[3][4] = {{fx, 0, 0, 0}, {0, up, fy, -eye * fy}, {0, 1, 0, 0}};
        std::memcpy(g.eye, at, sizeof at);
        for (int c = 0; c < 4; ++c) { g.matrix[c * 4] = rows[0][c]; g.matrix[c * 4 + 1] = rows[1][c]; g.matrix[c * 4 + 2] = rows[2][c] * .5f; g.matrix[c * 4 + 3] = rows[2][c]; }
        const float close = eye / .6f, far_ = eye / Edge; g.plane = {-close * 3, close, close * 3, close, -far_ * 3, far_, far_ * 3, far_};
    };
    const LONG left = W * 2 / 5, right = W * 3 / 5;
    const auto stage = [&](D3DCOLOR sky, bool islands) {
        const LONG low = (std::max)(row(-.03f), 1L), bottom = (std::max)(row(Edge), 1L);
        g.painted = {{{0, 0, LONG(W), bottom}, sky}};
        if (islands) { g.painted.push_back({{left, 0, right, bottom}, 0xff503010}); g.painted.push_back({{right, low, LONG(W), bottom}, 0xff503010}); }
        ComPtr<IDirect3DTexture9> t; g.d->CreateTexture(W, H, 1, 0, D3DFMT_R32F, D3DPOOL_MANAGED, &t, nullptr);
        D3DLOCKED_RECT r{}; t->LockRect(0, &r, nullptr, 0);
        for (LONG y = 0; y < LONG(H); ++y) for (LONG x = 0; x < LONG(W); ++x) {
            const float slope = (tilt - (1 - 2.f * y / H)) / fy;
            const bool land = islands && y < bottom && (x >= left && x < right || x >= right && y >= low);
            reinterpret_cast<float*>(static_cast<char*>(r.pBits) + size_t(y) * r.Pitch)[x] = land ? .4f : y < bottom ? 2.f : (std::min)((height + 3000) / (std::max)(slope, 1e-4f) / 1e6f, .985f);
        }
        t->UnlockRect(0); g.view_depth = t;
    };
    const auto far_off = [&](const Picture& p, LONG x, LONG y, D3DCOLOR want) { int most = 0; for (int s : {0, 8, 16}) { int sum = 0; for (LONG n = -20; n <= 20; ++n) sum += int(p[y * W + x + n] >> s & 255); most = (std::max)(most, std::abs(sum / 41 - int(want >> s & 255))); } return most; };
    constexpr D3DCOLOR Haze = 0xff99b3cc;  // c22 of the fixture
    struct Weather { const char* name; D3DCOLOR sky; float sun; } weathers[] = {{"day", 0xffb8dbf5, .9f}, {"night", 0xff0c0e12, .05f}, {"fog", 0xffb0b0ae, .3f}, {"dusk", 0xff7a7418, .4f}};
    for (const Pair& q : g.pairs) {
        if (q.name[0] != 'O') continue;
        for (const float strength : {0.f, 1.f}) {
            Settings s = more; s.strong = strength; w.Set(s); Picture a, b; char text[160];
            for (const float eye : {1900.f, 10000.f, 34000.f}) for (const Weather& t : weathers) {
                g.sun = t.sun; aim(eye, .5f); stage(t.sky, true); g.Render(q, &w, a);
                const LONG y = row(Edge) + 2, free_ = far_off(a, W / 5, y, t.sky), hidden = far_off(a, W / 2, y, Haze), low = far_off(a, W * 4 / 5, y, t.sky);
                std::snprintf(text, sizeof text, "%s, eye %.0f m, %s: edge of the sea against sky %ld, low island %ld, high island (haze) %ld of 255", strength > 0 ? "strong" : "calm", eye / 100, t.name, free_, low, hidden);
                Check(free_ <= 10 && hidden <= 10 && low <= 10, text);
            }
            // Where the haze has not begun, another sky changes nothing.
            g.sun = .9f; aim(4000, .5f); stage(0xffb8dbf5, false); g.Render(q, &w, a); g.painted[0].colour = 0xff7a7418; g.Render(q, &w, b);
            size_t other = 0; for (size_t n = size_t(row(.06f)) * W; n < a.size(); ++n) other += a[n] != b[n];
            Check(a != b && !other, "near sea does not depend on the sky at the horizon");
            // The horizon leaves the picture: a place on the sea keeps its colour from step to step.
            int jump = 0; float last[3]{};
            for (int n = 0; n <= 20; ++n) {
                aim(4000, .93f + n * .005f); stage(0xffb8dbf5, false); g.Render(q, &w, a);
                float now[3]{}; const LONG y = row(.016f); for (int k = 0; k < 3; ++k) for (LONG x = 200; x < LONG(W) - 200; ++x) now[k] += float(a[y * W + x] >> k * 8 & 255) / (W - 400);
                if (n) for (int k = 0; k < 3; ++k) jump = (std::max)(jump, int(std::fabs(now[k] - last[k]) + .5f));
                std::memcpy(last, now, sizeof now);
            }
            std::snprintf(text, sizeof text, "tilting the horizon out of the picture: largest step %d of 255", jump); Check(jump <= 6, text);
            size_t black = 0; for (const DWORD v : a) black += (v & 0xffffff) == 0; Check(!black, "no black point");
            // Cost of a view with the horizon.
            aim(4000, .5f); stage(0xffb8dbf5, true); std::vector<double> times;
            for (int n = 0; n < 12; ++n) { g.Bind(q); g.d->BeginScene(); g.Wait(); const double t = Now(); for (int i = 0; i < 40; ++i) { w.Frame(); Draw draw(&w, g.d.Get(), q.vertex.Get(), q.pixel.Get(), g.Distance()); g.Plane(); } g.Wait(); times.push_back((Now() - t) / 40); g.d->EndScene(); }
            std::sort(times.begin(), times.end()); std::printf("  %-28s %s, view with horizon: %.3f ms\n", q.name.c_str(), strength > 0 ? "strong" : "calm", times[6]);
        }
    }
    std::memcpy(g.matrix, old_matrix, sizeof old_matrix); std::memcpy(g.eye, old_eye, sizeof old_eye); g.plane.clear(); g.painted.clear(); g.view_depth.Reset(); g.sun = .5f;
    w.Set(on);
}

// The game's cone of rain is only watched. Its strength reaches the water of the next frames, softly.
void Rain(Stage& g, Water& w, const std::wstring& folder, const Settings& more, const Settings& on) {
    const auto vs = File(folder + L"\\rain.vs"), ps = File(folder + L"\\rain.ps");
    ComPtr<IDirect3DVertexShader9> vertex; ComPtr<IDirect3DPixelShader9> pixel;
    if (!Check(!vs.empty() && !ps.empty() && SUCCEEDED(g.d->CreateVertexShader(reinterpret_cast<const DWORD*>(vs.data()), &vertex)) && SUCCEEDED(g.d->CreatePixelShader(reinterpret_cast<const DWORD*>(ps.data()), &pixel)), "the game's rain programs")) return;
    w.Release(g.d.Get()); w.Set(more);
    bool replaced = false;
    const auto pass = [&](int frames, float limit) {
        for (int n = 0; n < frames; ++n) {
            w.Frame(); g.Bind(g.pairs.front());
            const float c[4] = {limit, 0, 0, 0}; g.d->SetPixelShaderConstantF(33, c, 1);
            Draw draw(&w, g.d.Get(), vertex.Get(), pixel.Get()); replaced |= draw.water != nullptr;
        }
    };
    for (const Pair& q : g.pairs) {
        if (q.name.find("WaterShader") && q.name.find("RiverColor-NV_High") && q.name.find("OceanWater-NV_High")) continue;
        Picture dry, wet;
        pass(300, 1); g.Render(q, &w, dry); Check(w.counters.rain == 0, "threshold 1: no rain");
        pass(300, .3f); Check(g.Render(q, &w, wet) && dry != wet && std::fabs(w.counters.rain - .67f) < .05f, "rain: rings on the water");
        pass(300, 1); Check(g.Render(q, &w, wet) && dry == wet, "after the rain: the same picture as before");
    }
    Check(!replaced && !w.Foreign(vertex.Get(), pixel.Get()), "the rain itself stays the game's and is watched every frame");
    w.Release(g.d.Get()); w.Set(on);
}

int Run(Stage& g, const std::wstring& folder) {
    const std::wstring table = folder + L"\\water.bin", texture = folder + L"\\detail.bin";
    Settings on; on.enabled = true;
    Water w;
    if (!Check(w.Open(table, texture, on), "water files opened")) return 1;
    Picture a, b, c;
    Settings more = on; more.more = true;
    for (const Pair& p : g.pairs) {
        std::printf("  %s\n", p.name.c_str());
        // The additions: calm and strong are two pictures, repeatable, and leave nothing behind.
        g.Render(p, nullptr, a); w.Set(more); const bool taken = g.Render(p, &w, b) && g.Render(p, &w, c);
        size_t black = 0; for (const DWORD v : b) black += (v & 0xffffff) == 0;
        Check(taken && b == c && a != b && !black, "additions: replaced, repeatable, no black point");
        Settings loud = more; loud.strong = 1; w.Set(loud); Check(g.Render(p, &w, c) && c != b, "additions, strong look: another picture");
        w.Set(on);
        if (p.more) { Check(!g.Render(p, &w, c) && a == c && !w.counters.failed, "additions off: byte-identical to the original"); continue; }
        Check(g.Render(p, &w, c) && c != b, "additions off: the water as it was");
        g.Render(p, nullptr, a); const bool first = g.Render(p, &w, b), second = g.Render(p, &w, c);
        size_t water = 0, lit = 0; for (size_t n = 0; n < a.size(); ++n) { water += (b[n] & 0xffffff) != 0x8a6a4a; lit += (b[n] & 0xffffff) != 0; }
        Check(first && second && a != b, "replaced, another picture"); Check(b == c, "same input, same picture");
        Check(water > a.size() / 3 && lit == a.size(), "water drawn, no black point");
        ComPtr<IDirect3DPixelShader9> bound; g.d->GetPixelShader(&bound); Check(bound == p.pixel, "original program bound again");
        Settings strong = on; strong.strong = 1; w.Set(strong); Check(g.Render(p, &w, c) && c != b && c != a, "strong look: a third picture"); w.Set(on); Check(g.Render(p, &w, c) && c == b, "back to calm: same picture as before");
        Settings off; w.Set(off); Check(!g.Render(p, &w, c) && c == a, "off: byte-identical to the original"); w.Set(on);
    }
    const Pair& p = g.pairs.front();
    { Pair mixed = p; mixed.vertex = g.pairs[1].vertex; Check(mixed.vertex != p.vertex && !w.Foreign(mixed.vertex.Get(), p.pixel.Get()) && !g.Render(mixed, &w, b), "known pixel program with another vertex program: original");
      Check(w.Foreign(mixed.vertex.Get(), p.pixel.Get()) && !w.Foreign(p.vertex.Get(), p.pixel.Get()), "foreign pair remembered, water pair not"); }
    { DWORD value = 0; float slot[4]{}; ComPtr<IDirect3DBaseTexture9> t; ComPtr<IDirect3DSurface9> rt; g.Render(p, &w, b); g.d->GetTexture(4, &t); g.d->GetSamplerState(4, D3DSAMP_MINFILTER, &value); g.d->GetPixelShaderConstantF(33, slot, 1); g.d->GetRenderTarget(0, &rt);
      Check(t.Get() == g.depth.Get() && value == D3DTEXF_POINT && slot[1] == .55f && rt == g.target, "the game's texture, sampler, constants and target untouched"); }
    { const auto before = w.counters.copies; w.Frame(); g.Bind(p); for (int n = 0; n < 50; ++n) Draw draw(&w, g.d.Get(), p.vertex.Get(), p.pixel.Get()); Check(w.counters.copies == before + 1, "one scene copy for 50 draws of a frame");
      g.d->SetTexture(SceneSampler, nullptr); w.Rebind(); { Draw draw(&w, g.d.Get(), p.vertex.Get(), p.pixel.Get()); ComPtr<IDirect3DBaseTexture9> t; g.d->GetTexture(SceneSampler, &t); Check(t && w.counters.copies == before + 1, "a state block: bound again, no second copy"); } }
    for (const Pair& q : g.pairs) if (q.flat) {
        w.Set(more); g.Render(q, nullptr, a); g.lend = false; Check(!g.Render(q, &w, b) && a == b, "flat ocean without a scene distance: byte-identical to the original"); g.lend = true;
        g.Bind(q); g.d->SetTexture(0, g.noise.Get()); w.Frame(); { Draw draw(&w, g.d.Get(), q.vertex.Get(), q.pixel.Get(), g.depth.Get()); ComPtr<IDirect3DBaseTexture9> t; g.d->GetTexture(0, &t); Check(draw.water && t.Get() == g.depth.Get(), "flat ocean: the distance is lent"); }
        ComPtr<IDirect3DBaseTexture9> t; DWORD u = 0, f = 0; g.d->GetTexture(0, &t); g.d->GetSamplerState(0, D3DSAMP_ADDRESSU, &u); g.d->GetSamplerState(0, D3DSAMP_MINFILTER, &f);
        Check(t.Get() == g.noise.Get() && u == D3DTADDRESS_WRAP && f == D3DTEXF_LINEAR, "and sampler 0 put back"); w.Set(on);
    }
    Falls(g, w, more, on);
    Rain(g, w, folder, more, on);
    Horizon(g, w, more, on);
    {   // The picture is read again after Release; a failed texture is tried once until then.
        const std::wstring own = folder + L"\\again.bin"; const auto bytes = File(texture);
        const auto put = [&](size_t size) { std::ofstream(own.c_str(), std::ios::binary).write(bytes.data(), size); };
        put(bytes.size()); Water again; Check(again.Open(table, own, on) && g.Render(p, &again, a), "own copy of the picture used");
        again.Lost(g.d.Get()); Check(g.Render(p, &again, b) && a == b, "lost scene copy: same picture");
        put(bytes.size() / 2); again.Release(g.d.Get()); Check(!g.Render(p, &again, b), "picture damaged after Release: original");
        put(bytes.size()); Check(!g.Render(p, &again, b), "no second try while drawing");
        again.Release(g.d.Get()); Check(g.Render(p, &again, b) && a == b, "after the next Release: read again, same picture");
        again.Release(g.d.Get());
    }
    auto raw = File(table);
    const auto damaged = [&](size_t at, size_t keep, const char* what) {
        auto bytes = raw; if (at < bytes.size()) bytes[at] ^= 1; bytes.resize(std::min(bytes.size(), keep));
        const std::wstring path = folder + L"\\damaged.bin"; std::ofstream(path.c_str(), std::ios::binary).write(bytes.data(), bytes.size());
        Water bad; Check(!bad.Open(path, texture, on) && !g.Render(p, &bad, b), what);
    };
    damaged(60, raw.size(), "damaged table refused"); damaged(raw.size() - 9, raw.size(), "damaged program refused"); damaged(raw.size(), raw.size() / 2, "short file refused");
    { Water none; Check(!none.Open(folder + L"\\missing", texture, on) && !none.Open(table, table, on) && !g.Render(p, &none, b), "missing files and a wrong texture: original"); }
    g.Render(p, &w, a); w.Lost(g.d.Get());
    g.target.Reset(); g.copy.Reset(); g.done.Reset();
    { ComPtr<IDirect3DSurface9> back; g.d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back); g.d->SetRenderTarget(0, back.Get()); }
    Check(SUCCEEDED(g.d->Reset(&g.pp)) && g.Targets(), "device reset succeeds with the scene copy given back");
    Check(g.Render(p, &w, b) && a == b, "same picture after the reset");
    w.Set(more); g.Render(p, &w, a); w.Lost(g.d.Get()); Check(g.Render(p, &w, b) && a == b, "additions: same picture after a lost scene copy");
    for (const float strength : {0.f, 1.f}) for (const Pair& q : g.pairs) {
        Settings timed = more; timed.strong = strength; w.Set(timed);
        std::array<std::vector<double>, 2> times;
        for (int n = 0; n < 32; ++n) {
            g.Bind(q); g.d->BeginScene(); g.Wait(); const double t = Now();
            for (int i = 0; i < 40; ++i) { if (n % 2) w.Frame(); Draw draw(n % 2 ? &w : nullptr, g.d.Get(), q.vertex.Get(), q.pixel.Get(), g.depth.Get()); g.Plane(); }
            g.Wait(); if (n > 1) times[n % 2].push_back((Now() - t) / 40); g.d->EndScene();
        }
        for (auto& t : times) std::sort(t.begin(), t.end());
        std::printf("  %-28s %s additions, full picture of water %.3f -> %.3f ms (with one scene copy each)\n", q.name.c_str(), strength > 0 ? "strong" : "calm", times[0][7], times[1][7]);
    }
    { g.Bind(p); const double t = Now(); for (int n = 0; n < 20000; ++n) Draw draw(&w, g.d.Get(), p.vertex.Get(), p.pixel.Get()); std::printf("  processor: %.2f us per replaced draw\n", (Now() - t) / 20); }
    w.Release(g.d.Get());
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
