// Original against replacement material programs on a given D3D9On12 runtime (docs/REMASTER-MATERIALS.md).
//   materials_fixture.exe <runtime folder or -> <prepared folder> check|craft|surfaces|shimmer|cost
#include <algorithm>
#include <cstdio>
#include <fstream>
#include "remaster_material.h"
#include <d3d9on12.h>
#include "remaster_units.h"
#include "fixture_card.h"
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "user32.lib")
using namespace RemasterMaterial;

namespace {
int failures = 0;
bool Check(bool good, const char* what) { if (!good) ++failures; std::printf("  %s %s\n", good ? "ok  " : "FAIL", what); std::fflush(stdout); return good; }
double Now() { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return 1000.0 * t.QuadPart / f.QuadPart; }
constexpr UINT W = 1707, H = 960;

std::vector<char> File(const std::wstring& path) {
    std::ifstream in(path.c_str(), std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

struct Pair { std::string name; unsigned group; ComPtr<IDirect3DVertexShader9> vertex, own; ComPtr<IDirect3DPixelShader9> pixel; };
using Picture = std::vector<DWORD>;
constexpr unsigned Borrower = 99;  // group of the unit programs here
RemasterUnits::Units* s_units = nullptr;

// As the host: a material program, or a unit program with the surfaces lent to it.
struct AnyDraw {
    Draw own; bool unit;
    AnyDraw(const Pair& p, Materials* m, IDirect3DDevice9* d) : own(p.group == Borrower ? nullptr : m, d, p.vertex.Get(), p.pixel.Get()), unit(p.group == Borrower && s_units && m) {
        if (unit) { s_units->Surfaces(m->Lend(d)); unit = s_units->Begin(d, p.vertex.Get(), p.pixel.Get()); }
    }
    ~AnyDraw() { if (unit) s_units->End(own.device); }
    bool Replaced() const { return own.materials || unit; }
};

struct Stage {
    ComPtr<IDirect3D9> api; ComPtr<IDirect3DDevice9> d; ComPtr<IDirect3DSurface9> target, copy; ComPtr<IDirect3DTexture9> noise; ComPtr<IDirect3DVertexBuffer9> mesh; ComPtr<IDirect3DVertexDeclaration9> layout;
    ComPtr<IDirect3DQuery9> done; D3DPRESENT_PARAMETERS pp{}; UINT triangles = 0;
    std::vector<Pair> pairs;
    float graze = 0, stretch = 0;  // the wall seen from the side, its picture drawn out
    float sun = 1;  // -1: it stands behind the wall
    ComPtr<IDirect3DTexture9> dress[3];  // instead of the noise: colour, normals, mask

    bool Create(const wchar_t* runtime, const std::wstring& folder) {
        FixtureCard::Runtime(runtime);
        const HMODULE system = LoadLibraryExW(L"d3d9.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        using Entry = IDirect3D9* (WINAPI*)(UINT, D3D9ON12_ARGS*, UINT);
        const auto create = system ? reinterpret_cast<Entry>(GetProcAddress(system, "Direct3DCreate9On12")) : nullptr;
        if (!create) return false;
        D3D9ON12_ARGS args{}; args.Enable9On12 = TRUE;
        api.Attach(create(D3D_SDK_VERSION, &args, 1));
        WNDCLASSW type{}; type.lpfnWndProc = DefWindowProcW; type.hInstance = GetModuleHandleW(nullptr); type.lpszClassName = L"RemasterMaterials";
        RegisterClassW(&type);
        const HWND window = CreateWindowExW(0, type.lpszClassName, L"Remaster materials fixture", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, type.hInstance, nullptr);
        pp.Windowed = TRUE; pp.BackBufferWidth = pp.BackBufferHeight = 64; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = window; pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        if (!api || FAILED(FixtureCard::Create(api.Get(), window, &pp, &d))) return false;
        const D3DVERTEXELEMENT9 parts[] = {{0, 0, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()};
        if (FAILED(d->CreateVertexDeclaration(parts, &layout)) || !Targets()) return false;
        std::vector<float> points;
        for (int y = 0; y < 36; ++y) for (int x = 0; x < 64; ++x) for (const auto& c : {std::pair{0, 0}, {1, 0}, {0, 1}, {1, 0}, {1, 1}, {0, 1}}) { points.push_back((x + c.first) / 32.f - 1); points.push_back((y + c.second) / 18.f - 1); }
        triangles = static_cast<UINT>(points.size() / 6);
        void* to = nullptr;
        if (FAILED(d->CreateVertexBuffer(static_cast<UINT>(points.size() * 4), D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &mesh, nullptr)) || FAILED(mesh->Lock(0, 0, &to, 0))) return false;
        std::memcpy(to, points.data(), points.size() * 4); mesh->Unlock();
        if (!Load(folder + L"\\noise.bin", noise)) return false;
        std::ifstream list((folder + L"\\list.txt").c_str());
        Pair p;
        for (int n = 0; list >> p.name >> p.group; ++n) {
            const auto part = [&](const wchar_t* suffix) { return File(folder + L"\\" + std::to_wstring(n) + suffix); };
            const auto vs = part(L".vs"), ps = part(L".ps"), own = part(L".own");
            if (FAILED(d->CreateVertexShader(reinterpret_cast<const DWORD*>(vs.data()), p.vertex.ReleaseAndGetAddressOf())) || FAILED(d->CreatePixelShader(reinterpret_cast<const DWORD*>(ps.data()), p.pixel.ReleaseAndGetAddressOf()))
                || FAILED(d->CreateVertexShader(reinterpret_cast<const DWORD*>(own.data()), p.own.ReleaseAndGetAddressOf()))) return false;
            pairs.push_back(p);
        }
        return !pairs.empty();
    }
    bool Load(const std::wstring& path, ComPtr<IDirect3DTexture9>& to) {
        const auto image = File(path);
        UINT levels = 0; if (image.size() > 16) std::memcpy(&levels, image.data() + 12, 4);
        if (image.size() < 16 + 1024 * 1024 * 4 || levels > 11 || FAILED(d->CreateTexture(1024, 1024, levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &to, nullptr))) return false;
        const char* at = image.data() + 16;
        for (UINT n = 0; n < levels; ++n) { D3DLOCKED_RECT r{}; to->LockRect(n, &r, nullptr, 0); for (UINT y = 0; y < 1024u >> n; ++y, at += (1024 >> n) * 4) std::memcpy(static_cast<char*>(r.pBits) + size_t(y) * r.Pitch, at, (1024 >> n) * 4); to->UnlockRect(n); }
        return true;
    }
    bool Targets() {
        return SUCCEEDED(d->CreateRenderTarget(W, H, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, nullptr)) && SUCCEEDED(d->CreateOffscreenPlainSurface(W, H, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, nullptr))
            && SUCCEEDED(d->CreateQuery(D3DQUERYTYPE_EVENT, &done));
    }
    // across: metres over the picture's width; shift: pixels.
    void Bind(const Pair& p, float across, float shift_x = 0, float shift_y = 0, float tilt = 0) {
        d->SetRenderTarget(0, target.Get()); d->SetRenderState(D3DRS_ZENABLE, FALSE); d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d->SetVertexDeclaration(layout.Get()); d->SetStreamSource(0, mesh.Get(), 0, 8);
        d->SetVertexShader(p.own.Get()); d->SetPixelShader(p.pixel.Get());
        const float place[8] = {across / 2, across / 2 * H / W, 30 + shift_x * across / W, 20 + shift_y * across / W, tilt, graze, stretch, 0};
        d->SetVertexShaderConstantF(0, place, 2);
        for (DWORD s = 0; s < 8; ++s) {
            d->SetTexture(s, s < 3 && dress[s] ? dress[s].Get() : noise.Get());
            for (const auto& v : {std::pair{D3DSAMP_ADDRESSU, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_ADDRESSV, DWORD(D3DTADDRESS_WRAP)}, {D3DSAMP_MINFILTER, DWORD(D3DTEXF_ANISOTROPIC)}, {D3DSAMP_MAGFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MIPFILTER, DWORD(D3DTEXF_LINEAR)}, {D3DSAMP_MAXANISOTROPY, 4ul}})
                d->SetSamplerState(s, v.first, v.second);
        }
        float c[120][4];
        for (auto& r : c) for (float& v : r) v = .5f;
        const float set[][5] = {{2, .5f, 1, 0, 0}, {5, -.542f, -.542f, .643f, 0}, {6, 1.18f, 1.06f, .92f, 1}, {7, 1, .95f, .85f, 1}, {8, .4f, .45f, .55f, 1}, {12, .42f, .42f, .44f, 1}, {13, .28f, .3f, .36f, 1}, {14, .42f, .4f, .42f, 1}, {15, .3f, .32f, .38f, 1}, {16, .5f, .55f, .65f, 1}, {17, .2f, .18f, .16f, 1}, {32, .6f, 18, 0, 0}, {34, 1, 24, 0, 0}};
        for (const auto& s : set) std::memcpy(c[static_cast<int>(s[0])], s + 1, 16);
        for (int n = 0; n < 3; ++n) c[5][n] *= sun;
        // Real values of the ground: exponent, detail, displacement; light multipliers. Grass patches hold them one register lower.
        const float exponent[4] = {p.name == "PSLayerMain" ? 60.f : 30.f, .7f, .05f, .7f}, light[4] = {1.0447639f, 1, 1, 0};
        if (p.group == Ground) { std::memcpy(c[33], p.name == "PSGrassMain" ? light : exponent, 16); std::memcpy(c[34], light, 16); c[34][3] = 1; if (p.name != "PSGrassMain") c[32][1] = 2; }  // c32.y: channel of the layer's opacity, 0 to 3
        d->SetPixelShaderConstantF(0, c[0], 120);
    }
    void Mesh() { d->DrawPrimitive(D3DPT_TRIANGLELIST, 0, triangles); }
    bool Render(const Pair& p, Materials* m, Picture& out, float across, float sx = 0, float sy = 0, float tilt = 0) {
        bool replaced = false;
        if (m && s_units) s_units->Frame();
        if (m) m->Frame();  // several instances share the device here
        Bind(p, across, sx, sy, tilt);
        d->BeginScene(); d->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1, 0);
        { AnyDraw draw(p, m, d.Get()); replaced = draw.Replaced(); Mesh(); }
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

struct Difference { int most = 0; double mean = 0, over = 0; };
Difference Compare(const Picture& a, const Picture& b) {
    Difference r;
    for (size_t n = 0; n < a.size(); ++n) for (int s = 0; s < 24; s += 8) { const int v = std::abs(int(a[n] >> s & 255) - int(b[n] >> s & 255)); r.most = std::max(r.most, v); r.mean += v; r.over += v > 1; }
    r.mean /= a.size() * 3.; r.over /= a.size() * 3.;
    return r;
}
double Light(DWORD p) { return .299 * (p >> 16 & 255) + .587 * (p >> 8 & 255) + .114 * (p & 255); }

Settings Zero() { Settings s; for (float& v : s.rock) v = 0; for (float& v : s.stone) v = 0; for (float* v : {s.meadow, s.earth, s.ground}) for (int n = 0; n < 4; ++n) v[n] = 0; s.groups = Rock | Stone | Ground; return s; }
Settings Full() { Settings s; s.groups = Rock | Stone | Ground; return s; }
Settings Deep() { Settings s = Full(); s.groups |= Relief; return s; }
Settings Cheap() { Settings s = Deep(); s.groups |= Few; return s; }
// The programs that know the direction of the view.
bool HasRelief(const std::string& name) {
    for (const char* known : {"PSRock0Main", "PSRock1Main", "PSSediment0Main", "PSSediment1Main", "PSRoofMain", "PSRoofAlphaMain", "PSFortificationMain", "PSBumpLayerMain"}) if (name == known) return true;
    return name.rfind("PSDiffuseNormalSpecular", 0) == 0;
}

int RunCheck(Stage& g, const std::wstring& folder) {
    const std::wstring table = folder + L"\\materials.bin", rock = folder + L"\\rock.bin", grass = folder + L"\\grass.bin", soil = folder + L"\\soil.bin";
    Materials zero, full;
    if (!Check(zero.Open(table, rock, Zero(), grass, soil) && full.Open(table, rock, Full(), grass, soil), "material files opened")) return 1;
    Picture a, b, c;
    for (const Pair& p : g.pairs) {
        g.Render(p, nullptr, a, 120); const bool x = g.Render(p, &zero, b, 120), y = g.Render(p, &full, c, 120);
        const Difference none = Compare(a, b), all = Compare(a, c);
        double mean = 0; for (DWORD v : a) mean += Light(v); mean /= a.size();
        double changed = 0; for (DWORD v : c) changed += Light(v); changed /= c.size();
        std::printf("  %-44s mean %.0f; strength 0: max %d, mean %.4f, over 1: %.5f%%; default: max %d, mean %.2f, light %.0f\n", p.name.c_str(), mean, none.most, none.mean, none.over * 100, all.most, all.mean, changed);
        Check(x && y && none.most <= 2 && none.over < .0005, "strength 0 is the original within rounding");
        Check(all.mean > .05, "default strength changes the picture");
        ComPtr<IDirect3DPixelShader9> bound; g.d->GetPixelShader(&bound); Check(bound == p.pixel, "original program bound again");
        if (failures) break;
    }
    for (const Pair& p : g.pairs) {
        // 25 m across: near enough for the relief of buildings.
        Settings none = Deep(); none.relief[3] = 0;
        full.Set(Cheap()); g.Render(p, &full, b, 25); full.Set(Deep()); g.Render(p, &full, c, 25); if (HasRelief(p.name)) Check(Compare(b, c).most > 0, "fewer samples give another picture");
        full.Set(Full()); g.Render(p, &full, a, 25); full.Set(none); g.Render(p, &full, b, 25); full.Set(Deep()); g.Render(p, &full, c, 25);
        const Difference off = Compare(a, b), on = Compare(a, c);
        double before = 0, after = 0; for (DWORD v : a) before += Light(v); for (DWORD v : c) after += Light(v);
        std::printf("  relief %-37s strength 0: max %d; default: max %d, mean %.2f, light %.3f\n", p.name.c_str(), off.most, on.most, on.mean, after / before);
        Check(off.most == 0, "relief of strength 0 changes nothing");
        Check(HasRelief(p.name) ? on.mean > .2 : p.group == Ground || on.most == 0, "relief where the view is known, nothing elsewhere");
        Check(after > before * .7 && after < before * 1.1, "relief keeps the brightness");
        g.Render(p, &full, c, 6000); full.Set(Full()); g.Render(p, &full, a, 6000); Check(Compare(a, c).most == 0, "no relief from afar");
    }
    const Pair& first = g.pairs.front(); const Pair& last = *std::find_if(g.pairs.begin(), g.pairs.end(), [](const Pair& p) { return p.group == Stone; }); const Pair& ground = *std::find_if(g.pairs.begin(), g.pairs.end(), [](const Pair& p) { return p.group == Ground; });
    { Pair mixed = first; mixed.vertex = last.vertex; Check(!g.Render(mixed, &full, b, 120), "known pixel program with another vertex program: original"); }
    { Settings only = Full(); only.groups = Stone; full.Set(only); Check(!g.Render(first, &full, b, 120) && g.Render(last, &full, b, 120), "groups switch separately"); only.groups = 0; full.Set(only); Check(!g.Render(last, &full, b, 120), "off: nothing replaced"); full.Set(Full()); }
    { Materials older; Check(older.Open(table, rock, Full()) && !g.Render(ground, &older, b, 120) && g.Render(first, &older, b, 120), "without grass and soil: ground original, the rest replaced"); }
    { Materials bad; Check(bad.Open(table, rock, Full(), grass, table) && !g.Render(ground, &bad, b, 120), "wrong soil texture: ground original"); }
    { full.Frame(); const bool early = full.Again(g.d.Get()); g.Bind(ground, 120); const bool one = full.Begin(g.d.Get(), ground.vertex.Get(), ground.pixel.Get()); ComPtr<IDirect3DPixelShader9> a1, a2, a3; g.d->GetPixelShader(&a1); full.End(g.d.Get());
      const bool two = full.Again(g.d.Get()); g.d->GetPixelShader(&a2); full.End(g.d.Get()); g.d->GetPixelShader(&a3); Check(!early && one && two && a1 == a2 && a1 != ground.pixel && a3 == ground.pixel, "short way: same replacement, original back");
      const bool other = full.Begin(g.d.Get(), first.vertex.Get(), ground.pixel.Get()), after = full.Again(g.d.Get()); full.Set(Full()); Check(!other && !after && !full.Again(g.d.Get()), "short way ends with another pair and with new settings"); }
    { DWORD value = 0; float slot[4]{}; ComPtr<IDirect3DBaseTexture9> t; g.Render(first, &full, b, 120); full.Frame(); g.d->GetTexture(0, &t); g.d->GetSamplerState(0, D3DSAMP_MAXANISOTROPY, &value); g.d->GetPixelShaderConstantF(32, slot, 1);
      Check(t.Get() == g.noise.Get() && value == 4 && slot[1] == 18, "the game's texture, sampler and constants untouched"); }
    auto raw = File(table);
    const auto damaged = [&](size_t at, size_t keep, const char* what) {
        auto copy = raw; if (at < copy.size()) copy[at] ^= 1; copy.resize(std::min(copy.size(), keep));
        const std::wstring path = folder + L"\\damaged.bin"; std::ofstream(path.c_str(), std::ios::binary).write(copy.data(), copy.size());
        Materials bad; Check(!bad.Open(path, rock, Full()) && !g.Render(first, &bad, b, 120), what);
    };
    damaged(60, raw.size(), "damaged table refused"); damaged(raw.size() - 9, raw.size(), "damaged program refused"); damaged(raw.size(), raw.size() / 2, "short file refused");
    { Materials none; Check(!none.Open(folder + L"\\missing", rock, Full()) && !none.Open(table, table, Full()) && !g.Render(first, &none, b, 120), "missing files and a wrong texture: original"); }
    // Resolution change.
    g.Render(first, &full, a, 120); full.Release(g.d.Get()); zero.Release(g.d.Get());
    g.target.Reset(); g.copy.Reset(); g.done.Reset();
    { ComPtr<IDirect3DSurface9> back; g.d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back); g.d->SetRenderTarget(0, back.Get()); }
    Check(SUCCEEDED(g.d->Reset(&g.pp)) && g.Targets(), "device reset succeeds");
    Check(g.Render(first, &full, b, 120) && Compare(a, b).most == 0, "same picture after the reset");
    return failures != 0;
}

// Carts and ships share their programs with the houses and are told by their picture. The same picture with one of
// its four places changed is a house: the difference is what the craft part does.
int RunCraft(Stage& g, const std::wstring& folder) {
    Materials m;
    if (!Check(m.Open(folder + L"\\materials.bin", folder + L"\\rock.bin", Deep()), "material files opened")) return 1;
    for (const wchar_t* kind : {L"cart", L"ship"}) {
        ComPtr<IDirect3DTexture9> colour, house;
        const std::wstring path = folder + L"\\" + kind;
        if (!Check(g.Load(path + L"-d.bin", colour) && g.Load(path + L"-d.bin", house) && g.Load(path + L"-n.bin", g.dress[1]) && g.Load(path + L"-m.bin", g.dress[2]), "pictures of the archive")) return 1;
        const RECT place{995, 323, 1005, 333};  // the first of the four
        D3DLOCKED_RECT r{}; house->LockRect(0, &r, &place, 0); for (int y = 0; y < 10; ++y) std::memset(static_cast<char*>(r.pBits) + y * r.Pitch, 200, 40); house->UnlockRect(0);
        for (const Pair& p : g.pairs) {
            if (p.name.rfind("PSDiffuseNormal", 0)) continue;
            Picture a, b, c, far_a, far_b, plain_a, plain_b;
            g.dress[0] = house; m.Set(Deep()); g.Render(p, nullptr, a, 44); g.Render(p, &m, b, 44); g.Render(p, &m, far_a, 400); m.Set(Full()); g.Render(p, &m, plain_a, 44);
            g.dress[0] = colour; g.Render(p, &m, plain_b, 44); m.Set(Deep()); g.Render(p, &m, c, 44); g.Render(p, &m, far_b, 400);
            const Difference near_by = Compare(b, c), away = Compare(far_a, far_b), light = Compare(plain_a, plain_b);
            double before = 0, after = 0; for (DWORD v : b) before += Light(v); for (DWORD v : c) after += Light(v);
            std::printf("  %ls %-44s near: max %d, mean %.2f, light %.3f; far: over 1 %.4f%%; subtle: over 1 %.4f%%\n", kind, p.name.c_str(), near_by.most, near_by.mean, after / before, away.over * 100, light.over * 100);
            Check(near_by.mean > .5, "near: a different picture"); Check(after > before * .9 && after < before * 1.2, "the brightness stays");
            Check(away.over < .002 && light.over < .002, "far away and without relief: the house's own look");
            const auto save = [&](const Picture& x, const wchar_t* what) { std::ofstream out((folder + L"\\craft-" + kind + L"-" + std::wstring(p.name.begin(), p.name.end()) + what + L".bin").c_str(), std::ios::binary); out.write(reinterpret_cast<const char*>(x.data()), x.size() * 4); };
            save(a, L"-0"); save(b, L"-1"); save(c, L"-2");
        }
    }
    for (auto& t : g.dress) t.Reset();
    return failures != 0;
}

// Own drawn surfaces on real pictures of houses. The last level of each is the game's own: by it the picture is known.
int RunSurfaces(Stage& g, const std::wstring& folder) {
    Materials m;
    if (!Check(m.Open(folder + L"\\materials.bin", folder + L"\\rock.bin", Deep()), "material files opened")) return 1;
    m.Drawn(folder + L"\\classes.bin", folder + L"\\surfaces.bin");
    Settings off = Deep(), on = Deep(); on.groups |= Surfaces;
    const auto save = [&](const Picture& x, const std::wstring& what) { std::ofstream out((folder + L"\\surface-" + what + L".bin").c_str(), std::ios::binary); out.write(reinterpret_cast<const char*>(x.data()), x.size() * 4); };
    Picture a, b, c;
    for (const Pair& p : g.pairs) if (p.group == Stone) {
        m.Set(off); g.Render(p, &m, a, 25); m.Set(on); g.Render(p, &m, b, 25);
        // Window glass needs no picture that is known: its mask says where it is.
        if (p.name == "PSWindowMain") Check(Compare(a, b).most > 0, "glass mirrors the sky");
        else Check(Compare(a, b).most == 0, ("unknown picture unchanged: " + p.name).c_str());
    }
    // Tools and goods have no normal map: the unit programs show them and borrow the surfaces.
    RemasterUnits::Units units; s_units = &units;
    Check(units.Open(folder + L"\\units.bin", RemasterUnits::Look(RemasterUnits::Full)), "unit programs opened");
    for (const char* name : {"UnitsSurfaceSpecular", "UnitsSurfacePlain"}) {
        Pair p; p.name = name; p.group = Borrower;
        const std::wstring path = folder + L"\\" + std::wstring(p.name.begin(), p.name.end());
        const auto vs = File(path + L".vs"), ps = File(path + L".ps"), own = File(path + L".own");
        if (!Check(SUCCEEDED(g.d->CreateVertexShader(reinterpret_cast<const DWORD*>(vs.data()), &p.vertex)) && SUCCEEDED(g.d->CreatePixelShader(reinterpret_cast<const DWORD*>(ps.data()), &p.pixel))
            && SUCCEEDED(g.d->CreateVertexShader(reinterpret_cast<const DWORD*>(own.data()), &p.own)), name)) return 1;
        m.Set(off); Check(g.Render(p, &m, a, 25), "unit program drawn"); m.Set(on); g.Render(p, &m, b, 25); Check(Compare(a, b).most == 0, "unknown picture unchanged");
        g.pairs.push_back(p);
    }
    std::ifstream list((folder + L"\\dress.txt").c_str());
    std::string name, program; float metres = 0;
    while (list >> name >> program >> metres) {
        const std::wstring path = folder + L"\\" + std::wstring(name.begin(), name.end());
        if (!Check(g.Load(path + L"-d.bin", g.dress[0]) && g.Load(path + L"-n.bin", g.dress[1]) && g.Load(path + L"-m.bin", g.dress[2]), name.c_str())) return 1;
        const Pair& p = *std::find_if(g.pairs.begin(), g.pairs.end(), [&](const Pair& x) { return x.name == program; });
        const float scale = 44 / metres;  // the wall repeats its picture every 44 units
        for (const float wide : {15.f, 55.f}) {
            std::array<std::vector<double>, 2> times;
            for (int n = 0; n < 16; ++n) {
                m.Set(n % 2 ? on : off); g.Bind(p, wide * scale); g.d->BeginScene(); g.Wait();
                const double t = Now();
                for (int i = 0; i < 6; ++i) { AnyDraw draw(p, &m, g.d.Get()); g.Mesh(); }
                g.Wait();
                if (n > 1) times[n % 2].push_back((Now() - t) / 6);
                g.d->EndScene();
            }
            for (auto& t : times) std::sort(t.begin(), t.end());
            std::printf("  %s, %.0f m across: ms for a whole %ux%u picture %.3f -> %.3f\n", name.c_str(), wide, W, H, times[0][3], times[1][3]);
        }
        for (const auto& view : {std::pair{L"near", 11.f}, {L"normal", 55.f}, {L"zoom", 130.f}, {L"far", 900.f}}) {
            const float across = view.second * scale;
            g.Render(p, nullptr, c, across); m.Set(off); g.Render(p, &m, a, across); m.Set(on); g.Render(p, &m, b, across);
            const Difference d = Compare(a, b);
            double before = 0, after = 0; for (DWORD v : a) before += Light(v); for (DWORD v : b) after += Light(v);
            double step[2]{};
            for (int k = 0; k < 2; ++k) { m.Set(k ? on : off); Picture x, y; g.Render(p, &m, x, across, .25f, .11f, .5f); g.Render(p, &m, y, across, .5f, .22f, .5f); for (size_t n = 0; n < x.size(); ++n) step[k] += std::abs(Light(x[n]) - Light(y[n])); step[k] /= x.size(); }
            std::printf("  %s %ls: max %d, mean %.2f, light %.3f; quarter pixel step %.2f -> %.2f\n", name.c_str(), view.first, d.most, d.mean, after / before, step[0], step[1]);
            if (view.second < 200) Check(d.mean > .4 && after > before * .93 && after < before * 1.07, "drawn, brightness kept"); else Check(d.most == 0, "nothing from afar");
            const std::wstring tag = path.substr(folder.size() + 1) + L"-" + view.first;
            save(c, tag + L"-0"); save(a, tag + L"-1"); save(b, tag + L"-2");
        }
        if (name == "s_camp_tent") {  // cloth lets the sun through, wood beside it does not
            const float across = 11 * scale; g.sun = -1; m.Set(off); g.Render(p, &m, a, across); m.Set(on); g.Render(p, &m, b, across); g.sun = 1;
            size_t glow = 0; for (size_t n = 0; n < a.size(); ++n) glow += Light(b[n]) > Light(a[n]) + 12;
            std::printf("  %s against the sun: %.1f %% of the picture glows\n", name.c_str(), 100. * glow / a.size()); Check(glow > a.size() / 10 && glow < a.size() * 9 / 10, "light through the cloth");
            save(a, path.substr(folder.size() + 1) + L"-behind-1"); save(b, path.substr(folder.size() + 1) + L"-behind-2");
        }
    }
    for (auto& t : g.dress) t.Reset();
    units.Release(); s_units = nullptr;
    // Ground and houses share two samplers.
    Materials both; Check(both.Open(folder + L"\\materials.bin", folder + L"\\rock.bin", on, folder + L"\\grass.bin", folder + L"\\soil.bin"), "with the ground"); both.Drawn(folder + L"\\classes.bin", folder + L"\\surfaces.bin");
    const auto kind = [&](unsigned group) -> const Pair& { return *std::find_if(g.pairs.begin(), g.pairs.end(), [=](const Pair& x) { return x.group == group; }); };
    both.Set(off); g.Render(kind(Ground), &both, a, 40); both.Set(on);
    both.Frame(); g.Bind(kind(Stone), 40); g.d->BeginScene(); { Draw draw(&both, g.d.Get(), kind(Stone).vertex.Get(), kind(Stone).pixel.Get()); g.Mesh(); } g.d->EndScene();
    g.Bind(kind(Ground), 40); g.d->BeginScene(); g.d->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1, 0); { Draw draw(&both, g.d.Get(), kind(Ground).vertex.Get(), kind(Ground).pixel.Get()); g.Mesh(); } g.d->EndScene();
    D3DLOCKED_RECT r{}; g.d->GetRenderTargetData(g.target.Get(), g.copy.Get()); g.copy->LockRect(&r, nullptr, D3DLOCK_READONLY); b.resize(W * H); for (UINT y = 0; y < H; ++y) std::memcpy(&b[y * W], static_cast<char*>(r.pBits) + size_t(y) * r.Pitch, W * 4); g.copy->UnlockRect();
    Check(Compare(a, b).most == 0, "ground after a house in one frame: its own pictures again");
    { Materials bad; bad.Open(folder + L"\\materials.bin", folder + L"\\rock.bin", on); bad.Drawn(folder + L"\\rock.bin", folder + L"\\surfaces.bin"); m.Set(off); g.Render(kind(Stone), &m, a, 40); Check(g.Render(kind(Stone), &bad, b, 40) && Compare(a, b).most == 0, "wrong class picture: as without the part"); }
    return failures != 0;
}

// Subpixel shifts of the same view: content finer than a pixel shows as change per shift.
// step = mean change between neighbouring quarter-pixel shifts; detail = contrast of neighbouring pixels.
int RunShimmer(Stage& g, const std::wstring& folder) {
    Materials m; Settings s = Deep(); s.mip_bias = 0;
    if (!m.Open(folder + L"\\materials.bin", folder + L"\\rock.bin", s)) return 1;
    std::printf("  metres across | tilt | program | original: step, detail, ratio | replacement: step, detail, ratio\n");
    for (const char* name : {"PSRock0Main", "PSRoofMain", "PSRock2Main", "PSSediment2Main", "PSMountain0Main", "PSDiffuseNormalSpecularStandardMain"}) for (const float across : {20.f, 40.f, 120.f, 400.f, 1200.f}) for (const float tilt : {0.f, .7f}) {
        const Pair& p = *std::find_if(g.pairs.begin(), g.pairs.end(), [&](const Pair& x) { return x.name == name; });
        double row[2][2]{};
        for (int k = 0; k < 2; ++k) {
            Picture before, now; double step = 0, detail = 0; int steps = 0;
            for (int n = 0; n < 5; ++n) {
                g.Render(p, k ? &m : nullptr, now, across, n * .25f, n * .11f, tilt);
                for (UINT y = 40; y < H - 40; y += 3) for (UINT x = 40; x < W - 40; x += 3) { const size_t i = size_t(y) * W + x; if (n) step += std::abs(Light(now[i]) - Light(before[i])); else detail += std::abs(Light(now[i]) - Light(now[i + 1])); if (!n) ++steps; }
                before = now;
            }
            row[k][0] = step / 4 / steps; row[k][1] = detail / steps;
        }
        std::printf("  %5.0f | %.1f | %-36s | %.2f %.2f %.2f | %.2f %.2f %.2f\n", across, tilt, name, row[0][0], row[0][1], row[0][0] / row[0][1], row[1][0], row[1][1], row[1][0] / row[1][1]);
    }
    return 0;
}

// Rocks near by, from the side, with a drawn out picture. The height along the ray must be read as coarse as its
// steps are long: finer, neighbouring pixels stop at places that have nothing to do with each other, and the rock tears into a comb.
int RunStreaks(Stage& g, const std::wstring& folder) {
    Materials m;
    if (!Check(m.Open(folder + L"\\materials.bin", folder + L"\\rock.bin", Full()), "material files opened")) return 1;
    for (const char* name : {"PSRock0Main", "PSRock1Main", "PSSediment0Main"}) for (const float across : {8.f, 25.f, 110.f}) for (const float graze : {0.f, .5f, .9f}) for (const float stretch : {0.f, 3.f}) {
        const Pair& p = *std::find_if(g.pairs.begin(), g.pairs.end(), [&](const Pair& x) { return x.name == name; });
        g.graze = graze; g.stretch = stretch;
        Picture a, b; double fine[2]{};
        m.Set(Full()); g.Render(p, &m, a, across); m.Set(Deep()); g.Render(p, &m, b, across);
        for (int k = 0; k < 2; ++k) for (UINT y = 40; y < H - 40; y += 2) for (UINT x = 40; x < W - 40; x += 2) {
            const Picture& q = k ? b : a; const size_t i = size_t(y) * W + x;
            fine[k] += std::abs(2 * Light(q[i]) - Light(q[i - 1]) - Light(q[i + 1])) + std::abs(2 * Light(q[i]) - Light(q[i - W]) - Light(q[i + W]));
        }
        std::printf("  %-16s %4.0f m, side %.1f, stretch %.0f: finest detail %.2f -> %.2f, x%.2f\n", name, across, graze, stretch + 1, fine[0] * 4 / a.size(), fine[1] * 4 / a.size(), fine[1] / fine[0]);
        if (across < 100) Check(fine[1] < fine[0] * 1.45, "no comb in the relief");
        std::ofstream out((folder + L"\\streak-" + std::wstring(p.name.begin(), p.name.end()) + L"-" + std::to_wstring(int(across)) + L"-" + std::to_wstring(int(graze * 10)) + L"-" + std::to_wstring(int(stretch)) + L".bin").c_str(), std::ios::binary);
        out.write(reinterpret_cast<const char*>(a.data()), a.size() * 4); out.write(reinterpret_cast<const char*>(b.data()), b.size() * 4);
    }
    g.graze = g.stretch = 0;
    return failures != 0;
}

int RunCost(Stage& g, const std::wstring& folder) {
    Materials m;
    if (!m.Open(folder + L"\\materials.bin", folder + L"\\rock.bin", Full(), folder + L"\\grass.bin", folder + L"\\soil.bin")) return 1;
    std::printf("  ms for one full %ux%u picture, median of 15 batches of 60: original, replaced, cheap relief, full relief\n", W, H);
    for (const float across : {25.f}) for (const Pair& p : g.pairs) {
        std::array<std::vector<double>, 4> times;
        for (int n = 0; n < 64; ++n) {
            const int k = n % 4; m.Set(k == 3 ? Deep() : k == 2 ? Cheap() : Full());
            g.Bind(p, across); g.d->BeginScene(); g.Wait();
            const double t = Now();
            for (int i = 0; i < 60; ++i) { Draw draw(k ? &m : nullptr, g.d.Get(), p.vertex.Get(), p.pixel.Get()); g.Mesh(); }
            g.Wait();
            if (n > 3) times[k].push_back((Now() - t) / 60);
            g.d->EndScene();
        }
        for (auto& t : times) std::sort(t.begin(), t.end());
        std::printf("  %-44s %.3f %.3f %.3f %.3f\n", p.name.c_str(), times[0][7], times[1][7], times[2][7], times[3][7]);
    }
    // Processor time of the substitution itself.
    const Pair& p = g.pairs.front(); g.Bind(p, 120); const double t = Now();
    for (int n = 0; n < 100000; ++n) Draw draw(&m, g.d.Get(), p.vertex.Get(), p.pixel.Get());
    std::printf("  CPU: %.2f us per replaced draw\n", (Now() - t) / 100);
    return 0;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) return 2;
    Stage g;
    if (!g.Create(argv[1], argv[2])) { std::printf("No D3D9On12 device or fixture data.\n"); return 3; }
    const std::wstring mode = argv[3];
    const int code = mode == L"check" ? RunCheck(g, argv[2]) : mode == L"craft" ? RunCraft(g, argv[2]) : mode == L"surfaces" ? RunSurfaces(g, argv[2]) : mode == L"streaks" ? RunStreaks(g, argv[2]) : mode == L"shimmer" ? RunShimmer(g, argv[2]) : mode == L"cost" ? RunCost(g, argv[2]) : 2;
    std::printf("%s\n", code ? "FAILED" : "PASSED");
    return code;
}
